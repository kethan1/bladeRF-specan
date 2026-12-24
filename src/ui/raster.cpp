#include "ui/raster.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

#include "specan_assets.hpp"

namespace specan {
namespace {

GlObject make_texture() {
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return {id, [](GLuint texture) { glDeleteTextures(1, &texture); }};
}

GlObject make_vertex_array() {
    GLuint id = 0;
    glGenVertexArrays(1, &id);
    return {id, [](GLuint array) { glDeleteVertexArrays(1, &array); }};
}

GlObject make_framebuffer() {
    GLuint id = 0;
    glGenFramebuffers(1, &id);
    return {id, [](GLuint framebuffer) { glDeleteFramebuffers(1, &framebuffer); }};
}

GlObject compile(GLenum type, std::span<const unsigned char> source) {
    GlObject shader(glCreateShader(type), [](GLuint id) { glDeleteShader(id); });
    const auto* text = reinterpret_cast<const char*>(source.data());
    const auto length = static_cast<GLint>(source.size());
    glShaderSource(shader.id(), 1, &text, &length);
    glCompileShader(shader.id());

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader.id(), GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
        std::array<char, 1024> log{};
        glGetShaderInfoLog(shader.id(), log.size(), nullptr, log.data());
        throw std::runtime_error(std::string("a shader does not compile: ") + log.data());
    }
    return shader;
}

GlObject link(std::span<const unsigned char> fragment_shader) {
    const GlObject vertex = compile(GL_VERTEX_SHADER, specan_assets::raster_vert);
    const GlObject fragment = compile(GL_FRAGMENT_SHADER, fragment_shader);
    GlObject program(glCreateProgram(), [](GLuint id) { glDeleteProgram(id); });
    glAttachShader(program.id(), vertex.id());
    glAttachShader(program.id(), fragment.id());
    glLinkProgram(program.id());

    GLint linked = GL_FALSE;
    glGetProgramiv(program.id(), GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE) {
        throw std::runtime_error("a shader does not link");
    }
    return program;
}

}  // namespace

Raster::Raster(std::span<const unsigned char> fragment_shader,
               std::initializer_list<TextureFormat> textures)
    : program_(link(fragment_shader)),
      vertices_(make_vertex_array()),
      target_(make_texture()),
      framebuffer_(make_framebuffer()) {
    glUseProgram(program_.id());
    for (const TextureFormat& format : textures) {
        const auto unit = static_cast<GLint>(textures_.size());
        glUniform1i(glGetUniformLocation(program_.id(), format.uniform), unit);
        textures_.push_back({format, make_texture()});
        glTexImage2D(GL_TEXTURE_2D, 0, format.internal, format.width, format.height, 0,
                     format.channels, format.type, nullptr);
    }
    glUseProgram(0);
}

void Raster::upload(std::size_t texture, int first_row, int width, int rows, const void* texels) {
    const auto& [format, object] = textures_[texture];
    glBindTexture(GL_TEXTURE_2D, object.id());
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, first_row, width, rows, format.channels, format.type,
                    texels);
}

void Raster::draw(ImDrawList& list, ImVec2 min, ImVec2 max,
                  std::initializer_list<Uniform> uniforms) {
    const ImVec2 density = ImGui::GetIO().DisplayFramebufferScale;
    resize(std::max(static_cast<int>(std::lround((max.x - min.x) * density.x)), 1),
           std::max(static_cast<int>(std::lround((max.y - min.y) * density.y)), 1));

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
    glViewport(0, 0, width_, height_);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glUseProgram(program_.id());
    for (const auto& [name, value] : uniforms) {
        glUniform1f(glGetUniformLocation(program_.id(), name), value);
    }
    for (std::size_t unit = 0; unit < textures_.size(); ++unit) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
        glBindTexture(GL_TEXTURE_2D, textures_[unit].object.id());
    }
    glBindVertexArray(vertices_.id());
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    list.AddImage(static_cast<ImTextureID>(target_.id()), min, max);
}

void Raster::resize(int width, int height) {
    if (width == width_ && height == height_) {
        return;
    }
    width_ = width;
    height_ = height;
    glBindTexture(GL_TEXTURE_2D, target_.id());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_.id());
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target_.id(), 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

}  // namespace specan
