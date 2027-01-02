#include "vr_targets.hpp"

#include "dw4/engine/math.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <utility>
#include <vector>

namespace dw4::game {
namespace {

constexpr char kScreenVertex[] = R"(#version 330 core
uniform mat4 clip;
uniform vec2 halfSize;
out vec2 uv;
void main() {
    uv = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    gl_Position = clip * vec4((2.0 * uv - 1.0) * halfSize, -2.25, 1.0);
}
)";
constexpr char kScreenFragment[] = R"(#version 330 core
uniform sampler2D picture;
in vec2 uv;
out vec4 colour;
void main() {
    colour = vec4(texture(picture, uv).rgb, 1.0);
}
)";

// Load once per GL context, including when a display mode change recreates it.
#define DW4_VR_GL(X) \
    X(PFNGLACTIVETEXTUREPROC, ActiveTexture) X(PFNGLBINDSAMPLERPROC, BindSampler) \
    X(PFNGLBINDBUFFERPROC, BindBuffer) X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) \
    X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) \
    X(PFNGLCREATESHADERPROC, CreateShader) X(PFNGLSHADERSOURCEPROC, ShaderSource) \
    X(PFNGLCOMPILESHADERPROC, CompileShader) X(PFNGLGETSHADERIVPROC, GetShaderiv) \
    X(PFNGLDELETESHADERPROC, DeleteShader) X(PFNGLCREATEPROGRAMPROC, CreateProgram) \
    X(PFNGLATTACHSHADERPROC, AttachShader) X(PFNGLLINKPROGRAMPROC, LinkProgram) \
    X(PFNGLGETPROGRAMIVPROC, GetProgramiv) X(PFNGLDELETEPROGRAMPROC, DeleteProgram) \
    X(PFNGLUSEPROGRAMPROC, UseProgram) X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) \
    X(PFNGLUNIFORMMATRIX4FVPROC, UniformMatrix4fv) X(PFNGLUNIFORM2FPROC, Uniform2f) \
    X(PFNGLCLEARBUFFERFVPROC, ClearBufferfv)

struct Gl {
#define DECLARE(type, name) type name{};
    DW4_VR_GL(DECLARE)
#undef DECLARE
    bool load() {
#define LOAD(type, name) name = reinterpret_cast<type>(SDL_GL_GetProcAddress("gl" #name)); if (!name) return false;
        DW4_VR_GL(LOAD)
#undef LOAD
        return true;
    }
};
#undef DW4_VR_GL

// Texture allocation must ignore any outstanding pixel-unpack buffer.
// Keep the original texture binding on the caller's active unit.
struct Allocation {
    explicit Allocation(const Gl& api) : gl(api) {
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &buffer);
        gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }
    ~Allocation() {
        glBindTexture(GL_TEXTURE_2D, GLuint(texture));
        gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, GLuint(buffer));
    }
    const Gl& gl;
    GLint texture{}, buffer{};
};

GLuint attachment(const Gl& gl, int w, int h, bool depth) {
    GLuint name{};
    glGenTextures(1, &name);
    if (!name) return 0;
    glBindTexture(GL_TEXTURE_2D, name);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, depth ? GL_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, depth ? GL_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, depth ? GL_DEPTH24_STENCIL8 : GL_RGBA8, w, h, 0,
                 depth ? GL_DEPTH_STENCIL : GL_RGBA, depth ? GL_UNSIGNED_INT_24_8 : GL_UNSIGNED_BYTE, nullptr);
    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, depth ? GL_DEPTH_STENCIL_ATTACHMENT : GL_COLOR_ATTACHMENT0,
                            GL_TEXTURE_2D, name, 0);
    return name;
}

bool compile(const Gl& gl, GLuint program, GLenum kind, const char* text) {
    const auto shader = gl.CreateShader(kind);
    if (!shader) return false;
    gl.ShaderSource(shader, 1, &text, nullptr);
    gl.CompileShader(shader);
    GLint ok{};
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) gl.AttachShader(program, shader);
    gl.DeleteShader(shader);
    return ok != 0;
}

} // namespace

struct VrTargets::Impl {
    SDL_GLContext context = SDL_GL_GetCurrentContext();
    Gl gl;
    GLuint fbo[2]{}, colour[2]{}, depth[2]{};
    GLuint screen{}, picture{}, program{}, vao{};
    GLint clip{}, half_size{}, max_side{}, viewport[4]{}, previous_draw{}, previous_read{};
    int width{}, height{}, captured_width{}, captured_height{};
    bool bound{}, captured{};

    bool current() const { return context && context == SDL_GL_GetCurrentContext(); }

    bool create(int w, int h) {
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_side);
        if (w > max_side || h > max_side) return false;
        width = w;
        height = h;
        program = gl.CreateProgram();
        if (!program || !compile(gl, program, GL_VERTEX_SHADER, kScreenVertex) ||
            !compile(gl, program, GL_FRAGMENT_SHADER, kScreenFragment)) return false;
        gl.LinkProgram(program);
        GLint ok{};
        gl.GetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) return false;
        clip = gl.GetUniformLocation(program, "clip");
        half_size = gl.GetUniformLocation(program, "halfSize");
        gl.GenVertexArrays(1, &vao);
        gl.GenFramebuffers(1, &screen);
        gl.GenFramebuffers(2, fbo);
        if (!vao || !screen || !fbo[0] || !fbo[1] || clip < 0 || half_size < 0) return false;
        Allocation allocation(gl);
        GLint draw{};
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        for (int i = 0; i < 2; ++i) {
            gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[i]);
            colour[i] = attachment(gl, w, h, false);
            depth[i] = attachment(gl, w, h, true);
            ok = colour[i] && depth[i] && gl.CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            if (!ok) break;
        }
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw));
        return ok != 0;
    }
};

VrTargets::VrTargets() = default;
VrTargets::~VrTargets() { shutdown(); }

bool VrTargets::init(int width, int height) {
    shutdown();
    if (width <= 0 || height <= 0) return false;
    auto targets = std::make_unique<Impl>();
    if (!targets->current() || !targets->gl.load()) return false;
    impl_ = std::move(targets);
    if (impl_->create(width, height)) return true;
    shutdown();
    return false;
}

unsigned VrTargets::texture(int index) const {
    return impl_ && index >= 0 && index < 2 && impl_->current() ? impl_->colour[index] : 0;
}

void VrTargets::bind(int index) {
    if (!texture(index)) return;
    auto& t = *impl_;
    if (!t.bound) {
        glGetIntegerv(GL_VIEWPORT, t.viewport);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &t.previous_draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &t.previous_read);
    }
    t.bound = true;
    t.gl.BindFramebuffer(GL_FRAMEBUFFER, t.fbo[index]);
    glViewport(0, 0, t.width, t.height);
}

void VrTargets::unbind() {
    if (!impl_ || !impl_->current()) return;
    auto& t = *impl_;
    if (!t.bound) return;
    t.gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(t.previous_draw));
    t.gl.BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(t.previous_read));
    glViewport(t.viewport[0], t.viewport[1], t.viewport[2], t.viewport[3]);
    t.bound = false;
}

void VrTargets::capture(int w, int h) {
    if (!impl_ || !impl_->current()) return;
    auto& t = *impl_;
    t.captured = false;
    if (w <= 0 || h <= 0 || w > t.max_side || h > t.max_side) return;
    const auto& gl = t.gl;
    GLint draw{}, read{}, source{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, t.screen);
    if (!t.picture || w != t.captured_width || h != t.captured_height) {
        Allocation allocation(gl);
        glDeleteTextures(1, &t.picture);
        t.picture = attachment(gl, w, h, false);
        if (!t.picture || gl.CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            glDeleteTextures(1, &t.picture);
            t.picture = 0;
            gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw));
            return;
        }
        t.captured_width = w;
        t.captured_height = h;
    }
    // A multisampled back buffer must resolve at the original size, without scaling.
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glGetIntegerv(GL_READ_BUFFER, &source);
    glReadBuffer(GL_BACK);
    const auto scissor = glIsEnabled(GL_SCISSOR_TEST);
    const auto srgb = glIsEnabled(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    gl.BlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (srgb) glEnable(GL_FRAMEBUFFER_SRGB);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glReadBuffer(GLenum(source));
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read));
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw));
    t.captured = true;
}

void VrTargets::panel(const engine::Mat4& clip, float aspect) {
    if (!impl_ || !impl_->current() || !impl_->bound) return;
    const auto& t = *impl_;
    if (!std::isfinite(aspect) || aspect <= 0.f) aspect = float(t.captured_width) / std::max(1, t.captured_height);
    const float half_height = std::min(0.88f, 2.0f / std::max(.01f, aspect));
    quad(clip, t.captured ? t.picture : 0, t.width, t.height, half_height * aspect, half_height);
}

void VrTargets::mirror(int width, int height) {
    if (!impl_ || !impl_->current() || impl_->bound || width < 1 || height < 1) return;
    const auto& t = *impl_;
    // A scaled framebuffer blit cannot target an MSAA window. Draw the
    // left eye as a single aspect-preserving quad without a readback.
    const float ratio = (float(t.width) / t.height) * (float(height) / width);
    quad(engine::scaling(1, 1, 0), t.colour[0], width, height, std::min(1.f, ratio), std::min(1.f, 1.f / ratio));
}

void VrTargets::quad(const engine::Mat4& clip, unsigned image, int width, int height,
                     float half_width, float half_height) {
    const auto& t = *impl_;
    const auto& gl = t.gl;
    GLint program{}, vao{}, unit{}, texture{}, sampler{}, viewport[4]{}, polygon[2]{};
    GLboolean colours[4]{};
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_POLYGON_MODE, polygon);
    glGetBooleanv(GL_COLOR_WRITEMASK, colours);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    gl.ActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler);

    constexpr GLenum switches[] = {GL_SCISSOR_TEST, GL_BLEND, GL_CULL_FACE, GL_DEPTH_TEST, GL_DEPTH_CLAMP,
                                   GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB, GL_RASTERIZER_DISCARD};
    GLboolean enabled[std::size(switches)]{};
    for (std::size_t i = 0; i < std::size(switches); ++i) {
        enabled[i] = glIsEnabled(switches[i]);
        if (enabled[i]) glDisable(switches[i]);
    }
    // With the depth test disabled the quad never writes depth. Leave the
    // renderer's depth/stencil masks and its scissor rectangle untouched.
    glViewport(0, 0, width, height);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    constexpr GLfloat backdrop[] = {0.016f, 0.021f, 0.035f, 1.f};
    gl.ClearBufferfv(GL_COLOR, 0, backdrop);
    if (image) {
        gl.UseProgram(t.program);
        gl.UniformMatrix4fv(t.clip, 1, GL_FALSE, clip.m.data());
        gl.Uniform2f(t.half_size, half_width, half_height);
        gl.BindVertexArray(t.vao);
        gl.BindSampler(0, 0);
        glBindTexture(GL_TEXTURE_2D, image);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    glBindTexture(GL_TEXTURE_2D, GLuint(texture));
    gl.BindSampler(0, GLuint(sampler));
    gl.ActiveTexture(GLenum(unit));
    gl.BindVertexArray(GLuint(vao));
    gl.UseProgram(GLuint(program));
    glColorMask(colours[0], colours[1], colours[2], colours[3]);
    glPolygonMode(GL_FRONT_AND_BACK, GLenum(polygon[0]));
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    for (std::size_t i = 0; i < std::size(switches); ++i)
        if (enabled[i]) glEnable(switches[i]);
}

bool VrTargets::dump(int index, const std::string& filename) {
    if (!texture(index) || filename.empty()) return false;
    const auto& t = *impl_;
    const auto& gl = t.gl;
    const int stride = t.width * 3;
    std::vector<unsigned char> pixels(std::size_t(stride) * std::size_t(t.height));
    GLint read{}, buffer{}, source{}, alignment{}, row{}, skip_x{}, skip_y{};
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &buffer);
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH, &row);
    glGetIntegerv(GL_PACK_SKIP_PIXELS, &skip_x);
    glGetIntegerv(GL_PACK_SKIP_ROWS, &skip_y);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, t.fbo[index]);
    glGetIntegerv(GL_READ_BUFFER, &source);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    glReadPixels(0, 0, t.width, t.height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    glPixelStorei(GL_PACK_ALIGNMENT, alignment);
    glPixelStorei(GL_PACK_ROW_LENGTH, row);
    glPixelStorei(GL_PACK_SKIP_PIXELS, skip_x);
    glPixelStorei(GL_PACK_SKIP_ROWS, skip_y);
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, GLuint(buffer));
    glReadBuffer(GLenum(source));
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read));
    // OpenGL's bottom row is last in a PNG. A negative stride avoids a flip
    // buffer and leaves stb's shared image-write settings alone.
    return stbi_write_png(filename.c_str(), t.width, t.height, 3,
                          pixels.data() + pixels.size() - stride, -stride) != 0;
}

void VrTargets::shutdown() {
    if (impl_ && impl_->current()) {
        auto& t = *impl_;
        const auto& gl = t.gl;
        if (t.bound) unbind();
        gl.DeleteFramebuffers(2, t.fbo);
        gl.DeleteFramebuffers(1, &t.screen);
        glDeleteTextures(2, t.colour);
        glDeleteTextures(2, t.depth);
        glDeleteTextures(1, &t.picture);
        gl.DeleteVertexArrays(1, &t.vao);
        if (t.program) gl.DeleteProgram(t.program);
    }
    impl_.reset();
}

} // namespace dw4::game
