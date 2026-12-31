#pragma once

#include <glad/gl.h>
#include <glm/mat4x4.hpp>

#include "render/gl_handle.hpp"
#include "render/lighting.hpp"

namespace manifold {

/// Screen-space ambient occlusion (SSAO): how much of the ambient light reaches each pixel of the picture, which
/// darkens the corners between walls, floors and ceilings and the feet of obstacles, so that surfaces in uniform
/// ambient light can be told apart.
///
/// Each frame, after begin_geometry(), the caller draws the depth and the view-space normals of the world into textures
/// smaller than the picture by the divisor (see set_divisor()), and compute() then tests, for each pixel, points in the
/// hemisphere above its surface within AmbientOcclusionSettings::radius against the depth, raises the share that
/// arrives to AmbientOcclusionSettings::strength, and blurs the result, which the lit pass of the world reads with
/// texture() at its pixel, see kFragmentShaderEnd in renderer.cpp.
///
/// Needs a current OpenGL 4.1 core context for its whole lifetime.
class AmbientOcclusion {
public:
    AmbientOcclusion();
    ~AmbientOcclusion() = default;
    // Not movable, since what is left would still have the size of the textures that it lost.
    AmbientOcclusion(const AmbientOcclusion&) = delete;
    AmbientOcclusion& operator=(const AmbientOcclusion&) = delete;
    AmbientOcclusion(AmbientOcclusion&&) = delete;
    AmbientOcclusion& operator=(AmbientOcclusion&&) = delete;

    /// Prepares the drawing of the depth and the normals of a frame of `frame_width` x `frame_height` pixels, at a
    /// lower resolution, see set_divisor(): binds its framebuffer, sets the viewport to it, binds its program, and
    /// clears it, which leaves the clear color changed. The caller then draws the solids with vertex arrays whose
    /// attribute 0 is the position and 1 the normal, with the depth test, culling of back faces and writing of depth
    /// on and blending off, and calls compute().
    void begin_geometry(int frame_width, int frame_height, const glm::mat4& view, const glm::mat4& projection);

    /// Sets by how much the resolution of the textures is below that of the frame, in each dimension, from 1 to 8.
    void set_divisor(int divisor) { divisor_ = divisor; }

    /// Computes the occlusion from what was drawn after begin_geometry(), and binds the framebuffer that was bound
    /// before it. Leaves the viewport, the program, the vertex array and the textures of units 0 and 1 changed, so the
    /// caller sets the viewport again, and the depth test on.
    void compute(const glm::mat4& projection, const AmbientOcclusionSettings& settings) const;

    /// The blurred occlusion of the last compute(): in the red channel, 1 where all ambient light arrives and 0 where
    /// none does.
    GLuint result() const { return blurred_.id(); }

private:
    /// Makes the textures of a frame of `width` x `height` pixels, if they have another size.
    void resize(int width, int height);

    GlProgram geometry_program_;
    GlProgram occlusion_program_;
    GlProgram blur_program_;
    GlVertexArray empty_vertex_array_;  ///< For the passes over the whole frame, which need no attributes.
    GlFramebuffer geometry_framebuffer_;
    GlFramebuffer occlusion_framebuffer_;
    GlFramebuffer blur_framebuffer_;
    GlTexture depth_;      ///< The depth of the frame.
    GlTexture normals_;    ///< The view-space normals of the frame.
    GlTexture occlusion_;  ///< The occlusion before the blur.
    GlTexture blurred_;    ///< The occlusion after the blur.
    int divisor_ = 4;      ///< See set_divisor().
    int width_ = 0;
    int height_ = 0;
    GLint previous_framebuffer_ = 0;
};

}  // namespace manifold
