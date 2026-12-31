#pragma once

#include <glad/gl.h>

#include "util/unique_handle.hpp"

namespace manifold {

// Owners of the objects of OpenGL, see UniqueHandle. They need the OpenGL context that the object was made in to be
// current when they are destroyed or assigned to, unless they own nothing.

/// How GlBuffer makes and deletes its object.
struct GlBufferTraits {
    using Id = GLuint;
    static GLuint create() {
        GLuint id = 0;
        glGenBuffers(1, &id);
        return id;
    }
    static void destroy(GLuint id) { glDeleteBuffers(1, &id); }
};

/// How GlVertexArray makes and deletes its object.
struct GlVertexArrayTraits {
    using Id = GLuint;
    static GLuint create() {
        GLuint id = 0;
        glGenVertexArrays(1, &id);
        return id;
    }
    static void destroy(GLuint id) { glDeleteVertexArrays(1, &id); }
};

/// How GlTexture makes and deletes its object.
struct GlTextureTraits {
    using Id = GLuint;
    static GLuint create() {
        GLuint id = 0;
        glGenTextures(1, &id);
        return id;
    }
    static void destroy(GLuint id) { glDeleteTextures(1, &id); }
};

/// How GlFramebuffer makes and deletes its object.
struct GlFramebufferTraits {
    using Id = GLuint;
    static GLuint create() {
        GLuint id = 0;
        glGenFramebuffers(1, &id);
        return id;
    }
    static void destroy(GLuint id) { glDeleteFramebuffers(1, &id); }
};

/// How GlRenderbuffer makes and deletes its object.
struct GlRenderbufferTraits {
    using Id = GLuint;
    static GLuint create() {
        GLuint id = 0;
        glGenRenderbuffers(1, &id);
        return id;
    }
    static void destroy(GLuint id) { glDeleteRenderbuffers(1, &id); }
};

/// How GlQuery makes and deletes its object.
struct GlQueryTraits {
    using Id = GLuint;
    static GLuint create() {
        GLuint id = 0;
        glGenQueries(1, &id);
        return id;
    }
    static void destroy(GLuint id) { glDeleteQueries(1, &id); }
};

/// How GlProgram makes and deletes its object.
struct GlProgramTraits {
    using Id = GLuint;
    static GLuint create() { return glCreateProgram(); }
    static void destroy(GLuint id) { glDeleteProgram(id); }
};

/// How GlShader deletes its object, which compile_shader() makes, since that needs the type of the shader.
struct GlShaderTraits {
    using Id = GLuint;
    static void destroy(GLuint id) { glDeleteShader(id); }
};

using GlBuffer = UniqueHandle<GlBufferTraits>;            ///< Owns a buffer.
using GlVertexArray = UniqueHandle<GlVertexArrayTraits>;  ///< Owns a vertex array.
using GlTexture = UniqueHandle<GlTextureTraits>;          ///< Owns a texture.
/// Owns a framebuffer. If it is bound when it is deleted, OpenGL binds the default framebuffer instead.
using GlFramebuffer = UniqueHandle<GlFramebufferTraits>;
using GlRenderbuffer = UniqueHandle<GlRenderbufferTraits>;  ///< Owns a renderbuffer.
using GlQuery = UniqueHandle<GlQueryTraits>;                ///< Owns a query.
using GlProgram = UniqueHandle<GlProgramTraits>;            ///< Owns a linked shader program.
using GlShader = UniqueHandle<GlShaderTraits>;              ///< Owns a compiled shader stage.

}  // namespace manifold
