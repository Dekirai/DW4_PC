#include "gl_renderer.hpp"
#ifdef DW4_STEAMVR
#include "vr_camera.hpp"
#include "vr_avatar.hpp"
#endif
#include "button_art.hpp"
#include "gl_reset.hpp"
#include "stat_art.hpp"
#include "stat_icons.hpp"
#include "texture_pack.hpp"
#include "texture_stream.hpp"

#include "dw4/engine/gx_color.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/textures.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

// Extension enums (GL 3.3 core has these only as extensions).
#ifndef GL_TEXTURE_MAX_ANISOTROPY
#define GL_TEXTURE_MAX_ANISOTROPY 0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY
#define GL_MAX_TEXTURE_MAX_ANISOTROPY 0x84FF
#endif
#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM 0x8E8C
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX
#define GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX 0x9049
#endif
// GL_ARB_robustness / GL_KHR_robustness (the same values; core from 4.5).
#ifndef GL_RESET_NOTIFICATION_STRATEGY
#define GL_RESET_NOTIFICATION_STRATEGY 0x8256
#endif
#ifndef GL_CONTEXT_LOST
#define GL_CONTEXT_LOST 0x0507
#endif

namespace dw4::game {

#define DW4_GAME_GL(X) \
    X(PFNGLGENSAMPLERSPROC, GenSamplers) X(PFNGLDELETESAMPLERSPROC, DeleteSamplers) X(PFNGLBINDSAMPLERPROC, BindSampler) \
    X(PFNGLSAMPLERPARAMETERIPROC, SamplerParameteri) X(PFNGLSAMPLERPARAMETERFPROC, SamplerParameterf) \
    X(PFNGLCOMPRESSEDTEXIMAGE2DPROC, CompressedTexImage2D) X(PFNGLCOMPRESSEDTEXSUBIMAGE2DPROC, CompressedTexSubImage2D) \
    X(PFNGLUNIFORM2IPROC, Uniform2i) \
    X(PFNGLGENBUFFERSPROC, GenBuffers) X(PFNGLBINDBUFFERPROC, BindBuffer) X(PFNGLBUFFERDATAPROC, BufferData) \
    X(PFNGLDELETEBUFFERSPROC, DeleteBuffers) X(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) X(PFNGLDELETEVERTEXARRAYSPROC, DeleteVertexArrays) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) X(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, DisableVertexAttribArray) X(PFNGLVERTEXATTRIB4FPROC, VertexAttrib4f) \
    X(PFNGLCREATESHADERPROC, CreateShader) X(PFNGLSHADERSOURCEPROC, ShaderSource) X(PFNGLCOMPILESHADERPROC, CompileShader) \
    X(PFNGLGETSHADERIVPROC, GetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) X(PFNGLDELETESHADERPROC, DeleteShader) \
    X(PFNGLCREATEPROGRAMPROC, CreateProgram) X(PFNGLATTACHSHADERPROC, AttachShader) X(PFNGLLINKPROGRAMPROC, LinkProgram) \
    X(PFNGLGETPROGRAMIVPROC, GetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) \
    X(PFNGLDELETEPROGRAMPROC, DeleteProgram) X(PFNGLUSEPROGRAMPROC, UseProgram) \
    X(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) X(PFNGLUNIFORMMATRIX4FVPROC, UniformMatrix4fv) \
    X(PFNGLUNIFORM1IPROC, Uniform1i) X(PFNGLUNIFORM1FPROC, Uniform1f) X(PFNGLUNIFORM4FPROC, Uniform4f) \
    X(PFNGLUNIFORM3FVPROC, Uniform3fv) X(PFNGLACTIVETEXTUREPROC, ActiveTexture) \
    X(PFNGLBLENDFUNCSEPARATEPROC, BlendFuncSeparate) X(PFNGLBLENDEQUATIONPROC, BlendEquation) \
    X(PFNGLGENERATEMIPMAPPROC, GenerateMipmap) X(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) \
    X(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) X(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) X(PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) \
    X(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) X(PFNGLGETSTRINGIPROC, GetStringi) \
    X(PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC, GetFramebufferAttachmentParameteriv) X(PFNGLCLEARBUFFERUIVPROC, ClearBufferuiv) \
    X(PFNGLMAPBUFFERRANGEPROC, MapBufferRange) X(PFNGLUNMAPBUFFERPROC, UnmapBuffer)

struct GlRenderer::Impl {
#define DECLARE(type, name) type name{};
    DW4_GAME_GL(DECLARE)
#undef DECLARE
    Impl() {
#define LOAD(type, name) name = reinterpret_cast<type>(SDL_GL_GetProcAddress("gl" #name)); \
        if (!name) throw std::runtime_error("Game renderer requires gl" #name);
        DW4_GAME_GL(LOAD)
#undef LOAD
    }
    int u_model{}, u_view{}, u_proj{}, u_color{}, u_modulate{}, u_use_vcol{}, u_use_tex{}, u_alpha_func{}, u_alpha_ref{};
    int u_lighting{}, u_light_dir{}, u_light_col{}, u_light_count{}, u_diffuse{}, u_tex{};
    int u_light_ambient{};
    int u_fog{}, u_fog_color{}, u_fog_range{}, u_skinned{}, u_palette{}, u_tex_matrix{};
    int u_shadow_matrix{}, u_shadow_tex{}, u_shadow_pass{}, u_vr_clip{};
    int u_texgen{}, u_pixel_center{}, u_normal{};
    int u_id_mode{}, u_id{}, u_lod_bias{};
    int u_depth_clamp{}, u_palette_tex{};
    PFNGLUNIFORM2FPROC Uniform2f{};
    PFNGLTEXSTORAGE2DPROC TexStorage2D{}; // GL 4.2 / ARB_texture_storage (null without)
    // OpenGL ES 3 (the Android port, docs/ANDROID.md) instead of OpenGL 3.3
    // core: the shaders' #version line, no GL_MULTISAMPLE switch, the kept
    // picture by a blit, the depth read through a texture (depth_probe_es).
    // Depth clamping is the context's own
    // where it has it (OpenGL 3.3, GL_EXT_depth_clamp), else the vertex
    // shader clamps z (u_depth_clamp).
    bool gles = gl_is_es();
    bool native_depth_clamp = true;
    // The skinning palette (kPaletteRows matrices): an RGBA32F texture the
    // vertex shader fetches (one row per matrix, one texel per column), not
    // uniforms: OpenGL ES guarantees only 256 vertex uniform vectors, and
    // some implementations (SwiftShader) count a uniform block's members
    // against them too. Texture unit 2.
    unsigned palette_texture{};
#ifdef DW4_STEAMVR
    std::array<engine::Mat4, kPaletteRows> vr_palette;
#endif
    // The kept picture's framebuffer (keep_picture's blit on OpenGL ES) and
    // the full-screen strips' vertex buffer (attribute 0 enabled: some GL ES
    // drivers draw nothing without one).
    unsigned kept_fbo{}, strip_vbo{};
    // OpenGL ES copies no multisampled framebuffer into a texture (the
    // Sharpening option's copy of the picture): the window's rectangle is
    // resolved by a blit (the same rectangle on both sides, as GLES wants
    // it) into resolve_texture and copied from there into the texture bound
    // to GL_TEXTURE_2D. (The PC copies the window directly.)
    unsigned resolve_fbo{}, resolve_texture{};
    int resolve_width{}, resolve_height{};
    // OpenGL ES 3.0 reads no depth buffer (its glReadPixels takes no
    // GL_DEPTH_COMPONENT), so the name tags' occlusion probes go through a
    // texture (depth_probe_es): the window's depth around them is blitted
    // into depth_texture (the window's own depth and stencil format: a depth
    // blit wants them equal; a multisampled window is resolved by it), one
    // pass of points (kDepthProbe*) fetches it at the probes into a row of
    // probe_texture (R32UI, the depth's float bits) and one glReadPixels
    // takes the row back. depth_read_off: the window has no depth buffer or
    // a step failed once (logged): no tag hides behind the scene then.
    unsigned depth_fbo{}, depth_texture{}, probe_fbo{}, probe_texture{}, probe_program{}, probe_vao{}, probe_vbo{};
    int depth_width{}, depth_height{}, probe_slots{}, u_probe_slots{-1}, u_probe_depth{-1};
    unsigned depth_internal{}, depth_format{}, depth_type{};
    bool depth_read_ready{}, depth_read_off{};
    // The figures' pictures (draw_figure): their colour and depth, as large as
    // the largest since the last rest_figures, the framebuffer their own
    // texture hangs on, and the buffer their pixels come back through.
    unsigned figure_fbo{}, figure_colour{}, figure_depth{}, figure_out_fbo{}, figure_buffer{};
    int figure_width{}, figure_height{};
    // DW4_CHECK_DEPTH_CLAMP=1 (any platform, a CPU check that changes no
    // picture): the vertex shader's clamp (GLES without GL_EXT_depth_clamp)
    // equals GL_DEPTH_CLAMP's per-pixel clamp only for triangles that lie
    // wholly on one side of the near and of the far plane. Counts the
    // orthographic triangles that cross one, logged at 1, 10, 100, ...
    // and as a total at the end.
    bool check_depth_clamp = std::getenv("DW4_CHECK_DEPTH_CLAMP") != nullptr;
    std::uint64_t clamp_checked{}, clamp_crossing{}, clamp_report{1};
    // The GL errors raised (GlRenderer::check_gl_errors), read about once
    // per second and where the texture uploads clear the error flags, with
    // DW4_GL_CHECK=1 (any platform) at the end of every frame; the first 20
    // are logged with where and when they were seen, the total when the
    // renderer ends.
    bool check_gl = [] {
        const char* value = std::getenv("DW4_GL_CHECK");
        return value && *value && *value != '0';
    }();
    std::uint64_t gl_errors{}, gl_checks{};
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    ~Impl() {
        if (check_depth_clamp)
            std::cout << "renderer: depth clamp check: " << clamp_crossing << " of " << clamp_checked
                      << " orthographic triangles crossed the near or far plane\n";
        if (check_gl || gl_errors) std::cout << "renderer: GL error check: " << gl_errors << " errors in " << gl_checks << " checks\n";
    }
    void check_clamp(const engine::GeometryData& g, const engine::Mat4& mvp) {
        auto side = [&](std::uint32_t index) {
            if (index >= g.positions.size()) return 0;
            const auto& p = g.positions[index];
            const float z = p.x * mvp(0, 2) + p.y * mvp(1, 2) + p.z * mvp(2, 2) + mvp(3, 2);
            const float w = p.x * mvp(0, 3) + p.y * mvp(1, 3) + p.z * mvp(2, 3) + mvp(3, 3);
            return z < -w ? -1 : z > w ? 1 : 0;
        };
        for (std::size_t i = 0; i + 2 < g.indices.size(); i += 3) {
            ++clamp_checked;
            const int a = side(g.indices[i]), b = side(g.indices[i + 1]), c = side(g.indices[i + 2]);
            if (a == b && b == c) continue;
            if (++clamp_crossing == clamp_report) {
                std::cout << "renderer: depth clamp check: " << clamp_crossing << " of " << clamp_checked
                          << " orthographic triangles cross the near or far plane\n";
                clamp_report *= 10;
            }
        }
    }
    void copy_window_es(int x, int y, int width, int height) {
        GLint bound = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        const int right = x + width, top = y + height;
        if (!resolve_texture) glGenTextures(1, &resolve_texture);
        if (!resolve_fbo) GenFramebuffers(1, &resolve_fbo);
        glBindTexture(GL_TEXTURE_2D, resolve_texture);
        if (right > resolve_width || top > resolve_height) {
            resolve_width = std::max(right, resolve_width);
            resolve_height = std::max(top, resolve_height);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, resolve_width, resolve_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        }
        // (A blit is scissored; the whole rectangle is wanted.)
        glDisable(GL_SCISSOR_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        BindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve_fbo);
        FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolve_texture, 0);
        BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        BlitFramebuffer(x, y, right, top, x, y, right, top, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        BindFramebuffer(GL_READ_FRAMEBUFFER, resolve_fbo);
        glBindTexture(GL_TEXTURE_2D, GLuint(bound));
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, x, y, width, height);
        BindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    void set_depth_clamp(bool on) {
        if (native_depth_clamp) {
            if (on) glEnable(GL_DEPTH_CLAMP);
            else glDisable(GL_DEPTH_CLAMP);
        } else {
            Uniform1i(u_depth_clamp, on ? 1 : 0);
        }
    }
    void upload_palette(const std::vector<engine::Mat4>& palette, [[maybe_unused]] const VrHeadSkin::Mask* head = nullptr) {
        const auto count = std::min<std::size_t>(palette.size(), kPaletteRows);
        if (count < palette.size()) {
            static bool noted = false;
            if (!noted) std::cerr << "renderer: a model with " << palette.size() << " bones, only " << kPaletteRows << " are drawn\n";
            noted = true;
        }
        ActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, palette_texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        const auto* rows = palette.data();
#ifdef DW4_STEAMVR
        if (head) {
            // Skinning only consumes XYZ. Use the spare homogeneous
            // component of the upload copy to blend the head weight in
            // the same texture fetches. Other passes keep the original.
            for (std::size_t i = 0; i < count; ++i) {
                auto& row = vr_palette[i];
                row = palette[i];
                row(0,3) = row(1,3) = row(2,3) = 0.f;
                row(3,3) = (*head)[i] ? 1.f : 0.f;
            }
            rows = vr_palette.data();
        }
#endif
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, GLsizei(count), GL_RGBA, GL_FLOAT, rows->m.data());
        ActiveTexture(GL_TEXTURE0);
    }
    // GX samples a pixel at 7/12 of its width and height instead of GL's 1/2
    // (unless antialiasing); Dolphin's VertexShaderManager compensates with
    // pixel_center_correction = 7/12 - 1/2, moving every vertex 1/12 of a
    // render pixel left and up. Clip-space offset for the current viewport.
    void pixel_center(int width, int height) {
        constexpr float kCorrection = 7.0f / 12.0f - 0.5f;
        if (width > 0 && height > 0) Uniform2f(u_pixel_center, -kCorrection * 2.0f / float(width), kCorrection * 2.0f / float(height));
    }
};

// A replacement going up in bands (GlRenderer::stream_textures).
struct GlRenderer::Upload {
    TexturePayload payload;
    GpuTexture texture;
    GLenum format{};             // 0: RGBA8
    std::size_t block_bytes{};
    std::size_t first{};         // the payload level that is GL level 0
    std::size_t level{};         // the payload level going up
    std::uint32_t row{};         // its next texel row
    bool whole_levels{};         // no immutable storage: each level whole
    GLenum error{};              // the first GL error while it went up
};

namespace {
const char* kVertex = R"(#version 330 core
layout(location=0) in vec3 a_pos;
layout(location=1) in vec3 a_normal;
layout(location=2) in vec4 a_color;
layout(location=3) in vec2 a_uv;
layout(location=4) in vec2 a_weights;
layout(location=5) in vec2 a_indices;
uniform mat4 u_model, u_view, u_proj;
uniform mat4 u_normal;
uniform int u_skinned;
uniform sampler2D u_palette_tex;
uniform mat4 u_tex_matrix;
uniform int u_texgen;
uniform int u_use_vcol;
uniform vec4 u_color;
uniform int u_lighting;
uniform vec3 u_light_dir[4];
uniform vec3 u_light_col[4];
uniform int u_light_count;
uniform vec3 u_light_ambient;
uniform vec4 u_diffuse;
uniform mat4 u_shadow_matrix;
uniform vec4 u_vr_clip;
uniform vec2 u_pixel_center;
uniform int u_depth_clamp;
out vec4 v_color;
out vec2 v_uv;
out float v_depth;
out vec4 v_shadow;
// The skinning palette's matrix i (Impl::palette_texture; PALETTE_ROWS:
// kPaletteRows, put in by create_objects). An index outside the texture has
// no defined value: kept inside.
mat4 u_palette(int i) {
    i = clamp(i, 0, PALETTE_ROWS - 1);
    return mat4(texelFetch(u_palette_tex, ivec2(0, i), 0), texelFetch(u_palette_tex, ivec2(1, i), 0),
                texelFetch(u_palette_tex, ivec2(2, i), 0), texelFetch(u_palette_tex, ivec2(3, i), 0));
}
void main() {
    vec4 local = vec4(a_pos, 1.0);
    vec3 normal = a_normal;
    float head_weight = 0.0;
    if (u_skinned != 0) {
        // A blended igVertexArray (visual context flag 0x10, 0x800FAD00) is
        // skinned on the CPU in the immediate draw 0x800EDD24. Positions sum
        // w_k * (p * M[i_k]) over the weights up to the first zero weight
        // (0x800F00FC..0x800F01B4; one weight per vertex: p * M[i0] alone,
        // 0x800F01BC, Mesh sets that weight to 1). The normal (flag 0x20,
        // 0x800F03D8..0x800F044C) goes through the 3x3 of the FIRST blend
        // index only (lbzx at 0x800F03FC), unweighted and not normalised on
        // the CPU (the XF's normal matrix and normalisation follow, see the
        // lighting below); so do the NBT vectors (flag 0x200,
        // 0x800F045C..0x800F0588) and the pre-blended buffer path
        // (0x800FA968, normals through 0x800ED4A0).
        // A vertex between two bones keeps the first bone's shading
        // (s_weregaru's shoulders and tail, the wings of s_impdrafm/pm).
        int i0 = int(a_indices.x + 0.5), i1 = int(a_indices.y + 0.5);
        vec4 p = vec4(0.0);
        if (a_weights.x != 0.0) {
            p = u_palette(i0) * local * a_weights.x;
            if (a_weights.y != 0.0) p += u_palette(i1) * local * a_weights.y;
        }
        local = vec4(p.xyz, 1.0);
        head_weight = p.w;
        normal = mat3(u_palette(i0)) * a_normal;
    }
    vec4 world = u_model * local;
    v_shadow = u_shadow_matrix * world;
)"
#ifdef DW4_STEAMVR
R"(
    if (u_vr_clip.w != 0.0) v_shadow = vec4((world.xyz - u_vr_clip.xyz) / abs(u_vr_clip.w), head_weight);
)"
#endif
R"(
    vec4 eye = u_view * world;
    v_depth = -eye.z;
    gl_Position = u_proj * eye;
    // GX pixel centre at 7/12 (see Impl::pixel_center): GL y points up.
    gl_Position.xy += gl_Position.w * u_pixel_center;
    // Depth clamping without GL_DEPTH_CLAMP (OpenGL ES): z into the clip
    // volume instead of clipping (the 2D layers in front of their near plane).
    if (u_depth_clamp != 0) gl_Position.z = clamp(gl_Position.z, -gl_Position.w, gl_Position.w);
    vec4 base = u_use_vcol != 0 ? a_color : u_color;
    if (u_lighting != 0) {
        // GX channel as Alchemy sets it up (800F6DC0): the material colour
        // times the clamped sum of the ambient register and each light's
        // colour times its diffuse term (the registers come in prepared).
        // The normal goes through the normal matrix the modelview flush
        // loads (u_normal, see the draw loop) and is normalised before the
        // lighting, as in Dolphin's vertex shader (_normal = normalize(N *
        // rawnormal): the lighting needs the unit normal, only the emboss
        // texgen sees the matrix's scale). A uniformly scaled model is lit
        // like an unscaled one.
        vec3 n = normalize(mat3(u_normal) * normal);
        vec3 lit = u_light_ambient;
        for (int i = 0; i < u_light_count; ++i)
            lit += u_light_col[i] * max(dot(n, -normalize(u_light_dir[i])), 0.0);
        vec4 material = u_use_vcol != 0 ? a_color : u_diffuse;
        base = vec4(clamp(lit, 0.0, 1.0) * material.rgb, material.a);
    }
    v_color = base;
    if (u_texgen == 2) {
        // igTextureCoordSourceAttr source 2 (800FCEA8 case 2): GX texgen
        // from the normal through the modelview rotation (translation 0),
        // normalised, then the post matrix MTXTrans(0.5, 0.5, 1) *
        // MTXScale(0.5, -0.5, 0) (GX_PTTEXMTX0); the texture matrix stack is
        // not used.
        vec3 nv = normalize(mat3(u_view) * (mat3(u_model) * normal));
        v_uv = vec2(0.5 + 0.5 * nv.x, 0.5 - 0.5 * nv.y);
    } else {
        v_uv = (u_tex_matrix * vec4(a_uv, 0.0, 1.0)).xy;
    }
}
)";
const char* kFragment = R"(#version 330 core
in vec4 v_color;
in vec2 v_uv;
in float v_depth;
in vec4 v_shadow;
uniform sampler2D u_shadow_tex;
uniform int u_shadow_pass;
uniform vec4 u_vr_clip;
uniform int u_fog;
uniform vec4 u_fog_color;
uniform vec2 u_fog_range;
uniform sampler2D u_tex;
uniform int u_use_tex;
// The Graphics options' mip LOD bias for a mipmapped texture (0 for the
// others). In the shader rather than the sampler: GLES 3 samplers have no
// LOD bias, the shader's texture() bias works on both.
uniform float u_lod_bias;
uniform vec4 u_modulate;
uniform int u_alpha_func;
uniform float u_alpha_ref;
uniform int u_id_mode;
uniform vec4 u_id;
out vec4 o_color;

// Soft receivers sample the current grey mask as if it had first been
// filtered with [1 4 6 4 1] / 16 in both directions. Blend neighbouring
// kernels by the fractional texel before pairing the six weights into
// three linear reads per axis. This keeps fine edges smooth as the light
// moves between texels, without another target or a history buffer.
vec3 shadow_axis(float uv, float size, out vec3 weights) {
    float p = uv * size - 0.5;
    float f = fract(p);
    vec3 pair = vec3(5.0 - 4.0 * f, 10.0, 1.0 + 4.0 * f);
    weights = pair / 16.0;
    vec3 offset = vec3(4.0 - 3.0 * f, 4.0 + 2.0 * f, f) / pair;
    return (floor(p) + vec3(-1.5, 0.5, 2.5) + offset) / size;
}
float shadow_row(vec3 x, float y, vec3 weights) {
    return dot(weights, vec3(textureLod(u_shadow_tex, vec2(x.x, y), 0.0).r,
                             textureLod(u_shadow_tex, vec2(x.y, y), 0.0).r,
                             textureLod(u_shadow_tex, vec2(x.z, y), 0.0).r));
}
float soft_shadow(vec2 uv) {
    vec2 size = vec2(textureSize(u_shadow_tex, 0));
    vec3 wx, wy;
    vec3 x = shadow_axis(uv.x, size.x, wx);
    vec3 y = shadow_axis(uv.y, size.y, wy);
    return dot(wy, vec3(shadow_row(x, y.x, wx), shadow_row(x, y.y, wx), shadow_row(x, y.z, wx)));
}

void main() {
)"
#ifdef DW4_STEAMVR
R"(
    // Both eyes share the same world-space clearance around the local
    // head. Discard only the avatar surface, including its weighted skin.
    // Leave the shadow, mirror, spectator and other avatars intact.
    if (u_vr_clip.w < 0.0) {
        // The local rig removes its head even when the snout extends
        // well beyond the eyes. Keep only a small lens clearance so
        // reaching in front of the face does not cut holes in the arms.
        if (v_shadow.w >= .25 || dot(v_shadow.xyz, v_shadow.xyz) < .16) discard;
    } else if (u_vr_clip.w > 0.0) {
        vec3 h = v_shadow.xyz;
        // The mouths of the short forms extend below the nominal eye
        // sphere while looking down. Taper around the neck so the arms
        // and the grips outside it keep their natural reach.
        float width = mix(.58, 1.8, smoothstep(-1.05,-.75,h.y));
        if (h.y > -1.35 && dot(h.xz,h.xz) < width*width) discard;
    }
)"
#endif
R"(
    // Receiver pass (801FE190): the light's map is the multiplier (white
    // where lit, _shadowFactor inside a shadow), MODULATE with white.
    // v_shadow is already the map coordinate; outside the light box the
    // clamped lookup lands on the map's white border (GX has no range test).
    if (u_shadow_pass == 2) {
        o_color = vec4(vec3(texture(u_shadow_tex, v_shadow.xy / v_shadow.w).r), 1.0);
        return;
    }
    if (u_shadow_pass == 3) {
        o_color = vec4(vec3(soft_shadow(v_shadow.xy / v_shadow.w)), 1.0);
        return;
    }
    vec4 c = v_color;
    if (u_use_tex != 0) c *= texture(u_tex, v_uv, u_lod_bias);
    c *= u_modulate;
    // GX alpha compare (800F8FB0): the 8-bit TEV alpha against the 8-bit
    // reference (int)(255.0 * ref); IG functions map 1:1 (table 0x80490530).
    float a = floor(c.a * 255.0 + 0.5);
    float r = floor(u_alpha_ref * 255.0);
    bool pass = true;
    if (u_alpha_func == 0) pass = false;
    else if (u_alpha_func == 1) pass = a < r;
    else if (u_alpha_func == 2) pass = a == r;
    else if (u_alpha_func == 3) pass = a <= r;
    else if (u_alpha_func == 4) pass = a > r;
    else if (u_alpha_func == 5) pass = a != r;
    else if (u_alpha_func == 6) pass = a >= r;
    if (!pass) discard;
    // Dev item-id pass (set_id_pass): the draw item's number.
    if (u_id_mode != 0) { o_color = u_id; return; }
    // Shadow map pass: casters in the _shadowColor grey (u_modulate) on the
    // white map. An imported cutout used its texture only for alpha above.
    if (u_shadow_pass != 0) { o_color = vec4(u_modulate.rgb, 1.0); return; }
    if (u_fog != 0) {
        float f = clamp((u_fog_range.y - v_depth) / max(u_fog_range.y - u_fog_range.x, 0.001), 0.0, 1.0);
        c.rgb = mix(u_fog_color.rgb, c.rgb, f);
    }
    o_color = c;
}
)";

// The movie picture: a screen-filling strip from the vertex index.
const char* kMovieVertex = R"(#version 330 core
out vec2 v_uv;
void main() {
    vec2 p = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    v_uv = vec2(p.x, 1.0 - p.y);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// The kept picture: the window as copied, rows bottom first.
const char* kKeptVertex = R"(#version 330 core
out vec2 v_uv;
void main() {
    vec2 p = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    v_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char* kMovieFragment = R"(#version 330 core
in vec2 v_uv;
uniform sampler2D u_tex;
out vec4 o_color;
void main() { o_color = vec4(texture(u_tex, v_uv).rgb, 1.0); }
)";

// The shaders are written for OpenGL 3.3 core; on OpenGL ES 3 their
// "#version 330 core" line becomes ES 3.00 with high precision (the alpha
// test compares 8-bit values: mediump is too coarse on some GPUs).
constexpr std::string_view kCoreHeader = "#version 330 core\n";
constexpr const char* kEsHeader = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n";

// The name tags' depth probes on OpenGL ES (GlRenderer::read_depths): one
// point per probe, in a row of an R32UI target, each fetching the window's
// depth (blitted into a depth texture) at its pixel and writing the float's
// bits, which one glReadPixels takes back exactly.
const char* kDepthProbeVertex = R"(#version 330 core
layout(location = 0) in vec3 a_probe; // the window pixel (x, y) and the probe's slot in the row
uniform float u_slots;
flat out ivec2 v_pixel;
void main() {
    v_pixel = ivec2(a_probe.xy);
    gl_Position = vec4((a_probe.z + 0.5) / u_slots * 2.0 - 1.0, 0.0, 0.0, 1.0);
    gl_PointSize = 1.0;
}
)";

// The probe row's clear: a NaN's bits, never a depth's (read_depths).
constexpr GLuint kProbeUnwritten = 0xFFFFFFFFu;

const char* kDepthProbeFragment = R"(#version 330 core
flat in ivec2 v_pixel;
uniform sampler2D u_depth;
out uvec4 o_bits;
void main() { o_bits = uvec4(floatBitsToUint(texelFetch(u_depth, v_pixel, 0).r), 0u, 0u, 1u); }
)";

// The Sharpening option: contrast adaptive sharpening of the game picture
// (written after the published description of AMD FidelityFX CAS, MIT: a
// cross-shaped negative lobe whose weight follows how far the 3x3
// neighbourhood is from clipping, so edges sharpen without halos and flat
// areas stay as they are). The picture comes copied into u_tex.
const char* kSharpenFragment = R"(#version 330 core
uniform sampler2D u_tex;
uniform float u_sharpness;
uniform ivec2 u_origin;
uniform ivec2 u_size;
out vec4 o_color;
vec3 at(ivec2 p) { return texelFetch(u_tex, clamp(p, ivec2(0), u_size - 1), 0).rgb; }
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy) - u_origin;
    vec3 a = at(p + ivec2(-1, 1)), b = at(p + ivec2(0, 1)), c = at(p + ivec2(1, 1));
    vec3 d = at(p + ivec2(-1, 0)), e = at(p), f = at(p + ivec2(1, 0));
    vec3 g = at(p + ivec2(-1, -1)), h = at(p + ivec2(0, -1)), i = at(p + ivec2(1, -1));
    // Soft minimum and maximum: the cross plus the whole 3x3 (each 0..2).
    vec3 mn = min(min(min(d, e), min(f, b)), h);
    mn += min(mn, min(min(a, c), min(g, i)));
    vec3 mx = max(max(max(d, e), max(f, b)), h);
    mx += max(mx, max(max(a, c), max(g, i)));
    vec3 amp = sqrt(clamp(min(mn, 2.0 - mx) / max(mx, vec3(1e-5)), 0.0, 1.0));
    // The lobe: -1/8 (soft) .. -1/5 (strong).
    vec3 w = amp * (-1.0 / mix(8.0, 5.0, u_sharpness));
    o_color = vec4(clamp(((b + d + f + h) * w + e) / (1.0 + 4.0 * w), 0.0, 1.0), 1.0);
}
)";

unsigned compile(GlRenderer::Impl& gl, unsigned type, const char* source) {
    const unsigned shader = gl.CreateShader(type);
    std::string es_source;
    if (gl.gles && std::string_view(source).substr(0, kCoreHeader.size()) == kCoreHeader) {
        es_source = kEsHeader + std::string(source + kCoreHeader.size());
        source = es_source.c_str();
    }
    gl.ShaderSource(shader, 1, &source, nullptr);
    gl.CompileShader(shader);
    int ok = 0;
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]{}; // (a lost context writes nothing)
        gl.GetShaderInfoLog(shader, sizeof log, nullptr, log);
        throw std::runtime_error(std::string("shader: ") + log);
    }
    return shader;
}

// A linked program; throws when the driver refuses it, as one whose context
// is lost does. So only create_objects makes programs this way: there a lost
// context is caught (gl_reset.hpp), in the middle of a picture it is not.
unsigned make_program(GlRenderer::Impl& gl, const char* vertex, const char* fragment, const char* name) {
    const unsigned vs = compile(gl, GL_VERTEX_SHADER, vertex);
    const unsigned fs = compile(gl, GL_FRAGMENT_SHADER, fragment);
    const unsigned program = gl.CreateProgram();
    gl.AttachShader(program, vs);
    gl.AttachShader(program, fs);
    gl.LinkProgram(program);
    gl.DeleteShader(vs);
    gl.DeleteShader(fs);
    int ok = 0;
    gl.GetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        gl.GetProgramInfoLog(program, sizeof log, nullptr, log);
        throw std::runtime_error(std::string(name) + " shader link failed: " + log);
    }
    return program;
}

GLenum blend_factor(int value, bool destination = false, bool gles = false) {
    // (OpenGL ES 3 takes SRC_ALPHA_SATURATE as a source factor only; GX has
    // no such factor, the IG enum's 10 is not known to occur.)
    if (value == 10 && destination && gles) {
        static bool noted = false;
        if (!noted) std::cerr << "renderer: SRC_ALPHA_SATURATE as a destination blend factor (OpenGL ES: ONE)\n";
        noted = true;
        return GL_ONE;
    }
    switch (value) {
    case 0: return GL_ZERO;
    case 1: return GL_ONE;
    case 2: return GL_SRC_COLOR;
    case 3: return GL_ONE_MINUS_SRC_COLOR;
    case 4: return GL_SRC_ALPHA;
    case 5: return GL_ONE_MINUS_SRC_ALPHA;
    case 6: return GL_DST_COLOR;
    case 7: return GL_ONE_MINUS_DST_COLOR;
    case 8: return GL_DST_ALPHA;
    case 9: return GL_ONE_MINUS_DST_ALPHA;
    case 10: return GL_SRC_ALPHA_SATURATE;
    default: return GL_ONE;
    }
}

// The full-screen strips' vertex array (their shaders use gl_VertexID):
// attribute 0 on a four-vertex buffer, unused by the shaders.
void strip_vao(GlRenderer::Impl& gl, unsigned& vao) {
    gl.GenVertexArrays(1, &vao);
    gl.BindVertexArray(vao);
    if (!gl.strip_vbo) {
        const float corners[8] = {0, 0, 1, 0, 0, 1, 1, 1};
        gl.GenBuffers(1, &gl.strip_vbo);
        gl.BindBuffer(GL_ARRAY_BUFFER, gl.strip_vbo);
        gl.BufferData(GL_ARRAY_BUFFER, sizeof corners, corners, GL_STATIC_DRAW);
    } else {
        gl.BindBuffer(GL_ARRAY_BUFFER, gl.strip_vbo);
    }
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    gl.BindVertexArray(0);
    gl.BindBuffer(GL_ARRAY_BUFFER, 0);
}

GLenum depth_func(int value) {
    static const GLenum table[] = {GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS};
    return value >= 0 && value < 8 ? table[value] : GL_LEQUAL;
}

// The first GL error raised since the last call (GL_NO_ERROR for none); the
// error flags are cleared (a few at most: one per kind).
GLenum take_gl_error() {
    GLenum first = GL_NO_ERROR;
    for (int i = 0; i < 8; ++i) {
        const GLenum error = glGetError();
        if (error == GL_NO_ERROR) break;
        if (first == GL_NO_ERROR) first = error;
    }
    return first;
}

// The window's depth (and stencil) format as a texture's (Impl::depth_*): a
// depth blit wants the formats of both sides equal. False without a depth
// buffer or in a format OpenGL ES has no texture for.
bool window_depth_format(GlRenderer::Impl& gl, std::string& name) {
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    auto query = [&](GLenum attachment, GLenum what) {
        GLint type = GL_NONE, value = 0;
        gl.GetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
        if (type != GL_NONE) gl.GetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, attachment, what, &value);
        return value;
    };
    const GLint depth = query(GL_DEPTH, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE);
    const GLint stencil = query(GL_STENCIL, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE);
    const GLint kind = depth ? query(GL_DEPTH, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE) : 0;
    take_gl_error();
    struct Format {
        GLint depth, stencil;
        bool floating;
        GLenum internal, format, type;
        const char* name;
    };
    static const Format formats[] = {
        {16, 0, false, GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, "DEPTH_COMPONENT16"},
        {24, 0, false, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, "DEPTH_COMPONENT24"},
        {24, 8, false, GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, "DEPTH24_STENCIL8"},
        {32, 0, true, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, "DEPTH_COMPONENT32F"},
        {32, 8, true, GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, "DEPTH32F_STENCIL8"},
    };
    name = "depth " + std::to_string(depth) + (kind == GL_FLOAT ? " float" : "") + ", stencil " + std::to_string(stencil);
    for (const auto& f : formats)
        if (f.depth == depth && f.stencil == stencil && f.floating == (kind == GL_FLOAT)) {
            gl.depth_internal = f.internal;
            gl.depth_format = f.format;
            gl.depth_type = f.type;
            name = f.name;
            return true;
        }
    return false;
}

// GlRenderer::read_depths' objects on OpenGL ES (Impl::depth_*, probe_*) for
// a window of this size and `slots` probes; false with the reason when they
// cannot be made. Texture work on unit 3 (the renderer's units are 0..2).
bool prepare_depth_probe(GlRenderer::Impl& gl, int width, int height, int slots, std::string& failure) {
    if (!gl.depth_read_ready) {
        std::string format;
        if (!window_depth_format(gl, format)) {
            failure = "the window's depth buffer (" + format + ") has no texture format";
            return false;
        }
        unsigned vs = 0, fs = 0;
        try {
            vs = compile(gl, GL_VERTEX_SHADER, kDepthProbeVertex);
            fs = compile(gl, GL_FRAGMENT_SHADER, kDepthProbeFragment);
        } catch (const std::exception& e) {
            if (vs) gl.DeleteShader(vs);
            failure = std::string("the probe shader does not compile: ") + e.what();
            return false;
        }
        gl.probe_program = gl.CreateProgram();
        gl.AttachShader(gl.probe_program, vs);
        gl.AttachShader(gl.probe_program, fs);
        gl.LinkProgram(gl.probe_program);
        gl.DeleteShader(vs);
        gl.DeleteShader(fs);
        int ok = 0;
        gl.GetProgramiv(gl.probe_program, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[1024]{};
            gl.GetProgramInfoLog(gl.probe_program, sizeof log, nullptr, log);
            failure = std::string("the probe shader does not link: ") + log;
            return false;
        }
        gl.u_probe_slots = gl.GetUniformLocation(gl.probe_program, "u_slots");
        gl.u_probe_depth = gl.GetUniformLocation(gl.probe_program, "u_depth");
        gl.GenFramebuffers(1, &gl.depth_fbo);
        gl.GenFramebuffers(1, &gl.probe_fbo);
        glGenTextures(1, &gl.depth_texture);
        glGenTextures(1, &gl.probe_texture);
        gl.GenVertexArrays(1, &gl.probe_vao);
        gl.GenBuffers(1, &gl.probe_vbo);
        gl.BindVertexArray(gl.probe_vao);
        gl.BindBuffer(GL_ARRAY_BUFFER, gl.probe_vbo);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
        gl.BindVertexArray(0);
        gl.depth_read_ready = true;
        std::cout << "renderer: the name tags' depth read-back through a " << format << " texture (OpenGL ES)\n";
    }
    gl.ActiveTexture(GL_TEXTURE3);
    gl.BindSampler(3, 0);
    if (width != gl.depth_width || height != gl.depth_height) {
        glBindTexture(GL_TEXTURE_2D, gl.depth_texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GLint(gl.depth_internal), width, height, 0, gl.depth_format, gl.depth_type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
        gl.BindFramebuffer(GL_FRAMEBUFFER, gl.depth_fbo);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, gl.depth_format == GL_DEPTH_STENCIL ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT,
                                GL_TEXTURE_2D, gl.depth_texture, 0);
        if (const GLenum status = gl.CheckFramebufferStatus(GL_FRAMEBUFFER); status != GL_FRAMEBUFFER_COMPLETE) {
            char text[64];
            std::snprintf(text, sizeof text, "the depth texture's framebuffer is incomplete (0x%x)", status);
            failure = text;
            return false;
        }
        gl.depth_width = width;
        gl.depth_height = height;
    }
    if (slots > gl.probe_slots) {
        int row = 32;
        while (row < slots) row *= 2;
        glBindTexture(GL_TEXTURE_2D, gl.probe_texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32UI, row, 1, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        gl.BindFramebuffer(GL_FRAMEBUFFER, gl.probe_fbo);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gl.probe_texture, 0);
        if (const GLenum status = gl.CheckFramebufferStatus(GL_FRAMEBUFFER); status != GL_FRAMEBUFFER_COMPLETE) {
            char text[64];
            std::snprintf(text, sizeof text, "the probe row's framebuffer is incomplete (0x%x)", status);
            failure = text;
            return false;
        }
        gl.probe_slots = row;
    }
    return true;
}
} // namespace

GlRenderer::GlRenderer() : gl_(std::make_unique<Impl>()) { create_objects(); }

void GlRenderer::check_gl_errors(const char* where) { note_gl_error(take_gl_error(), where); }

void GlRenderer::note_gl_error(unsigned error, const char* where) {
    auto& gl = *gl_;
    ++gl.gl_checks;
    if (error == GL_NO_ERROR || error == GL_CONTEXT_LOST) return;
    if (error == GL_OUT_OF_MEMORY) relief_.ask();
    if (++gl.gl_errors <= 20)
        std::cerr << "renderer: GL error 0x" << std::hex << error << std::dec << " " << where << " (frame " << frame_ << ")"
                  << (gl.gl_errors == 20 ? "; further errors are only counted" : "") << '\n';
}

void GlRenderer::make_up_out_of_memory() { note_gl_error(GL_OUT_OF_MEMORY, "made up (DW4_TEST_GL_RESET)"); }

bool GlRenderer::checking_gl() const { return gl_->check_gl; }

void GlRenderer::forget_context() {
    // (Every GL object went with the lost context.)
    upload_.reset();
    meshes_.clear();
    streamed_.clear();
    stream_.forget();
    stream_vao_ = stream_vbo_ = stream_ibo_ = 0;
    splits_.clear();
    textures_.clear();
    originals_.clear();
    replacements_.clear();
    failed_uploads_.clear();
    samplers_.clear();
    owned_bytes_ = 0;
    title_variants_.clear();
    form_textures_.clear();
    program_ = white_texture_ = 0;
    stat_art_texture_ = 0;
    sharpen_program_ = sharpen_texture_ = 0;
    sharpen_width_ = sharpen_height_ = 0;
    movie_program_ = movie_vao_ = 0;
    movie_textures_ = {};
    movie_pictures_ = {};
    movie_slot_ = 0;
    movie_width_ = movie_height_ = 0;
    kept_program_ = kept_texture_ = 0;
    kept_width_ = kept_height_ = 0;
    shadow_fbo_ = shadow_texture_ = 0;
    shadow_width_ = shadow_height_ = 0;
    shadow_ready_ = false;
    shadow_limit_ = 0;
    kept_failed_ = kept_again_ = sharpen_failed_ = false;
    relief_ = ReliefClock{};
    caps_ = Caps{};
    figure_limit_ = 0;
    reading_figure_ = false;
    normal_matrix_ = {}; // (create_objects sets it so)
    gl_->figure_fbo = gl_->figure_colour = gl_->figure_depth = gl_->figure_out_fbo = gl_->figure_buffer = 0;
    gl_->figure_width = gl_->figure_height = 0;
    gl_->palette_texture = gl_->kept_fbo = gl_->strip_vbo = gl_->resolve_fbo = gl_->resolve_texture = 0;
    gl_->depth_fbo = gl_->depth_texture = gl_->probe_fbo = gl_->probe_texture = gl_->probe_program = gl_->probe_vao = gl_->probe_vbo = 0;
}

void GlRenderer::reset_context() {
    // (The loading thread holds no GL objects; it starts again, configured
    // as before, and the pack's textures come again as they are drawn.)
    forget_context();
    // (The checks' counts go on in the new context's Impl: one total at the end.)
    auto fresh = std::make_unique<Impl>();
    fresh->gl_errors = gl_->gl_errors;
    fresh->gl_checks = gl_->gl_checks;
    fresh->clamp_checked = gl_->clamp_checked;
    fresh->clamp_crossing = gl_->clamp_crossing;
    fresh->clamp_report = gl_->clamp_report;
    gl_->check_gl = gl_->check_depth_clamp = false;
    gl_->gl_errors = 0;
    gl_ = std::move(fresh);
    create_objects();
    configure_streamer();
}

void GlRenderer::create_objects() {
    auto& gl = *gl_;
    if (std::exchange(fail_reset_, false)) throw std::runtime_error("shader: refused (DW4_TEST_GL_RESET)");
    std::string vertex = kVertex;
    constexpr std::string_view kRows = "PALETTE_ROWS - 1";
    vertex.replace(vertex.find(kRows), kRows.size(), std::to_string(kPaletteRows - 1));
    program_ = make_program(gl, vertex.c_str(), kFragment, "game");
    movie_program_ = make_program(gl, kMovieVertex, kMovieFragment, "movie");
    kept_program_ = make_program(gl, kKeptVertex, kMovieFragment, "kept picture");
    sharpen_program_ = make_program(gl, kKeptVertex, kSharpenFragment, "sharpening");
    strip_vao(gl, movie_vao_);
#define U(name) gl.u_##name = gl.GetUniformLocation(program_, "u_" #name);
    U(model) U(view) U(proj) U(color) U(modulate) U(use_vcol) U(use_tex) U(alpha_func) U(alpha_ref)
    U(lighting) U(light_dir) U(light_col) U(light_count) U(diffuse) U(tex) U(light_ambient)
    U(fog) U(fog_color) U(fog_range) U(skinned) U(palette) U(tex_matrix)
    U(shadow_matrix) U(shadow_tex) U(shadow_pass) U(vr_clip) U(texgen) U(pixel_center) U(normal) U(id_mode) U(id) U(lod_bias) U(depth_clamp) U(palette_tex)
#undef U
    const auto driver_text = [](GLenum name) {
        const auto* text = reinterpret_cast<const char*>(glGetString(name));
        return std::string(text ? text : "");
    };
    gl_strings_ = {driver_text(GL_VENDOR), driver_text(GL_RENDERER), driver_text(GL_VERSION)};
    if (gl.gles) {
        int extensions = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &extensions);
        gl.native_depth_clamp = false;
        for (int i = 0; i < extensions; ++i)
            if (const auto* name = reinterpret_cast<const char*>(gl.GetStringi(GL_EXTENSIONS, GLuint(i)));
                name && std::string_view(name) == "GL_EXT_depth_clamp")
                gl.native_depth_clamp = true;
        std::cout << "renderer: " << clean_gl_string(gl_strings_.version) << " on " << clean_gl_string(gl_strings_.renderer) << ", depth clamp "
                  << (gl.native_depth_clamp ? "GL_EXT_depth_clamp" : "in the vertex shader") << '\n';
    }
    gl.ActiveTexture(GL_TEXTURE2);
    glGenTextures(1, &gl.palette_texture);
    glBindTexture(GL_TEXTURE_2D, gl.palette_texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 4, kPaletteRows, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.UseProgram(program_);
    const engine::Mat4 identity{};
    gl.UniformMatrix4fv(gl.u_normal, 1, GL_FALSE, identity.m.data());
    gl.Uniform1f(gl.u_lod_bias, 0.0f);
    gl.Uniform1i(gl.u_depth_clamp, 0);
    gl.Uniform1i(gl.u_palette_tex, 2);
    gl.UseProgram(0);
    gl.Uniform2f = reinterpret_cast<PFNGLUNIFORM2FPROC>(SDL_GL_GetProcAddress("glUniform2f"));
    glGenTextures(1, &white_texture_);
    glBindTexture(GL_TEXTURE_2D, white_texture_);
    const std::uint32_t white = 0xffffffffu;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
    // What packs and the filtering options can use (GL 3.3 core has BPTC,
    // S3TC and anisotropic filtering only as extensions; BPTC is core from 4.2).
    int major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    caps_.bc7 = SDL_GL_ExtensionSupported("GL_ARB_texture_compression_bptc") || major > 4 || (major == 4 && minor >= 2);
    if (SDL_GL_ExtensionSupported("GL_ARB_texture_storage") || major > 4 || (major == 4 && minor >= 2))
        gl.TexStorage2D = reinterpret_cast<PFNGLTEXSTORAGE2DPROC>(SDL_GL_GetProcAddress("glTexStorage2D"));
    // (OpenGL ES 3.0 has immutable storage in its core, BPTC only as
    // GL_EXT_texture_compression_bptc; its version numbers are ES ones.)
    if (gl.gles) {
        caps_.bc7 = SDL_GL_ExtensionSupported("GL_EXT_texture_compression_bptc");
        if (major >= 3) gl.TexStorage2D = reinterpret_cast<PFNGLTEXSTORAGE2DPROC>(SDL_GL_GetProcAddress("glTexStorage2D"));
    }
    caps_.bc1 = caps_.bc3 = SDL_GL_ExtensionSupported("GL_EXT_texture_compression_s3tc");
    caps_.anisotropic =
        SDL_GL_ExtensionSupported("GL_ARB_texture_filter_anisotropic") || SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic");
    if (caps_.anisotropic) glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &caps_.max_anisotropy);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &caps_.max_texture_size);
    caps_.memory_info = SDL_GL_ExtensionSupported("GL_NVX_gpu_memory_info");
    caps_.reset_notification = gl_tells_resets(); // (and clears the error flags)
    // Test switches: DW4_TEXTURE_CPU_DECODE=1 decodes the block formats on
    // the loading thread as for a GPU without them; DW4_TEXTURE_UPLOAD_MS
    // sets the pass's upload time (default 1.5 ms).
    if (const char* cpu = std::getenv("DW4_TEXTURE_CPU_DECODE")) cpu_decode_ = std::atoi(cpu) != 0;
    if (const char* ms = std::getenv("DW4_TEXTURE_UPLOAD_MS")) upload_budget_ms_ = std::clamp(std::atof(ms), 0.1, 100.0);
    if (const char* trace = std::getenv("DW4_TRACE_TEXTURES")) trace_ = std::atoi(trace);
    // DW4_TEXTURE_TEST_REFUSE=<16 hex digits>: that pack texture's upload
    // raises a GL error, as a driver refusing it would (test of the fallback
    // to the game's own texture).
    if (const char* refuse = std::getenv("DW4_TEXTURE_TEST_REFUSE")) refuse_hash_ = std::strtoull(refuse, nullptr, 16);
    streamer_ = std::make_unique<TextureStreamer>();
}

GlRenderer::~GlRenderer() {
    // (The loading thread first: it holds no GL objects.)
    streamer_.reset();
    clear_cache();
    drop_originals();
    drop_replacements();
    drop_samplers();
    if (sharpen_texture_) glDeleteTextures(1, &sharpen_texture_);
    if (sharpen_program_) gl_->DeleteProgram(sharpen_program_);
    if (shadow_fbo_) gl_->DeleteFramebuffers(1, &shadow_fbo_);
    if (shadow_texture_) glDeleteTextures(1, &shadow_texture_);
    if (stream_vbo_) gl_->DeleteBuffers(1, &stream_vbo_);
    if (stream_ibo_) gl_->DeleteBuffers(1, &stream_ibo_);
    if (stream_vao_) gl_->DeleteVertexArrays(1, &stream_vao_);
    if (white_texture_) glDeleteTextures(1, &white_texture_);
    if (stat_art_texture_) glDeleteTextures(1, &stat_art_texture_);
    for (auto& texture : movie_textures_)
        if (texture) glDeleteTextures(1, &texture);
    if (kept_texture_) glDeleteTextures(1, &kept_texture_);
    if (kept_program_) gl_->DeleteProgram(kept_program_);
    if (movie_vao_) gl_->DeleteVertexArrays(1, &movie_vao_);
    if (gl_->strip_vbo) gl_->DeleteBuffers(1, &gl_->strip_vbo);
    if (gl_->kept_fbo) gl_->DeleteFramebuffers(1, &gl_->kept_fbo);
    if (gl_->resolve_fbo) gl_->DeleteFramebuffers(1, &gl_->resolve_fbo);
    if (gl_->resolve_texture) glDeleteTextures(1, &gl_->resolve_texture);
    if (gl_->depth_fbo) gl_->DeleteFramebuffers(1, &gl_->depth_fbo);
    if (gl_->probe_fbo) gl_->DeleteFramebuffers(1, &gl_->probe_fbo);
    if (gl_->depth_texture) glDeleteTextures(1, &gl_->depth_texture);
    if (gl_->probe_texture) glDeleteTextures(1, &gl_->probe_texture);
    if (gl_->probe_program) gl_->DeleteProgram(gl_->probe_program);
    if (gl_->probe_vao) gl_->DeleteVertexArrays(1, &gl_->probe_vao);
    if (gl_->probe_vbo) gl_->DeleteBuffers(1, &gl_->probe_vbo);
    if (gl_->palette_texture) glDeleteTextures(1, &gl_->palette_texture);
    rest_figures();
    if (movie_program_) gl_->DeleteProgram(movie_program_);
    if (program_) gl_->DeleteProgram(program_);
}

void GlRenderer::draw_movie(const std::uint8_t* rgba, int width, int height, std::uint64_t picture, const Viewport& screen,
                            int window_width, int window_height) {
    auto& gl = *gl_;
    if (width != movie_width_ || height != movie_height_) {
        // (Another size: the ring's textures are made again.)
        for (auto& texture : movie_textures_)
            if (texture) glDeleteTextures(1, &texture);
        movie_textures_ = {};
        movie_pictures_ = {};
        movie_width_ = width;
        movie_height_ = height;
    }
    // A picture is uploaded once, into the ring's next texture (its last draw
    // was two pictures ago, so the upload never waits for the GPU to finish
    // with it); a picture shown again draws the texture that holds it.
    // (Picture 0: no number, uploaded every time.)
    std::size_t slot = movie_textures_.size();
    if (picture)
        for (std::size_t i = 0; i < movie_textures_.size(); ++i)
            if (movie_textures_[i] && movie_pictures_[i] == picture) slot = i;
    gl.ActiveTexture(GL_TEXTURE0);
    if (slot == movie_textures_.size()) {
        slot = (movie_slot_ + 1) % movie_textures_.size();
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        if (!movie_textures_[slot]) {
            glGenTextures(1, &movie_textures_[slot]);
            glBindTexture(GL_TEXTURE_2D, movie_textures_[slot]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        } else {
            glBindTexture(GL_TEXTURE_2D, movie_textures_[slot]);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        }
        movie_pictures_[slot] = picture;
        movie_slot_ = slot;
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glViewport(screen.x, screen.y, screen.width, screen.height);
    gl.UseProgram(movie_program_);
    glBindTexture(GL_TEXTURE_2D, movie_textures_[slot]);
    gl.Uniform1i(gl.GetUniformLocation(movie_program_, "u_tex"), 0);
    gl.BindVertexArray(movie_vao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl.BindVertexArray(0);
    gl.UseProgram(0);
    glViewport(0, 0, window_width, window_height);
}

void GlRenderer::keep_picture(int window_width, int window_height) {
    if (window_width <= 0 || window_height <= 0) return;
    if (!kept_texture_) glGenTextures(1, &kept_texture_);
    glBindTexture(GL_TEXTURE_2D, kept_texture_);
    if (window_width != kept_width_ || window_height != kept_height_ || kept_again_) {
        check_gl_errors("before the kept picture's texture");
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, window_width, window_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        kept_width_ = window_width;
        kept_height_ = window_height;
        kept_again_ = false;
        const GLenum error = take_gl_error();
        note_gl_error(error, "making the kept picture's texture");
        kept_failed_ = error != GL_NO_ERROR;
    }
    if (kept_failed_) return; // (until another size, or relieve_memory)
    if (!gl_->gles) {
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, window_width, window_height);
        return;
    }
    // OpenGL ES copies no multisampled framebuffer into a texture: the
    // window's picture is blitted (resolved) into the texture's framebuffer.
    auto& gl = *gl_;
    if (!gl.kept_fbo) gl.GenFramebuffers(1, &gl.kept_fbo);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, gl.kept_fbo);
    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, kept_texture_, 0);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    gl.BlitFramebuffer(0, 0, window_width, window_height, 0, 0, window_width, window_height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
}

std::optional<float> GlRenderer::read_depth(int x, int y, int window_width, int window_height) {
    return read_depths({{x, y}}, window_width, window_height).front();
}

std::vector<std::optional<float>> GlRenderer::read_depths(const std::vector<std::array<int, 2>>& pixels, int window_width,
                                                          int window_height) {
    std::vector<std::optional<float>> depths(pixels.size());
    auto inside = [&](const std::array<int, 2>& p) { return p[0] >= 0 && p[1] >= 0 && p[0] < window_width && p[1] < window_height; };
    auto& gl = *gl_;
    if (!gl.gles) {
        // (The picture's own errors are noted, not taken for the read's.)
        if (!pixels.empty()) check_gl_errors("before the name tags' depth read-back");
        for (std::size_t i = 0; i < pixels.size(); ++i) {
            if (!inside(pixels[i])) continue;
            float depth = 1.0f;
            glReadPixels(pixels[i][0], pixels[i][1], 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
            if (const GLenum error = take_gl_error()) note_gl_error(error, "in the name tags' depth read-back");
            else depths[i] = depth;
        }
        return depths;
    }
    // OpenGL ES (Impl::depth_*): the window's depth inside the probes'
    // bounding rectangle blitted into the depth texture, one pass of points
    // fetching it into the probe row, one read of that row.
    if (gl.depth_read_off) return depths;
    std::vector<std::size_t> slots;
    int x0 = window_width, y0 = window_height, x1 = -1, y1 = -1;
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        if (!inside(pixels[i])) continue;
        slots.push_back(i);
        x0 = std::min(x0, pixels[i][0]);
        y0 = std::min(y0, pixels[i][1]);
        x1 = std::max(x1, pixels[i][0]);
        y1 = std::max(y1, pixels[i][1]);
    }
    if (slots.empty()) return depths;
    check_gl_errors("before the name tags' depth read-back");
    // (The state the frame's later passes and ImGui's backend find.)
    GLint viewport[4]{}, program = 0, active = GL_TEXTURE0, vao = 0, array_buffer = 0, unit3 = 0;
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array_buffer);
    GLboolean color_mask[4]{GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    glGetBooleanv(GL_COLOR_WRITEMASK, color_mask);
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST), depth_test = glIsEnabled(GL_DEPTH_TEST), blend = glIsEnabled(GL_BLEND),
                    cull = glIsEnabled(GL_CULL_FACE);
    gl.ActiveTexture(GL_TEXTURE3);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &unit3);
    std::string failure;
    std::vector<GLuint> bits;
    const int count = int(slots.size());
    if (prepare_depth_probe(gl, window_width, window_height, count, failure)) {
        // (A blit is scissored; a multisampled window wants the same
        // rectangle on both sides.)
        glDisable(GL_SCISSOR_TEST);
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, gl.depth_fbo);
        gl.BlitFramebuffer(x0, y0, x1 + 1, y1 + 1, x0, y0, x1 + 1, y1 + 1, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        std::vector<float> points;
        points.reserve(slots.size() * 3);
        for (std::size_t k = 0; k < slots.size(); ++k) {
            points.push_back(float(pixels[slots[k]][0]));
            points.push_back(float(pixels[slots[k]][1]));
            points.push_back(float(k));
        }
        gl.BindFramebuffer(GL_FRAMEBUFFER, gl.probe_fbo);
        glViewport(0, 0, count, 1);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        // (A slot the pass does not write keeps a NaN's bits, which no
        // depth is: the R32UI target has no alpha to mark the written ones,
        // GL_RGBA_INTEGER reads A = 1 for every pixel.)
        const GLuint unwritten[4]{kProbeUnwritten, 0, 0, 0};
        gl.ClearBufferuiv(GL_COLOR, 0, unwritten);
        gl.UseProgram(gl.probe_program);
        gl.Uniform1f(gl.u_probe_slots, float(count));
        gl.Uniform1i(gl.u_probe_depth, 3);
        glBindTexture(GL_TEXTURE_2D, gl.depth_texture);
        gl.BindVertexArray(gl.probe_vao);
        gl.BindBuffer(GL_ARRAY_BUFFER, gl.probe_vbo);
        gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(points.size() * sizeof(float)), points.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_POINTS, 0, count);
        bits.assign(std::size_t(count) * 4, 0);
        glReadPixels(0, 0, count, 1, GL_RGBA_INTEGER, GL_UNSIGNED_INT, bits.data());
        if (const GLenum error = take_gl_error(); error != GL_NO_ERROR) {
            note_gl_error(error, "in the name tags' depth read-back");
            char text[64];
            std::snprintf(text, sizeof text, "GL error 0x%x", error);
            failure = text;
        }
    }
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, GLuint(unit3));
    gl.ActiveTexture(GLenum(active));
    gl.BindVertexArray(GLuint(vao));
    gl.BindBuffer(GL_ARRAY_BUFFER, GLuint(array_buffer));
    gl.UseProgram(GLuint(program));
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glColorMask(color_mask[0], color_mask[1], color_mask[2], color_mask[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    if (depth_test) glEnable(GL_DEPTH_TEST);
    if (blend) glEnable(GL_BLEND);
    if (cull) glEnable(GL_CULL_FACE);
    take_gl_error();
    if (!failure.empty()) {
        gl.depth_read_off = true;
        std::cerr << "renderer: no depth read-back on this OpenGL ES context (" << failure
                  << "): the name tags never hide behind the scene\n";
        return depths;
    }
    for (std::size_t k = 0; k < slots.size(); ++k) {
        // (A probe the pass did not write: unknown, not "in front".)
        if (bits[k * 4] == kProbeUnwritten) continue;
        float depth = 1.0f;
        std::memcpy(&depth, &bits[k * 4], sizeof depth);
        depths[slots[k]] = depth;
    }
    return depths;
}

bool GlRenderer::draw_kept_picture(int window_width, int window_height) {
    if (!kept_texture_ || kept_failed_ || window_width != kept_width_ || window_height != kept_height_) return false;
    auto& gl = *gl_;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glViewport(0, 0, window_width, window_height);
    gl.UseProgram(kept_program_);
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, kept_texture_);
    gl.Uniform1i(gl.GetUniformLocation(kept_program_, "u_tex"), 0);
    gl.BindVertexArray(movie_vao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl.BindVertexArray(0);
    gl.UseProgram(0);
    return true;
}

unsigned GlRenderer::form_texture(const engine::FormImage& image) {
    auto& id = form_textures_[AddressKey(&image)];
    if (id) return id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
    return id;
}

void GlRenderer::clear_cache() {
    auto& gl = *gl_;
    for (auto& [_, m] : meshes_) {
        gl.DeleteBuffers(1, &m.vbo);
        gl.DeleteBuffers(1, &m.ibo);
        gl.DeleteVertexArrays(1, &m.vao);
    }
    meshes_.clear();
    for (auto& [_, split] : splits_) release(split);
    splits_.clear();
    for (auto& [_, t] : textures_) delete_texture(t.owned);
    textures_.clear();
    for (auto& [_, id] : form_textures_) glDeleteTextures(1, &id);
    form_textures_.clear();
    owned_bytes_ = 0;
    for (auto& [_, id] : title_variants_)
        if (id) glDeleteTextures(1, &id);
    title_variants_.clear();
}

void GlRenderer::forget_document(AddressKey document) {
    for (auto it = textures_.begin(); it != textures_.end();) {
        if (it->first.first != document) {
            ++it;
            continue;
        }
        owned_bytes_ -= std::min(owned_bytes_, it->second.owned.bytes);
        delete_texture(it->second.owned);
        it = textures_.erase(it);
    }
}

// ------------------------------------------------------------ texture packs

bool GlRenderer::waits_for_scan(const IgbDocument* document) const { return document && streaming() && !streamer_->scanned(document->serial()); }

bool GlRenderer::streaming() const {
    if (figure_ && !figure_->pack) return false; // (draw_figure: the disc's own pictures)
    return pack_ && pack_->replacement_count() > 0 && graphics_.texture_quality != TextureQuality::original;
}

void GlRenderer::delete_texture(GpuTexture& texture) {
    if (texture.id) glDeleteTextures(1, &texture.id);
    texture = GpuTexture{};
}

void GlRenderer::drop_originals() {
    for (auto& [_, t] : originals_) delete_texture(t);
    originals_.clear();
    for (auto& [_, t] : textures_) delete_texture(t.owned);
    owned_bytes_ = 0;
}

void GlRenderer::drop_replacements() {
    if (upload_) {
        delete_texture(upload_->texture);
        upload_.reset();
    }
    for (auto& [_, t] : replacements_) delete_texture(t);
    replacements_.clear();
    failed_uploads_.clear();
    for (auto& [_, id] : title_variants_)
        if (id) glDeleteTextures(1, &id);
    title_variants_.clear();
}

void GlRenderer::drop_samplers() {
    for (auto& [_, id] : samplers_) gl_->DeleteSamplers(1, &id);
    samplers_.clear();
}

void GlRenderer::configure_streamer() {
    TextureStreamer::Config config;
    if (streaming()) config.pack = pack_->shared_index();
    config.target_scale = target_scale(graphics_.texture_quality);
    config.gpu = {caps_.bc1 && !cpu_decode_, caps_.bc3 && !cpu_decode_, caps_.bc7 && !cpu_decode_};
    // The title's PRESS START: the prompts redraw its START from its pixels.
    config.rgba_hashes = {kTitlePressStartHash};
    streamer_->configure(std::move(config));
}

void GlRenderer::refresh_pack_flags() {
    // Records hashed before know at once whether the pack has their texture;
    // records drawn while nothing was hashed (Original, or no pack) are
    // keyed from the scan of their document the loading thread now makes,
    // so a running stage switches to the pack's textures without a load.
    const bool on = streaming();
    for (auto& [_, t] : textures_) {
        t.in_pack = t.keyed && on && pack_->index().textures.count(t.pack_hash) != 0;
        t.rekey = on && !t.keyed;
        t.asked_frame = 0;
    }
}

void GlRenderer::set_texture_pack(TexturePack* pack) {
    pack_ = pack;
    drop_replacements();
    configure_streamer();
    refresh_pack_flags();
}

void GlRenderer::set_graphics(const GraphicsOptions& requested) {
    const GraphicsOptions options = requested.clamped();
    const GraphicsOptions old = graphics_;
    graphics_ = options;
    if (original_mipmaps(old.texture_filter) != original_mipmaps(options.texture_filter)) drop_originals();
    if (old.texture_filter != options.texture_filter) drop_samplers();
    if (old.shadow_quality != options.shadow_quality) shadow_limit_ = 0;
    if (old.texture_memory_mb != options.texture_memory_mb) memory_limit_mb_ = 0;
    if (old.texture_quality != options.texture_quality) {
        drop_replacements();
        configure_streamer();
        refresh_pack_flags();
    }
}

GlRenderer::TextureStats GlRenderer::texture_stats() const {
    TextureStats s = stats_;
    s.originals = originals_.size();
    s.original_bytes = owned_bytes_;
    for (const auto& [_, t] : textures_)
        if (t.owned.id) ++s.originals;
    for (const auto& [_, t] : originals_) s.original_bytes += t.bytes;
    s.replacements = replacements_.size();
    s.replacement_bytes = 0;
    for (const auto& [_, t] : replacements_) s.replacement_bytes += t.bytes;
    const auto streamed = streamer_->stats();
    s.pending = streamed.queued;
    s.images_scanned = streamed.images_scanned;
    s.loads = streamed.loads;
    s.failed += streamed.failures;
    s.scan_ms = streamed.scan_ms;
    s.load_ms = streamed.load_ms;
    if (s.last_error.empty()) s.last_error = streamed.last_error;
    if (caps_.memory_info) {
        GLint kb = -1;
        glGetIntegerv(GL_GPU_MEMORY_INFO_CURRENT_AVAILABLE_VIDMEM_NVX, &kb);
        s.gpu_available_kb = kb; // (the extension is there: no error of this call's to clear)
    }
    return s;
}

void GlRenderer::reset_texture_stats() {
    stats_ = TextureStats{};
    note_bytes();
}

void GlRenderer::note_bytes() {
    std::size_t total = owned_bytes_;
    for (const auto& [_, t] : originals_) total += t.bytes;
    for (const auto& [_, t] : replacements_) total += t.bytes;
    stats_.peak_bytes = std::max(stats_.peak_bytes, total);
}

void GlRenderer::stream_textures(const std::vector<std::shared_ptr<const IgbDocument>>* documents) {
    if (documents) streamer_->set_documents(*documents);
    if (relief_.due(frame_)) relieve_memory();
    // Uploads within the pass's time budget: a replacement goes up in bands
    // of rows (a large one over several passes) and is drawn once it is
    // complete. Each pass moves at least one piece (a texture's storage or
    // a band); after that a piece goes only while the measured rates say it
    // ends within the budget, so a pass ends near the budget, not one band
    // past it.
    const auto started = std::chrono::steady_clock::now();
    const auto deadline = started + std::chrono::microseconds(std::int64_t(upload_budget_ms_ * 1000.0));
    bool moved = false;
    for (;;) {
        if (!upload_) {
            if (moved && std::chrono::steady_clock::now() + std::chrono::microseconds(std::int64_t(begin_upload_ms_ * 1000.0)) > deadline)
                break;
            auto payload = streamer_->take();
            if (!payload) break;
            const auto begun = std::chrono::steady_clock::now();
            begin_upload(std::move(*payload));
            if (!upload_) continue;
            moved = true;
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
            begin_upload_ms_ = std::clamp(0.75 * begin_upload_ms_ + 0.25 * ms, 0.001, 100.0);
        }
        const bool done = continue_upload(deadline, moved);
        if (done) finish_upload();
        if (!done || std::chrono::steady_clock::now() >= deadline) break;
    }
    const double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    stats_.upload_ms += elapsed;
    pass_texture_ms_ += elapsed;
    stats_.longest_upload_pass_ms = std::max(stats_.longest_upload_pass_ms, elapsed);
    // The memory budget: the least recently drawn textures known by hash go
    // (never one drawn in the last two frames); a replacement may be read
    // again when it is drawn later.
    const std::size_t budget = std::size_t(texture_budget_mb()) << 20;
    std::size_t total = owned_bytes_;
    for (const auto& [_, t] : originals_) total += t.bytes;
    for (const auto& [_, t] : replacements_) total += t.bytes;
    if (total > budget) evict_hashed(budget > owned_bytes_ ? budget - owned_bytes_ : 0);
    note_bytes();
}

int GlRenderer::texture_budget_mb() const {
    return memory_limit_mb_ ? std::min(memory_limit_mb_, graphics_.texture_memory_mb) : graphics_.texture_memory_mb;
}

void GlRenderer::relieve_memory() {
    memory_limit_mb_ = std::max(texture_budget_mb() / 2, GraphicsOptions::kMemoryMinMb);
    const auto held = [&] {
        Trimmed all;
        const auto count = [&](const GpuTexture& t) {
            all.textures += t.id != 0;
            all.bytes += t.bytes;
        };
        for (const auto& [_, t] : originals_) count(t);
        for (const auto& [_, t] : replacements_) count(t);
        for (const auto& [_, t] : textures_) count(t.owned);
        return all;
    };
    const Trimmed before = held();
    const std::size_t meshes = meshes_.size();
    for (auto& [_, m] : meshes_) release(m);
    meshes_.clear();
    trim_textures();
    // What was refused is not known by name (the driver may say so later), so
    // whatever is taken for complete is made again: the game's own textures,
    // also those just drawn, the particles' buffers, the film's, the
    // sharpening's and the kept picture's textures, the pictures of the stats.
    // (A pack's texture is checked when it goes up. The kept picture stays on
    // the screen until the next one is kept: a stage change may be showing it.)
    drop_originals();
    if (stat_art_texture_) glDeleteTextures(1, &stat_art_texture_);
    stat_art_texture_ = 0;
    streamed_.clear();
    stream_.forget();
    movie_width_ = movie_height_ = 0;
    sharpen_width_ = sharpen_height_ = 0;
    kept_again_ = true;
    rest_figures();
    figure_limit_ = 0;
    gl_->resolve_width = gl_->resolve_height = gl_->depth_width = gl_->depth_height = 0; // (OpenGL ES' copies of the window)
    note_bytes();
    const Trimmed after = held();
    std::cerr << "renderer: the driver is out of memory: " << meshes << " meshes and " << before.textures - after.textures << " textures ("
              << ((before.bytes - after.bytes) >> 20) << " MiB) let go, the textures get " << memory_limit_mb_ << " MiB now\n";
}

GlRenderer::Trimmed GlRenderer::evict_hashed(std::size_t shared_budget) {
    std::vector<BudgetEntry> entries;
    std::unordered_map<std::uint64_t, std::pair<bool, std::uint64_t>> by_slot; // slot -> (replacement, hash)
    for (const auto& [hash, t] : originals_) {
        entries.push_back({t.slot, t.bytes, t.last_frame});
        by_slot[t.slot] = {false, hash};
    }
    for (const auto& [hash, t] : replacements_) {
        entries.push_back({t.slot, t.bytes, t.last_frame});
        by_slot[t.slot] = {true, hash};
    }
    Trimmed trimmed;
    for (const auto slot : choose_evictions(std::move(entries), shared_budget, frame_ >= 2 ? frame_ - 2 : 0)) {
        const auto [replacement, hash] = by_slot[slot];
        auto& map = replacement ? replacements_ : originals_;
        if (auto found = map.find(hash); found != map.end()) {
            ++trimmed.textures;
            trimmed.bytes += found->second.bytes;
            delete_texture(found->second);
            map.erase(found);
            if (replacement) streamer_->forget(hash);
            ++stats_.evictions;
        }
    }
    return trimmed;
}

GlRenderer::Trimmed GlRenderer::trim_textures() {
    const Trimmed trimmed = evict_hashed(0);
    note_bytes();
    return trimmed;
}

void GlRenderer::begin_upload(TexturePayload payload) {
    if (payload.generation != streamer_->generation() || payload.levels.empty() || !streaming()) return;
    // A pack's font00: the composed glyph cells of translations (docs/L10N.md 2).
    if (atlas_font_ && atlas_pack_hash_ && payload.hash == atlas_pack_hash_) {
        const auto started = std::chrono::steady_clock::now();
        paint_font_payload(payload);
        if (trace_)
            std::printf("textures: composed glyphs painted into the pack's font atlas %016llx (%ux%u, %.1f ms)\n",
                        (unsigned long long)payload.hash, payload.levels[0].width, payload.levels[0].height,
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
    }
    auto up = std::make_unique<Upload>();
    switch (payload.encoding) {
    case TextureEncoding::bc1: up->format = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT; up->block_bytes = 8; break;
    case TextureEncoding::bc3: up->format = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT; up->block_bytes = 16; break;
    case TextureEncoding::bc7: up->format = GL_COMPRESSED_RGBA_BPTC_UNORM; up->block_bytes = 16; break;
    case TextureEncoding::rgba8: break;
    default:
        failed_uploads_[payload.hash] = true;
        ++stats_.failed;
        return;
    }
    // Levels larger than the GPU takes are left out.
    while (up->first + 1 < payload.levels.size() && (int(payload.levels[up->first].width) > caps_.max_texture_size ||
                                                      int(payload.levels[up->first].height) > caps_.max_texture_size))
        ++up->first;
    up->level = up->first;
    const auto& top = payload.levels[up->first];
    const GLsizei levels = GLsizei(payload.levels.size() - up->first);
    check_gl_errors("before a texture upload"); // (errors of earlier calls are not this texture's)
    glGenTextures(1, &up->texture.id);
    glBindTexture(GL_TEXTURE_2D, up->texture.id);
    // Immutable storage for every level at once (GL 4.2 / ARB_texture_storage),
    // then the rows in bands; without it each level goes up whole.
    if (gl_->TexStorage2D)
        gl_->TexStorage2D(GL_TEXTURE_2D, levels, up->format ? up->format : GL_RGBA8, GLsizei(top.width), GLsizei(top.height));
    else
        up->whole_levels = true;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
    if (const GLenum error = take_gl_error()) {
        // (The driver refused the format or the size: the game's own stays.)
        glDeleteTextures(1, &up->texture.id);
        refuse_upload(payload.hash, error);
        return;
    }
    up->texture.levels = int(levels);
    up->texture.width = int(top.width);
    up->texture.height = int(top.height);
    for (std::size_t i = up->first; i < payload.levels.size(); ++i) up->texture.bytes += payload.levels[i].size;
    up->payload = std::move(payload);
    upload_ = std::move(up);
}

bool GlRenderer::continue_upload(std::chrono::steady_clock::time_point deadline, bool& moved) {
    auto& up = *upload_;
    check_gl_errors("before a texture upload"); // (errors of the frame's draws are not this texture's)
    glBindTexture(GL_TEXTURE_2D, up.texture.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    constexpr std::size_t kBandBytes = std::size_t(256) << 10;
    while (up.level < up.payload.levels.size()) {
        const auto& l = up.payload.levels[up.level];
        const GLint gl_level = GLint(up.level - up.first);
        const std::uint8_t* bytes = up.payload.data.data() + l.offset;
        // The next piece: the whole level without immutable storage, else a
        // band of rows (block rows of four texel rows for the compressed
        // formats; the last band may end at the edge of the level, which
        // compressed sub-images allow).
        std::uint32_t rows = l.height - up.row;
        std::size_t offset = 0, size = l.size;
        if (!up.whole_levels) {
            if (up.format) {
                const std::size_t row_bytes = std::size_t((l.width + 3) / 4) * up.block_bytes;
                const auto block_rows = std::uint32_t(std::max<std::size_t>(1, kBandBytes / std::max<std::size_t>(row_bytes, 1)));
                rows = std::min(l.height - up.row, block_rows * 4);
                offset = std::size_t(up.row / 4) * row_bytes;
                size = std::size_t((rows + 3) / 4) * row_bytes;
            } else {
                const std::size_t row_bytes = std::size_t(l.width) * 4;
                rows = std::min(l.height - up.row, std::uint32_t(std::max<std::size_t>(1, kBandBytes / row_bytes)));
                offset = std::size_t(up.row) * row_bytes;
                size = std::size_t(rows) * row_bytes;
            }
        }
        const auto before = std::chrono::steady_clock::now();
        if (moved && before + std::chrono::nanoseconds(std::int64_t(double(size) * upload_ns_per_byte_)) > deadline) break;
        if (up.whole_levels) {
            if (up.format)
                gl_->CompressedTexImage2D(GL_TEXTURE_2D, gl_level, up.format, GLsizei(l.width), GLsizei(l.height), 0, GLsizei(l.size), bytes);
            else
                glTexImage2D(GL_TEXTURE_2D, gl_level, GL_RGBA8, GLsizei(l.width), GLsizei(l.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes);
            ++up.level;
        } else {
            if (up.format)
                gl_->CompressedTexSubImage2D(GL_TEXTURE_2D, gl_level, 0, GLint(up.row), GLsizei(l.width), GLsizei(rows), up.format,
                                             GLsizei(size), bytes + offset);
            else
                glTexSubImage2D(GL_TEXTURE_2D, gl_level, 0, GLint(up.row), GLsizei(l.width), GLsizei(rows), GL_RGBA, GL_UNSIGNED_BYTE,
                                bytes + offset);
            up.row += rows;
            if (up.row >= l.height) {
                up.row = 0;
                ++up.level;
            }
        }
        const auto after = std::chrono::steady_clock::now();
        moved = true;
        // (The rate from pieces large enough to time; tiny mip levels cost
        // little either way.)
        if (size >= 16384)
            upload_ns_per_byte_ = std::clamp(0.75 * upload_ns_per_byte_ +
                                                 0.25 * std::chrono::duration<double, std::nano>(after - before).count() / double(size),
                                             0.01, 1000.0);
        if (after >= deadline) break;
    }
    if (const GLenum error = take_gl_error(); error && !up.error) up.error = error;
    return up.level >= up.payload.levels.size();
}

void GlRenderer::refuse_upload(std::uint64_t hash, unsigned error) {
    failed_uploads_[hash] = true;
    ++stats_.failed;
    if (error == GL_OUT_OF_MEMORY) relief_.ask();
    char text[160];
    std::snprintf(text, sizeof text, "the GPU refused pack texture %016llx (GL error 0x%04x): the game's own texture is drawn",
                  (unsigned long long)hash, error);
    stats_.last_error = text;
    std::cerr << "textures: " << text << '\n';
}

void GlRenderer::finish_upload() {
    auto up = std::move(upload_);
    if (refuse_hash_ && up->payload.hash == refuse_hash_) {
        // (The test switch: an invalid parameter value, GL_INVALID_ENUM.)
        glBindTexture(GL_TEXTURE_2D, up->texture.id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x1234);
        if (const GLenum error = take_gl_error(); error && !up->error) up->error = error;
    }
    if (up->error) {
        delete_texture(up->texture);
        refuse_upload(up->payload.hash, up->error);
        return;
    }
    up->texture.slot = next_slot_++;
    up->texture.last_frame = frame_;
    if (up->first == 0) up->texture.rgba = std::move(up->payload.rgba);
    ++stats_.uploads;
    stats_.upload_bytes += up->texture.bytes;
    auto& stored = replacements_[up->payload.hash];
    delete_texture(stored);
    stored = std::move(up->texture);
    // (A title variant made from the game's own picture is made again.)
    if (up->payload.hash == kTitlePressStartHash) {
        for (auto& [_, id] : title_variants_)
            if (id) glDeleteTextures(1, &id);
        title_variants_.clear();
    }
}

unsigned GlRenderer::sampler(const Texture& texture, const GpuTexture& gpu) {
    // IG_GFX_TEXTURE_FILTER: 0 NEAREST, 1 LINEAR, 2 NEAREST_MIPMAP_NEAREST,
    // 3 NEAREST_MIPMAP_LINEAR, 4 LINEAR_MIPMAP_NEAREST, 5 LINEAR_MIPMAP_LINEAR
    // (min -> GX table 0x80414A40, mag table 0x80414A58 = nearest for 0/2/3).
    // A texture without mip levels samples its full-size image only, as GX
    // does whatever the min filter says; one with levels (a pack's, or the
    // game's own with Trilinear and above) blends them, with the options'
    // anisotropy and LOD bias.
    static const GLenum min_filters[] = {GL_NEAREST, GL_LINEAR, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST_MIPMAP_LINEAR,
                                         GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR_MIPMAP_LINEAR};
    const bool mip = gpu.levels > 1;
    const int min_index = mip ? 5 : (texture.min_filter >= 0 && texture.min_filter < 6 ? texture.min_filter : 1);
    const unsigned key = unsigned(texture.wrap_s != 0) | unsigned(texture.wrap_t != 0) << 1 | unsigned(texture.mag_nearest) << 2 |
                         unsigned(min_index) << 3 | unsigned(mip) << 6;
    if (const auto found = samplers_.find(key); found != samplers_.end()) return found->second;
    auto& gl = *gl_;
    unsigned id = 0;
    gl.GenSamplers(1, &id);
    // GX wraps (texture_sampler): 0 CLAMP, 1 REPEAT.
    gl.SamplerParameteri(id, GL_TEXTURE_WRAP_S, texture.wrap_s == 0 ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    gl.SamplerParameteri(id, GL_TEXTURE_WRAP_T, texture.wrap_t == 0 ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    gl.SamplerParameteri(id, GL_TEXTURE_MAG_FILTER, texture.mag_nearest ? GL_NEAREST : GL_LINEAR);
    gl.SamplerParameteri(id, GL_TEXTURE_MIN_FILTER, GLint(min_filters[min_index]));
    // (The LOD bias is the shader's: u_lod_bias, render().)
    if (mip && caps_.anisotropic)
        gl.SamplerParameterf(id, GL_TEXTURE_MAX_ANISOTROPY,
                             std::clamp(float(anisotropy(graphics_.texture_filter)), 1.0f, std::max(caps_.max_anisotropy, 1.0f)));
    samplers_[key] = id;
    return id;
}

namespace {
// A texture image's key: its document's serial and its reference in it.
std::pair<std::uint64_t, std::uint32_t> image_key(const engine::ObjectView& image) { return {image.document()->serial(), image.reference()}; }

// Adds the time of a decode or an upload to the pass's texture work.
struct TextureTime {
    double& total;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    ~TextureTime() { total += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(); }
};
} // namespace

GlRenderer::Texture* GlRenderer::texture(const engine::Attribute* binding) {
    if (!binding || !binding->image) return nullptr;
    const auto image = image_key(binding->image);
    // Keep a lexicon figure separate from the stage, even for the same document.
    const auto owner = figure_ ? figure_->owner : AddressKey(binding->image.document());
    const auto key = std::make_pair(owner, image);
    if (auto found = textures_.find(key); found != textures_.end()) return found->second.failed ? nullptr : &found->second;
    Texture t;
    t.key = image;
    const auto& s = binding->sampler;
    t.wrap_s = s.wrap_s;
    t.wrap_t = s.wrap_t;
    t.min_filter = s.min_filter;
    t.mag_nearest = s.mag_filter == 0 || s.mag_filter == 2 || s.mag_filter == 3;
    if (const auto mips = binding->texture.ref(16)) t.authored_mips = !mips.elements().empty();
    // With a pack streaming, the loading thread scanned the stage's
    // documents: the hashes come from it, without a decode here.
    if (streaming()) key_from_scan(t, *binding);
    return &textures_.emplace(key, std::move(t)).first->second;
}

bool GlRenderer::key_from_scan(Texture& t, const engine::Attribute& binding) {
    const auto scanned = streamer_->lookup(binding.image.document()->serial(), binding.image.reference());
    if (!scanned) return false;
    t.keyed = true;
    t.scanned = true;
    t.usa_pack_hash = scanned->pack_hash;
    t.usa_pixel_hash = scanned->pixel_hash;
    t.usa_width = scanned->width;
    t.usa_height = scanned->height;
    apply_language(t);
    t.title_press = t.title_press || (t.usa_width == 256 && t.usa_height == 128 && t.usa_pixel_hash == kTitlePressStartHash &&
                                      binding.image.str(22) == "mojigc.png");
    return true;
}

void GlRenderer::key_from_image(Texture& t, const RgbaImage& image) {
    // Texture packs: dumps and replacements by pixel hash. CMPR
    // textures keep the hash of the earlier decode with black
    // transparent texels, so existing packs still match them
    // (TexturePack::image_hash, shared with tools/dw4_texpack).
    t.usa_pack_hash = TexturePack::image_hash(image);
    t.usa_pixel_hash = image.block_compressed
                           ? TexturePack::hash(image.rgba.data(), image.rgba.size(), int(image.width), int(image.height))
                           : t.usa_pack_hash;
    t.usa_width = image.width;
    t.usa_height = image.height;
    t.keyed = true;
    apply_language(t);
}

bool GlRenderer::hashes_records() const { return streaming() || (pack_ && pack_->dumping()) || language_hashing_; }

void GlRenderer::note_title_press(Texture& t, const engine::Attribute& binding, const RgbaImage& image) {
    // The title's PRESS START (the USA mojigc.png, or a texture pack's
    // replacement of it): the prompts draw its START with player 1's
    // picture (button_art.hpp title_press_start; a replacement whose
    // START does not stand where the original's does is left alone).
    if (image.width != 256 || image.height != 128 || binding.image.str(22) != "mojigc.png" ||
        (t.keyed ? t.usa_pixel_hash : TexturePack::hash(image.rgba.data(), image.rgba.size(), 256, 128)) != kTitlePressStartHash)
        return;
    t.title_press = true;
    t.width_px = int(image.width);
    t.height_px = int(image.height);
    t.original = image.rgba;
    t.nearest = t.mag_nearest;
}

void GlRenderer::apply_language(Texture& t) {
    t.pack_hash = t.usa_pack_hash;
    t.pixel_hash = t.usa_pixel_hash;
    t.width = t.usa_width;
    t.height = t.usa_height;
    t.language = false;
    if (const auto found = language_.find(t.usa_pack_hash); found != language_.end() && !found->second.image.rgba.empty()) {
        const auto& picture = found->second;
        t.language = true;
        t.pack_hash = t.pixel_hash = picture.hash;
        t.width = std::uint32_t(picture.image.width);
        t.height = std::uint32_t(picture.image.height);
    }
    t.in_pack = streaming() && pack_->index().textures.count(t.pack_hash) != 0;
}

bool GlRenderer::font_atlas(const Texture& t) const {
    if (!atlas_font_) return false;
    if (t.keyed && atlas_pixel_hash_ && t.usa_pixel_hash == atlas_pixel_hash_) return true;
    return t.key == atlas_key_;
}

void GlRenderer::paint_font_payload(TexturePayload& payload) const {
    // (A pack's font00 is RGBA8; block encodings are decoded first, so the
    // cells can be painted at every level: the text samples the smaller
    // levels when it is drawn small.)
    if (payload.encoding != TextureEncoding::rgba8) {
        std::vector<std::uint8_t> data;
        std::vector<TextureLevel> levels;
        for (const auto& l : payload.levels) {
            std::vector<std::uint8_t> rgba;
            if (l.offset + l.size > payload.data.size() ||
                !decode_level(payload.encoding, std::span(payload.data.data() + l.offset, l.size), l.width, l.height, false, rgba))
                return; // (left as it is: only the composed glyphs are missing)
            levels.push_back({l.width, l.height, data.size(), rgba.size()});
            data.insert(data.end(), rgba.begin(), rgba.end());
        }
        payload.encoding = TextureEncoding::rgba8;
        payload.levels = std::move(levels);
        payload.data = std::move(data);
    }
    std::vector<std::uint8_t> level;
    for (const auto& l : payload.levels) {
        if (l.offset + l.size > payload.data.size() || l.size != std::size_t(l.width) * std::size_t(l.height) * 4) continue;
        level.assign(payload.data.begin() + std::ptrdiff_t(l.offset), payload.data.begin() + std::ptrdiff_t(l.offset + l.size));
        engine::paint_composed_glyphs(level, int(l.width), int(l.height), *atlas_font_);
        std::copy(level.begin(), level.end(), payload.data.begin() + std::ptrdiff_t(l.offset));
    }
}

const GlRenderer::GpuTexture* GlRenderer::resolve(Texture& t, const engine::Attribute& binding, bool& replaced) {
    replaced = false;
    if (t.failed) return nullptr;
    if (t.rekey) {
        // The pack or the quality changed while this record had no hashes:
        // keyed from its document's scan, which the loading thread makes
        // now (the game's own picture is drawn until then). A document the
        // thread does not scan is decoded and hashed here once.
        if (!streaming() || t.keyed || key_from_scan(t, binding)) {
            t.rekey = false;
        } else if (!streamer_->pending(binding.image.document()->serial())) {
            t.rekey = false;
            if (t.owned.id) {
                owned_bytes_ -= std::min(owned_bytes_, t.owned.bytes);
                delete_texture(t.owned);
            }
        }
    }
    if (t.in_pack && streaming()) {
        if (auto found = replacements_.find(t.pack_hash); found != replacements_.end()) {
            found->second.last_frame = frame_;
            replaced = true;
            return &found->second;
        }
        // (A replacement the GPU refused: the game's own, not counted as missing.)
        if (!failed_uploads_.count(t.pack_hash)) {
            ++stats_.missing_draws;
            if (trace_ >= 2 && t.asked_frame == 0)
                std::printf("textures: frame %llu draws %s (%016llx, %ux%u) before its pack texture (%s)\n", (unsigned long long)frame_,
                            std::string(binding.image.str(22)).c_str(), (unsigned long long)t.pack_hash, t.width, t.height,
                            t.scanned ? "read ahead, not uploaded yet" : "its document was not scanned yet");
            // (Asked again now and then: an evicted replacement is read again.)
            if (t.asked_frame == 0 || frame_ - t.asked_frame >= 30) {
                streamer_->request(t.pack_hash, t.width, t.height);
                t.asked_frame = frame_ ? frame_ : 1;
            }
        }
    }
    // (The title's PRESS START keeps its decoded pixels for the prompts: a
    // record without them decodes once.)
    if (t.keyed && !t.authored_mips && !(t.title_press && t.original.empty())) {
        if (auto found = originals_.find(t.pixel_hash); found != originals_.end()) {
            found->second.last_frame = frame_;
            return &found->second;
        }
    }
    if (t.owned.id) {
        t.owned.last_frame = frame_;
        return &t.owned;
    }
    return upload_original(t, binding);
}

const GlRenderer::GpuTexture* GlRenderer::upload_original(Texture& t, const engine::Attribute& binding) {
    const TextureTime timed{pass_texture_ms_};
    try {
        auto image = decode_igb_texture(*binding.image.document(), binding.image.reference());
        int width = int(image.width), height = int(image.height);
        t.usa_width = image.width;
        t.usa_height = image.height;
        if (!t.keyed) {
            t.width = image.width;
            t.height = image.height;
        }
        const bool dumping = pack_ && pack_->dumping();
        // (Hashed also while the display language swaps pictures: they are
        // found by the USA texture's hash.)
        if (!t.keyed && hashes_records()) {
            key_from_image(t, image);
            if (t.in_pack) {
                if (trace_ >= 2)
                    std::printf("textures: frame %llu hashes %s (%016llx) itself: its document was not scanned yet\n", (unsigned long long)frame_,
                                std::string(binding.image.str(22)).c_str(), (unsigned long long)t.pack_hash);
                streamer_->request(t.pack_hash, t.width, t.height);
                t.asked_frame = frame_ ? frame_ : 1;
            }
        }
        if (dumping) pack_->dump(std::string(binding.image.str(22)), image.rgba.data(), width, height, t.usa_pack_hash);
        note_title_press(t, binding, image);
        // The display language's picture for this texture (docs/L10N.md 3),
        // uploaded by its own hash instead of the USA texture's.
        const bool swapped = t.keyed && t.language;
        if (swapped) {
            if (const auto found = language_.find(t.usa_pack_hash); found != language_.end() && !found->second.image.rgba.empty()) {
                const auto& picture = found->second.image;
                image.rgba = picture.rgba;
                image.width = std::uint32_t(picture.width);
                image.height = std::uint32_t(picture.height);
                width = picture.width;
                height = picture.height;
            }
        }
        // The game font's atlas: the composed glyph cells translations use
        // (docs/L10N.md 2), painted in the atlas's free area, which English
        // text never samples.
        if (font_atlas(t)) engine::paint_composed_glyphs(image.rgba, width, height, *atlas_font_);
        GpuTexture g;
        glGenTextures(1, &g.id);
        glBindTexture(GL_TEXTURE_2D, g.id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, GLsizei(width), GLsizei(height), 0, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
        g.bytes = image.rgba.size();
        g.width = width;
        g.height = height;
        // The GX texture object (800FE744) is mipmapped only when the texture
        // carries mip images: GXInitTexObj(mipmap = count != 0) at 0x800FEDE4,
        // GXInitTexObjLOD(max_lod = count) at 0x800FEE50. Without them GX
        // samples level 0 only, whatever the min filter says. The game's IGBs
        // never store mip images (igTextureAttr _imageCount 1, empty
        // _imageMipMaps), so the original's textures stay sharp when shrunk.
        // Trilinear filtering and above (an option) give them a mip chain
        // (texture_codec.hpp mip_chain: colours by alpha, cut-outs keep a
        // binary alpha).
        int levels = 0;
        if (t.authored_mips && !swapped) {
            if (const auto mips = binding.texture.ref(16)) {
                int w = width, h = height;
                for (const auto& mip : mips.elements()) {
                    if (!mip || (w <= 1 && h <= 1)) break;
                    w = std::max(w / 2, 1), h = std::max(h / 2, 1);
                    const auto level = decode_igb_texture(*mip.document(), mip.reference());
                    if (int(level.width) != w || int(level.height) != h) break;
                    glTexImage2D(GL_TEXTURE_2D, levels + 1, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, level.rgba.data());
                    g.bytes += level.rgba.size();
                    ++levels;
                }
            }
        } else if (original_mipmaps(graphics_.texture_filter) && (width > 1 || height > 1)) {
            std::vector<TextureLevel> chain_levels;
            const auto kind = classify_alpha(image.rgba);
            const auto chain = mip_chain(std::move(image.rgba), image.width, image.height, kind, chain_levels);
            for (std::size_t i = 1; i < chain_levels.size(); ++i) {
                const auto& l = chain_levels[i];
                glTexImage2D(GL_TEXTURE_2D, GLint(i), GL_RGBA8, GLsizei(l.width), GLsizei(l.height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                             chain.data() + l.offset);
                g.bytes += l.size;
            }
            levels = int(chain_levels.size()) - 1;
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels);
        g.levels = levels + 1;
        g.slot = next_slot_++;
        g.last_frame = frame_;
        // Shared by pixel hash when a pack streams (the stage's copies of
        // one picture, and the next stages', upload once), else the
        // binding's own until the stage changes.
        if (t.keyed && !t.authored_mips) {
            auto& stored = originals_[t.pixel_hash];
            delete_texture(stored);
            stored = std::move(g);
            note_bytes();
            return &stored;
        }
        owned_bytes_ += g.bytes;
        t.owned = std::move(g);
        note_bytes();
        return &t.owned;
    } catch (const std::exception& error) {
        std::cerr << "texture decode failed: " << error.what() << '\n';
        t.failed = true;
        return nullptr;
    }
}

void GlRenderer::sharpen(const Viewport& area) {
    if (area.width <= 0 || area.height <= 0) return;
    auto& gl = *gl_;
    if (!sharpen_texture_) glGenTextures(1, &sharpen_texture_);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.BindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, sharpen_texture_);
    if (area.width != sharpen_width_ || area.height != sharpen_height_) {
        check_gl_errors("before the sharpening's texture");
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, area.width, area.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        sharpen_width_ = area.width;
        sharpen_height_ = area.height;
        const GLenum error = take_gl_error();
        note_gl_error(error, "making the sharpening's texture");
        sharpen_failed_ = error != GL_NO_ERROR;
    }
    if (sharpen_failed_) return; // (the picture stays as it is, until another size or relieve_memory)
    // (The window's picture, multisampling resolved as keep_picture's copy.)
    if (!gl.gles) glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, area.x, area.y, area.width, area.height);
    else gl.copy_window_es(area.x, area.y, area.width, area.height);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    // (render() turned depth clamping off before; GLES without
    // GL_EXT_depth_clamp has no such switch.)
    if (gl.native_depth_clamp) glDisable(GL_DEPTH_CLAMP);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(area.x, area.y, area.width, area.height);
    gl.UseProgram(sharpen_program_);
    gl.Uniform1i(gl.GetUniformLocation(sharpen_program_, "u_tex"), 0);
    gl.Uniform1f(gl.GetUniformLocation(sharpen_program_, "u_sharpness"), sharpness(graphics_.sharpening));
    gl.Uniform2i(gl.GetUniformLocation(sharpen_program_, "u_origin"), area.x, area.y);
    gl.Uniform2i(gl.GetUniformLocation(sharpen_program_, "u_size"), area.width, area.height);
    gl.BindVertexArray(movie_vao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl.BindVertexArray(0);
    gl.UseProgram(program_);
}

void GlRenderer::release(PromptSplit& split) {
    auto& gl = *gl_;
    if (split.text_vbo) gl.DeleteBuffers(1, &split.text_vbo);
    if (split.text_ibo) gl.DeleteBuffers(1, &split.text_ibo);
    if (split.text_vao) gl.DeleteVertexArrays(1, &split.text_vao);
    if (split.icon_vbo) gl.DeleteBuffers(1, &split.icon_vbo);
    if (split.icon_ibo) gl.DeleteBuffers(1, &split.icon_ibo);
    if (split.icon_vao) gl.DeleteVertexArrays(1, &split.icon_vao);
    split = PromptSplit{};
}

void GlRenderer::set_prompt_glyphs(const PromptGlyphs& glyphs) {
    glyph_key_ = {glyphs.document, glyphs.reference};
    glyphs_ = glyphs;
    for (auto& [_, split] : splits_) release(split);
    splits_.clear();
}

bool GlRenderer::prompt_glyphs_from(const engine::FontImage& font) const {
    return glyphs_.valid && font.binding && font.binding->image && glyph_key_ == image_key(font.binding->image);
}

void GlRenderer::set_font_atlas(const engine::FontImage& font) {
    if (!font.binding || !font.binding->image) return;
    const auto key = image_key(font.binding->image);
    if (atlas_font_ && key == atlas_key_) return;
    atlas_key_ = key;
    atlas_font_ = std::make_unique<engine::FontImage>();
    atlas_font_->name = font.name;
    atlas_font_->line_height = font.line_height;
    atlas_font_->glyphs = font.glyphs;
    // The atlas's hashes (one decode per font image): every texture of its
    // pixels and the pack's replacement get the cells.
    atlas_pack_hash_ = atlas_pixel_hash_ = 0;
    try {
        const auto image = decode_igb_texture(*font.binding->image.document(), font.binding->image.reference());
        atlas_pack_hash_ = TexturePack::image_hash(image);
        atlas_pixel_hash_ = image.block_compressed
                                ? TexturePack::hash(image.rgba.data(), image.rgba.size(), int(image.width), int(image.height))
                                : atlas_pack_hash_;
    } catch (const std::exception& error) {
        std::cerr << "font atlas decode failed: " << error.what() << '\n';
    }
    // (Uploads made before the font was known get their cells now: the
    // original uploads again, the pack's atlas is read again.)
    for (auto& [record_key, t] : textures_) {
        if (!font_atlas(t) || !t.owned.id) continue;
        owned_bytes_ -= std::min(owned_bytes_, t.owned.bytes);
        delete_texture(t.owned);
    }
    if (const auto found = originals_.find(atlas_pixel_hash_); atlas_pixel_hash_ && found != originals_.end()) {
        delete_texture(found->second);
        originals_.erase(found);
    }
    if (atlas_pack_hash_) {
        if (upload_ && upload_->payload.hash == atlas_pack_hash_) {
            delete_texture(upload_->texture);
            upload_.reset();
            streamer_->forget(atlas_pack_hash_);
        }
        if (const auto found = replacements_.find(atlas_pack_hash_); found != replacements_.end()) {
            delete_texture(found->second);
            replacements_.erase(found);
            streamer_->forget(atlas_pack_hash_);
        }
        for (auto& [record_key, t] : textures_)
            if (font_atlas(t)) t.asked_frame = 0;
    }
}

void GlRenderer::set_language_textures(LanguageTextures textures) {
    // Uploads hash their pixels only while a set swaps pictures (English and
    // a pack without pictures cost nothing). Hashed uploads are kept by hash
    // (the USA texture's and the language picture's own), so a switch only
    // points the keyed records at the other hash; a record uploaded without
    // its hash uploads again once a set with pictures starts hashing.
    const bool hashing = !textures.empty();
    const bool starts = hashing && !language_hashing_;
    language_ = std::move(textures);
    language_hashing_ = hashing;
    for (auto& [_, t] : textures_) {
        const bool before = t.language;
        if (t.keyed) apply_language(t);
        if (t.owned.id && ((t.keyed && t.language != before) || (!t.keyed && starts))) {
            owned_bytes_ -= std::min(owned_bytes_, t.owned.bytes);
            delete_texture(t.owned);
        }
        t.asked_frame = 0;
    }
}

namespace {
// The vertex layout of GlRenderer::mesh (52 bytes) on a vertex array.
template <class Gl>
void vertex_layout(Gl& gl) {
    constexpr GLsizei stride = 52;
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
    gl.EnableVertexAttribArray(1);
    gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(12));
    gl.EnableVertexAttribArray(2);
    gl.VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, reinterpret_cast<void*>(24));
    gl.EnableVertexAttribArray(3);
    gl.VertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(28));
    gl.EnableVertexAttribArray(4);
    gl.VertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(36));
    gl.EnableVertexAttribArray(5);
    gl.VertexAttribPointer(5, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(44));
}

// Quads in the vertex layout above (white, unweighted), in layout_text's
// winding.
struct QuadBuffer {
    static constexpr std::size_t kStride = 52;
    std::vector<std::uint8_t> data;
    std::vector<std::uint32_t> indices;
    // corners: x, y, z, u, v in layout_text's order (top left, top right,
    // bottom right, bottom left).
    void add(const std::array<std::array<float, 5>, 4>& corners) {
        const auto base = std::uint32_t(data.size() / kStride);
        for (const auto& c : corners) {
            std::uint8_t vertex[kStride]{};
            std::memcpy(vertex, c.data(), 12);
            const std::uint32_t white = 0xffffffffu;
            std::memcpy(vertex + 24, &white, 4);
            std::memcpy(vertex + 28, &c[3], 8);
            const float weight = 1.0f;
            std::memcpy(vertex + 36, &weight, 4);
            data.insert(data.end(), vertex, vertex + kStride);
        }
        indices.insert(indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
    }
};

template <class Gl>
void upload(Gl& gl, const QuadBuffer& quads, unsigned& vao, unsigned& vbo, unsigned& ibo) {
    gl.GenVertexArrays(1, &vao);
    gl.BindVertexArray(vao);
    gl.GenBuffers(1, &vbo);
    gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(quads.data.size()), quads.data.data(), GL_STATIC_DRAW);
    vertex_layout(gl);
    gl.GenBuffers(1, &ibo);
    gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(quads.indices.size() * 4), quads.indices.data(), GL_STATIC_DRAW);
}
} // namespace

// layout_text (ui.cpp) makes four vertices and six indices per glyph, in
// text order; prompt_layout.hpp decides which become pictures and where the
// rest goes. Kept per geometry; laid out again when its player's START
// picture has another width (another family). A line without a controller
// picture may get one of the stats' or weapon types' (stat_icons.hpp), kept
// until the source says that its answers changed.
const GlRenderer::PromptSplit* GlRenderer::prompt_split(const engine::GeometryData* g) {
    const bool prompts = prompts_ && glyphs_.valid && prompts_->active();
    const std::uint64_t stat_icons = stat_icons_ && stat_icons_->active() ? stat_icons_->generation() : 0;
    if (!g || (!prompts && !stat_icons)) return nullptr;
    PromptSource::Line line;
    bool line_known = false;
    if (auto found = splits_.find(AddressKey(g)); found != splits_.end()) {
        auto& split = found->second;
        if (split.serial == g->serial.value) {
            const bool same_prompts = split.prompts == prompts;
            if (same_prompts && (split.none || split.own_art)) {
                if (split.icons == stat_icons) return split.none ? nullptr : &split;
            } else if (same_prompts && (!split.words || prompts_->atlas_word(split.player).aspect == split.word_aspect)) {
                return &split;
            }
            line = {split.player, split.align};
            line_known = split.prompts;
        }
        release(split);
        splits_.erase(found);
    }
    float aspect = 0;
    PromptLayout layout;
    if (prompts) {
        if (!line_known) line = prompts_->line_info(g);
        aspect = prompts_->atlas_word(line.player).aspect;
        layout = layout_prompts(*g, glyphs_, aspect, line.align);
    }
    PromptSplit split;
    split.serial = g->serial.value;
    split.prompts = prompts;
    split.icons = stat_icons;
    split.player = line.player;
    split.align = line.align;
    split.word_aspect = aspect;
    split.words = layout.words > 0;
    // DW4_TRACE_PROMPTS=1 (test runs): every text line with prompts.
    static const bool trace = std::getenv("DW4_TRACE_PROMPTS") != nullptr;
    if (trace && !layout.pictures.empty()) {
        std::printf("prompts: geometry %llu, %zu quads, player %d, align %d, %zu pictures, %d words\n", (unsigned long long)g->serial.value,
                    g->positions.size() / 4, line.player, line.align, layout.pictures.size(), layout.words);
        for (const auto& p : layout.pictures) std::printf("  picture %d x %.3f..%.3f y %.3f..%.3f\n", p.control, p.x0, p.x1, p.y0, p.y1);
        std::fflush(stdout);
    }
    StatIconLayout stats;
    if (layout.pictures.empty() && stat_icons) stats = stat_icons_->layout(*g);
    split.own_art = !stats.pictures.empty();
    if (trace && split.own_art) {
        std::printf("stat icons: geometry %llu, %zu quads, shift %.3f, dropped %d\n", (unsigned long long)g->serial.value, g->positions.size() / 4,
                    stats.shift, stats.dropped ? int(*stats.dropped) : -1);
        for (const auto& p : stats.pictures)
            std::printf("  icon %d x %.3f..%.3f y %.3f..%.3f\n", int(p.icon), p.x0, p.x1, p.y0, p.y1);
        std::fflush(stdout);
    }
    auto& stored = splits_[AddressKey(g)];
    if (layout.pictures.empty() && !split.own_art) {
        split.none = true;
        stored = split;
        return nullptr;
    }
    QuadBuffer text, icons;
    const auto keep = [&](std::size_t quad, float shift) {
        std::array<std::array<float, 5>, 4> corners{};
        for (std::size_t k = 0; k < 4; ++k) {
            const auto& p = g->positions[quad * 4 + k];
            corners[k] = {p.x + shift, p.y, p.z, g->texcoords[(quad * 4 + k) * 2], g->texcoords[(quad * 4 + k) * 2 + 1]};
        }
        text.add(corners);
    };
    // uv: u0, v top, u1, v bottom; y points up in the text's space.
    const auto show = [&](const auto& p, const std::array<float, 4>& uv) {
        icons.add({{{p.x0, p.y1, p.z, uv[0], uv[1]}, {p.x1, p.y1, p.z, uv[2], uv[1]}, {p.x1, p.y0, p.z, uv[2], uv[3]}, {p.x0, p.y0, p.z, uv[0], uv[3]}}});
    };
    if (split.own_art) {
        for (std::size_t quad = 0; quad < g->positions.size() / 4; ++quad)
            if (stats.dropped != quad) keep(quad, stats.shift);
        for (const auto& p : stats.pictures) show(p, stat_cell_uv(p.icon));
    } else {
        for (const auto& t : layout.text) keep(t.quad, t.shift);
        for (const auto& p : layout.pictures) show(p, p.control >= 0 ? prompts_->atlas_cell(p.control) : prompts_->atlas_word(line.player).uv);
    }
    auto& gl = *gl_;
    if (!text.indices.empty()) {
        upload(gl, text, split.text_vao, split.text_vbo, split.text_ibo);
        split.text_count = int(text.indices.size());
    }
    upload(gl, icons, split.icon_vao, split.icon_vbo, split.icon_ibo);
    split.icon_count = int(icons.indices.size());
    gl.BindVertexArray(0);
    stored = split;
    return &stored;
}

// (As the controller pictures' atlas, ButtonPrompts::set_families: linear,
// with the mip levels its gutter allows.)
unsigned GlRenderer::stat_art_texture() {
    if (stat_art_texture_) return stat_art_texture_;
    const ArtImage& image = stat_atlas().image;
    glGenTextures(1, &stat_art_texture_);
    glBindTexture(GL_TEXTURE_2D, stat_art_texture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
    gl_->GenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    return stat_art_texture_;
}

// The title's PRESS START with player 1's START picture, made from the
// pixels drawn (the pack's replacement when it carries them, else the
// game's own); 0 when there is none (the texture is drawn as it is).
unsigned GlRenderer::title_texture(const Texture& t, const GpuTexture* replacement) {
    const bool from_pack = replacement && !replacement->rgba.empty();
    if (!from_pack && t.original.empty()) return 0;
    const std::uint64_t key = prompts_->art_key(0) ^ (from_pack ? 0x9e3779b97f4a7c15ull : 0);
    for (std::size_t i = 0; i < title_variants_.size(); ++i)
        if (title_variants_[i].first == key) {
            // (The latest first.)
            std::rotate(title_variants_.begin(), title_variants_.begin() + std::ptrdiff_t(i), title_variants_.begin() + std::ptrdiff_t(i) + 1);
            return title_variants_.front().second;
        }
    // Three variants at most (8 x the original: about 11 MB each with mipmaps).
    while (title_variants_.size() >= 3) {
        if (title_variants_.back().second) glDeleteTextures(1, &title_variants_.back().second);
        title_variants_.pop_back();
    }
    unsigned id = 0;
    std::vector<std::uint8_t> pixels;
    int width = 0, height = 0;
    const bool nearest = !from_pack && t.nearest;
    if (from_pack ? prompts_->title_variant(replacement->rgba, replacement->width, replacement->height, false, pixels, width, height)
                  : prompts_->title_variant(t.original, t.width_px, t.height_px, nearest, pixels, width, height)) {
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        gl_->GenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1000);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, nearest ? GL_NEAREST : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    title_variants_.insert(title_variants_.begin(), {key, id});
    return id;
}

void GlRenderer::release_split(std::uint64_t serial) {
    for (auto it = splits_.begin(); it != splits_.end(); ++it)
        if (it->second.serial == serial) {
            release(it->second);
            splits_.erase(it);
            break;
        }
}

void GlRenderer::release(Mesh& m) {
    auto& gl = *gl_;
    release_split(m.serial);
    gl.DeleteBuffers(1, &m.vbo);
    gl.DeleteBuffers(1, &m.ibo);
    gl.DeleteVertexArrays(1, &m.vao);
    m = Mesh{};
}

const GlRenderer::Mesh* GlRenderer::mesh(const engine::GeometryData* g) {
    if (g->streamed)
        if (const auto part = streamed_.find(AddressKey(g)); part != streamed_.end()) return &part->second;
    // The cache is keyed by address; a different serial means a new geometry
    // (e.g. replaced text digits) now lives at a freed address, or the same
    // one changed (the water's surface, in every step): its buffers are kept
    // and filled again.
    const auto [found, fresh] = meshes_.try_emplace(AddressKey(g));
    Mesh& m = found->second;
    m.last_frame = frame_;
    if (!fresh && m.serial == g->serial.value) return &m;
    if (!fresh) release_split(m.serial);
    auto& gl = *gl_;
    m.serial = g->serial.value;
    m.has_colors = !g->colors.empty();
    m.has_uvs = !g->texcoords.empty();
    m.has_normals = !g->normals.empty();
    std::vector<std::uint8_t> data;
    append_vertices(*g, data);
    const GLenum usage = fresh ? GL_STATIC_DRAW : GL_DYNAMIC_DRAW;
    if (!m.vao) {
        gl.GenVertexArrays(1, &m.vao);
        gl.GenBuffers(1, &m.vbo);
        gl.GenBuffers(1, &m.ibo);
        gl.BindVertexArray(m.vao);
        gl.BindBuffer(GL_ARRAY_BUFFER, m.vbo);
        vertex_layout(gl);
        gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    } else {
        gl.BindVertexArray(m.vao); // (it holds the index buffer's binding)
        gl.BindBuffer(GL_ARRAY_BUFFER, m.vbo);
    }
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size()), data.data(), usage);
    gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(g->indices.size() * 4), g->indices.data(), usage);
    m.index_count = static_cast<int>(g->indices.size());
    gl.BindVertexArray(0);
    return &m;
}

void GlRenderer::stream_geometry(const std::vector<engine::DrawItem>& items) {
    std::vector<const engine::GeometryData*> list; // (of this picture: nothing keeps a pointer into the engine)
    const auto collect = [&](const std::vector<engine::DrawItem>& drawn) {
        for (const auto& item : drawn)
            if (item.geometry && item.geometry->streamed) list.push_back(item.geometry);
    };
    collect(items);
    if (shadow_ && !id_pass_) {
        collect(shadow_->casters);
        collect(shadow_->receivers);
    }
    if (!stream_.build(list)) return;
    streamed_.clear();
    if (stream_.indices().empty()) return;
    auto& gl = *gl_;
    if (!stream_vao_) {
        gl.GenVertexArrays(1, &stream_vao_);
        gl.GenBuffers(1, &stream_vbo_);
        gl.GenBuffers(1, &stream_ibo_);
        gl.BindVertexArray(stream_vao_);
        gl.BindBuffer(GL_ARRAY_BUFFER, stream_vbo_);
        vertex_layout(gl);
        gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, stream_ibo_);
    } else {
        gl.BindVertexArray(stream_vao_);
        gl.BindBuffer(GL_ARRAY_BUFFER, stream_vbo_);
    }
    // (The whole buffers anew, once per picture: the driver gives the store
    // that is not in use any more, no draw waits for one before it.)
    gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(stream_.vertices().size()), stream_.vertices().data(), GL_STREAM_DRAW);
    gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(stream_.indices().size() * 4), stream_.indices().data(), GL_STREAM_DRAW);
    gl.BindVertexArray(0);
    for (const auto* g : list) {
        const auto* part = stream_.find(g);
        if (!part) continue;
        Mesh m;
        m.vao = stream_vao_;
        m.index_count = int(part->index_count);
        m.first_index = part->first_index;
        m.has_colors = part->has_colors;
        m.has_uvs = part->has_uvs;
        m.has_normals = part->has_normals;
        streamed_.emplace(AddressKey(g), m);
    }
}

void GlRenderer::draw(const Mesh& m) {
    gl_->BindVertexArray(m.vao);
    glDrawElements(GL_TRIANGLES, m.index_count, GL_UNSIGNED_INT, reinterpret_cast<const void*>(std::uintptr_t(m.first_index) * 4));
}

// igProjectiveShadowShader: the casters from the light into the map.
void GlRenderer::render_shadow_map() {
    auto& gl = *gl_;
    shadow_ready_ = false;
    if (!shadow_ || !shadow_->active || shadow_->casters.empty()) return;
    // Shadow quality (an option): the map with 4x / 8x the texels per side
    // and its border scaled alike, so the light box maps to the same part
    // of it (only the texel size changes; the GPU's limit caps it).
    int scale = shadow_scale(graphics_.shadow_quality);
    if (shadow_limit_ < 0) return;
    if (shadow_limit_ > 0) scale = std::min(scale, shadow_limit_);
    while (scale > 1 && std::max(shadow_->width, shadow_->height) * scale > caps_.max_texture_size) scale /= 2;
    const int map_width = shadow_->width * scale, map_height = shadow_->height * scale;
    shadow_border_ = shadow_->border * scale;
    if (!shadow_fbo_ || shadow_width_ != map_width || shadow_height_ != map_height) {
        check_gl_errors("before the shadow map");
        if (!shadow_texture_) glGenTextures(1, &shadow_texture_);
        glBindTexture(GL_TEXTURE_2D, shadow_texture_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, map_width, map_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (!shadow_fbo_) gl.GenFramebuffers(1, &shadow_fbo_);
        gl.BindFramebuffer(GL_FRAMEBUFFER, shadow_fbo_);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shadow_texture_, 0);
        const bool complete = gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
        const GLenum error = take_gl_error();
        note_gl_error(error, "making the shadow map");
        if (!complete || error) {
            // (Never the same size again in every picture: the game's own size
            // from the next one on, no shadows when that fails too.)
            if (error == GL_CONTEXT_LOST) return;
            shadow_limit_ = scale > 1 ? 1 : -1;
            shadow_width_ = shadow_height_ = 0;
            std::cerr << "renderer: no shadow map of " << map_width << " x " << map_height << ": "
                      << (scale > 1 ? "the game's own size instead\n" : "no shadows\n");
            return;
        }
        shadow_width_ = map_width;
        shadow_height_ = map_height;
    }
    // The map is about to be drawn into, and the shader has it (unit 1, bound
    // by the last picture's receivers) and the item's texture (unit 0, the map
    // right after it was made) as samplers: reading what is being drawn is
    // undefined even where no pixel uses it (OpenGL 3.3, 4.4.3).
    gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, white_texture_);
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, white_texture_);
    gl.BindFramebuffer(GL_FRAMEBUFFER, shadow_fbo_);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, shadow_width_, shadow_height_);
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // 801FD040 (0x801FD1D0): the casters go into _shadowInnerViewport, the
    // map inset by the border on every side.
    const int border = shadow_border_;
    glViewport(border, border, shadow_width_ - 2 * border, shadow_height_ - 2 * border);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gl.UseProgram(program_);
    gl.pixel_center(shadow_width_ - 2 * border, shadow_height_ - 2 * border);
    gl.Uniform1i(gl.u_shadow_pass, 1);
    gl.Uniform1i(gl.u_lighting, 0);
    gl.Uniform1i(gl.u_fog, 0);
    gl.Uniform1i(gl.u_use_tex, 0);
    gl.Uniform1i(gl.u_alpha_func, 7);
    // 801FDCCC (0x801FDD10..0x801FDD3C): _shadowColor = (f, f, f, 1) with
    // f = _shadowFactor, pushed while _useShadowFactor (default 1, never
    // serialized) is set; it is an igColorAttr (setColor, vtable +0x80), so
    // GX gets f rounded to 8 bits.
    const float shadow_grey = engine::gx_round(shadow_->factor);
    gl.Uniform4f(gl.u_modulate, shadow_grey, shadow_grey, shadow_grey, 1);
    gl.UniformMatrix4fv(gl.u_view, 1, GL_FALSE, shadow_->light_view.m.data());
    gl.UniformMatrix4fv(gl.u_proj, 1, GL_FALSE, shadow_->light_projection.m.data());
    const engine::Mat4 identity{};
    gl.UniformMatrix4fv(gl.u_tex_matrix, 1, GL_FALSE, identity.m.data());
    gl.Uniform1i(gl.u_texgen, 0);
    for (const auto& item : shadow_->casters) {
        const auto* m = mesh(item.geometry);
        if (!m || !m->index_count) continue;
        gl.UniformMatrix4fv(gl.u_model, 1, GL_FALSE, item.model.m.data());
        if (item.palette && !item.palette->empty()) {
            gl.upload_palette(*item.palette);
            gl.Uniform1i(gl.u_skinned, 1);
        } else {
            gl.Uniform1i(gl.u_skinned, 0);
        }
        // Hair and sleeves are alpha cutouts. The original proxies have
        // solid silhouettes and do not need this texture lookup.
        const auto* image = item.state.form_image;
        if (image) {
            gl.BindSampler(0, 0);
            glBindTexture(GL_TEXTURE_2D, form_texture(*image));
            gl.Uniform1i(gl.u_use_vcol, 0);
            gl.Uniform4f(gl.u_color, 1, 1, 1, 1);
            gl.Uniform1i(gl.u_use_tex, 1);
            gl.Uniform1i(gl.u_alpha_func, item.state.alpha_func);
            gl.Uniform1f(gl.u_alpha_ref, item.state.alpha_ref);
        }
        // 801FDCCC locks (801D5190) only igLightingStateAttr, igDepthStateAttr,
        // the unit-0 igTextureStateAttr, _shadowColor and the viewport; every
        // caster keeps its own blending (always added, as in the main pass)
        // and its own culling. An additive one (stagBS06 f_devl31 ring1 /
        // ring2: SRC_ALPHA, ONE) adds its grey to the white map and casts
        // nothing.
        const auto& s = item.state;
        if (s.blend_enabled) {
            glEnable(GL_BLEND);
            gl.BlendFuncSeparate(blend_factor(s.blend_src), blend_factor(s.blend_dst, true, gl.gles), GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            gl.BlendEquation(GL_FUNC_ADD);
        } else {
            glDisable(GL_BLEND);
        }
        if (s.cull_enabled) {
            glEnable(GL_CULL_FACE);
            glCullFace(s.cull_mode == 1 ? GL_FRONT : s.cull_mode == 2 ? GL_FRONT_AND_BACK : GL_BACK);
        } else {
            glDisable(GL_CULL_FACE);
        }
        draw(*m);
        if (image) {
            gl.Uniform1i(gl.u_use_tex, 0);
            gl.Uniform1i(gl.u_alpha_func, 7);
        }
    }
    gl.BindVertexArray(0);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    gl.Uniform1i(gl.u_shadow_pass, 0);
    if (static const bool trace = std::getenv("DW4_TRACE_SHADOW") != nullptr; trace && frame_ % 120 == 0) {
        std::vector<std::uint8_t> pixels(std::size_t(shadow_width_ * shadow_height_) * 4);
        glReadPixels(0, 0, shadow_width_, shadow_height_, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        std::size_t dark = 0;
        int x0 = shadow_width_, y0 = shadow_height_, x1 = -1, y1 = -1;
        for (int y = 0; y < shadow_height_; ++y)
            for (int x = 0; x < shadow_width_; ++x)
                if (pixels[std::size_t(y * shadow_width_ + x) * 4] < 255) {
                    ++dark;
                    x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
                }
        std::cerr << "shadow map: " << dark << " caster texels in x " << x0 << ".." << x1 << " y " << y0 << ".." << y1 << std::endl;
    }
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    shadow_ready_ = true;
}

// The receivers multiply the map over the opaque scene drawn so far.
void GlRenderer::render_shadow_receivers(const engine::FrameCamera& camera) {
    auto& gl = *gl_;
    if (!shadow_ready_ || shadow_->receivers.empty()) return;
    // 801FE504: the texture matrix is light view * projection * the bias
    // (0.5, 0.5) * the border matrix flt_804F8CC8 (scale (W - 2b) / W, offset
    // b / W). GL's map rows run bottom-up, so t keeps +0.5 where GX's bias
    // flips it.
    const float border = float(shadow_border_);
    const float inner_s = (float(shadow_width_) - 2.0f * border) / float(shadow_width_);
    const float inner_t = (float(shadow_height_) - 2.0f * border) / float(shadow_height_);
    engine::Mat4 bias;
    bias(0, 0) = 0.5f * inner_s;
    bias(1, 1) = 0.5f * inner_t;
    bias(3, 0) = 0.5f * inner_s + border / float(shadow_width_);
    bias(3, 1) = 0.5f * inner_t + border / float(shadow_height_);
    const auto matrix = shadow_->light_view * shadow_->light_projection * bias;
    gl.UniformMatrix4fv(gl.u_shadow_matrix, 1, GL_FALSE, matrix.m.data());
    gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, shadow_texture_);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.Uniform1i(gl.u_shadow_pass, graphics_.shadow_quality == ShadowQuality::soft ? 3 : 2);
    gl.Uniform1i(gl.u_skinned, 0);
    glEnable(GL_BLEND);
    gl.BlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_ZERO, GL_ONE);
    gl.BlendEquation(GL_FUNC_ADD);
    gl.set_depth_clamp(false);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    gl.UniformMatrix4fv(gl.u_view, 1, GL_FALSE, camera.view.m.data());
    gl.UniformMatrix4fv(gl.u_proj, 1, GL_FALSE, camera.projection.m.data());
    for (const auto& item : shadow_->receivers) {
        const auto* m = mesh(item.geometry);
        if (!m || !m->index_count) continue;
        // 801FE190 pushes the texture, colour, texture coordinate source and
        // function, the map, the texture matrix, the blend state and function
        // and a disabled alpha test, but no depth, cull or offset attribute:
        // each receiver is drawn again on its own vertices with its own depth
        // test, function, write and culling (GX has no polygon offset). A
        // decal receiver (dng307b2's boss arena emblem, 0.1 above the floor
        // and drawn first as a whole square) so writes its depth and keeps the
        // floor receiver from shading its pixels a second time, and a blended
        // item drawn later behind a receiver stays hidden (stagBS05's arena
        // receiver, y 10.2-10.8, covers the boss gate's centre tile at y
        // 10.53-10.77).
        const auto& s = item.state;
        if (s.depth_test) {
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(depth_func(s.depth_func));
        } else {
            glDisable(GL_DEPTH_TEST);
        }
        glDepthMask(s.depth_write ? GL_TRUE : GL_FALSE);
        if (s.cull_enabled) {
            glEnable(GL_CULL_FACE);
            glCullFace(s.cull_mode == 1 ? GL_FRONT : s.cull_mode == 2 ? GL_FRONT_AND_BACK : GL_BACK);
        } else {
            glDisable(GL_CULL_FACE);
        }
        gl.UniformMatrix4fv(gl.u_model, 1, GL_FALSE, item.model.m.data());
        draw(*m);
    }
    gl.BindVertexArray(0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gl.Uniform1i(gl.u_shadow_pass, 0);
}

void GlRenderer::render(const std::vector<engine::DrawItem>& items, const engine::FrameCamera& screen_camera,
                        const engine::Vec4f& clear, const Viewport& screen, const Viewport& wide, int window_width,
                        int window_height, Pass pass) {
    if (!figure_) stream_geometry(items);
    if (!id_pass_ && !figure_ && pass != Pass::shared_hud) render_shadow_map();
    draw_view<false>(items, screen_camera, clear, screen, wide, window_width, window_height, pass);
    if (!figure_ && pass != Pass::left && pass != Pass::right) end_picture();
}

#ifdef DW4_STEAMVR
void GlRenderer::prepare_vr_scene(const std::vector<engine::DrawItem>& items) {
    stream_geometry(items);
    render_shadow_map();
}

void GlRenderer::render_vr_eye(const std::vector<engine::DrawItem>& items, const engine::FrameCamera& camera,
                               const engine::Vec4f& clear, int width, int height, float eye_x_metres, const VrComfort& comfort,
                               const VrCut* cut) {
    if (width <= 0 || height <= 0 || id_pass_ || figure_) return;
    const auto hud = vr_hud(camera.projection, width, height, eye_x_metres, comfort);
    vr_cut_ = cut;
    draw_view<true>(items, camera, clear, {hud.x, hud.y, hud.width, hud.height},
                    {0, 0, width, height}, width, height, Pass::full);
    vr_cut_ = nullptr;
}
#endif

template<bool Eye>
void GlRenderer::draw_view(const std::vector<engine::DrawItem>& items, const engine::FrameCamera& screen_camera,
                           const engine::Vec4f& clear, const Viewport& screen, const Viewport& wide, int window_width,
                           int window_height, Pass pass) {
    auto& gl = *gl_;
    const bool hud = pass == Pass::shared_hud;
    const bool half = pass == Pass::left || pass == Pass::right;
    // Dev item-id pass: no blending and no multisampling (every sample of a
    // pixel gets the item's exact number), no shadow receivers.
    const bool multisample = !gl.gles && glIsEnabled(GL_MULTISAMPLE);
    if (id_pass_) {
        if (!gl.gles) glDisable(GL_MULTISAMPLE);
        glDisable(GL_DITHER);
    }
    // Widescreen: perspective projections keep their vertical field of view
    // and widen horizontally to the wide area.
    const float widen = !Eye && (half || wide.width > screen.width) ? view_x_scale(screen, wide) : 1.0f;
    auto widened = [&](engine::Mat4 projection) {
        for (int r = 0; r < 4; ++r) projection(r, 0) *= widen;
        return projection;
    };
    engine::FrameCamera camera = screen_camera;
    camera.projection = widened(screen_camera.projection);
    // A 2D item reaching every edge of the picture (fade, backdrop).
    auto full_screen = [&](const engine::DrawItem& item, const engine::Mat4& view, const engine::Mat4& projection) {
        const auto& positions = item.geometry->positions;
        if (positions.empty() || positions.size() > 64) return false;
        const auto to_ndc = item.model * view * projection;
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (const auto& p : positions) {
            const auto v = engine::transform_point(p, to_ndc);
            x0 = std::min(x0, v.x);
            x1 = std::max(x1, v.x);
            y0 = std::min(y0, v.y);
            y1 = std::max(y1, v.y);
        }
        return x0 <= -0.99f && x1 >= 0.99f && y0 <= -0.99f && y1 >= 0.99f;
    };
    bool receivers_drawn = hud;
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, window_width, window_height);
    glClearColor(0, 0, 0, 1);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    // Eye targets have no bars outside the scene. The clear below covers them completely.
    if constexpr (!Eye) {
        if (pass == Pass::full || pass == Pass::left) glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    glEnable(GL_SCISSOR_TEST);
    glScissor(wide.x, wide.y, wide.width, wide.height);
    // The GX copy clear colour each picture starts from is igClearAttr's
    // packed colour (apply 800BD7D0 -> 800EC01C), which the attribute packs
    // with 8012E1D8 (0x800BD8DC / 0x800BD924): rounded. beBkColor's float
    // setClearColor (802F29E8 -> 800EBF28) would truncate, but the clear
    // Dolphin shows is the rounded one: stagML14's 0.031 / 0.117 / 0.031
    // background is 8 / 30 / 8, not 7 / 29 / 7.
    if (id_pass_) glClearColor(0, 0, 0, 1);
    else glClearColor(engine::gx_round(clear.x), engine::gx_round(clear.y), engine::gx_round(clear.z), 1);
    if (!hud) glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gl.UseProgram(program_);
    gl.Uniform1i(gl.u_id_mode, id_pass_ ? 1 : 0);
    gl.Uniform1i(gl.u_tex, 0);
    gl.Uniform1i(gl.u_shadow_tex, 1);
    gl.Uniform1i(gl.u_shadow_pass, 0);
    gl.ActiveTexture(GL_TEXTURE0);
    const float sx = screen.width / 640.0f, sy = screen.height / 480.0f;
    if (id_pass_ || figure_) receivers_drawn = true;
    // The mip LOD bias of the texture bound (u_lod_bias: 0 for textures
    // without mip levels and those sampled with their own parameters).
    float bound_bias = 0.0f;
    gl.Uniform1f(gl.u_lod_bias, 0.0f);
    auto set_bias = [&](float bias) {
        if (bias != bound_bias) gl.Uniform1f(gl.u_lod_bias, bound_bias = bias);
    };
    std::uint32_t item_number = 0;
    // The eye pass draws many meshes from the same immutable skeleton.
    // Unit 2 is reserved for its palette. No reuse across views or frames.
    const std::vector<engine::Mat4>* eye_palette = nullptr;
    const VrHeadSkin::Mask* eye_head = nullptr;
    [[maybe_unused]] float clipping_body = 0.f;
    for (const auto& item : items) {
        const VrHeadSkin::Mask* head = nullptr;
        ++item_number;
        // All orthographic layers and explicit subwindows belong to
        // the one shared HUD. World geometry is drawn once per camera.
        if (pass != Pass::full) {
            const auto& state = item.state;
            const bool shared = state.viewport || (state.projection && (*state.projection)(2, 3) == 0.0f);
            if (shared != hud) continue;
        }
        if constexpr (Eye) {
#ifdef DW4_STEAMVR
            if (!vr_cut_ && item.owner == VrAvatar::glove_owner()) continue;
#endif
            const bool own = vr_cut_ && vr_cut_->owner && item.owner == vr_cut_->owner;
            if (own && vr_cut_->hide) continue;
            const bool body = own && !item.attachment;
            if (body) head = vr_cut_->skin.find(item);
            const float clip = body ? (head ? -vr_cut_->radius : vr_cut_->radius) : 0.f;
            if (clip != clipping_body) {
                if (clip) {
                    const auto p = vr_cut_->eye;
                    gl.Uniform4f(gl.u_vr_clip, p.x, p.y, p.z, clip);
                } else gl.Uniform4f(gl.u_vr_clip, 0, 0, 0, 0);
                clipping_body = clip;
            }
        }
        const auto* m = mesh(item.geometry);
        if (!m || !m->index_count) continue;
        const auto& s = item.state;
        if (id_pass_)
            gl.Uniform4f(gl.u_id, float(item_number & 0xFF) / 255.0f, float((item_number >> 8) & 0xFF) / 255.0f,
                         float((item_number >> 16) & 0xFF) / 255.0f, 1.0f);
        // igProjectiveShadowShader draws its receivers in a compound package
        // (801FE348 opens it with neither flag, 802062E0), which the sorter's
        // flush appends after the opaque packages and before the transparent
        // ones (Engine::render puts the blended items last).
        if (!receivers_drawn && s.blend_enabled) {
            if constexpr (Eye) if (clipping_body) gl.Uniform4f(gl.u_vr_clip, 0, 0, 0, 0);
            glViewport(wide.x, wide.y, wide.width, wide.height);
            gl.pixel_center(wide.width, wide.height);
            glScissor(wide.x, wide.y, wide.width, wide.height);
            render_shadow_receivers(camera);
            if constexpr (Eye) if (clipping_body) {
                const auto p = vr_cut_->eye;
                gl.Uniform4f(gl.u_vr_clip, p.x, p.y, p.z, clipping_body);
            }
            receivers_drawn = true;
        }
        const auto view = s.view.value_or(screen_camera.view);
        const auto authored = s.projection.value_or(screen_camera.projection);
        const bool flat = authored(2, 3) == 0.0f;
        const bool on_wide = half || ((Eye || widen != 1.0f) && !s.viewport && (!flat || full_screen(item, view, authored)));
        const auto proj = !flat && !s.viewport ? widened(authored) : authored;
        if (on_wide) {
            glViewport(wide.x, wide.y, wide.width, wide.height);
            gl.pixel_center(wide.width, wide.height);
            glScissor(wide.x, wide.y, wide.width, wide.height);
        } else if (s.viewport) {
            const auto& v = *s.viewport;
            const int x = screen.x + int(std::lround(v[0] * sx));
            const int y = screen.y + int(std::lround((480 - v[1] - v[3]) * sy));
            const int w = int(std::lround(v[2] * sx)), h = int(std::lround(v[3] * sy));
            glViewport(x, y, w, h);
            gl.pixel_center(w, h);
            glScissor(x, y, w, h);
        } else {
            glViewport(screen.x, screen.y, screen.width, screen.height);
            gl.pixel_center(screen.width, screen.height);
            glScissor(screen.x, screen.y, screen.width, screen.height);
        }
        // 2D layers (orthographic, e.g. the FONT camera with near 10) place
        // geometry in front of the near plane (item names at z -5); GX draws
        // it, so clamp depth there instead of clipping.
        gl.set_depth_clamp(proj(2, 3) == 0.0f && proj(3, 3) == 1.0f);
        if (gl.check_depth_clamp && proj(2, 3) == 0.0f && proj(3, 3) == 1.0f && item.geometry && !(item.palette && !item.palette->empty()))
            gl.check_clamp(*item.geometry, item.model * view * proj);
        gl.UniformMatrix4fv(gl.u_model, 1, GL_FALSE, item.model.m.data());
        // The modelview flush 800F805C (via 800F84EC) loads the position
        // matrix and, as the normal matrix, the transpose of its inverse:
        // PSMTXInverse 8025B5E4, PSMTXTranspose 8025B594, GXLoadNrmMtxImm
        // 802585D0. With a rotation and a uniform scale that is the
        // model's own rotation; a non-uniform scale (stage props such as
        // tower_insideShape2 at 1.5 / 1 / 1.5, or 0.84 / 0.84 / 1) tilts the
        // normals the other way than the plain matrix would. The view is a
        // rotation, so the world matrix stands in for the modelview. A
        // singular matrix fails the inverse (it returns 0 at 0x8025B650) and
        // the load is skipped: the previous normal matrix stays.
        if (engine::Mat4 inverse; engine::invert(item.model, inverse)) {
            engine::Mat4 normal;
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c) normal(r, c) = inverse(c, r);
            gl.UniformMatrix4fv(gl.u_normal, 1, GL_FALSE, normal.m.data());
            if (!Eye && !figure_) normal_matrix_ = normal;
        }
        const auto tex_matrix = s.texture_matrix.value_or(dw4::engine::Mat4{});
        gl.UniformMatrix4fv(gl.u_tex_matrix, 1, GL_FALSE, tex_matrix.m.data());
        const int texgen = s.texcoord_source == 2 && m->has_normals ? 2 : 0;
        gl.Uniform1i(gl.u_texgen, texgen);
        if (item.palette && !item.palette->empty()) {
            if (!Eye || eye_palette != item.palette.get() ||
                (eye_head != head && (!eye_head || !head || *eye_head != *head))) {
                gl.upload_palette(*item.palette, head);
                eye_palette = item.palette.get();
                eye_head = head;
            }
            gl.Uniform1i(gl.u_skinned, 1);
        } else {
            gl.Uniform1i(gl.u_skinned, 0);
        }
        gl.UniformMatrix4fv(gl.u_view, 1, GL_FALSE, view.m.data());
        gl.UniformMatrix4fv(gl.u_proj, 1, GL_FALSE, proj.m.data());
        // Constant colours reach GX as 8-bit register values (gx_color.hpp):
        // igColorAttr colours, the FADESET / FLASHSET override among them,
        // rounded like igColorAttr::setColor packs them (8012E1D8). A fade
        // at 127.54 / 255 is drawn at 128 / 255 as in the original.
        const auto color = engine::gx_round(s.color);
        gl.Uniform4f(gl.u_color, color.x, color.y, color.z, color.w);
        const auto mod = engine::gx_round(s.modulate.value_or(engine::Vec4f{1, 1, 1, 1}));
        gl.Uniform4f(gl.u_modulate, mod.x, mod.y, mod.z, mod.w);
        gl.Uniform1i(gl.u_use_vcol, m->has_colors ? 1 : 0);
        // (One of our own pictures, stat_art.hpp: no texture of the game's.)
        const bool own_art = s.texture_enabled && m->has_uvs && s.texture == &stat_art_binding();
        Texture* tex = (!own_art && s.texture_enabled && (m->has_uvs || texgen)) ? texture(s.texture) : nullptr;
        // The pack's replacement once it is on the GPU, else the game's own.
        bool replaced = false;
        const GpuTexture* gpu = tex ? resolve(*tex, *s.texture, replaced) : nullptr;
        if (!gpu) tex = nullptr;
        // The controller prompts: the font's button glyphs in each line's
        // player's pictures, the title's PRESS START in player 1's; and the
        // pictures of the stats and weapon types (presentation only).
        unsigned bound = own_art ? stat_art_texture() : gpu ? gpu->id : white_texture_;
        unsigned bound_sampler = gpu ? sampler(*tex, *gpu) : 0;
        if (s.form_image) bound = form_texture(*s.form_image);
        const PromptSplit* split = nullptr;
        unsigned split_atlas = 0;
        const bool prompts_active = prompts_ && prompts_->active();
        if (tex && !id_pass_ && (prompts_active || (stat_icons_ && stat_icons_->active()))) {
            if (glyphs_.valid && tex->key == glyph_key_) {
                split = prompt_split(item.geometry);
                // (A player on the game's own pictures: the line as it is.)
                if (split && (split_atlas = split->own_art ? stat_art_texture() : prompts_->atlas_texture(split->player)) == 0) split = nullptr;
            } else if (prompts_active && tex->title_press && prompts_->atlas_texture(0) != 0) {
                // (The variant samples with its own parameters.)
                if (const unsigned variant = title_texture(*tex, replaced ? gpu : nullptr)) {
                    bound = variant;
                    bound_sampler = 0;
                }
            }
        }
        gl.BindSampler(0, bound_sampler);
        glBindTexture(GL_TEXTURE_2D, bound);
        set_bias(gpu && bound_sampler && gpu->levels > 1 ? graphics_.lod_bias : 0.0f);
        gl.Uniform1i(gl.u_use_tex, (tex || own_art || s.form_image) ? 1 : 0);
        gl.Uniform1i(gl.u_alpha_func, s.alpha_test ? s.alpha_func : 7);
        gl.Uniform1f(gl.u_alpha_ref, s.alpha_ref);
        const bool lighting = s.lighting && m->has_normals && !s.lights.empty();
        gl.Uniform1i(gl.u_lighting, lighting ? 1 : 0);
        if (lighting) {
            // 800F6DC0 builds the GX registers in 8 bits: the ambient register
            // is emission + sum(light ambient * material ambient) (fmadds,
            // 0x800F6F30..0x800F6F40), a light's colour is light diffuse,
            // times the material diffuse unless the material colour comes
            // from the vertices (modes 2/3, mat_src VTX); each channel is
            // clamped to 1 and truncated (fctiwz of c * 255: the light
            // colours at 0x800F7228..0x800F727C, gx_trunc_light; the ambient
            // register at 0x800F7604..0x800F7678, gx_trunc). A light diffuse
            // above 1 (the lobby's 1.1) adds no more than 1.
            const auto reg = [](float v) { return engine::gx_trunc(v); };
            const auto light_reg = [](float v) { return engine::gx_trunc_light(v); };
            const engine::Vec4f tint = m->has_colors ? engine::Vec4f{1, 1, 1, 1} : s.diffuse;
            float dirs[12]{}, cols[12]{};
            engine::Vec3f ambient{s.emission.x, s.emission.y, s.emission.z};
            int count = 0;
            for (const auto* light : s.lights) {
                if (count >= 4) break;
                const engine::Attribute* attr = light;
                if (light->kind == engine::AttrKind::light_state) continue;
                ambient.x = std::fma(attr->ambient.x, s.ambient.x, ambient.x);
                ambient.y = std::fma(attr->ambient.y, s.ambient.y, ambient.y);
                ambient.z = std::fma(attr->ambient.z, s.ambient.z, ambient.z);
                dirs[count * 3] = attr->matrix(0, 0);
                dirs[count * 3 + 1] = attr->matrix(0, 1);
                dirs[count * 3 + 2] = attr->matrix(0, 2);
                cols[count * 3] = light_reg(attr->color.x * tint.x);
                cols[count * 3 + 1] = light_reg(attr->color.y * tint.y);
                cols[count * 3 + 2] = light_reg(attr->color.z * tint.z);
                ++count;
            }
            const float ambient_reg[3] = {reg(ambient.x), reg(ambient.y), reg(ambient.z)};
            gl.Uniform3fv(gl.u_light_dir, 4, dirs);
            gl.Uniform3fv(gl.u_light_col, 4, cols);
            gl.Uniform3fv(gl.u_light_ambient, 1, ambient_reg);
            gl.Uniform1i(gl.u_light_count, count);
            // The material colour channels as the flush converts them, each
            // clamped to 1 and truncated (0x800F76E0..0x800F7780; the alpha
            // goes into the ALPHA0 registers, 0x800F7788..0x800F77F0).
            const auto diffuse = engine::gx_trunc(s.diffuse);
            gl.Uniform4f(gl.u_diffuse, diffuse.x, diffuse.y, diffuse.z, diffuse.w);
        }
        const bool fog = s.fog && s.fog_params && !s.projection;
        gl.Uniform1i(gl.u_fog, fog ? 1 : 0);
        if (fog) {
            // The fog flush 800F9604 hands GXSetFog the colour as fctiwz of
            // 255 * c (0x800F9638..0x800F966C): truncated to 8 bits.
            const auto& f = s.fog_params->color;
            gl.Uniform4f(gl.u_fog_color, engine::gx_trunc_light(f.x), engine::gx_trunc_light(f.y), engine::gx_trunc_light(f.z), 1);
            gl.Uniform2f(gl.u_fog_range, s.fog_params->f0, s.fog_params->f1);
        }
        if (s.blend_enabled && !id_pass_) {
            // The GX visual context's blend flush 800F8EA8 calls
            // GXSetBlendMode(enabled ? GX_BM_BLEND : GX_BM_NONE, src, dst,
            // GX_LO_COPY): it never selects GX_BM_SUBTRACT, so every blended
            // item adds (the igBlendFunctionAttr equation is dropped, see the
            // blend_function case in scene_graph.cpp).
            glEnable(GL_BLEND);
            gl.BlendFuncSeparate(blend_factor(s.blend_src), blend_factor(s.blend_dst, true, gl.gles), GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            gl.BlendEquation(GL_FUNC_ADD);
        } else {
            glDisable(GL_BLEND);
        }
        if (s.depth_test) { glEnable(GL_DEPTH_TEST); glDepthFunc(depth_func(s.depth_func)); }
        else glDisable(GL_DEPTH_TEST);
        glDepthMask(s.depth_write ? GL_TRUE : GL_FALSE);
        // Looking through the hidden jaw can expose the inside of a
        // single-sided torso. Let its own depth-tested skin close that
        // opening in the two local eyes without drawing it a second time.
        const bool inside_body = Eye && head && s.depth_test && s.depth_write && !s.blend_enabled && s.cull_mode == 0;
        if (s.cull_enabled && !inside_body) {
            // IG_GFX_CULL_FACE_MODE (enum pairs at 0x8048F570): BACK = 0,
            // FRONT = 1; front faces wind counter-clockwise as in OpenGL.
            glEnable(GL_CULL_FACE);
            glCullFace(s.cull_mode == 1 ? GL_FRONT : s.cull_mode == 2 ? GL_FRONT_AND_BACK : GL_BACK);
        } else {
            glDisable(GL_CULL_FACE);
        }
        glColorMask(s.color_write, s.color_write, s.color_write, s.color_write);
        if (split) {
            // (The split's own buffers; the text part with the line's mesh state.)
            if (split->text_count) {
                gl.BindVertexArray(split->text_vao);
                glDrawElements(GL_TRIANGLES, split->text_count, GL_UNSIGNED_INT, nullptr);
            }
            gl.BindSampler(0, 0);
            glBindTexture(GL_TEXTURE_2D, split_atlas);
            set_bias(0.0f);
            gl.BindVertexArray(split->icon_vao);
            glDrawElements(GL_TRIANGLES, split->icon_count, GL_UNSIGNED_INT, nullptr);
            continue;
        }
        draw(*m);
    }
    gl.BindVertexArray(0);
    set_bias(0.0f);
    if constexpr (Eye) if (clipping_body) gl.Uniform4f(gl.u_vr_clip, 0, 0, 0, 0);
    if (!receivers_drawn) {
        glViewport(wide.x, wide.y, wide.width, wide.height);
        gl.pixel_center(wide.width, wide.height);
        glScissor(wide.x, wide.y, wide.width, wide.height);
        render_shadow_receivers(camera);
    }
    gl.set_depth_clamp(false);
    // (Later draws of the frame, the movie and the kept picture, sample with
    // their textures' own parameters.)
    gl.BindSampler(0, 0);
    // Sharpening (an option) over the game picture, before the menus.
    if constexpr (Eye) gl.UniformMatrix4fv(gl.u_normal, 1, GL_FALSE, normal_matrix_.m.data());
    else if (!half && !id_pass_ && !figure_ && graphics_.sharpening != Sharpening::off) sharpen(wide);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, window_width, window_height);
    if (id_pass_) {
        gl.Uniform1i(gl.u_id_mode, 0);
        if (multisample) glEnable(GL_MULTISAMPLE);
        glEnable(GL_DITHER);
    }

}

void GlRenderer::end_picture() {
    // Drop buffers of geometry not drawn for two seconds (replaced text).
    ++frame_;
    for (auto it = meshes_.begin(); it != meshes_.end();) {
        if (frame_ - it->second.last_frame > 120) {
            release(it->second);
            it = meshes_.erase(it);
        } else {
            ++it;
        }
    }
}

// ------------------------------------------------------------ the figures' pictures

namespace {
// What draw_figure and read_figure change of the context, as it was before.
struct GlState {
    explicit GlState(GlRenderer::Impl& table) : gl(table) {
        glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
        for (int i = 0; i < 3; ++i) {
            gl.ActiveTexture(GLenum(GL_TEXTURE0 + i));
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &textures[i]);
        }
        gl.ActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_SCISSOR_BOX, scissor);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
        glGetBooleanv(GL_COLOR_WRITEMASK, colours);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depths);
        glGetIntegerv(GL_DEPTH_FUNC, &depth_function);
        glGetIntegerv(GL_CULL_FACE_MODE, &cull);
        glGetIntegerv(GL_BLEND_SRC_RGB, &blend[0]);
        glGetIntegerv(GL_BLEND_DST_RGB, &blend[1]);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &blend[2]);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &blend[3]);
        glGetIntegerv(GL_BLEND_EQUATION, &blend[4]);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertices);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buffer);
        glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack);
        for (std::size_t i = 0; i < std::size(kSwitches); ++i) on[i] = switched(i) && glIsEnabled(kSwitches[i]);
    }
    ~GlState() {
        for (int i = 0; i < 3; ++i) {
            gl.ActiveTexture(GLenum(GL_TEXTURE0 + i));
            glBindTexture(GL_TEXTURE_2D, GLuint(textures[i]));
        }
        gl.BindSampler(0, GLuint(sampler));
        gl.ActiveTexture(GLenum(unit));
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, GLuint(draw));
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, GLuint(read));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glScissor(scissor[0], scissor[1], scissor[2], scissor[3]);
        glClearColor(clear[0], clear[1], clear[2], clear[3]);
        glColorMask(colours[0], colours[1], colours[2], colours[3]);
        glDepthMask(depths);
        glDepthFunc(GLenum(depth_function));
        glCullFace(GLenum(cull));
        gl.BlendFuncSeparate(GLenum(blend[0]), GLenum(blend[1]), GLenum(blend[2]), GLenum(blend[3]));
        gl.BlendEquation(GLenum(blend[4]));
        gl.UseProgram(GLuint(program));
        gl.BindVertexArray(GLuint(vertices));
        gl.BindBuffer(GL_ARRAY_BUFFER, GLuint(buffer));
        gl.BindBuffer(GL_PIXEL_PACK_BUFFER, GLuint(pack_buffer));
        glPixelStorei(GL_PACK_ALIGNMENT, pack);
        glPixelStorei(GL_UNPACK_ALIGNMENT, unpack);
        for (std::size_t i = 0; i < std::size(kSwitches); ++i) {
            if (!switched(i)) continue;
            if (on[i]) glEnable(kSwitches[i]);
            else glDisable(kSwitches[i]);
        }
    }
    GlState(const GlState&) = delete;
    GlState& operator=(const GlState&) = delete;

private:
    static constexpr GLenum kSwitches[] = {GL_SCISSOR_TEST, GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_DEPTH_CLAMP};
    // (Depth clamping is a switch only where the context has it.)
    bool switched(std::size_t i) const { return kSwitches[i] != GL_DEPTH_CLAMP || gl.native_depth_clamp; }
    GlRenderer::Impl& gl;
    GLint unit{}, textures[3]{}, sampler{}, draw{}, read{}, viewport[4]{}, scissor[4]{}, depth_function{}, cull{}, blend[5]{}, program{}, vertices{},
        buffer{}, pack_buffer{}, pack{}, unpack{};
    GLfloat clear[4]{};
    GLboolean colours[4]{}, depths{};
    bool on[std::size(kSwitches)]{};
};

void figure_sampling(GLint small, GLint large) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, small);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, large);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
} // namespace

// The framebuffer the figures are drawn into, at least this large; bound
// afterwards. (Its depth is a texture, as nothing here needs more.)
bool GlRenderer::make_figure_target(int width, int height) {
    auto& gl = *gl_;
    if (gl.figure_fbo && width <= gl.figure_width && height <= gl.figure_height) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, gl.figure_fbo);
        return true;
    }
    if (figure_limit_ && std::max(width, height) >= figure_limit_) return false;
    // (Steps of 64 pixels: a panel that grows does not make it anew each time.)
    width = std::max((width + 63) & ~63, gl.figure_width);
    height = std::max((height + 63) & ~63, gl.figure_height);
    check_gl_errors("before the figures' target");
    if (!gl.figure_colour) glGenTextures(1, &gl.figure_colour);
    glBindTexture(GL_TEXTURE_2D, gl.figure_colour);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    figure_sampling(GL_LINEAR, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    if (!gl.figure_depth) glGenTextures(1, &gl.figure_depth);
    glBindTexture(GL_TEXTURE_2D, gl.figure_depth);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    figure_sampling(GL_NEAREST, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    if (!gl.figure_fbo) gl.GenFramebuffers(1, &gl.figure_fbo);
    gl.BindFramebuffer(GL_FRAMEBUFFER, gl.figure_fbo);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gl.figure_colour, 0);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, gl.figure_depth, 0);
    const bool complete = gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    const GLenum error = take_gl_error();
    note_gl_error(error, "making the figures' target");
    if (complete && error == GL_NO_ERROR) {
        gl.figure_width = width;
        gl.figure_height = height;
        return true;
    }
    if (error != GL_CONTEXT_LOST) {
        figure_limit_ = std::max(width, height);
        std::cerr << "renderer: no picture of a figure of " << width << " x " << height << '\n';
    }
    rest_figures();
    return false;
}

void GlRenderer::make_figure_texture(FigureTexture& out, int width, int height, const std::uint8_t* rgba) {
    if (!out.id) glGenTextures(1, &out.id);
    glBindTexture(GL_TEXTURE_2D, out.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    figure_sampling(GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    gl_->GenerateMipmap(GL_TEXTURE_2D);
    out.width = width;
    out.height = height;
}

bool GlRenderer::load_figure(const std::uint8_t* rgba, int width, int height, FigureTexture& out) {
    if (!rgba || width <= 0 || height <= 0 || std::max(width, height) > std::min(kMaxFigureSide, caps_.max_texture_size)) return false;
    const GlState before(*gl_);
    gl_->ActiveTexture(GL_TEXTURE0);
    check_gl_errors("before a figure's kept picture");
    make_figure_texture(out, width, height, rgba);
    const GLenum error = take_gl_error();
    note_gl_error(error, "a figure's kept picture");
    if (error == GL_NO_ERROR) return true;
    delete_figure(out);
    return false;
}

bool GlRenderer::draw_figure(const Figure& figure, FigureTexture& out) {
    const int width = figure.width, height = figure.height, largest = std::max(width, height);
    if (!figure.items || width <= 0 || height <= 0 || largest > std::min(kMaxFigureSide, caps_.max_texture_size)) return false;
    auto& gl = *gl_;
    const GlState before(gl);
    const int finer = largest * 2 <= caps_.max_texture_size ? 2 : 1;
    const Viewport all{0, 0, width * finer, height * finer};
    gl.ActiveTexture(GL_TEXTURE0);
    gl.BindSampler(0, 0);
    if (!make_figure_target(all.width, all.height)) return false;
    {
        struct Mode {
            GlRenderer& renderer;
            bool ids;
            ~Mode() {
                renderer.figure_ = nullptr;
                renderer.id_pass_ = ids;
            }
        } mode{*this, std::exchange(id_pass_, false)};
        figure_ = &figure;
        render(*figure.items, {}, figure.clear, all, all, all.width, all.height);
    }
    // (The next picture of the window starts with the normal matrix it would
    // have found.)
    gl.UniformMatrix4fv(gl.u_normal, 1, GL_FALSE, normal_matrix_.m.data());
    // Opaque, whatever the figure's own textures left in the alpha.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    check_gl_errors("drawing a figure");
    if (!out.id || out.width != width || out.height != height) make_figure_texture(out, width, height, nullptr);
    if (!gl.figure_out_fbo) gl.GenFramebuffers(1, &gl.figure_out_fbo);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, gl.figure_out_fbo);
    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, out.id, 0);
    const bool complete = gl.CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (complete)
        gl.BlitFramebuffer(0, 0, all.width, all.height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, finer > 1 ? GL_LINEAR : GL_NEAREST);
    gl.FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, out.id);
    gl.GenerateMipmap(GL_TEXTURE_2D);
    const GLenum error = take_gl_error();
    note_gl_error(error, "a figure's picture");
    if (complete && error == GL_NO_ERROR) return true;
    if (error != GL_CONTEXT_LOST) figure_limit_ = largest * finer;
    delete_figure(out);
    return false;
}

void GlRenderer::read_figure(const FigureTexture& texture) {
    reading_figure_ = false;
    if (!texture.id) return;
    auto& gl = *gl_;
    const GlState before(gl);
    figure_read_bytes_ = std::size_t(texture.width) * std::size_t(texture.height) * 4;
    if (!gl.figure_buffer) gl.GenBuffers(1, &gl.figure_buffer);
    if (!gl.figure_out_fbo) gl.GenFramebuffers(1, &gl.figure_out_fbo);
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, gl.figure_buffer);
    gl.BufferData(GL_PIXEL_PACK_BUFFER, GLsizeiptr(figure_read_bytes_), nullptr, GL_STREAM_READ);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, gl.figure_out_fbo);
    gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture.id, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, texture.width, texture.height, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl.FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    const GLenum error = take_gl_error();
    note_gl_error(error, "reading a figure's picture");
    reading_figure_ = true;
    if (error != GL_NO_ERROR) figure_read_bytes_ = 0;
    figure_read_at_ = frame_;
}

std::optional<std::vector<std::uint8_t>> GlRenderer::figure_pixels() {
    // (Three pictures later the GPU is done with it: the buffer is mapped
    // without a wait.)
    if (reading_figure_ && figure_read_bytes_ && frame_ < figure_read_at_ + 3) return std::nullopt;
    std::vector<std::uint8_t> out;
    if (!std::exchange(reading_figure_, false) || !figure_read_bytes_) return out;
    auto& gl = *gl_;
    GLint bound = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &bound);
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, gl.figure_buffer);
    if (const void* pixels = gl.MapBufferRange(GL_PIXEL_PACK_BUFFER, 0, GLsizeiptr(figure_read_bytes_), GL_MAP_READ_BIT)) {
        const auto* first = static_cast<const std::uint8_t*>(pixels);
        out.assign(first, first + figure_read_bytes_);
        if (!gl.UnmapBuffer(GL_PIXEL_PACK_BUFFER)) out.clear(); // (its contents went meanwhile)
    }
    gl.BindBuffer(GL_PIXEL_PACK_BUFFER, GLuint(bound));
    check_gl_errors("a figure's pixels");
    return out;
}

void GlRenderer::delete_figure(FigureTexture& texture) {
    if (texture.id) glDeleteTextures(1, &texture.id);
    texture = {};
}

void GlRenderer::rest_figures() {
    auto& gl = *gl_;
    if (gl.figure_fbo) gl.DeleteFramebuffers(1, &gl.figure_fbo);
    if (gl.figure_out_fbo) gl.DeleteFramebuffers(1, &gl.figure_out_fbo);
    if (gl.figure_colour) glDeleteTextures(1, &gl.figure_colour);
    if (gl.figure_depth) glDeleteTextures(1, &gl.figure_depth);
    if (gl.figure_buffer) gl.DeleteBuffers(1, &gl.figure_buffer);
    gl.figure_fbo = gl.figure_out_fbo = gl.figure_colour = gl.figure_depth = gl.figure_buffer = 0;
    gl.figure_width = gl.figure_height = 0;
    reading_figure_ = false;
}

bool gl_tells_resets() {
    // (A few errors at most: a lost context answers GL_CONTEXT_LOST without end.)
    take_gl_error();
#ifdef SDL_PLATFORM_ANDROID
    // SDL replaces a lost EGL context and sends SDL_EVENT_RENDER_DEVICE_RESET.
    // GLES may return a non-null stub for the desktop reset query. Calling it
    // can report a spurious reset before the first frame.
    return false;
#else
    GLint strategy = -1; // (what a context that writes nothing leaves)
    glGetIntegerv(GL_RESET_NOTIFICATION_STRATEGY, &strategy);
    return tells_resets(strategy, take_gl_error());
#endif
}

bool gl_is_es() {
    const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    return version && std::string_view(version).rfind("OpenGL ES", 0) == 0;
}

} // namespace dw4::game
