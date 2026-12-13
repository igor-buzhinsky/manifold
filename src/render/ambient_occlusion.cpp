#include "render/ambient_occlusion.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

#include <glm/gtc/type_ptr.hpp>
#include <glm/matrix.hpp>

#include "render/gl_util.hpp"
#include "render/lighting.hpp"

namespace manifold {

namespace {

/// Draws the view-space normals of the world, with its depth, see AmbientOcclusion::begin_geometry().
constexpr const char* kGeometryVertexShader = R"glsl(
#version 410 core
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;

uniform mat4 u_view;
uniform mat4 u_projection;

out vec3 v_normal;

void main() {
    v_normal = mat3(u_view) * a_normal;  // The view only turns and moves, so it turns normals as it turns directions.
    gl_Position = u_projection * u_view * vec4(a_position, 1.0);
}
)glsl";

/// See kGeometryVertexShader.
constexpr const char* kGeometryFragmentShader = R"glsl(
#version 410 core
in vec3 v_normal;
out vec4 normal;

void main() {
    normal = vec4(normalize(v_normal), 1.0);
}
)glsl";

/// A triangle that covers the whole frame, without attributes, for the passes over each pixel.
constexpr const char* kFrameVertexShader = R"glsl(
#version 410 core
out vec2 v_uv;

void main() {
    vec2 corner = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    v_uv = corner;
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

/// For each pixel, the share of the points in the hemisphere above its surface, within u_radius, that the depth of the
/// frame doesn't hide: the ambient light that arrives, before the blur. Each pixel turns the points by its own angle,
/// which repeats every 4 x 4 pixels, so the blur of 4 x 4 pixels evens out the noise.
constexpr const char* kOcclusionFragmentShader = R"glsl(
#version 410 core
in vec2 v_uv;
out vec4 occlusion;

uniform sampler2D u_depth;
uniform sampler2D u_normals;
uniform mat4 u_projection;
uniform mat4 u_inverse_projection;
uniform float u_radius;
uniform float u_strength;
uniform float u_bias;
uniform int u_samples;  // How many points each pixel tests, see AmbientOcclusionSettings::samples.

vec3 view_position(vec2 uv) {
    float depth = texture(u_depth, uv).r;
    vec4 position = u_inverse_projection * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return position.xyz / position.w;
}

void main() {
    if (texture(u_depth, v_uv).r >= 1.0) {
        occlusion = vec4(1.0);  // Nothing was drawn here.
        return;
    }
    vec3 position = view_position(v_uv);
    vec3 normal = normalize(texture(u_normals, v_uv).xyz);
    // Each pixel of a 4 x 4 pattern turns its points by its own angle and moves them by its own share of the distance
    // between two of them, so that neighbors test other points, which the blur of 4 x 4 pixels averages. The order of
    // a Bayer matrix spreads the angles evenly over the pattern.
    ivec2 cell = ivec2(mod(floor(gl_FragCoord.xy), 4.0));
    const int kBayer[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
    float order = (float(kBayer[cell.y * 4 + cell.x]) + 0.5) / 16.0;
    float angle = 6.2831853 * order;
    vec3 turned = vec3(cos(angle), sin(angle), 0.0);
    vec3 tangent = turned - normal * dot(turned, normal);
    if (dot(tangent, tangent) < 1e-6) {
        tangent = cross(normal, vec3(0.0, 0.0, 1.0));
    }
    tangent = normalize(tangent);
    vec3 bitangent = cross(normal, tangent);
    float hidden = 0.0;
    for (int i = 0; i < u_samples; ++i) {
        // Directions spread over the hemisphere, more of them near the normal, at distances that are more often short.
        float t = (float(i) + 0.5) / float(u_samples);
        float phi = float(i) * 2.3999632;
        float sine = sqrt(t);
        vec3 direction = (tangent * cos(phi) + bitangent * sin(phi)) * sine + normal * sqrt(1.0 - t);
        float scale = fract(float(i) * 0.618034 + order);
        vec3 point = position + direction * mix(0.15, 1.0, scale * scale) * u_radius;
        vec4 clip = u_projection * vec4(point, 1.0);
        vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
            continue;
        }
        float scene_z = view_position(uv).z;
        // Surfaces far in front of the point, such as a pillar between it and the camera, don't occlude it.
        float in_range = smoothstep(0.0, 1.0, u_radius / max(abs(position.z - scene_z), 1e-4));
        hidden += (scene_z >= point.z + u_bias ? 1.0 : 0.0) * in_range;
    }
    float arrives = 1.0 - hidden / float(u_samples);
    occlusion = vec4(pow(clamp(arrives, 0.0, 1.0), u_strength));
}
)glsl";

/// Averages the occlusion over 4 x 4 pixels, the size of the pattern of kOcclusionFragmentShader.
constexpr const char* kBlurFragmentShader = R"glsl(
#version 410 core
in vec2 v_uv;
out vec4 blurred;

uniform sampler2D u_occlusion;

void main() {
    vec2 texel = 1.0 / vec2(textureSize(u_occlusion, 0));
    float sum = 0.0;
    for (int y = -2; y < 2; ++y) {
        for (int x = -2; x < 2; ++x) {
            // Whole texels from the center of this one, so that each of the 4 x 4 is read once: half texels would land
            // on the borders between texels, where nearest filtering may read one twice and miss another.
            sum += texture(u_occlusion, v_uv + vec2(x, y) * texel).r;
        }
    }
    blurred = vec4(sum / 16.0);
}
)glsl";

/// Makes a texture of `width` x `height` pixels without mipmaps, with nearest filtering and clamped to its edges, in
/// place of `texture` if that isn't 0.
void make_texture(GLuint& texture, int width, int height, GLint internal_format, GLenum format, GLenum type) {
    glDeleteTextures(1, &texture);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, internal_format, width, height, 0, format, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

/// The textures that a framebuffer draws into.
struct Attachments {
    GLuint color = 0;
    GLuint depth = 0;  ///< 0 for none.
};

/// Attaches `textures` to `framebuffer`.
///
/// \throws std::runtime_error if the framebuffer is then incomplete.
void attach(GLuint framebuffer, const Attachments& textures) {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures.color, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, textures.depth, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        throw std::runtime_error("the framebuffer of ambient occlusion is incomplete");
    }
}

}  // namespace

AmbientOcclusion::AmbientOcclusion()
    : geometry_program_(link_program(kGeometryVertexShader, kGeometryFragmentShader)),
      occlusion_program_(link_program(kFrameVertexShader, kOcclusionFragmentShader)),
      blur_program_(link_program(kFrameVertexShader, kBlurFragmentShader)) {
    glGenVertexArrays(1, &empty_vertex_array_);
    glGenFramebuffers(1, &geometry_framebuffer_);
    glGenFramebuffers(1, &occlusion_framebuffer_);
    glGenFramebuffers(1, &blur_framebuffer_);
    glUseProgram(occlusion_program_);
    glUniform1i(glGetUniformLocation(occlusion_program_, "u_depth"), 0);
    glUniform1i(glGetUniformLocation(occlusion_program_, "u_normals"), 1);
    glUseProgram(blur_program_);
    glUniform1i(glGetUniformLocation(blur_program_, "u_occlusion"), 0);
}

AmbientOcclusion::~AmbientOcclusion() {
    const std::array<GLuint, 4> textures{depth_, normals_, occlusion_, blurred_};
    glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
    const std::array<GLuint, 3> framebuffers{geometry_framebuffer_, occlusion_framebuffer_, blur_framebuffer_};
    glDeleteFramebuffers(static_cast<GLsizei>(framebuffers.size()), framebuffers.data());
    glDeleteVertexArrays(1, &empty_vertex_array_);
    glDeleteProgram(blur_program_);
    glDeleteProgram(occlusion_program_);
    glDeleteProgram(geometry_program_);
}

void AmbientOcclusion::resize(int width, int height) {
    if (width == width_ && height == height_) {
        return;
    }
    width_ = width;
    height_ = height;
    make_texture(depth_, width, height, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_FLOAT);
    make_texture(normals_, width, height, GL_RGBA16F, GL_RGBA, GL_FLOAT);
    make_texture(occlusion_, width, height, GL_R8, GL_RED, GL_UNSIGNED_BYTE);
    make_texture(blurred_, width, height, GL_R8, GL_RED, GL_UNSIGNED_BYTE);
    // The blurred occlusion is read at the pixels of the lit pass, which may fall between those of the texture.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    attach(geometry_framebuffer_, {.color = normals_, .depth = depth_});
    attach(occlusion_framebuffer_, {.color = occlusion_});
    attach(blur_framebuffer_, {.color = blurred_});
}

void AmbientOcclusion::begin_geometry(int frame_width, int frame_height, const glm::mat4& view,
                                      const glm::mat4& projection) {
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer_);
    std::array<GLint, 4> viewport{};
    glGetIntegerv(GL_VIEWPORT, viewport.data());
    previous_viewport_ = {.x = viewport[0], .y = viewport[1], .width = viewport[2], .height = viewport[3]};
    // A lower resolution costs less, and the occlusion is soft anyway.
    const int divisor = std::clamp(divisor_, 1, 8);
    const int width = std::max(1, frame_width / divisor);
    const int height = std::max(1, frame_height / divisor);
    resize(width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, geometry_framebuffer_);
    glViewport(0, 0, width, height);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(geometry_program_);
    glUniformMatrix4fv(glGetUniformLocation(geometry_program_, "u_view"), 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(glGetUniformLocation(geometry_program_, "u_projection"), 1, GL_FALSE,
                       glm::value_ptr(projection));
}

void AmbientOcclusion::compute(const glm::mat4& projection, const AmbientOcclusionSettings& settings) const {
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(empty_vertex_array_);

    glBindFramebuffer(GL_FRAMEBUFFER, occlusion_framebuffer_);
    glUseProgram(occlusion_program_);
    glUniformMatrix4fv(glGetUniformLocation(occlusion_program_, "u_projection"), 1, GL_FALSE,
                       glm::value_ptr(projection));
    const glm::mat4 inverse = glm::inverse(projection);
    glUniformMatrix4fv(glGetUniformLocation(occlusion_program_, "u_inverse_projection"), 1, GL_FALSE,
                       glm::value_ptr(inverse));
    glUniform1f(glGetUniformLocation(occlusion_program_, "u_radius"), settings.radius);
    glUniform1f(glGetUniformLocation(occlusion_program_, "u_strength"), settings.strength);
    glUniform1f(glGetUniformLocation(occlusion_program_, "u_bias"), settings.bias);
    glUniform1i(glGetUniformLocation(occlusion_program_, "u_samples"), std::clamp(settings.samples, 1, 64));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, normals_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, depth_);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_FRAMEBUFFER, blur_framebuffer_);
    glUseProgram(blur_program_);
    glBindTexture(GL_TEXTURE_2D, occlusion_);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glEnable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous_framebuffer_));
    glViewport(previous_viewport_.x, previous_viewport_.y, previous_viewport_.width, previous_viewport_.height);
}

}  // namespace manifold
