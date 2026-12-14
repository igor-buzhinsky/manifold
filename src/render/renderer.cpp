#include "render/renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <glad/gl.h>
#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include "render/camera.hpp"
#include "render/gl_util.hpp"
#include "render/lighting.hpp"
#include "render/monster_art.hpp"
#include "render/shadow_map.hpp"
#include "render/texture_image.hpp"
#include "render/viewport.hpp"
#include "render/water.hpp"
#include "render/world_mesh.hpp"
#include "world/door.hpp"
#include "world/item_pile.hpp"
#include "world/monster.hpp"
#include "world/monster_sprites.hpp"
#include "world/torch.hpp"
#include "world/world.hpp"

namespace manifold {

namespace {

/// Passes world positions, normals, texture coordinates and materials to the fragment shader.
constexpr const char* kVertexShader = R"glsl(
#version 410 core
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec3 a_color;
layout(location = 4) in float a_texture_weight;

uniform mat4 u_view_projection;
uniform float u_cut_height;  // See DrawOptions::cut_height. Only used while GL_CLIP_DISTANCE0 is on.

out vec3 v_position;
out vec3 v_normal;
out vec2 v_uv;
out vec3 v_color;
out float v_texture_weight;

invariant gl_Position;

void main() {
    v_position = a_position;
    v_normal = a_normal;
    v_uv = a_uv;
    v_color = a_color;
    v_texture_weight = a_texture_weight;
    gl_ClipDistance[0] = u_cut_height - a_position.z;
    gl_Position = u_view_projection * vec4(a_position, 1.0);
}
)glsl";

/// The GLSL that shows what is seen through water, as through_water() of render/water.hpp does, with its uniforms:
/// u_eye (where the camera is), u_water_level (the height of the surface, far below the level if it has no water) and
/// u_water_fog (see water_fog_color()).
std::string water_functions() {
    return std::format(R"glsl(
uniform vec3 u_eye;
uniform float u_water_level;
uniform vec3 u_water_fog;

const float kWaterVisibility = {};
const float kWaterTintDistance = {};
const vec3 kWaterTint = vec3({}, {}, {});

float underwater_length(vec3 point) {{
    float sight = distance(u_eye, point);
    bool eye_under = u_eye.z < u_water_level;
    bool point_under = point.z < u_water_level;
    if (eye_under == point_under) {{
        return eye_under ? sight : 0.0;
    }}
    float crossing = (u_water_level - u_eye.z) / (point.z - u_eye.z);
    return eye_under ? crossing * sight : (1.0 - crossing) * sight;
}}

// `color`, a display color at `point`, as seen through the water between it and the eye.
vec3 through_water(vec3 color, vec3 point) {{
    float under = underwater_length(point);
    if (under <= 0.0) {{
        return color;
    }}
    vec3 tinted = mix(color, color * kWaterTint, 1.0 - exp(-under / kWaterTintDistance));
    return mix(tinted, u_water_fog, 1.0 - exp(-under / kWaterVisibility));
}}
)glsl",
                       kWaterVisibility, kWaterTintDistance, kWaterTint.r, kWaterTint.g, kWaterTint.b);
}

/// `source`, a shader, with water_functions() after the line of its version.
std::string with_water(const std::string& source) {
    const std::size_t line_end = source.find('\n', source.find("#version")) + 1;
    return source.substr(0, line_end) + water_functions() + source.substr(line_end);
}

/// The size of the light array in kLightingFunctions.
static_assert(kMaxLights == 32, "update u_lights in kLightingFunctions");

/// The lights and the functions that light a point with them, which the fragment shaders of the world
/// (kFragmentShaderStart) and of the sprites (kSpriteFragmentShaderStart) share: the ambient light and the point
/// lights, with their shadows.
///
/// Lighting is computed in linear RGB and then tonemapped and converted to sRGB for the display.
constexpr const char* kLightingFunctions = R"glsl(
struct Light {
    vec4 position_range;   // xyz: position, w: range.
    vec4 color_intensity;  // rgb: color, a: intensity.
    vec4 shadow;           // x: layer of the light's shadow map in u_shadow_maps, or -1 for no shadows.
};

layout(std140) uniform Lights {
    Light u_lights[32];
    int u_light_count;
};

uniform samplerCubeArrayShadow u_shadow_maps;
uniform vec3 u_ambient;
uniform float u_shadow_bias;  // See kShadowBias.

// Surfaces closer to a light than 0.3 m are lit as if they were 0.3 m away. This keeps the walls right
// behind torch flames from turning white.
const float kMinDistanceSquared = 0.09;

// How much of light i reaches `position`: 1 if nothing is in the way, 0 if it is in shadow.
//
// The shadow map holds, for each direction, the distance from the light to the nearest back face of what is in
// the way, or the midpoint between it and the nearest front face (see ShadowSettings::midpoint), divided by the
// range. Linear filtering mixes the results of the 2 x 2 nearest texels, which
// softens the edges of shadows.
//
// This is called in non-uniform control flow, where implicit derivatives are undefined. That is harmless
// only because the shadow maps have no mipmaps, so texture() doesn't use the level of detail. Adding
// mipmaps would need the lookup to move out of the branches.
float light_reaching(int i, vec3 position) {
    float layer = u_lights[i].shadow.x;
    if (layer < 0.0) {
        return 1.0;
    }
    vec3 from_light = position - u_lights[i].position_range.xyz;
    float reference = (length(from_light) - u_shadow_bias) / u_lights[i].position_range.w;
    return texture(u_shadow_maps, vec4(from_light, layer), reference);
}

// The light that reaches `position` on a surface with the unit `normal`, in linear RGB.
//
// `wrap` lets light reach around the surface, for a picture of a round object: 0 for a flat surface, which a light
// reaches by the cosine of its angle to the normal, and 1 for one that a light reaches by half of that plus a half, so
// even from the side, as if the light fell on the round object.
vec3 irradiance(vec3 position, vec3 normal, float wrap) {
    vec3 result = u_ambient;
    for (int i = 0; i < u_light_count; ++i) {
        vec3 to_light = u_lights[i].position_range.xyz - position;
        float range = u_lights[i].position_range.w;
        float distance_squared = dot(to_light, to_light);
        if (distance_squared >= range * range) {
            continue;  // Out of range, where the light adds nothing, which also saves the shadow map lookup.
        }
        float cosine = dot(normal, to_light * inversesqrt(max(distance_squared, 1e-6)));
        float diffuse = max((cosine + wrap) / (1.0 + wrap), 0.0);
        if (diffuse == 0.0) {
            continue;  // Facing away from the light, which also saves the shadow map lookup.
        }
        // Inverse-square falloff, faded smoothly to zero at the range: (1 - (d / range)^4)^2.
        float ratio = distance_squared / (range * range);
        float window = clamp(1.0 - ratio * ratio, 0.0, 1.0);
        vec3 light = u_lights[i].color_intensity.rgb * u_lights[i].color_intensity.a;
        result += light * diffuse * window * window / max(distance_squared, kMinDistanceSquared) *
                  light_reaching(i, position);
    }
    return result;
}

vec3 linear_to_srgb(vec3 color) {
    return mix(color * 12.92, 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, color));
}

// The color of the light `radiance` on the display: Reinhard tonemapping maps any brightness into [0, 1), which is
// then converted to sRGB.
vec4 display_color(vec3 radiance) {
    return vec4(linear_to_srgb(radiance / (1.0 + radiance)), 1.0);
}
)glsl";

/// Lights each pixel of the world with the ambient light and the point lights, see kLightingFunctions, which comes
/// between its two parts.
constexpr const char* kFragmentShaderStart = R"glsl(
#version 410 core
in vec3 v_position;
in vec3 v_normal;
in vec2 v_uv;
in vec3 v_color;
in float v_texture_weight;

uniform sampler2D u_texture;
uniform sampler2D u_occlusion;      // See AmbientOcclusion::result().
uniform bool u_occlusion_on;        // Whether u_occlusion darkens the ambient light.
uniform bool u_occlusion_show;      // Whether to show only u_occlusion, see DrawOptions::ambient_occlusion_only.
uniform vec4 u_occlusion_viewport;  // The viewport that u_occlusion covers: x, y, width, height.
uniform bool u_lighting;  // If false, the surface has its plain color, without lights or shadows.
uniform bool u_cutaway;   // If true, back faces are the insides of solids that are cut open.

out vec4 frag_color;
)glsl";

/// See kFragmentShaderStart.
constexpr const char* kFragmentShaderEnd = R"glsl(
// Color of the cut through a solid, as seen from above, already sRGB.
const vec3 kCutColor = vec3(0.12, 0.12, 0.14);

void main() {
    if (u_cutaway && !gl_FrontFacing) {
        frag_color = vec4(kCutColor, 1.0);
        return;
    }
    // The texture has an sRGB format, so sampling returns linear RGB.
    vec3 albedo = v_color * mix(vec3(1.0), texture(u_texture, v_uv).rgb, v_texture_weight);
    if (!u_lighting) {
        frag_color = vec4(through_water(linear_to_srgb(albedo), v_position), 1.0);
        return;
    }
    vec3 light = irradiance(v_position, normalize(v_normal), 0.0);
    if (u_occlusion_on) {
        // Half a texel more: each texel of u_occlusion holds the average of a window centered half a texel before it.
        vec2 uv = (gl_FragCoord.xy - u_occlusion_viewport.xy) / u_occlusion_viewport.zw +
                  0.5 / vec2(textureSize(u_occlusion, 0));
        float arrives = texture(u_occlusion, uv).r;
        if (u_occlusion_show) {
            frag_color = vec4(vec3(arrives), 1.0);
            return;
        }
        light -= u_ambient * (1.0 - arrives);
    }
    vec3 color = display_color(albedo * light).rgb;
    frag_color = vec4(through_water(color, v_position), 1.0);
}
)glsl";

/// Draws each sprite, e.g. the bag of a pile of items (see BagView), as a quad that stands on its bottom edge and turns
/// around the vertical through it to face the camera's position, rather than lie parallel to the view. A wide picture
/// parallel to the view, such as a monster's swinging sword, would reach through a door or a wall in front of the
/// sprite where the camera looks past them at an angle, and would swing around its bottom as the camera turns in place,
/// while one that faces the camera stays behind them, as its bottom does, and keeps still. A bag also leans back, about
/// its bottom edge, towards a camera above it, by up to 45 degrees, see u_lean, and stands upright where the camera is
/// below it, so that an object on the floor seen from above isn't flattened, as an upright quad would be; monsters stay
/// upright. The picture, one layer of an array texture, is fitted into a square of the sprite's size, as wide as the
/// sprite's aspect says.
///
/// It is drawn instanced: one instance per sprite, four vertices each, as a triangle strip.
constexpr const char* kSpriteVertexShader = R"glsl(
#version 410 core
layout(location = 0) in vec3 a_bottom;
layout(location = 1) in float a_size;
layout(location = 2) in float a_aspect;  // Width of the sprite divided by its height.
layout(location = 3) in float a_white;   // 1 to draw the sprite all white, see SpriteInstance::white.
layout(location = 4) in float a_layer;   // The layer of the texture that holds the sprite's picture.

uniform mat4 u_view_projection;
uniform vec3 u_right;   // Horizontal unit vector to the right of the camera, for a sprite right below it.
uniform vec3 u_camera;  // Where the camera is.
// Whether each sprite leans back towards u_camera, by up to 45 degrees, or stays upright.
uniform bool u_lean;
uniform float u_cut_height;  // See DrawOptions::cut_height. Only used while GL_CLIP_DISTANCE0 is on.

out vec3 v_position;
out vec2 v_uv;
flat out vec3 v_normal;  // Unit vector from the sprite towards the camera, for its lighting.
flat out float v_white;
flat out float v_layer;

void main() {
    v_white = a_white;
    v_layer = a_layer;
    vec2 extent = a_aspect >= 1.0 ? vec2(a_size, a_size / a_aspect) : vec2(a_size * a_aspect, a_size);
    // Bottom left, bottom right, top left, top right.
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    // The rows of the picture are uploaded from the top down, so v grows downwards.
    v_uv = vec2(corner.x, 1.0 - corner.y);
    // Right below the camera, the sprite's sides follow the view.
    vec3 to_camera = u_camera - a_bottom;
    vec3 right = u_right;
    if (dot(to_camera.xy, to_camera.xy) > 1e-8) {
        vec2 across = normalize(to_camera.xy);
        right = vec3(-across.y, across.x, 0.0);
    }
    // Unit vector towards the camera, for the lighting.
    v_normal = vec3(right.y, -right.x, 0.0);
    if (u_lean) {
        // By the camera's elevation above the bottom, from 0, so that a sprite above the camera stays upright rather
        // than lean forward out of its box (see bag_box()), to kMaxLean, so that it stays above a floor that rises
        // away from the camera, such as a ramp, which would hide one that leans back further.
        const float kMaxLean = 0.785398;  // 45 degrees.
        float lean = 0.0;
        if (dot(to_camera, to_camera) > 1e-8) {
            lean = clamp(atan(to_camera.z, length(to_camera.xy)), 0.0, kMaxLean);
        }
        v_normal = cos(lean) * v_normal + vec3(0.0, 0.0, sin(lean));
    }
    vec3 up = cross(v_normal, right);
    v_position = a_bottom + right * ((corner.x - 0.5) * extent.x) + up * (corner.y * extent.y);
    gl_ClipDistance[0] = u_cut_height - v_position.z;
    gl_Position = u_view_projection * vec4(v_position, 1.0);
}
)glsl";

/// Lights the pixels of a sprite that its picture covers, see kLightingFunctions, which comes between its two parts,
/// as a round object, and leaves out the others, so sprites need no sorting by depth.
constexpr const char* kSpriteFragmentShaderStart = R"glsl(
#version 410 core
in vec3 v_position;
in vec2 v_uv;
flat in vec3 v_normal;
flat in float v_white;
flat in float v_layer;

uniform sampler2DArray u_texture;
uniform bool u_lighting;  // If false, the sprite has its plain colors, without lights or shadows.

out vec4 frag_color;
)glsl";

/// See kSpriteFragmentShaderStart.
constexpr const char* kSpriteFragmentShaderEnd = R"glsl(
void main() {
    // The texture has an sRGB format, so sampling returns linear RGB.
    vec4 texel = texture(u_texture, vec3(v_uv, v_layer));
    if (texel.a < 0.5) {
        discard;
    }
    if (v_white > 0.5) {
        frag_color = vec4(1.0);
        return;
    }
    if (!u_lighting) {
        frag_color = vec4(through_water(linear_to_srgb(texel.rgb), v_position), 1.0);
        return;
    }
    vec3 color = display_color(texel.rgb * irradiance(v_position, v_normal, 1.0)).rgb;
    frag_color = vec4(through_water(color, v_position), 1.0);
}
)glsl";

/// The source of a fragment shader that lights with kLightingFunctions, which comes between `start` and `end`.
std::string lit_fragment_shader(const char* start, const char* end) {
    return with_water(std::string(start) + kLightingFunctions + end);
}

/// Draws only the depth of the world, so that the lit pass shades each pixel once, see Renderer::draw(). The position
/// is computed as in kVertexShader, so that the depths match exactly.
constexpr const char* kDepthVertexShader = R"glsl(
#version 410 core
layout(location = 0) in vec3 a_position;

uniform mat4 u_view_projection;

invariant gl_Position;

void main() {
    gl_Position = u_view_projection * vec4(a_position, 1.0);
}
)glsl";

/// Writes nothing but the depth.
constexpr const char* kDepthFragmentShader = R"glsl(
#version 410 core
void main() {}
)glsl";

/// Draws the world from a point light into one face of its cube shadow map.
constexpr const char* kShadowVertexShader = R"glsl(
#version 410 core
layout(location = 0) in vec3 a_position;

uniform mat4 u_view_projection;  // See cube_face_view_projection().

out vec3 v_position;

void main() {
    v_position = a_position;
    gl_Position = u_view_projection * vec4(a_position, 1.0);
}
)glsl";

/// Records the distance from the light, divided by its range, as the depth.
///
/// The depth buffer then keeps the nearest of these distances in each direction. Storing distances,
/// rather than the usual perspective depth, lets light_reaching() of kLightingFunctions compare them directly.
constexpr const char* kShadowFragmentShader = R"glsl(
#version 410 core
in vec3 v_position;

uniform vec3 u_light_position;
uniform float u_range;

void main() {
    gl_FragDepth = length(v_position - u_light_position) / u_range;
}
)glsl";

/// Covers the whole viewport with one triangle, for kShadowResolveFragmentShader.
constexpr const char* kShadowResolveVertexShader = R"glsl(
#version 410 core
void main() {
    // (-1, -1), (3, -1) and (-1, 3).
    vec2 corner = vec2((gl_VertexID & 1) * 4 - 1, (gl_VertexID >> 1) * 4 - 1);
    gl_Position = vec4(corner, 0.0, 1.0);
}
)glsl";

/// Writes, as the depth of each texel of a face of a shadow map, the midpoint between the distances to the nearest
/// surfaces that face the light (layer 0 of u_depths) and that face away from it (layer 1), both divided by the
/// range as kShadowFragmentShader writes them, or the latter if no front face comes before it.
constexpr const char* kShadowResolveFragmentShader = R"glsl(
#version 410 core
uniform sampler2DArray u_depths;

void main() {
    ivec2 texel = ivec2(gl_FragCoord.xy);
    float front = texelFetch(u_depths, ivec3(texel, 0), 0).r;
    float back = texelFetch(u_depths, ivec3(texel, 1), 0).r;
    // Without a front face before the back face, e.g. one that the near plane cuts off, the midpoint would lie beyond
    // the back face and let light through it.
    gl_FragDepth = front < back ? 0.5 * (front + back) : back;
}
)glsl";

/// Draws each flame as an upright quad that turns around the vertical through its bottom to face the camera's position,
/// as sprites do, see kSpriteVertexShader.
///
/// It is drawn instanced: one instance per flame, four vertices each, as a triangle strip.
constexpr const char* kFlameVertexShader = R"glsl(
#version 410 core
layout(location = 0) in vec3 a_bottom;
layout(location = 1) in float a_phase;
layout(location = 2) in int a_flame;

uniform mat4 u_view_projection;
uniform vec3 u_right;   // Horizontal unit vector to the right of the camera, for a flame right below it.
uniform vec3 u_camera;  // Where the camera is.
uniform vec2 u_size;    // Width and height of a flame, in metres.
uniform float u_cut_height;  // See DrawOptions::cut_height. Only used while GL_CLIP_DISTANCE0 is on.

out vec3 v_position;
out vec2 v_uv;
flat out float v_phase;
flat out int v_flame;

void main() {
    v_flame = a_flame;
    // Bottom left, bottom right, top left, top right.
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    v_uv = corner;
    v_phase = a_phase;
    vec3 right = u_right;
    vec2 to_camera = u_camera.xy - a_bottom.xy;
    if (dot(to_camera, to_camera) > 1e-8) {
        vec2 across = normalize(to_camera);
        right = vec3(-across.y, across.x, 0.0);
    }
    vec3 position = a_bottom + right * ((corner.x - 0.5) * u_size.x) + vec3(0.0, 0.0, corner.y * u_size.y);
    v_position = position;
    gl_ClipDistance[0] = u_cut_height - position.z;
    gl_Position = u_view_projection * vec4(position, 1.0);
}
)glsl";

/// Paints a flickering, pixelated flame, without lighting.
///
/// The flame is a teardrop that sways and changes height over time, in three bands of color from the hot
/// core to the edge. The colors depend on the flame, in the order of TorchFlame. Pixels outside of it are
/// discarded, so flames need no sorting by depth.
constexpr const char* kFlameFragmentShader = R"glsl(
#version 410 core
in vec3 v_position;
in vec2 v_uv;  // x across the flame, y from the bottom up, both in [0, 1].
flat in float v_phase;
flat in int v_flame;  // TorchFlame: 0 orange, 1 blue, 2 green.

uniform float u_time;

out vec4 frag_color;

const vec2 kPixels = vec2(6.0, 11.0);  // Big pixels across and up the flame, for the retro look.
const float kPi = 3.14159265;

// Colors of the core, the middle and the edge of each kind of flame, already sRGB.
const vec3 kCore[3] = vec3[](vec3(1.0, 0.95, 0.7), vec3(0.85, 0.95, 1.0), vec3(0.9, 1.0, 0.7));
const vec3 kMiddle[3] = vec3[](vec3(1.0, 0.65, 0.15), vec3(0.3, 0.55, 1.0), vec3(0.45, 0.9, 0.2));
const vec3 kEdge[3] = vec3[](vec3(0.85, 0.25, 0.05), vec3(0.4, 0.15, 0.75), vec3(0.15, 0.4, 0.1));

float hash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

void main() {
    vec2 cell = floor(v_uv * kPixels);
    vec2 p = (cell + 0.5) / kPixels;
    float top = 0.8 + 0.2 * sin(11.0 * u_time + 3.0 * v_phase);
    float h = p.y / top;
    if (h >= 1.0) {
        discard;
    }
    // The sway grows towards the top of the flame.
    float sway = p.y * (0.15 * sin(6.0 * u_time + v_phase + 4.0 * p.y) + 0.07 * sin(13.0 * u_time + 2.0 * v_phase));
    float x = abs(p.x - 0.5 - sway) * 2.0;
    // Round at the bottom, pointed at the top.
    float half_width = sin(kPi * sqrt(h));
    // The noise changes 12 times a second. Wrapping the step keeps the argument of sin() in hash() small,
    // where it is precise.
    float noise = hash(cell + vec2(mod(floor(u_time * 12.0), 256.0), v_phase));
    float heat = (1.0 - x / max(half_width, 1e-3)) * (1.0 - 0.4 * h) + 0.25 * (noise - 0.5);
    if (heat < 0.1) {
        discard;
    }
    // Already sRGB: the flame is as bright as the display allows.
    vec3 color = heat > 0.65 ? kCore[v_flame] : heat > 0.35 ? kMiddle[v_flame] : kEdge[v_flame];
    frag_color = vec4(through_water(color, v_position), 1.0);
}
)glsl";

/// Spins the cube of the level exit around the vertical through its center, and moves it into place.
constexpr const char* kExitVertexShader = R"glsl(
#version 410 core
layout(location = 0) in vec3 a_position;  // Relative to the center of the cube.
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;

uniform mat4 u_view_projection;
uniform vec3 u_center;  // Center of the cube in the world.
uniform float u_angle;  // How far the cube has turned, in radians counter-clockwise.
uniform float u_cut_height;  // See DrawOptions::cut_height. Only used while GL_CLIP_DISTANCE0 is on.

out vec3 v_position;
out vec3 v_normal;
out vec2 v_uv;

void main() {
    mat2 turn = mat2(cos(u_angle), sin(u_angle), -sin(u_angle), cos(u_angle));
    v_position = u_center + vec3(turn * a_position.xy, a_position.z);
    v_normal = vec3(turn * a_normal.xy, a_normal.z);
    v_uv = a_uv;
    gl_ClipDistance[0] = u_cut_height - v_position.z;
    gl_Position = u_view_projection * vec4(v_position, 1.0);
}
)glsl";

/// Paints the faces of the exit cube as a pixelated portal: a glowing frame around a swirl of blue that turns
/// inwards, with sparkles. It glows by itself, without lighting.
///
/// The darker bands of the swirl are partly see-through, so the far faces of the cube show behind them. Faces
/// seen from the side are more see-through than faces seen from the front, which softens the outline.
constexpr const char* kExitFragmentShader = R"glsl(
#version 410 core
in vec3 v_position;
in vec3 v_normal;
in vec2 v_uv;  // From (0, 0) to (1, 1) across each face.

uniform vec3 u_camera;  // Where the camera is.
uniform float u_time;   // Seconds since the start of the game.
uniform float u_pulse;  // Brightness of the exit's light relative to its peak, see exit_pulse(): 0.6 to 1.

out vec4 frag_color;

const float kPixels = 8.0;  // Big pixels across a face, for the retro look.

// Colors of the frame and of the swirl from its brightest band to its darkest, already sRGB.
const vec3 kFrame = vec3(0.55, 0.8, 1.0);
const vec3 kCore = vec3(0.85, 0.95, 1.0);
const vec3 kMiddle = vec3(0.2, 0.45, 1.0);
const vec3 kEdge = vec3(0.04, 0.1, 0.55);

float hash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

void main() {
    // Texture coordinates of exactly 1 at the far edges of a face belong to the last cell.
    vec2 cell = min(floor(v_uv * kPixels), vec2(kPixels - 1.0));
    vec2 p = (cell + 0.5) / kPixels - 0.5;
    vec3 color;
    float alpha;
    if (cell.x == 0.0 || cell.y == 0.0 || cell.x == kPixels - 1.0 || cell.y == kPixels - 1.0) {
        color = kFrame;
        alpha = 0.9;
    } else {
        // Two spiral arms that turn and move inwards over time.
        float swirl = 0.5 + 0.5 * sin(18.0 * length(p) + 2.0 * atan(p.y, p.x) + 3.0 * u_time);
        // The noise changes 8 times a second. Wrapping the step keeps the argument of sin() in hash() small.
        float sparkle = hash(cell + vec2(mod(floor(u_time * 8.0), 256.0), 0.0));
        if (sparkle > 0.95 || swirl > 0.75) {
            color = kCore;
            alpha = 0.85;
        } else if (swirl > 0.4) {
            color = kMiddle;
            alpha = 0.6;
        } else {
            color = kEdge;
            alpha = 0.4;
        }
    }
    float facing = abs(dot(normalize(v_normal), normalize(u_camera - v_position)));
    alpha *= mix(0.35, 1.0, facing);
    frag_color = vec4(through_water(color * (0.55 + 0.45 * u_pulse), v_position), alpha);
}
)glsl";

/// Draws the marker of DrawOptions in one color.
constexpr const char* kMarkerVertexShader = R"glsl(
#version 410 core
layout(location = 0) in vec3 a_position;

uniform mat4 u_view_projection;

void main() {
    gl_Position = u_view_projection * vec4(a_position, 1.0);
}
)glsl";

/// Paints the marker bright magenta, which stands out against the level.
constexpr const char* kMarkerFragmentShader = R"glsl(
#version 410 core
out vec4 frag_color;

void main() {
    frag_color = vec4(1.0, 0.2, 0.9, 1.0);
}
)glsl";

/// Draws the water surface: a horizontal rectangle over the level's bounds at the height of the water, as a triangle
/// strip of four vertices without attributes.
constexpr const char* kWaterVertexShader = R"glsl(
#version 410 core
uniform mat4 u_view_projection;
uniform vec4 u_bounds;       // x_min, y_min, x_max and y_max of the level.
uniform float u_water_level;  // Height of the surface.
uniform float u_cut_height;  // See DrawOptions::cut_height. Only used while GL_CLIP_DISTANCE0 is on.

out vec3 v_position;

void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    v_position = vec3(mix(u_bounds.xy, u_bounds.zw, corner), u_water_level);
    gl_ClipDistance[0] = u_cut_height - v_position.z;
    gl_Position = u_view_projection * vec4(v_position, 1.0);
}
)glsl";

/// Lights the water surface, see kLightingFunctions, which comes between its two parts: blocky ripples of dark and
/// light blue that drift over time, lit from the side the camera is on. From above, it is mostly see-through, and less
/// at a grazing angle, as real water reflects more there. From below, it is nearly opaque, as water reflects most
/// light back down beyond a steep angle, and fades into the water's color with the distance, as Daggerfall shows it.
constexpr const char* kWaterFragmentShaderStart = R"glsl(
#version 410 core
in vec3 v_position;

uniform bool u_lighting;  // If false, the surface has its plain color, without lights or shadows.
uniform float u_time;     // Seconds since the start of the game.

out vec4 frag_color;
)glsl";

/// See kWaterFragmentShaderStart.
constexpr const char* kWaterFragmentShaderEnd = R"glsl(
const float kTexelsPerMetre = 16.0;  // Big texels, for the retro look.
// Colors of the troughs and the crests of the ripples, linear RGB.
const vec3 kTrough = vec3(0.03, 0.12, 0.2);
const vec3 kCrest = vec3(0.16, 0.42, 0.55);

float hash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

void main() {
    // Wrapping the cells keeps the arguments of sin() small, where they are precise.
    vec2 cell = mod(floor(v_position.xy * kTexelsPerMetre), 256.0);
    float wave = sin(0.45 * cell.x + 0.21 * cell.y + 0.9 * u_time) + sin(0.33 * cell.y - 0.17 * cell.x - 0.7 * u_time);
    float shade = clamp(0.5 + 0.22 * wave + 0.2 * (hash(cell) - 0.5), 0.0, 1.0);
    vec3 albedo = mix(kTrough, kCrest, shade);
    bool from_below = u_eye.z < u_water_level;
    vec3 normal = vec3(0.0, 0.0, from_below ? -1.0 : 1.0);
    vec3 color = u_lighting ? display_color(albedo * irradiance(v_position, normal, 0.0)).rgb : linear_to_srgb(albedo);
    float facing = abs(normalize(u_eye - v_position).z);
    float alpha = from_below ? mix(0.95, 0.75, facing) : mix(0.6, 0.2, facing);
    frag_color = vec4(through_water(color, v_position), alpha);
}
)glsl";

/// Height of the water surface given to the shaders for a level without water: far below any level.
constexpr float kNoWater = -1e9f;

/// One light in the `Lights` uniform block, laid out as std140 wants it.
struct GpuLight {
    glm::vec4 position_range;
    glm::vec4 color_intensity;
    glm::vec4 shadow;  ///< x: layer in the shadow map array, or -1 for no shadows.
};

/// The `Lights` uniform block, laid out as std140 wants it.
struct GpuLights {
    std::array<GpuLight, kMaxLights> lights;
    std::int32_t count;
    std::array<std::int32_t, 3> padding;  ///< A std140 block is a multiple of 16 bytes long.
};
static_assert(sizeof(GpuLights) == (kMaxLights * 48) + 16);

/// The uniform buffer binding that the `Lights` block uses.
constexpr GLuint kLightsBinding = 0;

/// Width and height of each face of a shadow map, in texels.
///
/// At 9 m, the range of a torch, a texel is about 7 cm wide. Lower resolution suits the retro look and
/// keeps the shadow maps of all slots in about 38 MB.
constexpr GLsizei kShadowMapSize = 256;

/// How many shadow maps are kept. More than kMaxLights, so that walking back and forth doesn't make
/// shadow maps be drawn again and again.
constexpr std::size_t kShadowSlots = 48;

/// Distance of the shell around the level boundary (see build_shadow_faces()) from the boundary, in metres.
constexpr float kShellThickness = 0.1f;

// kFlameFragmentShader has the colors of each TorchFlame at the index of its value.
static_assert(static_cast<int>(TorchFlame::kOrange) == 0 && static_cast<int>(TorchFlame::kBlue) == 1 &&
                  static_cast<int>(TorchFlame::kGreen) == 2,
              "update the flame colors in kFlameFragmentShader");

/// The flames of the torches, in the same order.
std::vector<Renderer::FlameInstance> make_flames(std::span<const Torch> torches) {
    std::vector<Renderer::FlameInstance> flames;
    flames.reserve(torches.size());
    for (std::size_t i = 0; i < torches.size(); ++i) {
        flames.push_back({.bottom = torches[i].flame_bottom(),
                          .phase = torch_phase(i),
                          .flame = static_cast<std::int32_t>(torches[i].flame)});
    }
    return flames;
}

/// Converts lights to the layout of the `Lights` uniform block, leaving out those after kMaxLights.
///
/// \param lights       The lights.
/// \param shadow_slots The shadow map slot of each light, if it has one. Lights after its end have none.
GpuLights to_gpu_lights(std::span<const PointLight> lights, std::span<const std::optional<std::size_t>> shadow_slots) {
    GpuLights block{};
    const std::size_t count = std::min(lights.size(), kMaxLights);
    for (std::size_t i = 0; i < count; ++i) {
        const PointLight& light = lights[i];
        const std::optional<std::size_t> slot = i < shadow_slots.size() ? shadow_slots[i] : std::nullopt;
        const float layer = slot ? static_cast<float>(*slot) : -1.0f;
        block.lights.at(i) = {.position_range = {light.position, light.range},
                              .color_intensity = {light.color, light.intensity},
                              .shadow = {layer, 0.0f, 0.0f, 0.0f}};
    }
    block.count = static_cast<std::int32_t>(count);
    return block;
}

/// One sprite, as uploaded to the GPU for kSpriteVertexShader.
struct SpriteInstance {
    glm::vec3 bottom;  ///< See BagView::bottom.
    float size;        ///< See BagView::size.
    float aspect;      ///< Width of the sprite divided by its height.
    /// 1 to draw the sprite all white where its picture covers it, e.g. a monster that was hurt, see
    /// Monster::hit_flash, or 0 to draw it as usual.
    float white = 0.0f;
    float layer = 0.0f;  ///< The layer of the array texture that holds its picture.
};

/// The sprites of monsters, see monster_views(), whose pictures are `width` x `height` pixels: each with its picture
/// as large as MonsterView::pixel_size says, all white if MonsterView::white. Views of pictures beyond the `layers` of
/// the texture are left out.
std::vector<SpriteInstance> monster_sprites(std::span<const MonsterView> views, int width, int height,
                                            std::size_t layers) {
    std::vector<SpriteInstance> instances;
    instances.reserve(views.size());
    for (const MonsterView& view : views) {
        if (view.image >= layers) {
            continue;
        }
        instances.push_back({.bottom = view.bottom,
                             .size = view.pixel_size * static_cast<float>(std::max(width, height)),
                             .aspect = height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 1.0f,
                             .white = view.white ? 1.0f : 0.0f,
                             .layer = static_cast<float>(view.image)});
    }
    return instances;
}

/// Uploads an image as a repeating texture with nearest-neighbour filtering and mipmaps.
///
/// \return The texture name. The texture stays bound to GL_TEXTURE_2D.
GLuint upload_texture(const Image& image) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    // Image rows go from the top down, while OpenGL expects the bottom row first. This is undone by
    // texture_coordinates() in world_mesh.cpp, where v grows downwards.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 image.pixels.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    // Sharp texels up close for the retro look. Mipmaps keep distant surfaces from shimmering.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
    return texture;
}

/// Uploads the pictures of sprites, which all have the size of the first, as the layers of an array texture with
/// nearest-neighbour filtering and mipmaps, whose edges don't repeat, so that they don't take the texels of the
/// opposite edges. Pictures of another size are left transparent.
///
/// \return The texture name. The texture stays bound to GL_TEXTURE_2D_ARRAY.
GLuint upload_sprite_textures(std::span<const Image> images) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const int width = images.empty() ? 1 : std::max(images.front().width, 1);
    const int height = images.empty() ? 1 : std::max(images.front().height, 1);
    const auto layers = static_cast<GLsizei>(std::max<std::size_t>(images.size(), 1));
    // Without pixels, the layers are transparent black.
    const std::vector<std::uint8_t> empty(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_SRGB8_ALPHA8, width, height, layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    for (GLsizei layer = 0; layer < layers; ++layer) {
        const Image* image = static_cast<std::size_t>(layer) < images.size() ? &images[layer] : nullptr;
        const bool fits = image != nullptr && image->width == width && image->height == height &&
                          image->pixels.size() == empty.size();
        // As in upload_texture(), the rows go from the top down, and v grows downwards.
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, width, height, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                        fits ? image->pixels.data() : empty.data());
    }
    glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
    return texture;
}

/// Creates the depth cube map array that holds kShadowSlots shadow maps, with depth comparison for
/// samplerCubeArrayShadow.
///
/// \return The texture name. The texture stays bound to GL_TEXTURE_CUBE_MAP_ARRAY.
GLuint create_shadow_maps() {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, texture);
    // 16 bits store distances up to the range in steps of range / 65536, about 0.1 mm for a torch.
    glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, GL_DEPTH_COMPONENT16, kShadowMapSize, kShadowMapSize,
                 static_cast<GLsizei>(kShadowSlots) * kCubeFaces, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, nullptr);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    return texture;
}

/// Creates the depth texture array of two layers, each as large as a face of a shadow map, in which the nearest front
/// faces and back faces are drawn before their midpoints go into a shadow map, see Renderer::update_shadow_maps().
///
/// \return The texture name. The texture stays bound to GL_TEXTURE_2D_ARRAY.
GLuint create_shadow_scratch() {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D_ARRAY, texture);
    // 32 bits, so that the midpoints don't lose precision before they are stored in 16 bits.
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT32F, kShadowMapSize, kShadowMapSize, 2, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, 0);
    return texture;
}

/// Creates a framebuffer that draws only depth, into one layer of `depth` at a time: a face of a cube map array, or a
/// layer of a texture array.
///
/// \throws std::runtime_error if the framebuffer is incomplete.
GLuint create_shadow_framebuffer(GLuint depth) {
    GLuint framebuffer = 0;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depth, 0, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        glDeleteFramebuffers(1, &framebuffer);
        throw std::runtime_error("shadow map framebuffer is incomplete: status " + std::to_string(status));
    }
    return framebuffer;
}

}  // namespace

Renderer::Renderer(const World& world, const Image& texture, std::span<const Image> bags,
                   std::span<const MonsterArt> monsters)
    : program_(link_program(kVertexShader, lit_fragment_shader(kFragmentShaderStart, kFragmentShaderEnd).c_str())),
      texture_(upload_texture(texture)),
      flame_program_(link_program(kFlameVertexShader, with_water(kFlameFragmentShader).c_str())),
      flame_count_(static_cast<GLsizei>(world.torches().size())),
      flames_(make_flames(world.torches())),
      depth_program_(link_program(kDepthVertexShader, kDepthFragmentShader)),
      shadow_program_(link_program(kShadowVertexShader, kShadowFragmentShader)),
      shadow_maps_(create_shadow_maps()),
      shadow_framebuffer_(create_shadow_framebuffer(shadow_maps_)),
      shadow_scratch_(create_shadow_scratch()),
      shadow_scratch_framebuffer_(create_shadow_framebuffer(shadow_scratch_)),
      shadow_resolve_program_(link_program(kShadowResolveVertexShader, kShadowResolveFragmentShader)),
      shadow_cache_(kShadowSlots),
      shadow_ranges_(kShadowSlots, 0.0f),
      shadow_positions_(kShadowSlots, glm::vec3(0.0f)),
      exit_program_(link_program(kExitVertexShader, with_water(kExitFragmentShader).c_str())),
      doors_(world.doors().begin(), world.doors().end()),
      door_texture_(upload_texture(make_door_texture(world.door_look()))),
      marker_program_(link_program(kMarkerVertexShader, kMarkerFragmentShader)),
      sprite_program_(link_program(kSpriteVertexShader,
                                   lit_fragment_shader(kSpriteFragmentShaderStart, kSpriteFragmentShaderEnd).c_str())),
      water_program_(link_program(kWaterVertexShader,
                                  lit_fragment_shader(kWaterFragmentShaderStart, kWaterFragmentShaderEnd).c_str())),
      bounds_(world.bounds()) {
    for (const MonsterArt& art : monsters) {
        monster_textures_.push_back({.texture = upload_sprite_textures(art.images),
                                     .sprites = art.sprites,
                                     .layers = art.images.size(),
                                     .width = art.images.empty() ? 1 : art.images.front().width,
                                     .height = art.images.empty() ? 1 : art.images.front().height});
    }
    for (const Image& bag : bags) {
        bag_textures_.push_back(upload_sprite_textures(std::span(&bag, 1)));
        bag_aspects_.push_back(bag.height > 0 ? static_cast<float>(bag.width) / static_cast<float>(bag.height) : 1.0f);
    }
    glGenVertexArrays(1, &vertex_array_);
    glBindVertexArray(vertex_array_);
    glGenBuffers(1, &vertex_buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_);
    // One buffer holds the world and the chests, then the torch handles, then the faces only shadow maps need. The
    // main pass draws the first two, the shadow pass the first and the last.
    std::vector<Vertex> vertices = build_world_mesh(world);
    const std::vector<Vertex> chest_mesh = build_chest_mesh(world.chests());
    vertices.insert(vertices.end(), chest_mesh.begin(), chest_mesh.end());
    world_vertex_count_ = static_cast<GLsizei>(vertices.size());
    const std::vector<Vertex> torch_mesh = build_torch_mesh(world.torches());
    vertices.insert(vertices.end(), torch_mesh.begin(), torch_mesh.end());
    vertex_count_ = static_cast<GLsizei>(vertices.size());
    const std::vector<Vertex> shadow_faces = build_shadow_faces(world, kShellThickness);
    vertices.insert(vertices.end(), shadow_faces.begin(), shadow_faces.end());
    shadow_face_vertex_count_ = static_cast<GLsizei>(shadow_faces.size());
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(std::span(vertices).size_bytes()), vertices.data(),
                 GL_STATIC_DRAW);
    set_vertex_attribute(0, 3, sizeof(Vertex), offsetof(Vertex, position));
    set_vertex_attribute(1, 3, sizeof(Vertex), offsetof(Vertex, normal));
    set_vertex_attribute(2, 2, sizeof(Vertex), offsetof(Vertex, uv));
    set_vertex_attribute(3, 3, sizeof(Vertex), offsetof(Vertex, color));
    set_vertex_attribute(4, 1, sizeof(Vertex), offsetof(Vertex, texture_weight));

    // Each flame is one instance: its attributes advance once per instance, not per vertex.
    glGenVertexArrays(1, &flame_vertex_array_);
    glBindVertexArray(flame_vertex_array_);
    glGenBuffers(1, &flame_buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, flame_buffer_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(std::span(flames_).size_bytes()), flames_.data(),
                 GL_DYNAMIC_DRAW);
    set_vertex_attribute(0, 3, sizeof(FlameInstance), offsetof(FlameInstance, bottom));
    set_vertex_attribute(1, 1, sizeof(FlameInstance), offsetof(FlameInstance, phase));
    // An integer attribute needs glVertexAttribIPointer, which keeps it from being converted to float.
    glEnableVertexAttribArray(2);
    glVertexAttribIPointer(2, 1, GL_INT, sizeof(FlameInstance), buffer_offset(offsetof(FlameInstance, flame)));
    glVertexAttribDivisor(0, 1);
    glVertexAttribDivisor(1, 1);
    glVertexAttribDivisor(2, 1);
    glBindVertexArray(0);

    // The doors' buffer is filled in draw(), which knows how far they are open.
    glGenVertexArrays(1, &door_vertex_array_);
    glBindVertexArray(door_vertex_array_);
    glGenBuffers(1, &door_buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, door_buffer_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(doors_.size() * kDoorVertexCount * sizeof(Vertex)), nullptr,
                 GL_DYNAMIC_DRAW);
    set_vertex_attribute(0, 3, sizeof(Vertex), offsetof(Vertex, position));
    set_vertex_attribute(1, 3, sizeof(Vertex), offsetof(Vertex, normal));
    set_vertex_attribute(2, 2, sizeof(Vertex), offsetof(Vertex, uv));
    set_vertex_attribute(3, 3, sizeof(Vertex), offsetof(Vertex, color));
    set_vertex_attribute(4, 1, sizeof(Vertex), offsetof(Vertex, texture_weight));
    glBindVertexArray(0);

    if (const std::optional<LevelExit>& exit = world.exit()) {
        exit_center_ = exit->center();
        const std::vector<Vertex> exit_mesh = build_exit_mesh();
        exit_vertex_count_ = static_cast<GLsizei>(exit_mesh.size());
        glGenVertexArrays(1, &exit_vertex_array_);
        glBindVertexArray(exit_vertex_array_);
        glGenBuffers(1, &exit_buffer_);
        glBindBuffer(GL_ARRAY_BUFFER, exit_buffer_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(std::span(exit_mesh).size_bytes()), exit_mesh.data(),
                     GL_STATIC_DRAW);
        set_vertex_attribute(0, 3, sizeof(Vertex), offsetof(Vertex, position));
        set_vertex_attribute(1, 3, sizeof(Vertex), offsetof(Vertex, normal));
        set_vertex_attribute(2, 2, sizeof(Vertex), offsetof(Vertex, uv));
        glBindVertexArray(0);
    }

    // The sprites' buffer is filled in draw(), which knows where they are.
    glGenVertexArrays(1, &sprite_vertex_array_);
    glBindVertexArray(sprite_vertex_array_);
    glGenBuffers(1, &sprite_buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, sprite_buffer_);
    set_vertex_attribute(0, 3, sizeof(SpriteInstance), offsetof(SpriteInstance, bottom));
    set_vertex_attribute(1, 1, sizeof(SpriteInstance), offsetof(SpriteInstance, size));
    set_vertex_attribute(2, 1, sizeof(SpriteInstance), offsetof(SpriteInstance, aspect));
    set_vertex_attribute(3, 1, sizeof(SpriteInstance), offsetof(SpriteInstance, white));
    set_vertex_attribute(4, 1, sizeof(SpriteInstance), offsetof(SpriteInstance, layer));
    for (GLuint location = 0; location < 5; ++location) {
        glVertexAttribDivisor(location, 1);
    }
    glBindVertexArray(0);

    glGenVertexArrays(1, &marker_vertex_array_);
    glBindVertexArray(marker_vertex_array_);
    glGenBuffers(1, &marker_buffer_);
    glBindBuffer(GL_ARRAY_BUFFER, marker_buffer_);
    set_vertex_attribute(0, 3, sizeof(glm::vec3), 0);
    glBindVertexArray(0);

    glGenBuffers(1, &light_buffer_);
    glBindBuffer(GL_UNIFORM_BUFFER, light_buffer_);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(GpuLights), nullptr, GL_DYNAMIC_DRAW);
    for (const GLuint lit : {program_, sprite_program_, water_program_}) {
        glUniformBlockBinding(lit, glGetUniformBlockIndex(lit, "Lights"), kLightsBinding);
        glUseProgram(lit);
        glUniform1i(glGetUniformLocation(lit, "u_texture"), 0);
        glUniform1i(glGetUniformLocation(lit, "u_shadow_maps"), 1);
    }
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "u_occlusion"), 2);
    // The water surface has no vertex attributes, but drawing needs a vertex array.
    glGenVertexArrays(1, &water_vertex_array_);
    glUseProgram(flame_program_);
    glUniform2f(glGetUniformLocation(flame_program_, "u_size"), kFlameWidth, kFlameHeight);
    glUseProgram(shadow_resolve_program_);
    glUniform1i(glGetUniformLocation(shadow_resolve_program_, "u_depths"), 0);
    glGenVertexArrays(1, &shadow_resolve_vertex_array_);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    // Linear filtering across the edges of cube faces, so shadows don't show the seams.
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
}

Renderer::~Renderer() {
    glDeleteTextures(static_cast<GLsizei>(bag_textures_.size()), bag_textures_.data());
    for (const MonsterTexture& monster : monster_textures_) {
        glDeleteTextures(1, &monster.texture);
    }
    glDeleteBuffers(1, &sprite_buffer_);
    glDeleteVertexArrays(1, &sprite_vertex_array_);
    glDeleteProgram(sprite_program_);
    glDeleteVertexArrays(1, &water_vertex_array_);
    glDeleteProgram(water_program_);
    glDeleteBuffers(1, &marker_buffer_);
    glDeleteVertexArrays(1, &marker_vertex_array_);
    glDeleteProgram(marker_program_);
    glDeleteTextures(1, &door_texture_);
    glDeleteBuffers(1, &door_buffer_);
    glDeleteVertexArrays(1, &door_vertex_array_);
    // Deleting the names 0 does nothing, so this is safe also when the level has no exit.
    glDeleteBuffers(1, &exit_buffer_);
    glDeleteVertexArrays(1, &exit_vertex_array_);
    glDeleteProgram(exit_program_);
    glDeleteVertexArrays(1, &shadow_resolve_vertex_array_);
    glDeleteProgram(shadow_resolve_program_);
    glDeleteFramebuffers(1, &shadow_scratch_framebuffer_);
    glDeleteTextures(1, &shadow_scratch_);
    glDeleteFramebuffers(1, &shadow_framebuffer_);
    glDeleteTextures(1, &shadow_maps_);
    glDeleteProgram(shadow_program_);
    glDeleteProgram(depth_program_);
    glDeleteBuffers(1, &flame_buffer_);
    glDeleteVertexArrays(1, &flame_vertex_array_);
    glDeleteProgram(flame_program_);
    glDeleteBuffers(1, &light_buffer_);
    glDeleteTextures(1, &texture_);
    glDeleteBuffers(1, &vertex_buffer_);
    glDeleteVertexArrays(1, &vertex_array_);
    glDeleteProgram(program_);
}

std::vector<std::optional<std::size_t>> Renderer::update_shadow_maps(std::span<const PointLight> lights,
                                                                     bool midpoint) {
    if (midpoint != shadow_midpoint_) {
        // The maps hold other distances: all are drawn again, as if their lights' ranges had changed.
        std::ranges::fill(shadow_ranges_, 0.0f);
        shadow_midpoint_ = midpoint;
    }
    // The ids of the lights that cast shadows, and which light each belongs to.
    const std::size_t count = std::min(lights.size(), kMaxLights);
    std::vector<std::uint32_t> ids;
    std::vector<std::size_t> owners;
    for (std::size_t i = 0; i < count; ++i) {
        if (const std::optional<std::uint32_t>& shadow_id = lights[i].shadow_id) {
            ids.push_back(*shadow_id);
            owners.push_back(i);
        }
    }
    const ShadowCache::Assignment assignment = shadow_cache_.assign(ids);
    std::vector<std::optional<std::size_t>> slots(count);
    // The lights whose maps are drawn: those with a new slot, and those whose range changed, e.g. in the
    // debug overlay, because a map stores distances divided by the range. A door that moves near a light sets its
    // stored range to zero, see update_doors().
    std::vector<bool> to_draw(ids.size(), false);
    std::size_t draw_count = 0;
    for (std::size_t k = 0; k < ids.size(); ++k) {
        slots[owners[k]] = assignment.slots[k];
        if (const std::optional<std::size_t> slot = assignment.slots[k]) {
            to_draw[k] = std::ranges::find(assignment.to_draw, *slot) != assignment.to_draw.end() ||
                         shadow_ranges_[*slot] != lights[owners[k]].range;
            draw_count += to_draw[k] ? 1 : 0;
        }
    }
    stats_.shadow_maps_drawn = draw_count;
    if (draw_count == 0) {
        return slots;
    }

    GLint previous_framebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glViewport(0, 0, kShadowMapSize, kShadowMapSize);
    for (std::size_t k = 0; k < ids.size(); ++k) {
        if (!to_draw[k]) {
            continue;
        }
        const std::size_t slot = *assignment.slots[k];
        const PointLight& light = lights[owners[k]];
        shadow_ranges_[slot] = light.range;
        shadow_positions_[slot] = light.position;
        for (int face = 0; face < kCubeFaces; ++face) {
            draw_shadow_face(light, (static_cast<GLint>(slot) * kCubeFaces) + face, face, midpoint);
        }
    }
    glCullFace(GL_BACK);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous_framebuffer));
    return slots;
}

void Renderer::draw_shadow_face(const PointLight& light, GLint layer, int face, bool midpoint) {
    glUseProgram(shadow_program_);
    glUniform3fv(glGetUniformLocation(shadow_program_, "u_light_position"), 1, glm::value_ptr(light.position));
    glUniform1f(glGetUniformLocation(shadow_program_, "u_range"), light.range);
    const glm::mat4 view_projection = cube_face_view_projection(light.position, light.range, face);
    glUniformMatrix4fv(glGetUniformLocation(shadow_program_, "u_view_projection"), 1, GL_FALSE,
                       glm::value_ptr(view_projection));
    // Only back faces, as seen from the light, go into a shadow map, or, with midpoints, the midpoint between the
    // nearest front face and the nearest back face. A lit surface is then never compared with itself, which would
    // shadow parts of it at random (shadow acne). Surfaces that face away from the light are compared with themselves,
    // but they get no light anyway.
    //
    // Back faces alone let light leak into corners where a lit surface meets an occluder whose back face goes on
    // beyond it, such as the floor behind a wall, whose back face is the wall's far side, or the bottom of a wall that
    // a light below the floor slab under it reaches: there, a texel next to the surface's own one finds the back face
    // farther away than the surface. Midpoints are half the occluder's thickness nearer to the light.
    if (!midpoint) {
        glBindFramebuffer(GL_FRAMEBUFFER, shadow_framebuffer_);
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadow_maps_, 0, layer);
        glClear(GL_DEPTH_BUFFER_BIT);
        glCullFace(GL_FRONT);
        draw_shadow_casters();
        return;
    }
    // The front faces into layer 0 of the scratch texture, the back faces into layer 1.
    glBindFramebuffer(GL_FRAMEBUFFER, shadow_scratch_framebuffer_);
    for (const GLint scratch_layer : {0, 1}) {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadow_scratch_, 0, scratch_layer);
        glClear(GL_DEPTH_BUFFER_BIT);
        glCullFace(scratch_layer == 0 ? GL_BACK : GL_FRONT);
        draw_shadow_casters();
    }
    // Then their midpoints into the shadow map, replacing what it held.
    glBindFramebuffer(GL_FRAMEBUFFER, shadow_framebuffer_);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadow_maps_, 0, layer);
    glUseProgram(shadow_resolve_program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, shadow_scratch_);
    glDepthFunc(GL_ALWAYS);
    glCullFace(GL_BACK);  // The triangle faces the viewer.
    glBindVertexArray(shadow_resolve_vertex_array_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthFunc(GL_LESS);
}

void Renderer::draw_shadow_casters() {
    // Torch handles cast no shadows: a real flame is much larger than our point light, so the handle under
    // it would cast a long, hard shadow down the wall that a real torch doesn't.
    glBindVertexArray(vertex_array_);
    glDrawArrays(GL_TRIANGLES, 0, world_vertex_count_);
    glDrawArrays(GL_TRIANGLES, vertex_count_, shadow_face_vertex_count_);
    if (!doors_.empty()) {
        glBindVertexArray(door_vertex_array_);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(doors_.size() * kDoorVertexCount));
    }
}

void Renderer::draw_exit(const Camera& camera, const glm::mat4& view_projection, float time,
                         const DrawOptions& options) {
    if (!exit_center_) {
        return;
    }
    use_with_water(exit_program_);
    glUniformMatrix4fv(glGetUniformLocation(exit_program_, "u_view_projection"), 1, GL_FALSE,
                       glm::value_ptr(view_projection));
    glUniform3fv(glGetUniformLocation(exit_program_, "u_center"), 1, glm::value_ptr(*exit_center_));
    glUniform1f(glGetUniformLocation(exit_program_, "u_angle"), exit_spin_angle(time));
    glUniform1f(glGetUniformLocation(exit_program_, "u_cut_height"), options.cut_height.value_or(0.0f));
    glUniform3fv(glGetUniformLocation(exit_program_, "u_camera"), 1, glm::value_ptr(camera.position));
    glUniform1f(glGetUniformLocation(exit_program_, "u_time"), time);
    glUniform1f(glGetUniformLocation(exit_program_, "u_pulse"), exit_pulse(time));
    glBindVertexArray(exit_vertex_array_);
    // The cube is see-through, so it is drawn after everything opaque, without writing depth: the far faces
    // first, then the near faces over them.
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glCullFace(GL_FRONT);
    glDrawArrays(GL_TRIANGLES, 0, exit_vertex_count_);
    glCullFace(GL_BACK);
    glDrawArrays(GL_TRIANGLES, 0, exit_vertex_count_);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void Renderer::update_doors(std::span<const DoorState> doors) {
    // At the first draw, every door counts as moved, so the buffer gets filled.
    const bool first = door_openness_.size() != doors_.size();
    door_openness_.resize(doors_.size(), 0.0f);
    bool moved = false;
    for (std::size_t i = 0; i < doors_.size(); ++i) {
        const float openness = i < doors.size() ? doors[i].openness : 0.0f;
        if (!first && openness == door_openness_[i]) {
            continue;
        }
        moved = true;
        door_openness_[i] = openness;
        // Maps of lights that aren't drawn now are kept for later, so they are marked too.
        for (std::size_t slot = 0; slot < shadow_ranges_.size(); ++slot) {
            if (shadow_ranges_[slot] > 0.0f &&
                light_reaches_door(shadow_positions_[slot], shadow_ranges_[slot], doors_[i])) {
                shadow_ranges_[slot] = 0.0f;
            }
        }
    }
    if (!moved) {
        return;
    }
    const std::vector<Vertex> vertices = build_door_mesh(doors_, doors);
    glBindBuffer(GL_ARRAY_BUFFER, door_buffer_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(std::span(vertices).size_bytes()), vertices.data());
}

void Renderer::draw_sprites(const Camera& camera, const glm::mat4& view_projection, std::span<const BagView> bags,
                            std::span<const Monster> monsters, const Lighting& lighting,
                            const DrawOptions& options) const {
    if ((bags.empty() || bag_textures_.empty()) && monsters.empty()) {
        return;
    }
    // For a sprite right below the camera, see kSpriteVertexShader.
    const glm::vec3 right{std::sin(camera.yaw), -std::cos(camera.yaw), 0.0f};
    use_with_water(sprite_program_);
    glUniformMatrix4fv(glGetUniformLocation(sprite_program_, "u_view_projection"), 1, GL_FALSE,
                       glm::value_ptr(view_projection));
    glUniform3fv(glGetUniformLocation(sprite_program_, "u_right"), 1, glm::value_ptr(right));
    glUniform3fv(glGetUniformLocation(sprite_program_, "u_camera"), 1, glm::value_ptr(camera.position));
    glUniform3fv(glGetUniformLocation(sprite_program_, "u_ambient"), 1, glm::value_ptr(lighting.ambient));
    glUniform1i(glGetUniformLocation(sprite_program_, "u_lighting"), options.lighting ? 1 : 0);
    glUniform1f(glGetUniformLocation(sprite_program_, "u_shadow_bias"), options.shadow_bias);
    glUniform1f(glGetUniformLocation(sprite_program_, "u_cut_height"), options.cut_height.value_or(0.0f));
    glBindVertexArray(sprite_vertex_array_);
    glBindBuffer(GL_ARRAY_BUFFER, sprite_buffer_);
    glDisable(GL_CULL_FACE);
    const auto draw = [](GLuint texture, std::span<const SpriteInstance> instances) {
        glBindTexture(GL_TEXTURE_2D_ARRAY, texture);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(instances.size_bytes()), instances.data(),
                     GL_STREAM_DRAW);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(instances.size()));
    };
    // Bags lean back to face the camera.
    glUniform1i(glGetUniformLocation(sprite_program_, "u_lean"), 1);
    // The bags of each size have a picture of their own, made for their size, so they are drawn by size.
    for (std::size_t size = 0; size < bag_textures_.size(); ++size) {
        std::vector<SpriteInstance> instances;
        for (const BagView& bag : bags) {
            if (std::min(bag.size_index, bag_textures_.size() - 1) == size) {
                instances.push_back({.bottom = bag.bottom,
                                     .size = bag.size,
                                     .aspect = bag_aspects_[size],
                                     .white = 0.0f,
                                     .layer = 0.0f});
            }
        }
        if (!instances.empty()) {
            draw(bag_textures_[size], instances);
        }
    }
    // Monsters stand upright, so they turn to the camera around the vertical only.
    if (!monsters.empty()) {
        glUniform1i(glGetUniformLocation(sprite_program_, "u_lean"), 0);
        // Each type of monsters has its own pictures, so they are drawn by type.
        std::vector<Monster> of_type;
        for (std::size_t type = 0; type < monster_textures_.size(); ++type) {
            of_type.clear();
            for (const Monster& monster : monsters) {
                if (monster_type_index(monster.type) == type) {
                    of_type.push_back(monster);
                }
            }
            const MonsterTexture& pictures = monster_textures_[type];
            const std::vector<SpriteInstance> instances =
                monster_sprites(monster_views(of_type, pictures.sprites, camera.position), pictures.width,
                                pictures.height, pictures.layers);
            if (!instances.empty()) {
                draw(pictures.texture, instances);
            }
        }
    }
    glEnable(GL_CULL_FACE);
}

void Renderer::update_flames(std::span<const std::size_t> torches_out) {
    if (std::ranges::equal(torches_out, torches_out_)) {
        return;
    }
    torches_out_.assign(torches_out.begin(), torches_out.end());
    std::vector<FlameInstance> burning;
    for (std::size_t i = 0; i < flames_.size(); ++i) {
        if (std::ranges::find(torches_out, i) == torches_out.end()) {
            burning.push_back(flames_[i]);
        }
    }
    flame_count_ = static_cast<GLsizei>(burning.size());
    glBindBuffer(GL_ARRAY_BUFFER, flame_buffer_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(std::span(burning).size_bytes()), burning.data());
}

void Renderer::use_with_water(GLuint program) const {
    glUseProgram(program);
    glUniform3fv(glGetUniformLocation(program, "u_eye"), 1, glm::value_ptr(water_uniforms_.eye));
    glUniform1f(glGetUniformLocation(program, "u_water_level"), water_uniforms_.level);
    glUniform3fv(glGetUniformLocation(program, "u_water_fog"), 1, glm::value_ptr(water_uniforms_.fog));
}

void Renderer::draw_water(const glm::mat4& view_projection, const Lighting& lighting, float time,
                          const DrawOptions& options) const {
    use_with_water(water_program_);
    glUniformMatrix4fv(glGetUniformLocation(water_program_, "u_view_projection"), 1, GL_FALSE,
                       glm::value_ptr(view_projection));
    glUniform4f(glGetUniformLocation(water_program_, "u_bounds"), bounds_.x_min, bounds_.y_min, bounds_.x_max,
                bounds_.y_max);
    glUniform1f(glGetUniformLocation(water_program_, "u_cut_height"), options.cut_height.value_or(0.0f));
    glUniform1i(glGetUniformLocation(water_program_, "u_lighting"), options.lighting ? 1 : 0);
    glUniform3fv(glGetUniformLocation(water_program_, "u_ambient"), 1, glm::value_ptr(lighting.ambient));
    glUniform1f(glGetUniformLocation(water_program_, "u_shadow_bias"), options.shadow_bias);
    glUniform1f(glGetUniformLocation(water_program_, "u_time"), time);
    glBindVertexArray(water_vertex_array_);
    // See-through, so drawn after everything opaque, without writing depth, and seen from both sides.
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void Renderer::draw(const Camera& camera, const Lighting& lighting, const Viewport& viewport, float time,
                    std::span<const DoorState> doors, std::span<const BagView> bags, std::span<const Monster> monsters,
                    std::optional<float> water, std::span<const std::size_t> torches_out, const DrawOptions& options) {
    update_flames(torches_out);
    water_uniforms_.eye = camera.position;
    water_uniforms_.level = water.value_or(kNoWater);
    water_uniforms_.fog = water_fog_color(lighting, camera.position, options.lighting);
    update_doors(doors);
    // Without lighting, no lights are needed, nor their shadow maps.
    const std::span<const PointLight> used_lights =
        options.lighting ? std::span<const PointLight>(lighting.lights) : std::span<const PointLight>();
    const std::vector<std::optional<std::size_t>> shadow_slots =
        update_shadow_maps(used_lights, options.shadow_midpoint);
    stats_.lights = std::min(used_lights.size(), kMaxLights);
    stats_.shadowed_lights = static_cast<std::size_t>(
        std::ranges::count_if(shadow_slots, [](const std::optional<std::size_t>& slot) { return slot.has_value(); }));

    // Ambient occlusion only darkens the ambient light, so it is left out without it. Cutaways draw the insides of
    // solids, which it would darken all over.
    const bool occlusion = options.lighting && options.ambient_occlusion.enabled && !options.cut_height &&
                           lighting.ambient != glm::vec3(0.0f) && viewport.width > 0 && viewport.height > 0;
    if (occlusion) {
        ambient_occlusion_.set_divisor(options.ambient_occlusion.divisor);
        ambient_occlusion_.begin_geometry(viewport.width, viewport.height, camera.view(), camera.projection());
        glBindVertexArray(vertex_array_);
        glDrawArrays(GL_TRIANGLES, 0, vertex_count_);
        if (!doors_.empty()) {
            glBindVertexArray(door_vertex_array_);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(doors_.size() * kDoorVertexCount));
        }
        ambient_occlusion_.compute(camera.projection(), options.ambient_occlusion);
    }

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glViewport(viewport.x, viewport.y, viewport.width, viewport.height);
    const glm::mat4 view_projection = camera.projection() * camera.view();

    const GpuLights lights = to_gpu_lights(used_lights, shadow_slots);
    glBindBuffer(GL_UNIFORM_BUFFER, light_buffer_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(GpuLights), &lights);
    glBindBufferBase(GL_UNIFORM_BUFFER, kLightsBinding, light_buffer_);

    use_with_water(program_);
    glUniformMatrix4fv(glGetUniformLocation(program_, "u_view_projection"), 1, GL_FALSE,
                       glm::value_ptr(view_projection));
    glUniform3fv(glGetUniformLocation(program_, "u_ambient"), 1, glm::value_ptr(lighting.ambient));
    glUniform1i(glGetUniformLocation(program_, "u_lighting"), options.lighting ? 1 : 0);
    glUniform1i(glGetUniformLocation(program_, "u_cutaway"), options.cut_height ? 1 : 0);
    glUniform1f(glGetUniformLocation(program_, "u_shadow_bias"), options.shadow_bias);
    glUniform1f(glGetUniformLocation(program_, "u_cut_height"), options.cut_height.value_or(0.0f));
    glUniform1i(glGetUniformLocation(program_, "u_occlusion_on"), occlusion ? 1 : 0);
    glUniform1i(glGetUniformLocation(program_, "u_occlusion_show"), options.ambient_occlusion_only ? 1 : 0);
    glUniform4f(glGetUniformLocation(program_, "u_occlusion_viewport"), static_cast<float>(viewport.x),
                static_cast<float>(viewport.y), static_cast<float>(viewport.width),
                static_cast<float>(viewport.height));
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, ambient_occlusion_.result());
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, shadow_maps_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    // The world with the level texture, then the door halves with theirs, both with the same lighting.
    const auto draw_solids = [&options](GLuint vertex_array, GLsizei vertex_count) {
        glBindVertexArray(vertex_array);
        if (options.cut_height) {
            // The insides of cut solids are seen through the cut: their back faces are drawn first, in the cut
            // color. Neighboring blocks share the planes of their sides, so a block's inside lies in the same
            // plane as the outside of its neighbor. Pulling the insides a little towards the camera keeps them
            // in front there, so the cut looks solid.
            glCullFace(GL_FRONT);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(0.0f, -4.0f);
            glDrawArrays(GL_TRIANGLES, 0, vertex_count);
            glDisable(GL_POLYGON_OFFSET_FILL);
            glCullFace(GL_BACK);
        }
        glDrawArrays(GL_TRIANGLES, 0, vertex_count);
    };
    // A depth pre-pass, so that the expensive lighting runs only for the pixels that are seen. Not for cutaways,
    // which draw the insides of solids first.
    const bool pre_pass = !options.cut_height;
    if (pre_pass) {
        glUseProgram(depth_program_);
        glUniformMatrix4fv(glGetUniformLocation(depth_program_, "u_view_projection"), 1, GL_FALSE,
                           glm::value_ptr(view_projection));
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glBindVertexArray(vertex_array_);
        glDrawArrays(GL_TRIANGLES, 0, vertex_count_);
        if (!doors_.empty()) {
            glBindVertexArray(door_vertex_array_);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(doors_.size() * kDoorVertexCount));
        }
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
        glUseProgram(program_);
    }
    if (options.cut_height) {
        glEnable(GL_CLIP_DISTANCE0);
    }
    draw_solids(vertex_array_, vertex_count_);
    stats_.triangles = (static_cast<std::size_t>(vertex_count_) + (doors_.size() * kDoorVertexCount)) / 3;
    if (!doors_.empty()) {
        glBindTexture(GL_TEXTURE_2D, door_texture_);
        draw_solids(door_vertex_array_, static_cast<GLsizei>(doors_.size() * kDoorVertexCount));
        glBindTexture(GL_TEXTURE_2D, texture_);
    }
    if (pre_pass) {
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
    }
    draw_sprites(camera, view_projection, bags, monsters, lighting, options);

    if (flame_count_ > 0) {
        // Flames turn to the camera's position only around the vertical, so they stay upright when looking up or down.
        const glm::vec3 right{std::sin(camera.yaw), -std::cos(camera.yaw), 0.0f};
        use_with_water(flame_program_);
        glUniformMatrix4fv(glGetUniformLocation(flame_program_, "u_view_projection"), 1, GL_FALSE,
                           glm::value_ptr(view_projection));
        glUniform3fv(glGetUniformLocation(flame_program_, "u_right"), 1, glm::value_ptr(right));
        glUniform3fv(glGetUniformLocation(flame_program_, "u_camera"), 1, glm::value_ptr(camera.position));
        glUniform1f(glGetUniformLocation(flame_program_, "u_time"), time);
        glUniform1f(glGetUniformLocation(flame_program_, "u_cut_height"), options.cut_height.value_or(0.0f));
        glBindVertexArray(flame_vertex_array_);
        glDisable(GL_CULL_FACE);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, flame_count_);
        glEnable(GL_CULL_FACE);
    }
    // Both are see-through, so the one on the far side of the surface from the camera goes first.
    const bool exit_beyond_water =
        water && exit_center_ && ((exit_center_->z < *water) != (camera.position.z < *water));
    if (exit_beyond_water) {
        draw_exit(camera, view_projection, time, options);
    }
    if (water) {
        draw_water(view_projection, lighting, time, options);
    }
    if (!exit_beyond_water) {
        draw_exit(camera, view_projection, time, options);
    }
    glDisable(GL_CLIP_DISTANCE0);

    if (!options.marker.empty()) {
        // On top of everything, and from both sides, so it can be seen through floors and walls.
        glUseProgram(marker_program_);
        glUniformMatrix4fv(glGetUniformLocation(marker_program_, "u_view_projection"), 1, GL_FALSE,
                           glm::value_ptr(view_projection));
        glBindVertexArray(marker_vertex_array_);
        glBindBuffer(GL_ARRAY_BUFFER, marker_buffer_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(options.marker.size_bytes()), options.marker.data(),
                     GL_STREAM_DRAW);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(options.marker.size()));
        glEnable(GL_CULL_FACE);
        glEnable(GL_DEPTH_TEST);
    }
    glBindVertexArray(0);
}

}  // namespace manifold
