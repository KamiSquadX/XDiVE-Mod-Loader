// Texture decoding for PC mod textures: DXT1/DXT5/BC4/BC5/BC7 and Unity crunch -> RGBA32 (mip 0 only).
#include "textures.h"
#include <cstring>
#define BCDEC_IMPLEMENTATION
#include "../third_party/bcdec/bcdec.h"
#include "../third_party/crunch/crn_decomp.h"

namespace tex {
static size_t blockBytes(int fmt) { switch (fmt) { case 10: case 26: return 8; case 12: case 25: case 27: return 16; default: return 0; } }
static bool decodeBlocks(int fmt, const uint8_t* src, size_t len, int w, int h, std::vector<uint8_t>& out) {
    size_t bb = blockBytes(fmt); int bw = (w + 3) / 4, bh = (h + 3) / 4; if (!bb || len < bb * bw * bh) return false;
    int pw = bw * 4, ph = bh * 4; std::vector<uint8_t> full((size_t)pw * ph * 4, 255);
    for (int by = 0; by < bh; by++) for (int bx = 0; bx < bw; bx++) {
        const uint8_t* b = src + (by * bw + bx) * bb; uint8_t* d = &full[((size_t)by * 4 * pw + bx * 4) * 4];
        switch (fmt) {
        case 10: bcdec_bc1(b, d, pw * 4); break;
        case 12: bcdec_bc3(b, d, pw * 4); break;
        case 25: bcdec_bc7(b, d, pw * 4); break;
        case 26: { uint8_t r[16]; bcdec_bc4(b, r, 4); for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { uint8_t* p = d + (y * pw + x) * 4; p[0] = r[y * 4 + x]; p[1] = p[2] = 0; p[3] = 255; } break; }
        case 27: { uint8_t r[32]; bcdec_bc5(b, r, 8); for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { uint8_t* p = d + (y * pw + x) * 4; p[0] = r[(y * 4 + x) * 2]; p[1] = r[(y * 4 + x) * 2 + 1]; p[2] = 0; p[3] = 255; } break; }
        }
    }
    out.resize((size_t)w * h * 4); for (int y = 0; y < h; y++) memcpy(&out[(size_t)y * w * 4], &full[(size_t)y * pw * 4], (size_t)w * 4);
    return true;
}
static bool decodeCrunch(int fmt, const uint8_t* src, size_t len, int w, int h, std::vector<uint8_t>& out, std::string& err) {
    crnd::crn_texture_info ti; if (!crnd::crnd_get_texture_info(src, (uint32_t)len, &ti)) { err = "crunch header unreadable"; return false; }
    crnd::crnd_unpack_context ctx = crnd::crnd_unpack_begin(src, (uint32_t)len); if (!ctx) { err = "crunch data unreadable"; return false; }
    uint32_t bw = (ti.m_width + 3) / 4, bh = (ti.m_height + 3) / 4, bpb = crnd::crnd_get_bytes_per_dxt_block(ti.m_format);
    std::vector<uint8_t> blocks((size_t)bw * bh * bpb); void* dst[1] = {blocks.data()};
    bool ok = crnd::crnd_unpack_level(ctx, dst, (uint32_t)blocks.size(), bw * bpb, 0); crnd::crnd_unpack_end(ctx);
    if (!ok) { err = "crunch unpack failed"; return false; }
    int dxt = bpb == 8 ? 10 : 12; // crunched DXT1 -> BC1 blocks, crunched DXT5 -> BC3 blocks
    (void)fmt; if (!decodeBlocks(dxt, blocks.data(), blocks.size(), w, h, out)) { err = "crunch output size mismatch"; return false; }
    return true;
}
bool isPcCompressed(int fmt) { return fmt == 10 || fmt == 12 || fmt == 25 || fmt == 26 || fmt == 27 || fmt == 28 || fmt == 29; }
bool toRGBA(int fmt, const uint8_t* src, size_t len, int w, int h, std::vector<uint8_t>& out, std::string& err) {
    if (w <= 0 || h <= 0) { err = "empty texture"; return false; }
    if (fmt == 28 || fmt == 29) return decodeCrunch(fmt, src, len, w, h, out, err);
    if (blockBytes(fmt)) { if (decodeBlocks(fmt, src, len, w, h, out)) return true; err = "texture data too short"; return false; }
    err = "texture format " + std::to_string(fmt) + " is not supported"; return false;
}
}  // namespace tex
