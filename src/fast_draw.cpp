// Native versions of the game's hottest drawing and pixel code.
//
// The game composes every frame in software on a 256x224 surface. Its sprite
// draw (0x443540) makes a temporary copy of the WHOLE image for every mirrored,
// recoloured, faded or grey sprite, on every frame, and recolours it one pixel
// at a time through several function calls and a linked list of colour pairs.
// Stages with large colour-cycling art (Rainbow Man, Comet Woman) spent most of
// the frame there. draw_sprite() below reads the original image directly and
// only touches the pixels that land on the screen.
//
// Everything here computes exactly the same pixels as the original code,
// quirks included. RECOMP_ORIGINAL_DRAW=1 switches back to the lifted
// originals; tools/recomp/compare_frames.py compares the two frame by frame.
#include "recomp/runtime.h"

#include <cstdlib>
#include <cstring>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace {

bool original_draw() {
    static const bool on = std::getenv("RECOMP_ORIGINAL_DRAW") != nullptr;
    return on;
}

int16_t rd16s(uint32_t a) { int16_t v; std::memcpy(&v, rt_mem + a, 2); return v; }
uint16_t rd16u(uint32_t a) { uint16_t v; std::memcpy(&v, rt_mem + a, 2); return v; }

// ---- SDL 1.2 structures in guest memory
struct Format {  // SDL_PixelFormat
    uint32_t palette, mask[4];
    uint8_t bytes, loss[4], shift[4];
    explicit Format(uint32_t f) {
        palette = rt_rd32(f);
        bytes = rt_mem[f + 5u];
        for (unsigned i = 0; i < 4; ++i) {
            loss[i] = rt_mem[f + 6u + i];
            shift[i] = rt_mem[f + 0xau + i];
            mask[i] = rt_rd32(f + 0x10u + 4u * i);
        }
    }
    bool is(uint32_t r, uint32_t g, uint32_t b, uint32_t a, int size = 4) const {
        return bytes == size && !palette && mask[0] == r && mask[1] == g && mask[2] == b && mask[3] == a;
    }
    bool is_sprite() const { return is(0xffu, 0xff00u, 0xff0000u, 0xff000000u); }  // bytes R,G,B,A
    bool is_art24() const { return is(0xffu, 0xff00u, 0xff0000u, 0u, 3); }         // bytes R,G,B
    bool is_screen() const { return is(0xff0000u, 0xff00u, 0xffu, 0u); }           // bytes B,G,R,x
};
struct Surface {  // SDL_Surface
    uint32_t flags, format, pixels;
    int w, h, pitch;
    int clip_x, clip_y, clip_w, clip_h;
    bool locked;
    explicit Surface(uint32_t s) {
        flags = rt_rd32(s);
        format = rt_rd32(s + 4u);
        w = (int)rt_rd32(s + 8u);
        h = (int)rt_rd32(s + 0xcu);
        pitch = rd16u(s + 0x10u);
        pixels = rt_rd32(s + 0x14u) + rt_rd32(s + 0x18u);  // pixels + offset
        clip_x = rd16s(s + 0x20u);
        clip_y = rd16s(s + 0x22u);
        clip_w = rd16u(s + 0x24u);
        clip_h = rd16u(s + 0x26u);
        locked = rt_rd32(s + 0x2cu) != 0;
    }
};
constexpr uint32_t kSrcColorKey = 0x1000u, kRleAccel = 0x4000u, kSrcAlpha = 0x10000u;

// ---- blending
// SDL 1.2's ALPHA_BLEND on 32-bit unsigned values, sprite (R,G,B,A) over screen
// (B,G,R,x): d' = ((s - d) * a + 255) / 256 + d. Two quirks are kept: a = 255
// gives s + 1 where s < d, and a blue channel that gets darker carries into bit
// 24, the unused byte.
void blend_row(uint8_t* dst, const uint8_t* src, int n) {
    int x = 0;
#if defined(__ARM_NEON)
    const uint16x8_t k255 = vdupq_n_u16(255);
    for (; x + 8 <= n; x += 8, src += 32, dst += 32) {
        const uint8x8x4_t s = vld4_u8(src);
        const uint8x8_t drawn = vtst_u8(s.val[3], s.val[3]);
        if (vget_lane_u64(vreinterpret_u64_u8(drawn), 0) == 0) continue;
        const uint8x8x4_t d = vld4_u8(dst);
        // The low byte of (t / 256 + d) only needs t modulo 65536.
        const auto mix = [&](uint8x8_t sv, uint8x8_t dv) {
            const uint16x8_t t = vaddq_u16(vsubq_u16(vmull_u8(sv, s.val[3]), vmull_u8(dv, s.val[3])), k255);
            return vadd_u8(vshrn_n_u16(t, 8), dv);
        };
        // Carry into bit 24: (d - s) * a > 255.
        const uint8x8_t fall = vshrn_n_u16(vmull_u8(vqsub_u8(d.val[0], s.val[2]), s.val[3]), 8);
        uint8x8x4_t o;
        o.val[0] = vbsl_u8(drawn, mix(s.val[2], d.val[0]), d.val[0]);
        o.val[1] = vbsl_u8(drawn, mix(s.val[1], d.val[1]), d.val[1]);
        o.val[2] = vbsl_u8(drawn, mix(s.val[0], d.val[2]), d.val[2]);
        o.val[3] = vbsl_u8(drawn, vand_u8(vtst_u8(fall, fall), vdup_n_u8(1)), d.val[3]);
        vst4_u8(dst, o);
    }
#endif
    for (; x < n; ++x, src += 4, dst += 4) {
        const uint32_t a = src[3];
        if (!a) continue;
        uint32_t d;
        std::memcpy(&d, dst, 4);
        const uint32_t db = d & 255u, dg = (d >> 8) & 255u, dr = (d >> 16) & 255u;
        const uint32_t b = ((src[2] - db) * a + 255u) / 256u + db;
        const uint32_t g = ((src[1] - dg) * a + 255u) / 256u + dg;
        const uint32_t r = ((src[0] - dr) * a + 255u) / 256u + dr;
        const uint32_t out = r << 16 | g << 8 | b;  // the carries of r and g fall off the top
        std::memcpy(dst, &out, 4);
    }
}

// Opaque art: copied without blending, the unused byte becomes 0.
void copy_row(uint8_t* dst, const uint8_t* src, int src_bytes, int n) {
    int x = 0;
#if defined(__ARM_NEON)
    for (; x + 16 <= n; x += 16, src += 16 * src_bytes, dst += 64) {
        uint8x16x4_t o;
        if (src_bytes == 3) {
            const uint8x16x3_t s = vld3q_u8(src);
            o.val[0] = s.val[2]; o.val[1] = s.val[1]; o.val[2] = s.val[0];
        } else {
            const uint8x16x4_t s = vld4q_u8(src);
            o.val[0] = s.val[2]; o.val[1] = s.val[1]; o.val[2] = s.val[0];
        }
        o.val[3] = vdupq_n_u8(0);
        vst4q_u8(dst, o);
    }
#endif
    for (; x < n; ++x, src += src_bytes, dst += 4) {
        dst[0] = src[2];
        dst[1] = src[1];
        dst[2] = src[0];
        dst[3] = 0;
    }
}

// ---- recolouring
struct Swap { uint8_t from[3], to[3]; };
constexpr int kMaxSwaps = 64;

// Replaces colours (R,G,B compared, alpha ignored: even a transparent pixel of
// a listed colour becomes opaque). Every pair tests the original colour, so the
// last matching pair wins.
void swap_row(uint8_t* p, int n, const Swap* swaps, int count) {
    int x = 0;
#if defined(__ARM_NEON)
    for (; x + 16 <= n; x += 16, p += 64) {
        const uint8x16x4_t s = vld4q_u8(p);
        uint8x16x4_t o = s;
        uint8x16_t any = vdupq_n_u8(0);
        for (int k = 0; k < count; ++k) {
            const Swap& c = swaps[k];
            const uint8x16_t hit = vandq_u8(vandq_u8(vceqq_u8(s.val[0], vdupq_n_u8(c.from[0])),
                                                     vceqq_u8(s.val[1], vdupq_n_u8(c.from[1]))),
                                            vceqq_u8(s.val[2], vdupq_n_u8(c.from[2])));
            any = vorrq_u8(any, hit);
            for (int i = 0; i < 3; ++i) o.val[i] = vbslq_u8(hit, vdupq_n_u8(c.to[i]), o.val[i]);
        }
        const uint64x2_t bits = vreinterpretq_u64_u8(any);
        if ((vgetq_lane_u64(bits, 0) | vgetq_lane_u64(bits, 1)) == 0) continue;
        o.val[3] = vorrq_u8(s.val[3], any);
        vst4q_u8(p, o);
    }
#endif
    // Runs of one colour are common in pixel art: remember the last answer.
    uint32_t last = ~0u;
    int found = -1;
    for (; x < n; ++x, p += 4) {
        const uint32_t color = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
        if (color != last) {
            last = color;
            found = -1;
            for (int k = count - 1; k >= 0 && found < 0; --k)
                if (std::memcmp(p, swaps[k].from, 3) == 0) found = k;
        }
        if (found < 0) continue;
        std::memcpy(p, swaps[found].to, 3);
        p[3] = 255;
    }
}

// ---- 0x44374c, inside the sprite draw 0x443540(this = [ebp+8], swaps), after
// the position is known and when the sprite is not rotated. Returns 1 when the
// draw is done (continue at 0x443c70, the animation step), 0 to run the
// original code.
//   this: +0x18 visible, +0x19 mirrored, +0x1a upside down, +0x1b grey,
//         +0x24 hit flash, +0x64 frame (-> surface), +0x74/+0x78 fade
//   stack: +0x18 flash colour, +0x28 x,y  +0x2c clipped w,h  +0x30 source rect
int draw_sprite(Cpu* c) {
    const uint32_t self = c->esi, esp = c->esp;
    const uint32_t src_va = rt_rd32(rt_rd32(self + 0x64u)), dst_va = rt_rd32(0x6c55dcu);
    if (!src_va || !dst_va) return 0;
    const Surface src(src_va), dst(dst_va);
    const Format sf(src.format), df(dst.format);
    if (!df.is_screen() || src.locked || dst.locked) return 0;
    // Sprites are RGBA (SDL ignores the surface's own alpha value for those);
    // level art is opaque, 24-bit or 8-bit with a palette.
    const uint32_t blend_flags = src.flags & (kSrcAlpha | kSrcColorKey | kRleAccel);
    const bool sprite = sf.is_sprite() && blend_flags == kSrcAlpha;
    const bool art24 = sf.is_art24() && blend_flags == 0;
    const bool art8 = sf.bytes == 1 && sf.palette && blend_flags == 0;
    if (!sprite && !art24 && !art8) return 0;
    const bool mirrored = rt_mem[self + 0x19u] != 0, flipped = rt_mem[self + 0x1au] != 0;
    if (!sprite && (mirrored || flipped)) return 0;  // SDL_gfx converts these first

    const int x = rd16s(esp + 0x28u), y = rd16s(esp + 0x2au);
    const int w = rd16u(esp + 0x34u), h = rd16u(esp + 0x36u);
    // Sprites always draw their whole frame; leave anything else to the original.
    if (rt_rd32(esp + 0x30u) != 0 || w > src.w || h > src.h) return 0;

    enum { kPlain, kSwap, kFade, kGrey, kFlash } mode = kPlain;
    Swap swaps[kMaxSwaps];
    int swap_count = 0;
    uint8_t fade[256];
    double grey[3] = {};
    const uint32_t list = rt_rd32(c->ebp + 0xcu);
    if (list && rt_rd32(list + 0x18u) != 0) {  // std::list of pointers to {from, to}, 0xRRGGBB
        mode = kSwap;
        const uint32_t head = rt_rd32(list + 0x14u);
        for (uint32_t node = rt_rd32(head); node != head; node = rt_rd32(node)) {
            if (swap_count == kMaxSwaps) return 0;
            const uint32_t pair = rt_rd32(node + 8u);
            const uint32_t from = rt_rd32(pair), to = rt_rd32(pair + 4u);
            Swap& s = swaps[swap_count++];
            for (int i = 0; i < 3; ++i) {
                s.from[i] = (uint8_t)(from >> (16 - 8 * i));
                s.to[i] = (uint8_t)(to >> (16 - 8 * i));
            }
        }
    } else if ((int32_t)rt_rd32(self + 0x78u) > 0) {  // 0x44ba70: v - v / steps * level
        mode = kFade;
        const uint32_t steps = rt_rd32(self + 0x74u), level = rt_rd32(self + 0x78u);
        if (!steps) return 0;
        for (uint32_t v = 0; v < 256; ++v) fade[v] = (uint8_t)(v - v / steps * level);
    } else if (rt_mem[self + 0x1bu]) {  // 0x44bc20: weighted sum of B, G, R
        mode = kGrey;
        std::memcpy(&grey[0], rt_mem + 0x698770u, 8);
        std::memcpy(&grey[1], rt_mem + 0x698768u, 8);
        std::memcpy(&grey[2], rt_mem + 0x698760u, 8);
    } else if (rt_rd32(self + 0x24u)) {
        mode = kFlash;
    }

    uint32_t colors[256] = {};  // 8-bit art: index -> R,G,B,0
    if (art8) {
        const uint32_t count = rt_rd32(sf.palette) < 256 ? rt_rd32(sf.palette) : 256;
        std::memcpy(colors, rt_mem + rt_rd32(sf.palette + 4u), count * 4u);
        if (mode == kFade || mode == kGrey) return 0;
        // The original would write R,G,B over palette indices. The game's 8-bit
        // art has none of the listed colours, so the swap does nothing there.
        if (mode == kSwap) {
            for (uint32_t i = 0; i < count; ++i)
                for (int k = 0; k < swap_count; ++k)
                    if (std::memcmp(&colors[i], swaps[k].from, 3) == 0) return 0;
            mode = kPlain;
        }
    }
    c->ebx = src_va;  // the frame's own surface: nothing to free afterwards
    if (!sprite && mode == kFlash) return 1;  // the flash only fills pixels with alpha
    if (!rt_mem[self + 0x18u]) return 1;
    if (rd16u(esp + 0x2cu) + x < 0 || x >= 256 || rd16u(esp + 0x2eu) + y < 0 || y >= 224) return 1;

    int x0 = x > dst.clip_x ? x : dst.clip_x, x1 = x + w < dst.clip_x + dst.clip_w ? x + w : dst.clip_x + dst.clip_w;
    int y0 = y > dst.clip_y ? y : dst.clip_y, y1 = y + h < dst.clip_y + dst.clip_h ? y + h : dst.clip_y + dst.clip_h;
    if (mode == kFlash) {
        // A solid silhouette, stored without blending: the original fills one
        // pixel at a time, columns from right to left, reusing one 1x1 SDL_Rect.
        // SDL_FillRect empties that rectangle at the first pixel outside the
        // clip area, so no later pixel is drawn either.
        const uint32_t flash = rt_rd32(esp + 0x18u);
        for (int col = w - 1; col >= 0; --col) {
            const int sx = mirrored ? src.w - 1 - col : col, px = x + col;
            for (int row = 0; row < h; ++row) {
                const int sy = flipped ? src.h - 1 - row : row, py = y + row;
                if (!rt_mem[src.pixels + (uint32_t)(sy * src.pitch + sx * 4 + 3)]) continue;
                if (px < dst.clip_x || px >= dst.clip_x + dst.clip_w || py < dst.clip_y || py >= dst.clip_y + dst.clip_h)
                    return 1;
                rt_wr32(dst.pixels + (uint32_t)(py * dst.pitch + px * 4), flash);
            }
        }
        return 1;
    }

    constexpr int kChunk = 256;
    uint32_t line[kChunk];
    for (; x0 < x1; x0 += kChunk) {  // one pass for the 256-pixel screen
        const int n = x1 - x0 < kChunk ? x1 - x0 : kChunk;
        for (int row = y0; row < y1; ++row) {
            const int sy = flipped ? src.h - 1 - (row - y) : row - y;
            const uint8_t* s = rt_mem + src.pixels + (size_t)sy * (size_t)src.pitch;
            uint8_t* d = rt_mem + dst.pixels + (size_t)row * (size_t)dst.pitch + (size_t)x0 * 4u;
            if (art24) {
                s += (size_t)(x0 - x) * 3u;
                if (mode == kPlain) {
                    copy_row(d, s, 3, n);
                    continue;
                }
                for (int i = 0; i < n; ++i) line[i] = s[3 * i] | (uint32_t)s[3 * i + 1] << 8 | (uint32_t)s[3 * i + 2] << 16;
            } else if (art8) {
                s += x0 - x;
                for (int i = 0; i < n; ++i) line[i] = colors[s[i]];
            } else if (mirrored) {
                const uint8_t* p = s + (size_t)(src.w - 1 - (x0 - x)) * 4u;
                for (int i = 0; i < n; ++i) std::memcpy(&line[i], p - (size_t)i * 4u, 4);
                s = (const uint8_t*)line;
            } else {
                s += (size_t)(x0 - x) * 4u;
                if (mode != kPlain) {
                    std::memcpy(line, s, (size_t)n * 4u);
                    s = (const uint8_t*)line;
                }
            }
            uint8_t* px = (uint8_t*)line;
            switch (mode) {
            case kPlain:
                break;
            case kSwap:
                swap_row(px, n, swaps, swap_count);
                break;
            case kFade:
                for (int i = 0; i < n; ++i, px += 4)
                    for (int k = 0; k < 3; ++k) px[k] = fade[px[k]];
                break;
            case kGrey:
                for (int i = 0; i < n; ++i, px += 4) {
                    double sum = px[2] * grey[0];
                    sum += px[1] * grey[1];
                    sum += px[0] * grey[2];
                    px[0] = px[1] = px[2] = (uint8_t)(int32_t)sum;
                }
                break;
            case kFlash:
                break;  // done above
            }
            if (sprite) blend_row(d, s, n);
            else copy_row(d, (const uint8_t*)line, 4, n);
        }
    }
    return 1;
}

// SDL_GetRGB for one channel of a non-palette format.
uint8_t channel(uint32_t px, const Format& f, int i) {
    const uint32_t v = (px & f.mask[i]) >> (f.shift[i] & 31u);
    return (uint8_t)((v << (f.loss[i] & 31u)) + (v >> ((8u - 2u * f.loss[i]) & 31u)));
}

}  // namespace

extern "C" int rt_hook_draw_sprite(Cpu* c) { return original_draw() ? 0 : draw_sprite(c); }

// 0x4458b0(x = ecx, y = edx, surface = esi, out rgb = edi): one pixel of a
// collision image, black outside. Called for every pixel of every collision
// shape near the screen.
extern "C" int rt_hook_get_pixel(Cpu* c) {
    if (original_draw()) return 0;
    const int x = (int)c->ecx, y = (int)c->edx;
    uint8_t* out = rt_mem + c->edi;
    if (x < 0 || y < 0 || x >= (int)rt_rd32(c->esi + 8u) || y >= (int)rt_rd32(c->esi + 0xcu)) {
        out[0] = out[1] = out[2] = 0;
        return 1;
    }
    const Format f(rt_rd32(c->esi + 4u));
    if (f.bytes < 1 || f.bytes > 4) return 0;
    uint32_t px = 0;
    std::memcpy(&px, rt_mem + rt_rd32(c->esi + 0x14u) + (uint32_t)rd16u(c->esi + 0x10u) * (uint32_t)y + (uint32_t)f.bytes * (uint32_t)x, f.bytes);
    if (f.palette) {
        std::memcpy(out, rt_mem + rt_rd32(f.palette + 4u) + 4u * px, 3);
    } else {
        for (int i = 0; i < 3; ++i) out[i] = channel(px, f, i);
    }
    return 1;
}

// ---- collision
// Shapes are images whose colours name collision types (0x445130). Results are
// remembered per colour; the original function stays the only colour table.
extern "C" uint32_t rt_guest_call(uint32_t va, unsigned nargs, const uint32_t* args);
namespace {

uint32_t collision_type(Cpu* c, const uint8_t rgb[3]) {
    static struct { uint32_t color, type; } cache[1024];  // color + 1, 0 = empty
    const uint32_t color = rgb[0] | (uint32_t)rgb[1] << 8 | (uint32_t)rgb[2] << 16;
    if (color == 0) return 0;
    auto& e = cache[(color * 2654435769u) >> 22];
    if (e.color != color + 1) {
        const Cpu saved = *c;
        c->esp -= 16;
        const uint32_t at = c->esp;
        std::memcpy(rt_mem + at, rgb, 3);
        c->eax = at;  // register argument
        rt_guest_call(0x445130u, 0, nullptr);
        e = {color + 1, c->eax};
        *c = saved;
    }
    return e.type;
}

// Reads collision types straight from a shape's pixels.
class Shape {
public:
    explicit Shape(uint32_t surface) : fmt_(rt_rd32(surface + 4u)) {
        w_ = (int)rt_rd32(surface + 8u);
        h_ = (int)rt_rd32(surface + 0xcu);
        pitch_ = rd16u(surface + 0x10u);
        pixels_ = rt_rd32(surface + 0x14u);
        if (fmt_.palette) colors_ = rt_rd32(fmt_.palette + 4u);
    }
    bool ok() const { return fmt_.bytes >= 1 && fmt_.bytes <= 4; }
    uint32_t type(Cpu* c, int x, int y) const {
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return 0;
        uint32_t px = 0;
        std::memcpy(&px, rt_mem + pixels_ + pitch_ * (uint32_t)y + (uint32_t)fmt_.bytes * (uint32_t)x, fmt_.bytes);
        uint8_t rgb[3];
        if (fmt_.palette) std::memcpy(rgb, rt_mem + colors_ + 4u * px, 3);
        else for (int i = 0; i < 3; ++i) rgb[i] = channel(px, fmt_, i);
        return collision_type(c, rgb);
    }
private:
    Format fmt_;
    int w_, h_;
    uint32_t pitch_, pixels_, colors_ = 0;
};

float rdf(uint32_t a) { float v; std::memcpy(&v, rt_mem + a, 4); return v; }
int truncate(double v) {  // cvttsd2si (0x6253a0)
    return v > -2147483649.0 && v < 2147483648.0 ? (int)v : INT32_MIN;
}

// The collision grid *[0x6c55c4]: 424 cells per column of screen pixels, with a
// 100 pixel margin; each cell heads a chain of {type, object id, next node}.
constexpr uint32_t kGridColumn = 0x1a8u, kGridCells = 0x124f80u, kGridCount = 0x1e1c84u, kGridLevel = 0x1e1c8cu;
constexpr uint32_t kGridMax = 100000u;
constexpr uint32_t kCameraOffset = 0x58u;  // camera *[0x6c55f8]: float x, y
int sprite_width(uint32_t sprite) { return (int)rt_rd32(rt_rd32(rt_rd32(sprite + 0x64u)) + 8u); }
int sprite_height(uint32_t sprite) { return (int)rt_rd32(rt_rd32(rt_rd32(sprite + 0x64u)) + 0xcu); }

}  // namespace

// 0x445920(object id, shape, from, to, position), callee pops: adds a shape's
// pixels to the grid.
extern "C" int rt_hook_grid_add(Cpu* c) {
    if (original_draw()) return 0;
    const uint32_t id = rt_rd32(c->esp + 4u), from = rt_rd32(c->esp + 0xcu), to = rt_rd32(c->esp + 0x10u),
                   pos = rt_rd32(c->esp + 0x14u), grid = rt_rd32(0x6c55c4u);
    const Shape shape(rt_rd32(c->esp + 8u));
    if (!shape.ok()) return 0;
    double limit_x, limit_y;
    std::memcpy(&limit_x, rt_mem + 0x698780u, 8);
    std::memcpy(&limit_y, rt_mem + 0x698778u, 8);
    const double w = (double)rdf(to) - rdf(from), h = (double)rdf(to + 4u) - rdf(from + 4u);
    const double px = rdf(pos), py = rdf(pos + 4u);
    const int from_x = truncate(rdf(from)), from_y = truncate(rdf(from + 4u));
    const int cell_x = truncate(px), cell_y = truncate(py);
    for (int i = 0; i < w; ++i) {
        if (!(px + i < limit_x) || px + i < 0) continue;
        for (int j = 0; j < h; ++j) {
            if (!(py + j < limit_y) || py + j < 0) continue;
            const uint32_t type = shape.type(c, from_x + i, from_y + j);
            if (!type) continue;
            const uint32_t n = rt_rd32(grid + kGridCount) + 1u;
            if (n > kGridMax) return 1;
            rt_wr32(grid + kGridCount, n);
            const uint32_t node = grid + n * 12u;
            rt_wr32(node, type);
            rt_wr32(node + 4u, id);
            rt_wr32(node + 8u, 0);
            const uint32_t cell = grid + kGridCells + 4u * ((uint32_t)(cell_x + i) * kGridColumn + (uint32_t)(cell_y + j));
            uint32_t last = rt_rd32(cell);
            if (!last) {
                rt_wr32(cell, n);
                continue;
            }
            last = grid + last * 12u;
            while (const uint32_t next = rt_rd32(last + 8u)) last = next;
            rt_wr32(last + 8u, node);
        }
    }
    return 1;
}

// 0x445c12: top of the pixel loop of 0x445b20(grid, object, shape, x, y, type
// mask, hits), which tests a shape against the grid and the level, one column
// at a time. Moves the loop on to the next pixel of this column that can hit
// something (or to the last one); the original code then handles that pixel.
//   ebx = [esp+0xc] y, edx = [esp+0x24] row, [esp+0x38] end y, [esp+0x10] x,
//   [esp+0x20] column, esi = [esp+0x1c] cell index base
extern "C" void rt_hook_collision_scan(Cpu* c) {
    if (original_draw()) return;
    const uint32_t grid = rt_rd32(c->ebp + 8u), object = rt_rd32(c->ebp + 0xcu), mask = rt_rd32(c->ebp + 0x1cu);
    const Shape shape(rt_rd32(c->ebp + 0x10u));
    if (!shape.ok()) return;
    const int x = (int)rt_rd32(c->esp + 0x10u), col = (int)rt_rd32(c->esp + 0x20u), base = (int)rt_rd32(c->esp + 0x1cu);
    const int end = (int)rt_rd32(c->esp + 0x38u);
    const uint32_t own_id = object ? rt_rd32(object + 0x54u) : 0;

    // 0x5b48c0: the level's own collision map, one uint32 per pixel.
    const uint32_t level = rt_rd32(grid + kGridLevel);
    int map_x = 0, map_y = 0, map_w = 0, map_h = 0;
    uint32_t map = 0;
    if (level) {
        const uint32_t camera = rt_rd32(0x6c55f8u) + kCameraOffset, frame = rt_rd32(level + 0x74u);
        map_x = truncate((double)rdf(camera) - rdf(level + 0x58u)) + x;
        map_y = truncate((double)rdf(camera + 4u) - rdf(level + 0x5cu));
        map_w = sprite_width(frame);
        map_h = sprite_height(frame);
        map = rt_rd32(level + 0x1d0u);
    }

    int y = (int)c->ebx, row = (int)c->edx;
    const bool column_ok = base >= 0x49444 && base < 0x78784;
    for (; y < end - 1; ++y, ++row) {
        if (!column_ok) continue;
        if (y < -100 || y >= 324 || !shape.type(c, col, row)) continue;
        bool hit = false;
        for (uint32_t node = grid + 12u * rt_rd32(grid + 4u * (uint32_t)(base + y)); node && !hit; node = rt_rd32(node + 8u))
            hit = (rt_rd32(node) & mask) && !(object && rt_rd32(node + 4u) == own_id);
        const int my = map_y + y;
        if (!hit && level && map_x >= 0 && map_x < map_w && my >= 0 && my < map_h)
            hit = (rt_rd32(map + 4u * ((uint32_t)my * (uint32_t)map_w + (uint32_t)map_x)) & mask) != 0;
        if (hit) break;
    }
    c->ebx = (uint32_t)y;
    c->edx = (uint32_t)row;
    rt_wr32(c->esp + 0xcu, c->ebx);
    rt_wr32(c->esp + 0x24u, c->edx);
}

// SDL.dll 0x10014030 (0x58414030 here), BlitNtoNPixelAlpha(SDL_BlitInfo*): what
// SDL_UpperBlit uses for RGBA images. Other formats run the original.
//   +0 pixels, +0xc skip, +0x10 dest pixels, +0x14 w, +0x18 h, +0x1c dest skip,
//   +0x24 source format, +0x2c dest format
extern "C" int rt_hook_blit_pixel_alpha(Cpu* c) {
    if (original_draw()) return 0;
    const uint32_t info = rt_rd32(c->esp + 4u);
    const int w = (int)rt_rd32(info + 0x14u), h = (int)rt_rd32(info + 0x18u);
    if (w <= 0 || !Format(rt_rd32(info + 0x24u)).is_sprite() || !Format(rt_rd32(info + 0x2cu)).is_screen()) return 0;
    const uint8_t* s = rt_mem + rt_rd32(info);
    uint8_t* d = rt_mem + rt_rd32(info + 0x10u);
    const ptrdiff_t s_step = (ptrdiff_t)w * 4 + (int32_t)rt_rd32(info + 0xcu);
    const ptrdiff_t d_step = (ptrdiff_t)w * 4 + (int32_t)rt_rd32(info + 0x1cu);
    for (int row = 0; row < h; ++row, s += s_step, d += d_step) blend_row(d, s, w);
    return 1;
}

// msvcr90 memcpy / memmove (both handle overlap) and memset, cdecl.
extern "C" int rt_hook_memmove(Cpu* c) {
    const uint32_t dst = rt_rd32(c->esp + 4u), src = rt_rd32(c->esp + 8u), n = rt_rd32(c->esp + 0xcu);
    std::memmove(rt_mem + dst, rt_mem + src, n);
    c->eax = dst;
    return 1;
}
extern "C" int rt_hook_memset(Cpu* c) {
    const uint32_t dst = rt_rd32(c->esp + 4u), n = rt_rd32(c->esp + 0xcu);
    std::memset(rt_mem + dst, (int)(rt_rd32(c->esp + 8u) & 255u), n);
    c->eax = dst;
    return 1;
}
