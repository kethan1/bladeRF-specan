#pragma once

#include <epoxy/gl.h>
#include <imgui.h>

#include <initializer_list>
#include <span>
#include <utility>
#include <vector>

namespace specan {

// Owns an OpenGL object.
class GlObject {
  public:
    using Deleter = void (*)(GLuint);

    GlObject(GLuint id, Deleter deleter) : id_(id), deleter_(deleter) {}
    ~GlObject() {
        if (id_ != 0) {
            deleter_(id_);
        }
    }

    GlObject(GlObject&& other) noexcept
        : id_(std::exchange(other.id_, 0)), deleter_(other.deleter_) {}
    GlObject& operator=(GlObject&& other) noexcept {
        std::swap(id_, other.id_);
        std::swap(deleter_, other.deleter_);
        return *this;
    }

    [[nodiscard]] GLuint id() const {
        return id_;
    }

  private:
    GLuint id_;
    Deleter deleter_;
};

// Draws a rectangle using a fragment shader that reads data from textures.
class Raster {
  public:
    struct TextureFormat {
        const char* uniform;
        GLint internal;
        GLenum channels;
        GLenum type;
        int width;
        int height;
    };
    struct Uniform {
        const char* name;
        float value;
    };

    Raster(std::span<const unsigned char> fragment_shader,
           std::initializer_list<TextureFormat> textures);

    // Overwrites the beginning of consecutive rows.
    void upload(std::size_t texture, int first_row, int width, int rows, const void* texels);

    // Adds the rectangle between two screen positions to a draw list.
    void draw(ImDrawList& list, ImVec2 min, ImVec2 max, std::initializer_list<Uniform> uniforms);

  private:
    struct Texture {
        TextureFormat format;
        GlObject object;
    };

    void resize(int width, int height);

    GlObject program_;
    GlObject vertices_;
    std::vector<Texture> textures_;
    GlObject target_;
    GlObject framebuffer_;
    int width_ = 0;
    int height_ = 0;
};

} // namespace specan
