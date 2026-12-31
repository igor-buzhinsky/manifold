#include "render/gl_util.hpp"

#include <cstddef>
#include <stdexcept>
#include <string>

#include <glad/gl.h>

#include "render/gl_handle.hpp"

namespace manifold {

GlShader compile_shader(GLenum type, const char* source) {
    GlShader shader(glCreateShader(type));
    glShaderSource(shader.id(), 1, &source, nullptr);
    glCompileShader(shader.id());
    GLint success = GL_FALSE;
    glGetShaderiv(shader.id(), GL_COMPILE_STATUS, &success);
    if (success != GL_TRUE) {
        std::string log(1024, '\0');
        glGetShaderInfoLog(shader.id(), static_cast<GLsizei>(log.size()), nullptr, log.data());
        throw std::runtime_error("shader compilation failed: " + log);
    }
    return shader;
}

GlProgram link_program(const char* vertex_source, const char* fragment_source) {
    const GlShader vertex_shader = compile_shader(GL_VERTEX_SHADER, vertex_source);
    const GlShader fragment_shader = compile_shader(GL_FRAGMENT_SHADER, fragment_source);
    GlProgram program = GlProgram::create();
    glAttachShader(program.id(), vertex_shader.id());
    glAttachShader(program.id(), fragment_shader.id());
    glLinkProgram(program.id());
    GLint success = GL_FALSE;
    glGetProgramiv(program.id(), GL_LINK_STATUS, &success);
    if (success != GL_TRUE) {
        std::string log(1024, '\0');
        glGetProgramInfoLog(program.id(), static_cast<GLsizei>(log.size()), nullptr, log.data());
        throw std::runtime_error("shader linking failed: " + log);
    }
    return program;
}

void clear_to_black() {
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

const void* buffer_offset(std::size_t offset) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
    return reinterpret_cast<const void*>(offset);
}

void set_vertex_attribute(GLuint location, GLint components, std::size_t stride, std::size_t offset) {
    glEnableVertexAttribArray(location);
    glVertexAttribPointer(location, components, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(stride),
                          buffer_offset(offset));
}

}  // namespace manifold
