/*
 * KanaStation is an experimental PlayStation Portable emulator.
 * Copyright (C) 2026  noumidev
 */

/* core/hw/ge/ge.cpp - Software rasterizer */

#include <core/hw/ge/rasterizer.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include <spdlog/spdlog.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <core/kanacore.hpp>
#include <core/hw/bus.hpp>
#include <core/hw/ge/ge.hpp>

namespace kanacore::hw::ge::rasterizer {

using namespace common;

constexpr u64 NUM_LIGHTS = 4;
constexpr u64 NUM_MORPH_WEIGHTS = 8;
constexpr u64 NUM_VIEWPORT_COORDS = 3;

constexpr const char* VTYPE_TT_NAMES[] = {
    "none", "U8", "U16", "F32",
};

constexpr const char* VTYPE_CT_NAMES[] = {
    "none"  , "N/A"     , "N/A"     , "N/A"     ,
    "RGB565", "RGBA5551", "RGBA4444", "RGBA8888",
};

constexpr const char* VTYPE_NT_NAMES[] = {
    "none", "S8", "S16", "F32",
};

constexpr const char* VTYPE_VT_NAMES[] = {
    "none", "S8", "S16", "F32",
};

constexpr const char* VTYPE_WT_NAMES[] = {
    "none", "U8", "U16", "F32",
};

constexpr const char* VTYPE_IT_NAMES[] = {
    "none", "U8", "U16", "N/A",
};

constexpr const char* PRIMITIVE_NAMES[] = {
    "Point"         , "Line"        , "Line strip", "Triangle",
    "Triangle strip", "Triangle fan", "Rectangle" , "N/A"     ,
};

constexpr const char* PATCH_PRIMITIVE_NAMES[] = {
    "Triangle", "Line", "Point", "N/A",
};

constexpr const char* TEXEL_FORMAT_NAMES[] = {
    "RGB565", "RGBA5551", "RGBA4444", "RGBA8888",
    "IDX4"  , "IDX8"    , "IDX16"   , "IDX32"   ,
    "DXT1"  , "DXT3"    , "DXT5"    , "N/A"     ,
    "N/A"   , "N/A"     , "N/A"     , "N/A"     ,
};

constexpr const char* CLUT_FORMAT_NAMES[] = {
    "RGB565", "RGBA5551", "RGBA4444", "RGBA8888",
};

constexpr const char* BLEND_FUNC_NAMES[] = {
    "Add", "Subtract", "Reverse subtract", "Min",
    "Max", "Abs"     , "N/A"             , "N/A",
};

enum TexcoordType {
    TEXCOORD_TYPE_NONE = 0,
    TEXCOORD_TYPE_FP8  = 1,
    TEXCOORD_TYPE_FP16 = 2,
    TEXCOORD_TYPE_F32  = 3,
};

enum ColorType {
    COLOR_TYPE_NONE     = 0,
    COLOR_TYPE_RGB565   = 4,
    COLOR_TYPE_RGBA5551 = 5,
    COLOR_TYPE_RGBA4444 = 6,
    COLOR_TYPE_RGBA8888 = 7,
};

enum NormalType {
    NORMAL_TYPE_NONE = 0,
    NORMAL_TYPE_FP8  = 1,
    NORMAL_TYPE_FP16 = 2,
    NORMAL_TYPE_F32  = 3,
};

enum ModcoordType {
    MODCOORD_TYPE_NONE = 0,
    MODCOORD_TYPE_FP8  = 1,
    MODCOORD_TYPE_FP16 = 2,
    MODCOORD_TYPE_F32  = 3,
};

enum WeightType {
    WEIGHT_TYPE_NONE = 0,
    WEIGHT_TYPE_FP8  = 1,
    WEIGHT_TYPE_F32  = 3,
};

enum IndexType {
    INDEX_TYPE_NONE = 0,
    INDEX_TYPE_U8   = 1,
    INDEX_TYPE_U16  = 2,
};

enum PatchPrimitive {
    PATCH_PRIMITIVE_TRIANGLE = 0,
};

enum KnotType {
    KNOT_TYPE_CLOSE_CLOSE = 0,
    KNOT_TYPE_OPEN_CLOSE  = 1,
    KNOT_TYPE_CLOSE_OPEN  = 2,
    KNOT_TYPE_OPEN_OPEN   = 3,
};

enum PrimType {
    PRIM_TYPE_POINT          = 0,
    PRIM_TYPE_LINE           = 1,
    PRIM_TYPE_LINE_STRIP     = 2,
    PRIM_TYPE_TRIANGLE       = 3,
    PRIM_TYPE_TRIANGLE_STRIP = 4,
    PRIM_TYPE_TRIANGLE_FAN   = 5,
    PRIM_TYPE_RECTANGLE      = 6,
};

enum TexelFormat {
    TEXEL_FORMAT_RGB565   = 0,
    TEXEL_FORMAT_RGBA5551 = 1,
    TEXEL_FORMAT_RGBA4444 = 2,
    TEXEL_FORMAT_RGBA8888 = 3,
    TEXEL_FORMAT_IDX4     = 4,
    TEXEL_FORMAT_IDX8     = 5,
    TEXEL_FORMAT_IDX16    = 6,
    TEXEL_FORMAT_IDX32    = 7,
    TEXEL_FORMAT_DXT1     = 8,
    TEXEL_FORMAT_DXT3     = 9,
    TEXEL_FORMAT_DXT5     = 10,
};

enum ClutFormat {
    CLUT_FORMAT_RGB565   = 0,
    CLUT_FORMAT_RGBA5551 = 1,
    CLUT_FORMAT_RGBA4444 = 2,
    CLUT_FORMAT_RGBA8888 = 3,
};

enum Test {
    TEST_NEVER         = 0,
    TEST_ALWAYS        = 1,
    TEST_EQUAL         = 2,
    TEST_NOT_EQUAL     = 3,
    TEST_LESS          = 4,
    TEST_LESS_EQUAL    = 5,
    TEST_GREATER       = 6,
    TEST_GREATER_EQUAL = 7,
};

enum BlendFunc {
    BLEND_FUNC_ADD              = 0,
    BLEND_FUNC_SUBTRACT         = 1,
    BLEND_FUNC_REVERSE_SUBTRACT = 2,
    BLEND_FUNC_MIN              = 3,
    BLEND_FUNC_MAX              = 4,
    BLEND_FUNC_ABS              = 5,
};

enum ModelColor {
    MODEL_COLOR_EMISSION = 0,
    MODEL_COLOR_AMBIENT  = 1,
    MODEL_COLOR_DIFFUSE  = 2,
    MODEL_COLOR_SPECULAR = 3,
};

struct Vertex {
    // For debugging purposes
    u32 addr;

    // Texture coordinates
    f32 s, t;
    bool has_texcoords;

    // Vertex colors
    f32 r, g, b, a;
    bool has_colors;

    f32 weights[8];
    bool has_weights;

    f32 nx, ny, nz;
    bool has_normals;

    // Model coordinates
    f32 x, y, z, w;
};

union Color {
    u32 raw;

    struct {
        u8 r;
        u8 g;
        u8 b;
        u8 a;
    };
};

union ClutColor {
    u16 half[2];
    u32 full;
};

static struct Context {
    u32 base;
    u32 vertex_addr;
    u32 index_addr;

    union {
        u32 raw;

        struct {
            u32 texcoord_type : 2;
            u32 color_type    : 3;
            u32 normal_type   : 2;
            u32 modcoord_type : 2;
            u32 weight_type   : 2;
            u32 index_type    : 2;
            u32               : 1;
            u32 num_weights   : 3;
            u32               : 1;
            u32 num_morph     : 3;
            u32               : 2;
            u32 through_mode  : 1;
            u32               : 8;
        };
    } vertex_type;

    int vertex_size;

    // The drawing region is used for culling
    struct {
        u32 sx1, sx2;
        u32 sy1, sy2;
    } region, scissor;

    // A lot of these don't do anything yet, but they give me some
    // insight as to why graphics look the way they look
    bool clipping_enable;
    bool backface_culling_enable;
    bool texture_mapping_enable;
    bool fogging_enable;
    bool stencil_test_enable;
    bool antialiasing_enable;
    bool patch_culling_enable;
    bool color_test_enable;
    bool logic_operation_enable;
    bool gouraud_shading_enable;

    bool clamp_s, clamp_t;

    u32 cull_mode;

    f32 weights[NUM_MORPH_WEIGHTS];

    struct Lighting {
        bool enable;
        Color model_colors[4];
        Color ambient_color;

        bool use_vertex_ambient;
        bool use_vertex_diffuse;
        bool use_vertex_specular;

        struct Light {
            bool enable;
            f32 x, y, z;
            f32 dx, dy, dz;
            f32 attenuation_factors[3];
            f32 convergence_factor;
            f32 cutoff_coefficient;

            Color colors[3];
        } light[NUM_LIGHTS];
    } lighting;

    struct {
        u32 u_div, v_div;

        PatchPrimitive primitive;

        bool is_ccw;
    } patch_control;

    f32 viewport_scale[NUM_VIEWPORT_COORDS], viewport_offset[NUM_VIEWPORT_COORDS];
    f32 texture_scale[2], texture_offset[2];

    f32 offset_x, offset_y;

    struct {
        u32 addr;
        u32 width;
    } framebuffer;

    struct {
        u32 addr;
        u32 width;

        u16 minz, maxz;

        bool mask;
    } depth_buffer;

    struct {
        u32 addr;
        u32 buf_width;
        u32 width;
        u32 height;
    } texture[8];

    u32 u_light, v_light;
    u32 texture_mapping_mode;
    u32 texture_format;
    bool fast_mode;

    Color tex_env_color;

    struct {
        u32 addr;
        ClutFormat format;

        // Index gen
        u32 shift;
        u32 mask;
        u32 start_addr;

        ClutColor data[256];
    } clut;

    // Pixel tests and parameters
    struct {
        bool enable;
        Test test;

        u32 ref, mask;
    } alpha_test;

    u8 alpha_mask;

    struct {
        bool enable;
        Test test;
    } depth_test;

    struct {
        bool enable;
        u32 src_input;
        u32 dst_input;
        u32 func;

        Color fixa, fixb;
    } blend_params;

    struct {
        bool use_tex_alpha;
        u32 func;
    } tex_blend_params;

    struct {
        bool enable;
        int matrix[4][4];
    } dithering;

    struct {
        struct {
            u32 addr;
            u32 width;
        } source_buffer, destination_buffer;

        u32 sx1, sx2;
        u32 sy1, sy2;
        u32 width, height;
    } transfer;

    struct {
        bool enable;

        bool color_enable;
        bool alpha_enable;
        bool depth_enable;
    } clear_mode;

    bool render_splines;
} ctx;

static std::shared_ptr<spdlog::logger> logger;

static inline int align_up(const int data, const int alignment) {
    if ((data & (alignment - 1)) != 0) {
        return (data | (alignment - 1)) + 1;
    }

    return data;
}

static int get_vertex_size() {
    // This function is pretty ugly, that needs to be fixed at some point
    int size = 0;

    bool halfword_align = false;
    bool word_align = false;

    if (!ctx.vertex_type.through_mode) {
        const u32 weight_type = ctx.vertex_type.weight_type;

        size += ((weight_type != WeightType::WEIGHT_TYPE_F32) ? weight_type : 4) * (ctx.vertex_type.num_weights + 1);

        if (weight_type == WeightType::WEIGHT_TYPE_F32) {
            word_align = true;
        }
    }

    const u32 texcoord_type = ctx.vertex_type.texcoord_type;

    if (texcoord_type != TexcoordType::TEXCOORD_TYPE_NONE) {
        if (texcoord_type == TexcoordType::TEXCOORD_TYPE_FP16) {
            size = align_up(size, sizeof(u16));

            halfword_align = true;
        } else if (texcoord_type == TexcoordType::TEXCOORD_TYPE_F32) {
            size = align_up(size, sizeof(u32));

            word_align = true;
        }

        size += 2 * ((texcoord_type != TexcoordType::TEXCOORD_TYPE_F32) ? texcoord_type : 4);
    }

    const u32 color_type = ctx.vertex_type.color_type;

    if (color_type != ColorType::COLOR_TYPE_NONE) {
        if (color_type == ColorType::COLOR_TYPE_RGBA8888) {
            size = align_up(size, sizeof(u32));

            word_align = true;
        } else {
            size = align_up(size, sizeof(u16));

            halfword_align = true;
        }

        size += (color_type == ColorType::COLOR_TYPE_RGBA8888) ? 4 : 2;
    }

    if (!ctx.vertex_type.through_mode) {
        const u32 normal_type = ctx.vertex_type.normal_type;

        if (normal_type == NormalType::NORMAL_TYPE_FP16) {
            size = align_up(size, sizeof(u16));

            halfword_align = true;
        } else if (normal_type == NormalType::NORMAL_TYPE_F32) {
            size = align_up(size, sizeof(u32));

            word_align = true;
        }

        size += 3 * ((normal_type != NormalType::NORMAL_TYPE_F32) ? normal_type : 4);
    }

    const u32 modcoord_type = ctx.vertex_type.modcoord_type;

    if (modcoord_type == ModcoordType::MODCOORD_TYPE_FP16) {
        size = align_up(size, sizeof(u16));

        halfword_align = true;
    } else if (modcoord_type == ModcoordType::MODCOORD_TYPE_F32) {
        size = align_up(size, sizeof(u32));

        word_align = true;
    }

    size += 3 * ((modcoord_type != ModcoordType::MODCOORD_TYPE_F32) ? modcoord_type : 4);

    if (word_align) {
        size = align_up(size, sizeof(u32));
    } else if (halfword_align) {
        size = align_up(size, sizeof(u16));
    }

    return size;
}

void initialize(const Configuration config) {
    logger = spdlog::stdout_color_st("Rasterizer");

    std::memset(&ctx, 0, sizeof(ctx));

    ctx.render_splines = config.render_splines;
}

void soft_reset() {
    hard_reset();
}

void hard_reset() {
    ctx.framebuffer.addr  = 0x04000000;
    ctx.depth_buffer.addr = 0x04000000;
}

void shutdown() {

}

template<typename T>
static T read(const u32 addr) {
    bus::Bus* bus = kanacore::get_sc_bus_ptr();

    return bus->read<T>(addr & 0x1FFFFFFF);
}

template<typename T>
static void write(const u32 addr, const T data) {
    bus::Bus* bus = kanacore::get_sc_bus_ptr();

    bus->write<T>(addr & 0x1FFFFFFF, data);
}

void set_base(const u32 data) {
    ctx.base = data;
}

void set_vertex_addr(const u32 data) {
    ctx.vertex_addr = data;
}

void set_index_addr(const u32 data) {
    ctx.index_addr = data;
}

void set_vertex_type(const u32 data) {
    ctx.vertex_type.raw = data;

    logger->debug(
        "New vertex type (TT: {}, CT: {}, NT: {}, VT: {}, WT: {}, IT: {}, WC: {}, MC: {}, TRU: {})",
        VTYPE_TT_NAMES[ctx.vertex_type.texcoord_type],
        VTYPE_CT_NAMES[ctx.vertex_type.color_type],
        VTYPE_NT_NAMES[ctx.vertex_type.normal_type],
        VTYPE_VT_NAMES[ctx.vertex_type.modcoord_type],
        VTYPE_WT_NAMES[ctx.vertex_type.weight_type],
        VTYPE_IT_NAMES[ctx.vertex_type.index_type],
        ctx.vertex_type.num_weights + 1,
        (ctx.vertex_type.num_morph > 0) ? ctx.vertex_type.num_morph + 1 : 0,
        (bool)ctx.vertex_type.through_mode
    );

    // Precalculate the size of a single vertex according to the new format
    ctx.vertex_size = get_vertex_size();

    logger->debug("Vertex size: {}", ctx.vertex_size);
}

void set_region_upper(const u32 data) {
    ctx.region.sx1 = data & 0x3FF;
    ctx.region.sy1 = (data >> 10) & 0x3FF;

    logger->debug(
        "New region (SX1: {}, SX2: {}, SY1: {}, SY2: {})",
        ctx.region.sx1,
        ctx.region.sx2,
        ctx.region.sy1,
        ctx.region.sy2
    );
}

void set_region_lower(const u32 data) {
    ctx.region.sx2 = data & 0x3FF;
    ctx.region.sy2 = (data >> 10) & 0x3FF;

    logger->debug(
        "New region (SX1: {}, SX2: {}, SY1: {}, SY2: {})",
        ctx.region.sx1,
        ctx.region.sx2,
        ctx.region.sy1,
        ctx.region.sy2
    );
}

void set_lighting_enable(const bool enable) {
    ctx.lighting.enable = enable;

    logger->debug("Lighting enabled: {}", enable);
}

void set_light_enable(const u32 idx, const bool enable) {
    assert(idx < NUM_LIGHTS);

    ctx.lighting.light[idx].enable = enable;

    logger->debug("Light {} enabled: {}", idx, enable);
}

void set_clipping_enable(const bool enable) {
    ctx.clipping_enable = enable;

    logger->debug("Clipping enabled: {}", enable);
}

void set_backface_culling_enable(const bool enable) {
    ctx.backface_culling_enable = enable;

    logger->debug("Backface culling enabled: {}", enable);
}

void set_texture_mapping_enable(const bool enable) {
    ctx.texture_mapping_enable = enable;

    logger->debug("Texture mapping enabled: {}", enable);
}

void set_fogging_enable(const bool enable) {
    ctx.fogging_enable = enable;

    logger->debug("Fogging enabled: {}", enable);
}

void set_dithering_enable(const bool enable) {
    ctx.dithering.enable = enable;

    logger->debug("Dithering enabled: {}", enable);
}

void set_alpha_blending_enable(const bool enable) {
    ctx.blend_params.enable = enable;

    logger->debug("Alpha blending enabled: {}", enable);
}

void set_alpha_test_enable(const bool enable) {
    ctx.alpha_test.enable = enable;

    logger->debug("Alpha test enabled: {}", enable);
}

void set_depth_test_enable(const bool enable) {
    ctx.depth_test.enable = enable;

    logger->debug("Depth test enabled: {}", enable);
}

void set_stencil_test_enable(const bool enable) {
    ctx.stencil_test_enable = enable;

    logger->debug("Stencil test enabled: {}", enable);

    // assert(!enable);
}

void set_antialiasing_enable(const bool enable) {
    ctx.antialiasing_enable = enable;

    logger->debug("Antialiasing enabled: {}", enable);
}

void set_patch_culling_enable(const bool enable) {
    ctx.patch_culling_enable = enable;

    logger->debug("Patch culling enabled: {}", enable);
}

void set_color_test_enable(const bool enable) {
    ctx.color_test_enable = enable;

    logger->debug("Color test enabled: {}", enable);

    assert(!enable);
}

void set_logic_operation_enable(const bool enable) {
    ctx.logic_operation_enable = enable;

    logger->debug("Logic operation enabled: {}", enable);

    assert(!enable);
}

void set_morph_weight(const u32 idx, const f32 data) {
    assert(idx < NUM_MORPH_WEIGHTS);

    ctx.weights[idx] = data;

    logger->debug("Morph weight {}: {}", idx, data);
}

void set_patch_division(const u32 u_div, const u32 v_div) {
    ctx.patch_control.u_div = u_div;
    ctx.patch_control.v_div = v_div;
}

void set_patch_primitive(const u32 primitive) {
    ctx.patch_control.primitive = PatchPrimitive(primitive & 3);

    logger->debug("Patch primitive: {}", PATCH_PRIMITIVE_NAMES[ctx.patch_control.primitive]);
}

void set_patch_face(const bool is_ccw) {
    ctx.patch_control.is_ccw = is_ccw;

    logger->debug("Patch is CCW: {}", is_ccw);
}

void set_viewport_scale(const u32 idx, const f32 data) {
    assert(idx < NUM_VIEWPORT_COORDS);

    ctx.viewport_scale[idx] = data;

    logger->debug("Viewport S{}: {}", (char)('X' + idx), data);
}

void set_viewport_offset(const u32 idx, const f32 data) {
    assert(idx < NUM_VIEWPORT_COORDS);

    ctx.viewport_offset[idx] = data;

    logger->debug("Viewport T{}: {}", (char)('X' + idx), data);
}

void set_texture_scale(const u32 idx, const f32 data) {
    assert(idx < 2);

    ctx.texture_scale[idx] = data;

    logger->debug("Texture {} scale: {}", (char)('U' + idx), data);
}

void set_texture_offset(const u32 idx, const f32 data) {
    assert(idx < 2);

    ctx.texture_offset[idx] = data;

    logger->debug("Texture {} offset: {}", (char)('U' + idx), data);
}

void set_offset_x(const f32 data) {
    ctx.offset_x = data;

    logger->debug("X offset: {}", data);
}

void set_offset_y(const f32 data) {
    ctx.offset_y = data;

    logger->debug("Y offset: {}", data);
}

void set_gouraud_shading_enable(const bool enable) {
    ctx.gouraud_shading_enable = enable;

    logger->debug("Gouraud shading enabled: {}", enable);
}

void set_model_color(const u32 idx, const u32 data) {
    constexpr const char* MODEL_COLOR_NAMES[] = {
        "Emission", "Ambient", "Diffuse", "Specular",
    };

    assert(idx <= ModelColor::MODEL_COLOR_SPECULAR);

    Color& model_color = ctx.lighting.model_colors[idx];

    model_color.raw &= ~0xFFFFFF;
    model_color.raw |= data;

    logger->debug("Model {} color: {:08X}", MODEL_COLOR_NAMES[idx], model_color.raw);
}

void set_model_alpha(const u32 data) {
    Color& model_color = ctx.lighting.model_colors[ModelColor::MODEL_COLOR_AMBIENT];

    model_color.a = data;

    logger->debug("Model Ambient alpha: {:02X}", model_color.a);
}

void set_ambient_color(const u32 data) {
    Color& ambient_color = ctx.lighting.ambient_color;

    ambient_color.raw &= ~0xFFFFFF;
    ambient_color.raw |= data;

    logger->debug("Global Ambient color: {:08X}", ambient_color.raw);
}

void set_ambient_alpha(const u32 data) {
    Color& ambient_color = ctx.lighting.ambient_color;

    ambient_color.a = data;

    logger->debug("Global Ambient alpha: {:02X}", ambient_color.a);
}

void set_light_vector(const u32 light_idx, const u32 idx, const f32 data) {
    assert(light_idx < NUM_LIGHTS);
    assert(idx < 3);

    auto& light = ctx.lighting.light[light_idx];

    switch (idx) {
        case 0:
            light.x = data;
            break;
        case 1:
            light.y = data;
            break;
        case 2:
            light.z = data;
            break;
    }
}

void set_light_direction(const u32 light_idx, const u32 idx, const f32 data) {
    assert(light_idx < NUM_LIGHTS);
    assert(idx < 3);

    auto& light = ctx.lighting.light[light_idx];

    switch (idx) {
        case 0:
            light.dx = data;
            break;
        case 1:
            light.dy = data;
            break;
        case 2:
            light.dz = data;
            break;
    }
}

void set_light_attenuation_factor(const u32 light_idx, const u32 idx, const f32 data) {
    assert(light_idx < NUM_LIGHTS);
    assert(idx < 3);

    auto& light = ctx.lighting.light[light_idx];

    light.attenuation_factors[idx] = data;
}

void set_light_convergence_factor(const u32 light_idx, const f32 data) {
    assert(light_idx < NUM_LIGHTS);

    auto& light = ctx.lighting.light[light_idx];

    light.convergence_factor = data;
}

void set_light_cutoff_coefficient(const u32 light_idx, const f32 data) {
    assert(light_idx < NUM_LIGHTS);

    auto& light = ctx.lighting.light[light_idx];

    light.cutoff_coefficient = data;
}

void set_light_color(const u32 light_idx, const u32 idx, const u32 data) {
    constexpr const char* LIGHT_COLOR_NAMES[] = {
        "Ambient", "Diffuse", "Specular",
    };

    assert(idx < 3);

    Color& light_color = ctx.lighting.light[light_idx].colors[idx];

    light_color.raw = data;

    logger->debug("Light {} {} color: {:08X}", light_idx, LIGHT_COLOR_NAMES[idx], light_color.raw);
}

void set_cull_mode(const u32 cull_mode) {
    ctx.cull_mode = cull_mode;
}

void set_framebuffer_base(const u32 addr_lo) {
    u32& addr = ctx.framebuffer.addr;

    addr &= ~0xFFFFFF;
    addr |= addr_lo & ~0x1FFF;

    logger->debug("Framebuffer address: {:08X}", addr);
}

void set_framebuffer_width(const u32 width) {
    if (width == 0) {
        // On boot, all GE regs are cleared to 0. We ignore this here
        return;
    }

    assert((width >= 64) && (width <= 1024));

    auto& framebuffer = ctx.framebuffer;

    u32& addr = framebuffer.addr;

    // The XMB never sets the high byte, so the framebuffer is presumably always
    // in EDRAM
    addr |= 0x04000000;

    framebuffer.width = width;

    logger->debug("Framebuffer address: {:08X}", addr);
    logger->debug("Framebuffer width: {}", framebuffer.width);
}

void set_depth_buffer_base(const u32 addr_lo) {
    assert((addr_lo & 0x1FFF) == 0);

    u32& addr = ctx.depth_buffer.addr;

    addr &= ~0xFFFFFF;
    addr |= addr_lo;

    logger->debug("Depth buffer address: {:08X}", addr);
}

void set_depth_buffer_width(const u32 width) {
    if (width == 0) {
        // On boot, all GE regs are cleared to 0. We ignore this here
        return;
    }

    assert((width >= 64) && (width <= 1024));

    auto& depth_buffer = ctx.depth_buffer;

    u32& addr = depth_buffer.addr;

    // The XMB never sets the high byte, so the depth buffer is presumably always
    // in EDRAM
    addr |= 0x04000000;

    depth_buffer.width = width;

    logger->debug("Depth buffer address: {:08X}", addr);
    logger->debug("Depth buffer width: {}", depth_buffer.width);
}

void set_texture_base(const u32 idx, const u32 addr_lo) {
    assert(idx < 8);

    u32& addr = ctx.texture[idx].addr;

    addr &= ~0xFFFFFF;
    addr |= addr_lo;

    logger->debug("Texture {} address: {:08X}", idx, addr);
}

void set_texture_buffer_width(const u32 idx, const u32 addr_hi, const u32 width) {
    assert(idx < 8);

    auto& texture = ctx.texture[idx];

    u32& addr = texture.addr;

    addr &= ~0xFF000000;
    addr |= addr_hi;

    texture.buf_width = width;

    logger->debug("Texture {} address: {:08X}", idx, addr);
    logger->debug("Texture {} buffer width: {}", idx, texture.buf_width);
}

void set_clut_base_lo(const u32 addr_lo) {
    u32& addr = ctx.clut.addr;

    addr &= ~0xFFFFFF;
    addr |= addr_lo;

    logger->debug("Color LUT address; {:08X}", addr);
}

void set_clut_base_hi(const u32 addr_hi) {
    u32& addr = ctx.clut.addr;

    addr &= ~0xFF000000;
    addr |= addr_hi;

    logger->debug("Color LUT address; {:08X}", addr);
}

void set_source_buffer_base(const u32 addr_lo) {
    u32& addr = ctx.transfer.source_buffer.addr;

    addr &= ~0xFFFFFF;
    addr |= addr_lo & ~0xF;

    logger->debug("Source buffer address: {:08X}", addr);
}

void set_source_buffer_width(const u32 addr_hi, const u32 width) {
    if (width == 0) {
        // On boot, all GE regs are cleared to 0. We ignore this here
        return;
    }

    assert((width >= 8) && (width <= 1024));

    auto& source_buffer = ctx.transfer.source_buffer;

    u32& addr = source_buffer.addr;

    addr &= ~0xFF000000;
    addr |= addr_hi;

    source_buffer.width = width;

    logger->debug("Source buffer address: {:08X}", addr);
    logger->debug("Source buffer width: {}", source_buffer.width);
}

void set_destination_buffer_base(const u32 addr_lo) {
    u32& addr = ctx.transfer.destination_buffer.addr;

    addr &= ~0xFFFFFF;
    addr |= addr_lo & ~0xF;

    logger->debug("Destination buffer address: {:08X}", addr);
}

void set_destination_buffer_width(const u32 addr_hi, const u32 width) {
    if (width == 0) {
        // On boot, all GE regs are cleared to 0. We ignore this here
        return;
    }

    assert((width >= 8) && (width <= 1024));

    auto& destination_buffer = ctx.transfer.destination_buffer;

    u32& addr = destination_buffer.addr;

    addr &= ~0xFF000000;
    addr |= addr_hi;

    destination_buffer.width = width;

    logger->debug("Destination buffer address: {:08X}", addr);
    logger->debug("Destination buffer width: {}", destination_buffer.width);
}

void set_texture_size(const u32 idx, const u32 width, const u32 height) {
    assert(idx < 8);
    assert((width <= 9) && (height <= 9));

    auto& texture = ctx.texture[idx];

    texture.width  = 1 << width;
    texture.height = 1 << height;

    logger->debug("Texture {} dimensions: ({}, {})", idx, texture.width, texture.height);
}

void set_shade_mapping(const u32 u_light, const u32 v_light) {
    ctx.u_light = u_light;
    ctx.v_light = v_light;
}

void set_texture_mapping_mode(const u32 mode) {
    ctx.texture_mapping_mode = mode;
}

void set_texture_format(const u32 format) {
    ctx.texture_format = format;

    logger->debug("Texture format: {}", format);
}

void set_fast_mode(const bool enable) {
    ctx.fast_mode = enable;
}

void load_clut(const u32 num_palettes) {
    if (num_palettes == 0) {
        return;
    }

    auto& clut = ctx.clut;

    const bool is_full_color = clut.format == ClutFormat::CLUT_FORMAT_RGBA8888;

    u32 clut_addr = clut.addr;

    // Not exactly sure if this is how the CLUT is supposed to work,
    // but the colors *have* to be occupying the same space in palette memory, so
    // full[0] is half[0] and half[1], and so on...?
    for (u32 palette = 0; palette < num_palettes; palette++) {
        for (u32 i = 0; i < 8; i++) {
            if (is_full_color) {
                clut.data[8 * palette + i].full = read<u32>(clut_addr + sizeof(u32) * i);
            } else {
                clut.data[8 * palette + i].half[0] = read<u16>(clut_addr + sizeof(u32) * i + 0);
                clut.data[8 * palette + i].half[1] = read<u16>(clut_addr + sizeof(u32) * i + 2);
            }
        }

        clut_addr += 0x20;
    }
}

void set_clut(const u32 data) {
    auto& clut = ctx.clut;

    clut.format = (ClutFormat)(data & 3);

    clut.shift = (data >> 2) & 0x1F;
    clut.mask  = (data >> 8) & 0xFF;
    clut.start_addr = (data >> 16) & 0x1F;

    logger->debug(
        "Color LUT format: {}, shift: {}, mask: {:02X}, start address: {}",
        CLUT_FORMAT_NAMES[clut.format],
        clut.shift,
        clut.mask,
        clut.start_addr << 4
    );
}

void set_texture_wrap_mode(const bool clamp_s, const bool clamp_t) {
    ctx.clamp_s = clamp_s;
    ctx.clamp_t = clamp_t;
}

void set_texture_blend_params(const u32 data) {
    auto& blend_params = ctx.tex_blend_params;

    blend_params.func = data & 7;
    blend_params.use_tex_alpha = (data & 0x100) != 0;
}

void set_texture_env_color(const u32 data) {
    ctx.tex_env_color.r = (data >>  0) & 0xFF;
    ctx.tex_env_color.g = (data >>  8) & 0xFF;
    ctx.tex_env_color.b = (data >> 16) & 0xFF;
}

void set_clear_mode(const u32 data) {
    auto &clear_mode = ctx.clear_mode;

    clear_mode.enable = (data & 1) != 0;

    clear_mode.color_enable = ((data >>  8) & 1) != 0;
    clear_mode.alpha_enable = ((data >>  9) & 1) != 0;
    clear_mode.depth_enable = ((data >> 10) & 1) != 0;

    logger->debug(
        "Clear mode: {} (CEN: {}, AEN: {}, ZEN: {})",
        clear_mode.enable,
        clear_mode.color_enable, clear_mode.alpha_enable, clear_mode.depth_enable
    );
}

void set_scissor_upper(const u32 data) {
    ctx.scissor.sx1 = data & 0x3FF;
    ctx.scissor.sy1 = (data >> 10) & 0x3FF;

    logger->debug(
        "New scissor (SX1: {}, SX2: {}, SY1: {}, SY2: {})",
        ctx.scissor.sx1,
        ctx.scissor.sx2,
        ctx.scissor.sy1,
        ctx.scissor.sy2
    );
}

void set_scissor_lower(const u32 data) {
    ctx.scissor.sx2 = data & 0x3FF;
    ctx.scissor.sy2 = (data >> 10) & 0x3FF;

    logger->debug(
        "New scissor (SX1: {}, SX2: {}, SY1: {}, SY2: {})",
        ctx.scissor.sx1,
        ctx.scissor.sx2,
        ctx.scissor.sy1,
        ctx.scissor.sy2
    );
}

void set_minimum_depth(const u16 minz) {
    ctx.depth_buffer.minz = minz;

    logger->debug("Minimum depth: {}", minz);
}

void set_maximum_depth(const u16 maxz) {
    ctx.depth_buffer.maxz = maxz;

    logger->debug("Maximum depth: {}", maxz);
}

void set_alpha_test(const u32 data) {
    ctx.alpha_test.test = (Test)(data & 7);
    ctx.alpha_test.ref  = (data >>  8) & 0xFF;
    ctx.alpha_test.mask = (data >> 16) & 0xFF;
}

void set_depth_test(const u32 data) {
    assert(data < 8);

    ctx.depth_test.test = (Test)data;
}

void set_blend_params(const u32 data) {
    auto& blend_params = ctx.blend_params;

    const u32 func = (data >> 8) & 7;

    assert(func <= BlendFunc::BLEND_FUNC_ABS);

    blend_params.src_input = (data >> 0) & 0xF;
    blend_params.dst_input = (data >> 4) & 0xF;
    blend_params.func = (BlendFunc)func;
}

void set_fixed_color_a(const u32 data) {
    Color& fixa = ctx.blend_params.fixa;

    fixa.raw = data;
    fixa.a = 0xFF;
}

void set_fixed_color_b(const u32 data) {
    Color& fixb = ctx.blend_params.fixb;

    fixb.raw = data;
    fixb.a = 0xFF;
}

void set_dither_matrix(const u32 idx, const u32 data) {
    assert(idx < 4);

    auto& matrix = ctx.dithering.matrix;

    matrix[0][idx] = ((int)data << 28) >> 28;
    matrix[1][idx] = ((int)data << 24) >> 28;
    matrix[2][idx] = ((int)data << 20) >> 28;
    matrix[3][idx] = ((int)data << 16) >> 28;
}

void set_depth_mask_enable(const bool enable) {
    ctx.depth_buffer.mask = enable;
}

void set_color_mask(const u32 data) {
    assert(data == 0);

    logger->debug("Color mask: {:06X}", data);
}

void set_alpha_mask(const u32 data) {
    logger->debug("Alpha mask: {:02X}", data);

    ctx.alpha_mask = data;
}

void start_transfer(const bool is_full_color) {
    assert(is_full_color);

    auto& transfer = ctx.transfer;

    auto& src_buffer = transfer.source_buffer;
    auto& dst_buffer = transfer.destination_buffer;

    for (u32 y = 0; y <= transfer.height; y++) {
        for (u32 x = 0; x <= transfer.width; x++) {
            write<u32>(
                dst_buffer.addr + sizeof(u32) * ((transfer.sy2 + y) * dst_buffer.width + (transfer.sx2 + x)),
                read<u32>(
                    src_buffer.addr + sizeof(u32) * ((transfer.sy1 + y) * src_buffer.width + (transfer.sx1 + x))
                )
            );
        }
    }
}

void set_source_buffer_start(const u32 data) {
    auto &transfer = ctx.transfer;

    transfer.sx1 = (data >>  0) & 0x3FF;
    transfer.sy1 = (data >> 10) & 0x3FF;
}

void set_destination_buffer_start(const u32 data) {
    auto &transfer = ctx.transfer;

    transfer.sx2 = (data >>  0) & 0x3FF;
    transfer.sy2 = (data >> 10) & 0x3FF;
}

void set_transfer_size(const u32 data) {
    auto &transfer = ctx.transfer;

    transfer.width  = (data >>  0) & 0x3FF;
    transfer.height = (data >> 10) & 0x3FF;
}

u32 get_base() {
    return ctx.base;
}

u32 get_vertex_addr() {
    return ctx.vertex_addr;
}

u32 get_index_addr() {
    return ctx.index_addr;
}

static void transform_3d(std::vector<Vertex>& vertices, const f32* matrix) {
    for (Vertex& vertex : vertices) {
        const f32 w[3] = {
            matrix[0] * vertex.x + matrix[3] * vertex.y + matrix[6] * vertex.z,
            matrix[1] * vertex.x + matrix[4] * vertex.y + matrix[7] * vertex.z,
            matrix[2] * vertex.x + matrix[5] * vertex.y + matrix[8] * vertex.z,
        };

        vertex.x = w[0] + matrix[9];
        vertex.y = w[1] + matrix[10];
        vertex.z = w[2] + matrix[11];
    }
}

static void transform_bone(std::vector<Vertex>& vertices) {
    for (Vertex& vertex : vertices) {
        f32 x = 0;
        f32 y = 0;
        f32 z = 0;
    
        for (u32 i = 0; i <= ctx.vertex_type.num_weights; i++) {
            const f32* matrix = ge::get_bone_matrix(i);

            const f32 w[3] = {
                matrix[0] * vertex.x + matrix[3] * vertex.y + matrix[6] * vertex.z,
                matrix[1] * vertex.x + matrix[4] * vertex.y + matrix[7] * vertex.z,
                matrix[2] * vertex.x + matrix[5] * vertex.y + matrix[8] * vertex.z,
            };

            x += vertex.weights[i] * (w[0] + matrix[9 ]);
            y += vertex.weights[i] * (w[1] + matrix[10]);
            z += vertex.weights[i] * (w[2] + matrix[11]);
        }

        vertex.x = x;
        vertex.y = y;
        vertex.z = z;
    }
}

static void transform_4d(Vertex& vertex, const f32* matrix) {
    const f32 w[4] = {
        matrix[0] * vertex.x + matrix[4] * vertex.y + matrix[8 ] * vertex.z + matrix[12],
        matrix[1] * vertex.x + matrix[5] * vertex.y + matrix[9 ] * vertex.z + matrix[13],
        matrix[2] * vertex.x + matrix[6] * vertex.y + matrix[10] * vertex.z + matrix[14],
        matrix[3] * vertex.x + matrix[7] * vertex.y + matrix[11] * vertex.z + matrix[15],
    };

    vertex.x = w[0];
    vertex.y = w[1];
    vertex.z = w[2];
    vertex.w = w[3];
}

static void viewport_transform(Vertex& vertex) {
    const f32 w = vertex.w;

    vertex.x = ctx.viewport_scale[0] * vertex.x / w + ctx.viewport_offset[0];
    vertex.y = ctx.viewport_scale[1] * vertex.y / w + ctx.viewport_offset[1];
    vertex.z = ctx.viewport_scale[2] * vertex.z / w + ctx.viewport_offset[2];
}

static void screen_transform(Vertex& vertex) {
    vertex.x -= ctx.offset_x;
    vertex.y -= ctx.offset_y;
}

// Blending/lighting helpers

static inline u8 color_clamp(const int color) {
    if (color > 255) {
        return 255;
    } else if (color < 0) {
        return 0;
    }

    return (u8)color;
}

static inline Color color_add(const Color src_color, const Color dst_color) {
    return Color {
        .r = color_clamp((int)src_color.r + (int)dst_color.r),
        .g = color_clamp((int)src_color.g + (int)dst_color.g),
        .b = color_clamp((int)src_color.b + (int)dst_color.b),
        .a = color_clamp((int)src_color.a + (int)dst_color.a),
    };
}

static inline u8 color_add(const int src_color, const int dst_color) {
    return color_clamp(src_color + dst_color);
}

static inline Color color_subtract(const Color src_color, const Color dst_color) {
    return Color {
        .r = color_clamp((int)src_color.r - (int)dst_color.r),
        .g = color_clamp((int)src_color.g - (int)dst_color.g),
        .b = color_clamp((int)src_color.b - (int)dst_color.b),
        .a = color_clamp((int)src_color.a - (int)dst_color.a),
    };
}

static inline Color color_multiply(const Color src_color, const Color dst_color) {
    return Color {
        .r = (u8)(((int)src_color.r * (int)dst_color.r) / 255),
        .g = (u8)(((int)src_color.g * (int)dst_color.g) / 255),
        .b = (u8)(((int)src_color.b * (int)dst_color.b) / 255),
        .a = (u8)(((int)src_color.a * (int)dst_color.a) / 255),
    };
}

static inline u8 color_multiply(const int src_color, const int dst_color) {
    return (src_color * dst_color) / 255;
}

static void calculate_lighting(Vertex& vertex) {
    auto& lighting = ctx.lighting;

    Color final_color, vertex_color{ .r = (u8)vertex.r, .g = (u8)vertex.g, .b = (u8)vertex.b, .a = (u8)vertex.a };

    if (lighting.enable) {
        // Set color to model emission color + global ambient
        final_color = color_add(lighting.model_colors[ModelColor::MODEL_COLOR_EMISSION], color_multiply(lighting.model_colors[ModelColor::MODEL_COLOR_AMBIENT], lighting.ambient_color));

        // The rest is a big TODO...
    } else {
        final_color = vertex_color;
    }

    vertex.r = final_color.r;
    vertex.g = final_color.g;
    vertex.b = final_color.b;
    vertex.a = final_color.a;
}

template<int size>
static inline f32 get_scale_factor() {
    if (ctx.vertex_type.through_mode) {
        return 1.0F;
    }

    if constexpr (size == 1) {
        return 128.0F;
    }

    return 32768.0F;
}

static Vertex fetch_vertex(u32 addr) {
    assert(ctx.vertex_type.modcoord_type != ModcoordType::MODCOORD_TYPE_NONE);

    Vertex vertex{ .addr = addr };

    const bool through_mode = ctx.vertex_type.through_mode;

    if (!through_mode) {
        // Only fetch weights in Normal mode
        const u32 weight_type = ctx.vertex_type.weight_type;

        vertex.has_weights = weight_type != WeightType::WEIGHT_TYPE_NONE;

        switch (weight_type) {
            case WeightType::WEIGHT_TYPE_NONE:
                break;
            case WeightType::WEIGHT_TYPE_FP8: {
                for (u32 i = 0; i <= ctx.vertex_type.num_weights; i++) {
                    // We always scale this since skinning isn't performed in Through mode
                    vertex.weights[i] = (f32)read<u8>(addr + i) / 128.0;

                    addr += sizeof(u8);
                }
                break;
            }
            case WeightType::WEIGHT_TYPE_F32: {
                addr = align_up(addr, 4);

                for (u32 i = 0; i <= ctx.vertex_type.num_weights; i++) {
                    vertex.weights[i] = from_u32(read<u32>(addr));

                    addr += sizeof(f32);
                }
                break;
            }
            default:
                logger->error("Unimplemented weight type {}", VTYPE_WT_NAMES[weight_type]);
                exit(1);
        }
    }

    const u32 texcoord_type = ctx.vertex_type.texcoord_type;

    vertex.has_texcoords = texcoord_type != TexcoordType::TEXCOORD_TYPE_NONE;

    switch (texcoord_type) {
        case TexcoordType::TEXCOORD_TYPE_NONE:
            break;
        case TexcoordType::TEXCOORD_TYPE_FP8:
            vertex.s = (f32)read<u8>(addr + 0) / get_scale_factor<sizeof(u8)>();
            vertex.t = (f32)read<u8>(addr + 1) / get_scale_factor<sizeof(u8)>();

            addr += 2 * sizeof(u8);
            break;
        case TexcoordType::TEXCOORD_TYPE_FP16:
            addr = align_up(addr, 2);

            vertex.s = (f32)(u16)read<u16>(addr + 0) / get_scale_factor<sizeof(u16)>();
            vertex.t = (f32)(u16)read<u16>(addr + 2) / get_scale_factor<sizeof(u16)>();

            addr += 2 * sizeof(u16);
            break;
        case TexcoordType::TEXCOORD_TYPE_F32:
            addr = align_up(addr, 4);

            vertex.s = from_u32(read<u32>(addr + 0));
            vertex.t = from_u32(read<u32>(addr + 4));

            addr += 2 * sizeof(f32);
            break;
        default:
            logger->error("Unimplemented texcoord type {}", VTYPE_TT_NAMES[texcoord_type]);
            exit(1);
    }

    const u32 color_type = ctx.vertex_type.color_type;

    vertex.has_colors = color_type != ColorType::COLOR_TYPE_NONE;

    switch (color_type) {
        case ColorType::COLOR_TYPE_NONE:
            vertex.has_colors = false;
            break;
        case ColorType::COLOR_TYPE_RGB565: {
            addr = align_up(addr, 2);

            const u16 color = read<u16>(addr);

            const u8 b = (color >> 11) & 0x1F;
            const u8 g = (color >>  5) & 0x3F;
            const u8 r = (color >>  0) & 0x1F;

            vertex.a = 0;
            vertex.b = (b << 3) | (b >> 2);
            vertex.g = (g << 2) | (g >> 4);
            vertex.r = (r << 3) | (r >> 2);
            
            addr += sizeof(u16);
            break;
        }
        case ColorType::COLOR_TYPE_RGBA5551: {
            addr = align_up(addr, 2);

            const u16 color = read<u16>(addr);

            const u8 b = (color >> 10) & 0x1F;
            const u8 g = (color >>  5) & 0x1F;
            const u8 r = (color >>  0) & 0x1F;

            vertex.a = 0xFF * (color >> 15);
            vertex.b = (b << 3) | (b >> 2);
            vertex.g = (g << 3) | (g >> 2);
            vertex.r = (r << 3) | (r >> 2);
            
            addr += sizeof(u16);
            break;
        }
        case ColorType::COLOR_TYPE_RGBA8888: {
            addr = align_up(addr, 4);

            const u32 color = read<u32>(addr);

            vertex.a = (color >> 24) & 0xFF;
            vertex.b = (color >> 16) & 0xFF;
            vertex.g = (color >>  8) & 0xFF;
            vertex.r = (color >>  0) & 0xFF;

            addr += sizeof(u32);
            break;
        }
        default:
            logger->error("Unimplemented color type {}", VTYPE_CT_NAMES[color_type]);
            exit(1);
    }

    if (!through_mode) {
        // Only fetch normals in Normal mode
        const u32 normal_type = ctx.vertex_type.normal_type;

        vertex.has_normals = normal_type != NormalType::NORMAL_TYPE_NONE;

        switch (normal_type) {
            case NormalType::NORMAL_TYPE_NONE:
                break;
            case NormalType::NORMAL_TYPE_FP8:
                vertex.nx = (f32)(i8)read<u8>(addr + 0) / 128.0;
                vertex.ny = (f32)(i8)read<u8>(addr + 1) / 128.0;
                vertex.nz = (f32)(i8)read<u8>(addr + 2) / 128.0;

                addr += 3 * sizeof(u8);
                break;
            case NormalType::NORMAL_TYPE_F32:
                addr = align_up(addr, 4);

                vertex.nx = from_u32(read<u32>(addr + 0));
                vertex.ny = from_u32(read<u32>(addr + 4));
                vertex.nz = from_u32(read<u32>(addr + 8));

                addr += 3 * sizeof(f32);
                break;
            default:
                logger->error("Unimplemented normal type {}", VTYPE_NT_NAMES[normal_type]);
                exit(1);
        }
    }

    const u32 modcoord_type = ctx.vertex_type.modcoord_type;

    switch (modcoord_type) {
        case ModcoordType::MODCOORD_TYPE_FP8:
            vertex.x = (f32)(i8)read<u8>(addr + 0) / get_scale_factor<sizeof(u8)>();
            vertex.y = (f32)(i8)read<u8>(addr + 1) / get_scale_factor<sizeof(u8)>();
            vertex.z = (f32)(i8)read<u8>(addr + 2) / get_scale_factor<sizeof(u8)>();

            addr += 3 * sizeof(u8);
            break;
        case ModcoordType::MODCOORD_TYPE_FP16:
            addr = align_up(addr, 2);

            vertex.x = (f32)(i16)read<u16>(addr + 0) / get_scale_factor<sizeof(u16)>();
            vertex.y = (f32)(i16)read<u16>(addr + 2) / get_scale_factor<sizeof(u16)>();

            if (through_mode) {
                vertex.z = (f32)read<u16>(addr + 4) / get_scale_factor<sizeof(u16)>();
            } else {
                vertex.z = (f32)(i16)read<u16>(addr + 4) / get_scale_factor<sizeof(u16)>();
            }
            break;
        case ModcoordType::MODCOORD_TYPE_F32:
            addr = align_up(addr, 4);

            vertex.x = from_u32(read<u32>(addr + 0));
            vertex.y = from_u32(read<u32>(addr + 4));
            vertex.z = from_u32(read<u32>(addr + 8));
            break;
        default:
            logger->error("Unimplemented modcoord type {}", VTYPE_VT_NAMES[modcoord_type]);
            exit(1);
    }

    return vertex;
}

static inline f32 vec3_length(const f32 x, const f32 y, const f32 z) {
    return std::sqrtf(x * x + y * y + z * z);
}

static f32 get_shade_intensity(
    const Context::Lighting::Light& light, 
    const f32 nx, const f32 ny, const f32 nz, 
    const f32 n_length
) {
    const f32 lv_length = vec3_length(light.x, light.y, light.z);

    if ((n_length == 0) || (lv_length == 0)) {
        return 0;
    }

    const f32 dot = (light.x * nx + light.y * ny + light.z * nz);
    const f32 intensity = dot / (lv_length * n_length);

    return intensity;
}

static void get_shade_coords(Vertex& vertex) {
    const auto& u_light = ctx.lighting.light[ctx.u_light];
    const auto& v_light = ctx.lighting.light[ctx.v_light];

    const f32 nx = vertex.nx;
    const f32 ny = vertex.ny;
    const f32 nz = vertex.nz;
    const f32 n_length = vec3_length(nx, ny, nz);

    const f32 pu = get_shade_intensity(u_light, nx, ny, nz, n_length);
    const f32 pv = get_shade_intensity(v_light, nx, ny, nz, n_length);

    vertex.s = (pu + 1) * 0.5;
    vertex.t = (pv + 1) * 0.5;
}

enum Outcode {
    OUTCODE_LEFT   = 1 << 0,
    OUTCODE_RIGHT  = 1 << 1,
    OUTCODE_BOTTOM = 1 << 2,
    OUTCODE_TOP    = 1 << 3,
    OUTCODE_NEAR   = 1 << 4,
};

static inline u32 get_outcode(const Vertex& vertex) {
    u32 outcode = 0;

    if (vertex.x < -vertex.w) {
        outcode |= Outcode::OUTCODE_LEFT;
    }

    if (vertex.x > vertex.w) {
        outcode |= Outcode::OUTCODE_RIGHT;
    }

    if (vertex.y < -vertex.w) {
        outcode |= Outcode::OUTCODE_BOTTOM;
    }

    if (vertex.y > vertex.w) {
        outcode |= Outcode::OUTCODE_TOP;
    }

    if (vertex.z < -vertex.w) {
        outcode |= Outcode::OUTCODE_NEAR;
    }

    return outcode;
}

static void transform_geometry(std::vector<Vertex>& vertices) {
    if (ctx.vertex_type.through_mode) {
        return;
    }

    transform_3d(vertices, ge::get_world_matrix());
    transform_3d(vertices, ge::get_view_matrix());

    // End transforms here so we can perform near clipping in view space
}

static Vertex interpolate_vertex(const Vertex& a, const Vertex& b, const f32 t) {
    Vertex vertex{};
 
    vertex.x = a.x + t * (b.x - a.x);
    vertex.y = a.y + t * (b.y - a.y);
    vertex.z = a.z + t * (b.z - a.z);
    vertex.w = a.w + t * (b.w - a.w);
 
    vertex.has_texcoords = a.has_texcoords;

    if (a.has_texcoords) {
        vertex.s = a.s + t * (b.s - a.s);
        vertex.t = a.t + t * (b.t - a.t);
    }
 
    vertex.has_colors = a.has_colors;

    if (a.has_colors) {
        vertex.r = a.r + t * (b.r - a.r);
        vertex.g = a.g + t * (b.g - a.g);
        vertex.b = a.b + t * (b.b - a.b);
        vertex.a = a.a + t * (b.a - a.a);
    }
 
    vertex.has_normals = a.has_normals;

    if (a.has_normals) {
        vertex.nx = a.nx + t * (b.nx - a.nx);
        vertex.ny = a.ny + t * (b.ny - a.ny);
        vertex.nz = a.nz + t * (b.nz - a.nz);
    }
 
    return vertex;
}

static void near_clip_triangle(const Vertex& a, const Vertex& b, const Vertex& c, std::vector<Vertex>& out) {
    const Vertex* in[3] = { &a, &b, &c };
 
    for (int i = 0; i < 3; i++) {
        const Vertex& curr = *in[i];
        const Vertex& next = *in[(i + 1) % 3];
 
        const f32 curr_d = curr.z + curr.w;
        const f32 next_d = next.z + next.w;
 
        if (curr_d >= 0.0F) {
            out.push_back(curr);
        }
 
        if ((curr_d >= 0.0F) != (next_d >= 0.0F)) {
            out.push_back(interpolate_vertex(curr, next, curr_d / (curr_d - next_d)));
        }
    }
}

static std::vector<Vertex> fetch_vertices(const u32 count) {
    std::vector<Vertex> vertices(count);

    const bool morph_enable = !ctx.vertex_type.through_mode && (ctx.vertex_type.num_morph > 0);

    // Input vertices per output vertex
    const u32 num_vertices = !morph_enable ? 1 : (ctx.vertex_type.num_morph + 1);

    for (u32 i = 0; i < count; i++) {
        Vertex& vertex = vertices[i];

        u32 vertex_addr = ctx.vertex_addr;

        switch (ctx.vertex_type.index_type) {
            case IndexType::INDEX_TYPE_NONE:
                vertex_addr += num_vertices * i * ctx.vertex_size;
                break;
            case IndexType::INDEX_TYPE_U8:
                vertex_addr += num_vertices * ctx.vertex_size * read<u8>(ctx.index_addr + i);
                break;
            case IndexType::INDEX_TYPE_U16:
                vertex_addr += num_vertices * ctx.vertex_size * read<u16>(ctx.index_addr + i * sizeof(u16));
                break;
            default:
                logger->error("Invalid index type");
                exit(1);
        }

        if (morph_enable) {
            vertex.has_weights = ctx.vertex_type.weight_type != WeightType::WEIGHT_TYPE_NONE;
            vertex.has_texcoords = ctx.vertex_type.texcoord_type != TexcoordType::TEXCOORD_TYPE_NONE;
            vertex.has_colors = ctx.vertex_type.color_type != ColorType::COLOR_TYPE_NONE;

            for (u32 j = 0; j < num_vertices; j++) {
                const f32 weight = ctx.weights[j];

                Vertex blend_vertex = fetch_vertex(vertex_addr);

                if (blend_vertex.has_weights) {
                    for (u32 i = 0; i <= ctx.vertex_type.num_weights; i++) {
                        vertex.weights[i] += blend_vertex.weights[i] * weight;
                    }
                }

                if (blend_vertex.has_texcoords) {
                    vertex.s += blend_vertex.s * weight;
                    vertex.t += blend_vertex.t * weight;
                }

                if (blend_vertex.has_colors) {
                    vertex.r += blend_vertex.r * weight;
                    vertex.g += blend_vertex.g * weight;
                    vertex.b += blend_vertex.b * weight;
                    vertex.a += blend_vertex.a * weight;
                }

                if (blend_vertex.has_normals) {
                    vertex.nx += blend_vertex.nx * weight;
                    vertex.ny += blend_vertex.ny * weight;
                    vertex.nz += blend_vertex.nz * weight;
                }

                vertex.x += blend_vertex.x * weight;
                vertex.y += blend_vertex.y * weight;
                vertex.z += blend_vertex.z * weight;

                vertex_addr += ctx.vertex_size;
            }
        } else {
            vertex = fetch_vertex(vertex_addr);
        }

        logger->trace("Vertex @ {:08X}", vertex.addr);

        if (vertex.has_texcoords) {
            logger->trace("S: {}, T: {}", vertex.s, vertex.t);
        }

        if (vertex.has_colors) {
            logger->trace("R: {}, G: {}, B: {}, A: {}", vertex.r, vertex.g, vertex.b, vertex.a);
        }

        if (vertex.has_normals) {
            logger->trace("NX: {}, NY: {}, NZ: {}", vertex.nx, vertex.ny, vertex.nz);
        }

        logger->trace("X: {}, Y: {}, Z: {}", vertex.x, vertex.y, vertex.z);
    }

    if (!ctx.vertex_type.through_mode && (ctx.vertex_type.weight_type != WeightType::WEIGHT_TYPE_NONE)) {
        transform_bone(vertices);
    }

    return vertices;
}

static inline f32 edge_function(const Vertex& a, const Vertex& b, const Vertex& c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

static inline f32 interpolate(
    const f32 w0,
    const f32 w1,
    const f32 w2,
    const f32 a,
    const f32 b,
    const f32 c,
    const f32 area
) {
    return (w0 * a + w1 * b + w2 * c) / area;
}

static inline void st_interpolate(
    const f32 w0,
    const f32 w1,
    const f32 w2,
    const Vertex& a,
    const Vertex& b,
    const Vertex& c,
    f32* s,
    f32* t
) {
    const f32 w = w0 * (1.0 / a.w) + w1 * (1.0 / b.w) + w2 * (1.0 / c.w);

    // Perspectively interpolates S and T
    *s = (w0 * (a.s / a.w) + w1 * (b.s / b.w) + w2 * (c.s / c.w)) / w;
    *t = (w0 * (a.t / a.w) + w1 * (b.t / b.w) + w2 * (c.t / c.w)) / w;
}

static u32 swizzle_to_linear(const u32 u, const u32 v, const u32 width, const u32 bpp) {
    const u32 ubpp = u * bpp;

    return ((v / 8) * width * bpp) + (16 * (v % 8)) + (ubpp & ~127) + ((ubpp & 127) / 8);
}

static u32 from_rgba5551(const u16 color) {
    Color new_color;

    new_color.r = ((color >>  0) & 0x1F) << 3;
    new_color.g = ((color >>  5) & 0x1F) << 3;
    new_color.b = ((color >> 10) & 0x1F) << 3;
    new_color.a = ((color >> 15) & 0x01) << 0;

    new_color.r |= new_color.r >> 5;
    new_color.g |= new_color.g >> 5;
    new_color.b |= new_color.b >> 5;
    new_color.a *= 0xFF;

    return new_color.raw;
}

static u32 from_rgba4444(const u16 color) {
    Color new_color;

    new_color.r = (color >>  0) & 0xF;
    new_color.g = (color >>  4) & 0xF;
    new_color.b = (color >>  8) & 0xF;
    new_color.a = (color >> 12) & 0xF;

    return new_color.raw | (new_color.raw << 4);
}

static u32 fetch_clut(const u32 idx) {
    auto& clut = ctx.clut;

    const u32 csa = clut.start_addr;

    // clut_idx[8]   = csa[4]
    // clut_idx[7:4] = csa[3:0] | ((idx >> shift) & mask)[7:4]
    // clut_idx[3:0] = ((idx >> shift) & mask)[3:0]
    const u32 clut_idx = (csa << 4) | ((u8)(idx >> clut.shift) & clut.mask);

    // Unsure what happens when the index is larger than 256 in RGBA8888 mode
    assert((clut.format != ClutFormat::CLUT_FORMAT_RGBA8888) || (clut_idx < 256));

    switch (clut.format) {
        case ClutFormat::CLUT_FORMAT_RGBA4444:
            return from_rgba4444(clut.data[clut_idx >> 1].half[clut_idx & 1]);
        case ClutFormat::CLUT_FORMAT_RGBA8888:
            return clut.data[clut_idx].full;
        default:
            logger->error("Unimplemented color LUT format {}", CLUT_FORMAT_NAMES[clut.format]);
            exit(1);
    }
}

static u32 fetch_texel(const u32 u, const u32 v) {
    // For now we use texture 0. The rest is related to MIP mapping
    const u32 tex0_addr = ctx.texture[0].addr;
    const u32 tex0_buf_width = ctx.texture[0].buf_width;

    switch (ctx.texture_format) {
        case TexelFormat::TEXEL_FORMAT_RGBA5551: {
            u32 offset = sizeof(u16) * (v * tex0_buf_width + u);

            if (ctx.fast_mode) {
                offset = swizzle_to_linear(u, v, tex0_buf_width, 16);
            }

            return from_rgba5551(read<u16>(tex0_addr + offset));
        }
        case TexelFormat::TEXEL_FORMAT_RGBA4444: {
            u32 offset = sizeof(u16) * (v * tex0_buf_width + u);

            if (ctx.fast_mode) {
                offset = swizzle_to_linear(u, v, tex0_buf_width, 16);
            }

            return from_rgba4444(read<u16>(tex0_addr + offset));
        }
        case TexelFormat::TEXEL_FORMAT_RGBA8888: {
            u32 offset = sizeof(u32) * (v * tex0_buf_width + u);

            if (ctx.fast_mode) {
                offset = swizzle_to_linear(u, v, tex0_buf_width, 32);
            }

            return read<u32>(tex0_addr + offset);
        }
        case TexelFormat::TEXEL_FORMAT_IDX4: {
            u32 offset = (v * tex0_buf_width + u) / 2;

            if (ctx.fast_mode) {
                offset = swizzle_to_linear(u, v, tex0_buf_width, 4);
            }

            const u32 u_offset = 4 * (u & 1);

            return fetch_clut((read<u8>(tex0_addr + offset) >> u_offset) & 0xF);
        }
        case TexelFormat::TEXEL_FORMAT_IDX8: {
            u32 offset = v * tex0_buf_width + u;

            if (ctx.fast_mode) {
                offset = swizzle_to_linear(u, v, tex0_buf_width, 8);
            }

            return fetch_clut(read<u8>(tex0_addr + offset));
        }
        case TexelFormat::TEXEL_FORMAT_IDX32: {
            u32 offset = sizeof(u32) * (v * tex0_buf_width + u);

            if (ctx.fast_mode) {
                offset = swizzle_to_linear(u, v, tex0_buf_width, 32);
            }

            return fetch_clut(read<u32>(tex0_addr + offset));
        }
        default:
            logger->error("Unimplemented texture format {}", TEXEL_FORMAT_NAMES[ctx.texture_format]);
            exit(1);
    }

    exit(1);
}

static u32 read_framebuffer(const u32 x, const u32 y) {
    const auto& framebuffer = ctx.framebuffer;

    // This will do automatic format conversion when we add other formats
    return read<u32>(framebuffer.addr + sizeof(u32) * (y * framebuffer.width + x));
}

static std::array<u16, 480 * 272> z_buffer;

static u16 read_depth_buffer(const u32 x, const u32 y) {
    const auto& depth_buffer = ctx.depth_buffer;

    // return read<u16>(depth_buffer.addr + sizeof(u16) * (y * depth_buffer.width + x));

    // I've had some issues with depth buffers corrupting some memory allocator's
    // state in VRAM, so for now we will render to this external buffer
    return z_buffer[y * 480 + x];
}

static void write_framebuffer(const u32 x, const u32 y, const u32 color) {
    const auto& framebuffer = ctx.framebuffer;

    // This will do automatic format conversion when we add other formats
    write<u32>(framebuffer.addr + sizeof(u32) * (y * framebuffer.width + x), color);
}

static void write_depth_buffer(const u32 x, const u32 y, const u16 depth) {
    const auto& depth_buffer = ctx.depth_buffer;

    //write<u16>(depth_buffer.addr + sizeof(u16) * (y * depth_buffer.width + x), depth);

    z_buffer[y * 480 + x] = depth;
}

static bool depth_range_test(const u16 depth) {
    if (!ctx.vertex_type.through_mode) {
        return (depth >= ctx.depth_buffer.minz) && (depth <= ctx.depth_buffer.maxz);
    }

    // The depth range test always passes in Through mode
    return true;
}

static bool alpha_test(u32 alpha) {
    auto& alpha_test = ctx.alpha_test;

    if (ctx.clear_mode.enable) {
        return true;
    }

    if (alpha_test.enable) {
        const u32 ref = alpha_test.ref & alpha_test.mask;

        alpha &= alpha_test.mask;

        switch (alpha_test.test) {
            case Test::TEST_NEVER:
                return false;
            case Test::TEST_ALWAYS:
                return true;
            case Test::TEST_EQUAL:
                return alpha == ref;
            case Test::TEST_NOT_EQUAL:
                return alpha != ref;
            case Test::TEST_LESS:
                return alpha < ref;
            case Test::TEST_LESS_EQUAL:
                return alpha <= ref;
            case Test::TEST_GREATER:
                return alpha > ref;
            case Test::TEST_GREATER_EQUAL:
                return alpha >= ref;
        }
    }

    return true;
}

static bool depth_test(const u32 x, const u32 y, const u16 depth) {
    auto& depth_test = ctx.depth_test;

    if (ctx.clear_mode.enable) {
        if (ctx.clear_mode.depth_enable) {
            write_depth_buffer(x, y, depth);
        }

        return true;
    }

    if (depth_test.enable) {
        const u16 old_depth = read_depth_buffer(x, y);

        bool test_passed;

        switch (depth_test.test) {
            case Test::TEST_NEVER:
                // Always fails
                return false;
            case Test::TEST_ALWAYS:
                // Always passes
                test_passed = true;
                break;
            case Test::TEST_EQUAL:
                test_passed = depth == old_depth;
                break;
            case Test::TEST_NOT_EQUAL:
                test_passed = depth != old_depth;
                break;
            case Test::TEST_LESS:
                test_passed = depth < old_depth;
                break;
            case Test::TEST_LESS_EQUAL:
                test_passed = depth <= old_depth;
                break;
            case Test::TEST_GREATER:
                test_passed = depth > old_depth;
                break;
            case Test::TEST_GREATER_EQUAL:
                test_passed = depth >= old_depth;
                break;
        }

        if (!test_passed) {
            return false;
        }

        if (!ctx.depth_buffer.mask) {
            write_depth_buffer(x, y, depth);
        }
    }

    // If the test is disabled, it always passes, but the depth buffer
    // isn't updated
    return true;
}

static Color blend(const Color color, const Color old_color) {
    auto& blend_params = ctx.blend_params;

    if (!blend_params.enable || ctx.clear_mode.enable) {
        return color;
    }

    const Color src_color = color;
    const Color dst_color = old_color;
    
    Color a_color, b_color;

    switch (blend_params.src_input) {
        case 1:
            // Reverse destination color
            a_color.r = 255 - dst_color.r;
            a_color.g = 255 - dst_color.g;
            a_color.b = 255 - dst_color.b;
            a_color.a = 255 - dst_color.a;
            break;
        case 2:
            // Source alpha
            a_color.r = src_color.a;
            a_color.g = src_color.a;
            a_color.b = src_color.a;
            a_color.a = src_color.a;
            break;
        case 10:
            // FIXA
            a_color = ctx.blend_params.fixa;
            break;
        default:
            logger->error("Unimplemented blend source input {}", blend_params.src_input);
            exit(1);
    }

    switch (blend_params.dst_input) {
        case 3:
            // Reverse source alpha
            b_color.r = 255 - src_color.a;
            b_color.g = 255 - src_color.a;
            b_color.b = 255 - src_color.a;
            b_color.a = 255 - src_color.a;
            break;
        case 10:
            // FIXB
            b_color = blend_params.fixb;
            break;
        default:
            logger->error("Unimplemented blend destination input {}", blend_params.dst_input);
            exit(1);
    }

    Color final_color;

    switch (blend_params.func) {
        case BlendFunc::BLEND_FUNC_ADD:
            final_color = color_add(color_multiply(src_color, a_color), color_multiply(dst_color, b_color));
            break;
        case BlendFunc::BLEND_FUNC_REVERSE_SUBTRACT:
            final_color = color_subtract(color_multiply(dst_color, b_color), color_multiply(src_color, a_color));
            break;
        default:
            logger->error("Unimplemented blend function {}", BLEND_FUNC_NAMES[blend_params.func]);
            exit(1);
    }

    return final_color;
}

static Color blend_texture(const Color vertex_color, const Color tex_color) {
    auto& blend_params = ctx.tex_blend_params;

    Color final_color;

    const bool use_tex_alpha = blend_params.use_tex_alpha && (ctx.texture_format != TexelFormat::TEXEL_FORMAT_RGB565);

    switch (blend_params.func) {
        case 0:
            // Modulate
            final_color.r = color_multiply(vertex_color.r, tex_color.r);
            final_color.g = color_multiply(vertex_color.g, tex_color.g);
            final_color.b = color_multiply(vertex_color.b, tex_color.b);

            if (use_tex_alpha) {
                final_color.a = color_multiply(vertex_color.a, tex_color.a);
            } else {
                final_color.a = vertex_color.a;
            }
            break;
        case 1:
            // Decal
            if (use_tex_alpha) {
                final_color.r = color_add(color_multiply(255 - tex_color.a, vertex_color.r), color_multiply(tex_color.a, tex_color.r));
                final_color.g = color_add(color_multiply(255 - tex_color.a, vertex_color.g), color_multiply(tex_color.a, tex_color.g));
                final_color.b = color_add(color_multiply(255 - tex_color.a, vertex_color.b), color_multiply(tex_color.a, tex_color.b));
            } else {
                final_color.r = tex_color.r;
                final_color.g = tex_color.g;
                final_color.b = tex_color.b;
            }

            final_color.a = vertex_color.a;
            break;
        case 2:
            // Blend
            final_color.r = color_add(color_multiply(255 - tex_color.r, vertex_color.r), color_multiply(tex_color.r, ctx.tex_env_color.r));
            final_color.g = color_add(color_multiply(255 - tex_color.g, vertex_color.g), color_multiply(tex_color.g, ctx.tex_env_color.g));
            final_color.b = color_add(color_multiply(255 - tex_color.b, vertex_color.b), color_multiply(tex_color.b, ctx.tex_env_color.b));

            if (use_tex_alpha) {
                final_color.a = color_multiply(vertex_color.a, tex_color.a);
            } else {
                final_color.a = vertex_color.a;
            }
            break;
        case 3:
            // Replace
            final_color.r = tex_color.r;
            final_color.g = tex_color.g;
            final_color.b = tex_color.b;
            
            if (use_tex_alpha) {
                final_color.a = tex_color.a;
            } else {
                final_color.a = vertex_color.a;
            }
            break;
        default:
            logger->error("Unimplemented texture function {}", blend_params.func);
            exit(1);
    }

    return final_color;
}

static inline int clamp_texcoord(const int coord, const int size, const bool clamp) {
    if (clamp) {
        return std::clamp<int>(coord, 0, size - 1);
    }

    return coord & (size - 1);
}

static inline Color interpolate_color(const Color a, const Color b, const f32 t) {
    return Color {
        .r = (u8)(a.r + (b.r - a.r) * t),
        .g = (u8)(a.g + (b.g - a.g) * t),
        .b = (u8)(a.b + (b.b - a.b) * t),
        .a = (u8)(a.a + (b.a - a.a) * t),
    };
}

static u32 tex_sample_bilinear(const f32 u, const f32 v) {
    const int width  = ctx.texture[0].width;
    const int height = ctx.texture[0].height;

    const int x0 = (int)std::floor(u);
    const int y0 = (int)std::floor(v);

    const bool clamp_s = ctx.clamp_s;
    const bool clamp_t = ctx.clamp_t;

    const int xa = clamp_texcoord(x0,     width,  clamp_s);
    const int xb = clamp_texcoord(x0 + 1, width,  clamp_s);
    const int ya = clamp_texcoord(y0,     height, clamp_t);
    const int yb = clamp_texcoord(y0 + 1, height, clamp_t);

    const f32 dx = u - x0;
    const f32 dy = v - y0;
    
    const Color top    = interpolate_color({ fetch_texel(xa, ya) }, { fetch_texel(xb, ya) }, dx);
    const Color bottom = interpolate_color({ fetch_texel(xa, yb) }, { fetch_texel(xb, yb) }, dx);

    return interpolate_color(top, bottom, dy).raw;
}

static void draw_rectangle(const Vertex a, const Vertex b) {
    logger->trace(
        "Rectangle ({}, {}, {}), ({}, {}, {})",
        a.x, a.y, a.z,
        b.x, b.y, b.z
    );

    const int x_min = std::round(std::max(std::min(a.x, b.x), (f32)ctx.scissor.sx1));
    const int x_max = std::round(std::min(std::max(a.x, b.x), (f32)ctx.scissor.sx2));
    const int y_min = std::round(std::max(std::min(a.y, b.y), (f32)ctx.scissor.sy1));
    const int y_max = std::round(std::min(std::max(a.y, b.y), (f32)ctx.scissor.sy2));

    logger->trace("Bounding box: ({}, {}), ({}, {})", x_min, y_min, x_max, y_max);

    if ((x_min >= x_max) || (y_min >= y_max)) {
        return;
    }

    Color vertex_color, final_color;

    if (b.has_colors) {
        // Rectangles use the color and depth of the second vertex
        vertex_color.r = b.r;
        vertex_color.g = b.g;
        vertex_color.b = b.b;
        vertex_color.a = b.a;
    } else {
        // Use model ambient color if there is no color data
        vertex_color = ctx.lighting.model_colors[ModelColor::MODEL_COLOR_AMBIENT];
    }

    const u16 z = (u16)std::clamp<f32>(b.z, 0.0F, 65535.0F);
            
    if (!depth_range_test(z)) {
        return;
    }

    const f32 ds = (b.s - a.s) / (b.x - a.x);
    const f32 dt = (b.t - a.t) / (b.y - a.y);

    for (int y = y_min; y <= y_max; y++) {
        for (int x = x_min; x <= x_max; x++) {
            if (ctx.texture_mapping_enable && !ctx.clear_mode.enable) {
                f32 s, t;
                f32 u, v;

                if (!ctx.vertex_type.through_mode) {
                    switch (ctx.texture_mapping_mode) {
                        case 0: {
                            // UV mapping
                            s = a.s + ds * (x - a.x);
                            t = a.t + dt * (y - a.y);

                            s = s * ctx.texture_scale[0] + ctx.texture_offset[0];
                            t = t * ctx.texture_scale[1] + ctx.texture_offset[1];
                            break;
                        }
                        default:
                            logger->error("Unimplemented texture mapping mode {}", ctx.texture_mapping_mode);
                            exit(1);
                    }

                    u = s * ctx.texture[0].width;
                    v = t * ctx.texture[0].height;
                } else {
                    // Maybe?
                    u = a.s + ds * (x - a.x);
                    v = a.t + dt * (y - a.y);
                }

                const Color tex_color { .raw = tex_sample_bilinear(u, v) };

                final_color = blend_texture(vertex_color, tex_color);
            } else {
                final_color = vertex_color;
            }

            if (!alpha_test(final_color.a)) {
                continue;
            }

            if (!depth_test(x, y, z)) {
                continue;
            }

            const Color old_color = { read_framebuffer(x, y) };

            final_color = blend(final_color, old_color);

            if (ctx.dithering.enable) {
                const int dither_coeff = ctx.dithering.matrix[y & 3][x & 3];

                final_color.r = color_add(final_color.r, dither_coeff);
                final_color.g = color_add(final_color.g, dither_coeff);
                final_color.b = color_add(final_color.b, dither_coeff);
            }

            if (ctx.clear_mode.enable && !ctx.clear_mode.alpha_enable) {
                final_color.a = old_color.a;
            } else if (ctx.alpha_mask > 0) {
                final_color.a &= ~ctx.alpha_mask;
                final_color.a |= old_color.a & ctx.alpha_mask;
            }

            write_framebuffer(x, y, final_color.raw);
        }
    }
}

static void draw_triangle(Vertex a, Vertex b, Vertex c) {
    logger->trace(
        "Triangle ({}, {}, {}), ({}, {}, {}), ({}, {}, {})",
        a.x, a.y, a.z,
        b.x, b.y, b.z,
        c.x, c.y, c.z
    );

    assert(!ctx.clear_mode.enable);

    const Color c_color = { .r = (u8)c.r, .g = (u8)c.g, .b = (u8)c.b, .a = (u8)c.a };

    if (ctx.backface_culling_enable && !ctx.vertex_type.through_mode) {
        const bool is_clockwise = edge_function(a, b, c) > 0.0;

        if (is_clockwise == (ctx.cull_mode == 0)) {
            return;
        }
    }

    if (edge_function(a, b, c) < 0.0) {
        std::swap(b, c);
    }

    const f32 area = edge_function(a, b, c);

    if (area == 0) {
        // This triangle is degenerate and can't really be drawn
        return;
    }

    // Calculate bounding box
    const int x_min = std::round(std::max(std::min(c.x, std::min(a.x, b.x)), (f32)ctx.scissor.sx1));
    const int x_max = std::round(std::min(std::max(c.x, std::max(a.x, b.x)), (f32)ctx.scissor.sx2));
    const int y_min = std::round(std::max(std::min(c.y, std::min(a.y, b.y)), (f32)ctx.scissor.sy1));
    const int y_max = std::round(std::min(std::max(c.y, std::max(a.y, b.y)), (f32)ctx.scissor.sy2));

    logger->trace("Bounding box: ({}, {}), ({}, {})", x_min, y_min, x_max, y_max);

    if ((x_min > x_max) || (y_min > y_max)) {
        return;
    }

    for (int y = y_min; y <= y_max; y++) {
        for (int x = x_min; x <= x_max; x++) {
            Vertex p{ .x = (f32)x, .y = (f32)y };

            // Calculate weights
            const f32 w0 = edge_function(b, c, p);
            const f32 w1 = edge_function(c, a, p);
            const f32 w2 = edge_function(a, b, p);

            if ((w0 >= 0.0) && (w1 >= 0.0) && (w2 >= 0.0)) {
                const u16 z = (u16)std::clamp<f32>(interpolate(w0, w1, w2, a.z, b.z, c.z, area), 0.0F, 65535.0F);

                if (!depth_range_test(z)) {
                    continue;
                }

                Color vertex_color, final_color;

                if (a.has_colors) {
                    if (ctx.gouraud_shading_enable) {
                        vertex_color.r = interpolate(w0, w1, w2, a.r, b.r, c.r, area);
                        vertex_color.g = interpolate(w0, w1, w2, a.g, b.g, c.g, area);
                        vertex_color.b = interpolate(w0, w1, w2, a.b, b.b, c.b, area);
                        vertex_color.a = interpolate(w0, w1, w2, a.a, b.a, c.a, area);
                    } else {
                        vertex_color = c_color;
                    }
                } else {
                    // Use model ambient color if there is no color data
                    vertex_color = ctx.lighting.model_colors[ModelColor::MODEL_COLOR_AMBIENT];
                }

                if (ctx.texture_mapping_enable && !ctx.clear_mode.enable) {
                    f32 s, t;
                    f32 u, v;

                    if (!ctx.vertex_type.through_mode) {
                        switch (ctx.texture_mapping_mode) {
                            case 0: {
                                // UV mapping
                                st_interpolate(w0, w1, w2, a, b, c, &s, &t);

                                s = s * ctx.texture_scale[0] + ctx.texture_offset[0];
                                t = t * ctx.texture_scale[1] + ctx.texture_offset[1];
                                break;
                            }
                            case 1: {
                                // Projection mapping
                                const f32* matrix = ge::get_texgen_matrix();

                                const f32 w[3] = {
                                    matrix[0] * p.x + matrix[3] * p.y + matrix[6] * z,
                                    matrix[1] * p.x + matrix[4] * p.y + matrix[7] * z,
                                    matrix[2] * p.x + matrix[5] * p.y + matrix[8] * z,
                                };

                                s = w[0] + matrix[9];
                                t = w[1] + matrix[10];
                                // q = w[2] + matrix[11];
                                break;
                            }
                            case 2: {
                                // Shade mapping
                                st_interpolate(w0, w1, w2, a, b, c, &s, &t);
                                break;
                            }
                            default:
                                logger->error("Unimplemented texture mapping mode {}", ctx.texture_mapping_mode);
                                exit(1);
                        }

                        u = s * ctx.texture[0].width;
                        v = t * ctx.texture[0].height;
                    } else {
                        u = interpolate(w0, w1, w2, a.s, b.s, c.s, area);
                        v = interpolate(w0, w1, w2, a.t, b.t, c.t, area);
                    }

                    const Color tex_color { .raw = tex_sample_bilinear(u, v) };

                    final_color = blend_texture(vertex_color, tex_color);
                } else {
                    final_color = vertex_color;
                }

                if (!alpha_test(final_color.a)) {
                    continue;
                }

                if (!depth_test(x, y, z)) {
                    continue;
                }

                const Color old_color = { read_framebuffer(x, y) };

                final_color = blend(final_color, old_color);

                if (ctx.dithering.enable) {
                    const int dither_coeff = ctx.dithering.matrix[y & 3][x & 3];

                    final_color.r = color_add(final_color.r, dither_coeff);
                    final_color.g = color_add(final_color.g, dither_coeff);
                    final_color.b = color_add(final_color.b, dither_coeff);
                }

                if (ctx.clear_mode.enable && !ctx.clear_mode.alpha_enable) {
                    final_color.a = old_color.a;
                } else if (ctx.alpha_mask > 0) {
                    final_color.a &= ~ctx.alpha_mask;
                    final_color.a |= old_color.a & ctx.alpha_mask;
                }

                write_framebuffer(p.x, p.y, final_color.raw);
            }
        }
    }
}

static void transform_and_draw_triangle(Vertex a, Vertex b, Vertex c) {
    for (Vertex* v : { &a, &b, &c }) {
        viewport_transform(*v);

        if (!((v->x >= 0.0F) && (v->x < 4096.0F) && (v->y >= 0.0F) && (v->y < 4096.0F))) {
            return;
        }

        v->z = std::clamp(v->z, 0.0F, 65535.0F);

        screen_transform(*v);
        calculate_lighting(*v);

        if (ctx.texture_mapping_mode == 2) {
            get_shade_coords(*v);
        }
    }

    draw_triangle(a, b, c);
}

static void clip_and_draw_triangle(const Vertex& a, const Vertex& b, const Vertex& c) {
    if (ctx.vertex_type.through_mode) {
        draw_triangle(a, b, c);
        return;
    }

    Vertex tri[3] = { a, b, c };

    for (Vertex& vertex : tri) {
        transform_4d(vertex, ge::get_perspective_matrix());
    }

    const u32 outcodes[3] = { get_outcode(tri[0]), get_outcode(tri[1]), get_outcode(tri[2]) };

    // All vertices outside one clipping surface
    if ((outcodes[0] & outcodes[1] & outcodes[2]) != 0) {
        return;
    }
 
    if (!ctx.clipping_enable) {
        // This discards the whole triangle because it lies behind the viewpoint
        if ((tri[0].w <= 0.0F) || (tri[1].w <= 0.0F) || (tri[2].w <= 0.0F)) {
            return;
        }
 
        transform_and_draw_triangle(tri[0], tri[1], tri[2]);
        return;
    }

    if (((outcodes[0] | outcodes[1] | outcodes[2]) & Outcode::OUTCODE_NEAR) == 0) {
        // No need to clip here
        transform_and_draw_triangle(tri[0], tri[1], tri[2]);
        return;
    }
 
    std::vector<Vertex> clipped_vertices;

    near_clip_triangle(a, b, c, clipped_vertices);
 
    for (u32 i = 1; (i + 1) < clipped_vertices.size(); i++) {
        transform_and_draw_triangle(clipped_vertices[0], clipped_vertices[i], clipped_vertices[i + 1]);
    }
}

void draw_primitive(const u32 count, const u32 prim_type) {
    assert(prim_type <= PrimType::PRIM_TYPE_RECTANGLE);

    if (count == 0) {
        return;
    }

    const bool is_rectangle = prim_type == PrimType::PRIM_TYPE_RECTANGLE;

    std::vector<Vertex> vertices = fetch_vertices(count);

    if (!ctx.vertex_type.through_mode && !is_rectangle) {
        transform_geometry(vertices);
    }

    switch (prim_type) {
        case PrimType::PRIM_TYPE_TRIANGLE: {
            assert((count % 3) == 0);

            for (u32 i = 0; i < count; i += 3) {
                clip_and_draw_triangle(vertices[i + 0], vertices[i + 1], vertices[i + 2]);
            }
            break;
        }
        case PrimType::PRIM_TYPE_TRIANGLE_STRIP: {
            assert(count > 2);

            for (u32 i = 0; i < (count - 2); i++) {
                // Keep winding order consistent so backface culling works correctly
                if ((i & 1) == 0) {
                    clip_and_draw_triangle(vertices[i + 0], vertices[i + 1], vertices[i + 2]);
                } else {
                    clip_and_draw_triangle(vertices[i + 1], vertices[i + 0], vertices[i + 2]);
                }
            }
            break;
        }
        case PrimType::PRIM_TYPE_RECTANGLE: {
            assert((count & 1) == 0);

            for (u32 i = 0; i < count; i += 2) {
                draw_rectangle(vertices[i + 0], vertices[i + 1]);
            }
            break;
        }
        default:
            logger->warn("Unimplemented primitive type {}", PRIMITIVE_NAMES[prim_type]);
            break;
    }
}

// This calculates the value of the Bernstein basis polynomial B_idx
static inline f32 get_bernstein_value(const int idx, const f32 x) {
    assert((idx >= 0) && (idx <= 3));

    switch (idx) {
        case 0:
            // (1 - x)^3
            return (1 - x) * (1 - x) * (1 - x);
        case 1:
            // 3x * (1 - x)^2
            return 3 * x * (1 - x) * (1 - x);
        case 2:
            // 3x^2 * (1 - x)
            return 3 * x * x * (1 - x);
        case 3:
            // x^3
            return x * x * x;
    }

    // Whatever
    exit(1);
}

static void draw_bezier_patch(
    const std::vector<Vertex>& control_points,
    const u32 patch_u,
    const u32 patch_v,
    const u32 u_count
) {
    logger->trace("Drawing Bezier patch ({}, {})", patch_u / 3, patch_v / 3);

    const u32 u_div = ctx.patch_control.u_div;
    const u32 v_div = ctx.patch_control.v_div;

    assert((u_div >= 1) && (u_div <= 64));
    assert((v_div >= 1) && (v_div <= 64));

    // We only support triangles for now
    assert(ctx.patch_control.primitive == PATCH_PRIMITIVE_TRIANGLE);

    std::vector<Vertex> vertices((u_div + 1) * (v_div + 1));

    // If one control point has texcoords, all of them do. Applies to the
    // vertices we generate, too
    const bool has_texcoords = control_points[0].has_texcoords;
    const bool has_colors = control_points[0].has_colors;

    // Tessellate the patch
    for (u32 v = 0; v <= v_div; v++) {
        for (u32 u = 0; u <= u_div; u++) {
            Vertex& vertex = vertices[v * (u_div + 1) + u];

            vertex.has_texcoords = has_texcoords;
            vertex.has_colors = has_colors;

            const f32 u_sub = (f32)u / u_div;
            const f32 v_sub = (f32)v / v_div;

            for (int i = 0; i < 4; i++) {
                for (int j = 0; j < 4; j++) {
                    const f32 bernstein_u = get_bernstein_value(i, u_sub);
                    const f32 bernstein_v = get_bernstein_value(j, v_sub);

                    const Vertex& control_point = control_points[(patch_v + j) * u_count + patch_u + i];

                    vertex.x += bernstein_u * bernstein_v * control_point.x;
                    vertex.y += bernstein_u * bernstein_v * control_point.y;
                    vertex.z += bernstein_u * bernstein_v * control_point.z;

                    if (has_texcoords) {
                        vertex.s += bernstein_u * bernstein_v * control_point.s;
                        vertex.t += bernstein_u * bernstein_v * control_point.t;
                    }

                    if (has_colors) {
                        vertex.r += bernstein_u * bernstein_v * control_point.r;
                        vertex.g += bernstein_u * bernstein_v * control_point.g;
                        vertex.b += bernstein_u * bernstein_v * control_point.b;
                        vertex.a += bernstein_u * bernstein_v * control_point.a;
                    }
                }
            }

            logger->trace("Patch vertex (X: {}, Y: {}, Z: {})", vertex.x, vertex.y, vertex.z);
        }
    }

    // Now we can apply T&L, otherwise we might not have any surface normals
    // for lighting
    if (!ctx.vertex_type.through_mode) {
        transform_geometry(vertices);
    }

    // Draw the patch mesh
    for (u32 v = 0; v < v_div; v++) {
        for (u32 u = 0; u < u_div; u++) {
            Vertex& a = vertices[(v + 0) * (u_div + 1) + (u + 0)];
            Vertex& b = vertices[(v + 0) * (u_div + 1) + (u + 1)];
            Vertex& c = vertices[(v + 1) * (u_div + 1) + (u + 0)];
            Vertex& d = vertices[(v + 1) * (u_div + 1) + (u + 1)];

            // Not technically correct, but it'll remind me to properly implement this...
            if (!ctx.patch_control.is_ccw) {
                clip_and_draw_triangle(a, b, c);
                clip_and_draw_triangle(c, b, d);
            } else {
                clip_and_draw_triangle(a, c, b);
                clip_and_draw_triangle(c, d, b);
            }
        }
    }
}

void draw_bezier(const u32 u_count, const u32 v_count) {
    // A patch needs 16 control points, edges overlap so every
    // subsequent patch only needs three extra points in every direction
    assert((u_count >= 4) && (((u_count - 1) % 3) == 0));
    assert((v_count >= 4) && (((v_count - 1) % 3) == 0));

    const std::vector<Vertex> control_points = fetch_vertices(u_count * v_count);

    for (u32 patch_v = 0; patch_v < (v_count - 1); patch_v += 3) {
        for (u32 patch_u = 0; patch_u < (u_count - 1); patch_u += 3) {
            draw_bezier_patch(control_points, patch_u, patch_v, u_count);
        }
    }
}

static std::vector<int> get_knots(const int count, const KnotType knot_type) {
    // Every knot vector needs (number of control points + 4) knots
    const int knot_count = count + 5;

    std::vector<int> knots(knot_count);

    switch (knot_type) {
        case KnotType::KNOT_TYPE_CLOSE_CLOSE:
            for (int i = 0; i < knot_count; i++) {
                knots[i] = i - 3;
            }
            break;
        case KnotType::KNOT_TYPE_OPEN_CLOSE:
            for (int i = 0; i < knot_count; i++) {
                if (i < 4) {
                    knots[i] = 0;
                } else {
                    knots[i] = i - 3;
                }
            }
            break;
        case KnotType::KNOT_TYPE_CLOSE_OPEN:
            for (int i = 0; i < knot_count; i++) {
                if (i > count) {
                    knots[i] = count - 2;
                } else {
                    knots[i] = i - 3;
                }
            }
            break;
        case KnotType::KNOT_TYPE_OPEN_OPEN:
            for (int i = 0; i < knot_count; i++) {
                if (i < 4) {
                    knots[i] = 0;
                } else if (i > count) {
                    knots[i] = count - 2;
                } else {
                    knots[i] = i - 3;
                }
            }
            break;
    }
    
    return knots;
}

static f32 get_basis_spline_value(const int i, const int j, const f32 x, const std::vector<int>& knots) {
    if (j == 0) {
        if ((knots[i] <= x) && (x < knots[i + 1])) {
            return 1;
        }

        if ((x == knots[i + 1]) && (knots[i] < knots[i + 1])) {
            if (knots[i + 1] == knots.back()) {
                return 1;
            }
        }

        return 0;
    }

    f32 w0 = 0;
    f32 w1 = 0;

    if ((knots[i + j] - knots[i]) != 0) {
        w0 = (x - knots[i]) / (knots[i + j] - knots[i]);
    }

    if ((knots[i + j + 1] - knots[i + 1]) != 0) {
        w1 = (knots[i + j + 1] - x) / (knots[i + j + 1] - knots[i + 1]);
    }

    return
        w0 * get_basis_spline_value(i + 0, j - 1, x, knots) +
        w1 * get_basis_spline_value(i + 1, j - 1, x, knots);
}

// We need this to calculate surface normals. No clue if this is even correct
static f32 get_basis_spline_derivative(const int i, const int j, const f32 x, const std::vector<int>& knots) {
    if (j == 0) {
        return 0;
    }

    f32 halves[2] = {};

    if ((knots[i + j] - knots[i]) != 0) {
        halves[0] = (j * get_basis_spline_value(i, j - 1, x, knots)) / (knots[i + j] - knots[i]);
    }

    if ((knots[i + j + 1] - knots[i + 1]) != 0) {
        halves[1] = (j * get_basis_spline_value(i + 1, j - 1, x, knots)) / (knots[i + j + 1] - knots[i + 1]);
    }

    return halves[0] - halves[1];
}

f32 get_spline_param(const u32 step, const u32 div, const u32 patch_idx) {
    if (step == 0) {
        return patch_idx;
    } else if (step == div) {
        return patch_idx + 1;
    } else {
        return patch_idx + (f32)step / (f32)div;
    }
}

static void draw_spline_patch(
    const std::vector<Vertex>& control_points,
    const u32 patch_u,
    const u32 patch_v,
    const u32 u_count,
    const u32 v_count,
    const KnotType u_knot_type,
    const KnotType v_knot_type
) {
    logger->trace("Drawing spline patch ({}, {})", patch_u, patch_v);

    const u32 u_div = ctx.patch_control.u_div;
    const u32 v_div = ctx.patch_control.v_div;

    assert((u_div >= 1) && (u_div <= 64));
    assert((v_div >= 1) && (v_div <= 64));

    // We only support triangles for now
    assert(ctx.patch_control.primitive == PATCH_PRIMITIVE_TRIANGLE);

    std::vector<Vertex> vertices((u_div + 1) * (v_div + 1));

    const int n = u_count - 1;
    const int m = v_count - 1;

    const std::vector<int> u_knots = get_knots(n, u_knot_type);
    const std::vector<int> v_knots = get_knots(m, v_knot_type);

    const bool has_normals = ctx.vertex_type.normal_type != NormalType::NORMAL_TYPE_NONE;

    // Tessellate the patch
    for (u32 v = 0; v <= v_div; v++) {
        const f32 param_v = get_spline_param(v, v_div, patch_v);

        for (u32 u = 0; u <= u_div; u++) {
            const f32 param_u = get_spline_param(u, u_div, patch_u);

            Vertex& vertex = vertices[v * (u_div + 1) + u];
            
            // When the control points don't have normals, we
            // need to generate them ourselves
            f32 tu_x = 0, tu_y = 0, tu_z = 0;
            f32 tv_x = 0, tv_y = 0, tv_z = 0;

            for (int i = 0; i < 4; i++) {
                const f32 spline_u = get_basis_spline_value(i + patch_u, 3, param_u, u_knots);

                for (int j = 0; j < 4; j++) {
                    const f32 spline_v = get_basis_spline_value(j + patch_v, 3, param_v, v_knots);

                    const Vertex& control_point = control_points[(patch_v + j) * u_count + patch_u + i];

                    vertex.x += spline_u * spline_v * control_point.x;
                    vertex.y += spline_u * spline_v * control_point.y;
                    vertex.z += spline_u * spline_v * control_point.z;

                    if (control_point.has_colors) {
                        vertex.r += spline_u * spline_v * control_point.r;
                        vertex.g += spline_u * spline_v * control_point.g;
                        vertex.b += spline_u * spline_v * control_point.b;
                        vertex.a += spline_u * spline_v * control_point.a;

                        vertex.has_colors = true;
                    }

                    if (has_normals) {
                        vertex.nx += spline_u * spline_v * control_point.nx;
                        vertex.ny += spline_u * spline_v * control_point.ny;
                        vertex.nz += spline_u * spline_v * control_point.nz;
                    } else {
                        const f32 d_spline_u = get_basis_spline_derivative(i + patch_u, 3, param_u, u_knots);
                        const f32 d_spline_v = get_basis_spline_derivative(j + patch_v, 3, param_v, v_knots);

                        tu_x += d_spline_u * spline_v * control_point.x;
                        tu_y += d_spline_u * spline_v * control_point.y;
                        tu_z += d_spline_u * spline_v * control_point.z;
                        tv_x += spline_u * d_spline_v * control_point.x;
                        tv_y += spline_u * d_spline_v * control_point.y;
                        tv_z += spline_u * d_spline_v * control_point.z;
                    }
                }
            }

            if (!has_normals) {
                f32 nx = tu_y * tv_z - tu_z * tv_y;
                f32 ny = tu_z * tv_x - tu_x * tv_z;
                f32 nz = tu_x * tv_y - tu_y * tv_x;

                if (ctx.patch_control.is_ccw) {
                    nx *= -1;
                    ny *= -1;
                    nz *= -1;
                }

                vertex.nx = nx;
                vertex.ny = ny;
                vertex.nz = nz;
            }

            vertex.has_normals = true;

            logger->trace("Patch vertex (X: {}, Y: {}, Z: {})", vertex.x, vertex.y, vertex.z);
        }
    }

    // Now we can apply T&L, otherwise we might not have any surface normals
    // for lighting
    if (!ctx.vertex_type.through_mode) {
        transform_geometry(vertices);
    }

    // Draw the patch mesh
    for (u32 v = 0; v < v_div; v++) {
        for (u32 u = 0; u < u_div; u++) {
            Vertex& a = vertices[(v + 0) * (u_div + 1) + (u + 0)];
            Vertex& b = vertices[(v + 0) * (u_div + 1) + (u + 1)];
            Vertex& c = vertices[(v + 1) * (u_div + 1) + (u + 0)];
            Vertex& d = vertices[(v + 1) * (u_div + 1) + (u + 1)];
            
            // Not technically correct, but it'll remind me to properly implement this...
            // I think I need to traverse the loop backwards actually?
            if (!ctx.patch_control.is_ccw) {
                clip_and_draw_triangle(a, b, c);
                clip_and_draw_triangle(c, b, d);
            } else {
                clip_and_draw_triangle(a, c, b);
                clip_and_draw_triangle(c, d, b);
            }
        }
    }
}

void draw_spline(const u32 u_count, const u32 v_count, const u32 u_knot_type, const u32 v_knot_type) {
    // A patch needs 16 control points, edges overlap so every
    // subsequent patch only needs one extra point in every direction
    assert(u_count >= 4);
    assert(v_count >= 4);

    if (!ctx.render_splines) {
        return;
    }

    const std::vector<Vertex> control_points = fetch_vertices(u_count * v_count);

    for (u32 patch_v = 0; patch_v < (v_count - 3); patch_v++) {
        for (u32 patch_u = 0; patch_u < (u_count - 3); patch_u++) {
            draw_spline_patch(control_points, patch_u, patch_v, u_count, v_count, (KnotType)(u_knot_type & 3), (KnotType)(v_knot_type & 3));
        }
    }
}

u32 get_fb_addr() {
    return ctx.framebuffer.addr;
}

u32 get_fb_width() {
    return ctx.framebuffer.width;
}

};
