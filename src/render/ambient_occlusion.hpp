#pragma once

#include <glad/gl.h>
#include <glm/mat4x4.hpp>

#include "render/lighting.hpp"
#include "render/viewport.hpp"

namespace manifold {

/// Screen-space ambient occlusion (SSAO): how much of the ambient light reaches each pixel of the picture, which
/// darkens the corners between walls, floors and ceilings and the feet of obstacles, so that surfaces in uniform
/// ambient light can be told apart.
///
/// Each frame, draw_geometry() draws the depth and the view-space normals of the world into textures of the size of
/// the viewport, and compute() then tests, for each pixel, points in the hemisphere above its surface within
/// AmbientOcclusionSettings::radius against the depth, and blurs the result, which the lit pass reads with
/// texture(), see kOcclusionFunctions.
///
/// Needs a current OpenGL 4.1 core context for its whole lifetime.
class AmbientOcclusion {
public:
    AmbientOcclusion();
    ~AmbientOcclusion();
    AmbientOcclusion(const AmbientOcclusion&) = delete;
    AmbientOcclusion& operator=(const AmbientOcclusion&) = delete;
    AmbientOcclusion(AmbientOcclusion&&) = delete;
    AmbientOcclusion& operator=(AmbientOcclusion&&) = delete;

    /// Prepares the drawing of the depth and the normals of a frame of `frame_width` x `frame_height` pixels, at a
    /// lower resolution, see set_divisor(): binds its framebuffer and program and clears it. The caller then draws the
    /// solids with vertex arrays whose attribute 0 is the position and 1 the normal, and calls compute(), which binds
    /// the framebuffer that was bound before.
    void begin_geometry(int frame_width, int frame_height, const glm::mat4& view, const glm::mat4& projection);

    /// Sets by how much the resolution of the textures is below that of the frame, in each dimension, from 1 to 8.
    void set_divisor(int divisor) { divisor_ = divisor; }

    /// Computes the occlusion from what was drawn after begin_geometry(), and binds the framebuffer and the viewport
    /// that were bound before it.
    void compute(const glm::mat4& projection, const AmbientOcclusionSettings& settings) const;

    /// The blurred occlusion of the last compute(): in the red channel, 1 where all ambient light arrives and 0 where
    /// none does.
    GLuint result() const { return blurred_; }

private:
    /// Makes the textures of a frame of `width` x `height` pixels, if they have another size.
    void resize(int width, int height);

    GLuint geometry_program_ = 0;
    GLuint occlusion_program_ = 0;
    GLuint blur_program_ = 0;
    GLuint empty_vertex_array_ = 0;  ///< For the passes over the whole frame, which need no attributes.
    GLuint geometry_framebuffer_ = 0;
    GLuint occlusion_framebuffer_ = 0;
    GLuint blur_framebuffer_ = 0;
    GLuint depth_ = 0;      ///< The depth of the frame.
    GLuint normals_ = 0;    ///< The view-space normals of the frame.
    GLuint occlusion_ = 0;  ///< The occlusion before the blur.
    GLuint blurred_ = 0;    ///< The occlusion after the blur.
    int divisor_ = 4;       ///< See set_divisor().
    int width_ = 0;
    int height_ = 0;
    GLint previous_framebuffer_ = 0;
    Viewport previous_viewport_;
};

}  // namespace manifold
