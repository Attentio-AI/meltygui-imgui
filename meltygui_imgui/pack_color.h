// A Melty colour (extended sRGB floats) packed into imgui's 32-bit vertex colour, in doubles, to the
// very bytes the Python packer gave (MeltyGUI hdr_color.py holds the layout and the decoding shader):
// bit 31 says plain sRGB bytes, bits 24..30 are alpha, else the bytes are Rec. 2020 on a log curve.
// Levers: color_curve_set (range, octaves), color_gamut_set (the matrix); core.pyx binds them.
#pragma once
#include <math.h>
#include <stdint.h>

namespace meltygui {

struct ColorCurve {
    double range = 64.0, octaves = 12.0;        // Toggles.HDR.vertex_range, vertex_octaves
    double gamut[3][3] = {                      // linear sRGB to linear Rec. 2020 (hdr_color.SRGB_TO_BT2020)
        {0.6274039409879355, 0.3292829774978541, 0.04331308151421036},
        {0.06909727778274018, 0.919540438674391, 0.011362283542869014},
        {0.016391420754644927, 0.08801332126905458, 0.8955952579763005}};
};
inline ColorCurve& color_curve() { static ColorCurve value; return value; }
inline void color_curve_set(double range, double octaves) { color_curve().range = range; color_curve().octaves = octaves; }
inline void color_gamut_set(const double* rows) {
    for (int at = 0; at < 9; at++) color_curve().gamut[at / 3][at % 3] = rows[at];
}

// a * b, rounded before anything is added to it: a fused multiply-add would round once where Python
// rounds twice, and a byte could differ. Free where the compiler has no such instruction to use.
inline double color_product(double a, double b) {
#if defined(__FMA__) || defined(__AVX2__) || defined(__aarch64__) || defined(_M_ARM64) || defined(__FP_FAST_FMA)
    volatile double product = a * b;
    return product;
#else
    return a * b;
#endif
}

// Extended sRGB decode: the curve mirrored for negatives, no ceiling.
inline double color_decode(double c) {
    double s = c < 0.0 ? -1.0 : 1.0;
    c = fabs(c);
    return c <= 0.04045 ? s * c / 12.92 : s * pow((c + 0.055) / 1.055, 2.4);
}

// One linear Rec. 2020 channel on the log curve: code 0 is exactly 0, 1..255 span the octaves below the range.
inline uint32_t color_code(double v, const ColorCurve& curve) {
    v = v > 0.0 ? v : 0.0;                      // a NaN is 0 too
    v = v < curve.range ? v : curve.range;
    if (!(v > 0.0)) return 0;
    double code = 1.0 + color_product(254.0, 1.0 + log2(v / curve.range) / curve.octaves) + 0.5;
    return code >= 255.0 ? 255 : code >= 1.0 ? (uint32_t)code : 0;
}

inline uint32_t pack_color(double r, double g, double b, double a) {
    double level = color_product(a, 127.0) + 0.5;
    uint32_t alpha = (level >= 127.0 ? 127u : level >= 1.0 ? (uint32_t)level : 0u) << 24;      // a NaN is 0
    // Inside sRGB, and a little under zero: noise of colour math, not a colour outside the gamut.
    if (r >= -0.02 && g >= -0.02 && b >= -0.02 && r <= 1.0 && g <= 1.0 && b <= 1.0) {
        r = r > 0.0 ? r : 0.0; g = g > 0.0 ? g : 0.0; b = b > 0.0 ? b : 0.0;
        return 0x80000000u | alpha | ((uint32_t)(color_product(b, 255.0) + 0.5) << 16)
               | ((uint32_t)(color_product(g, 255.0) + 0.5) << 8) | (uint32_t)(color_product(r, 255.0) + 0.5);
    }
    const ColorCurve& curve = color_curve();
    double v[3] = {color_decode(r), color_decode(g), color_decode(b)};
    uint32_t packed = alpha;
    for (int at = 0; at < 3; at++) {
        const double* m = curve.gamut[at];
        packed |= color_code(color_product(m[0], v[0]) + color_product(m[1], v[1]) + color_product(m[2], v[2]), curve) << (8 * at);
    }
    return packed;
}

// The four floats an imgui style entry holds for the colour: imgui rounds them back to the packed bytes.
inline void style_color(double r, double g, double b, double a, double* out) {
    uint32_t packed = pack_color(r, g, b, a);
    for (int at = 0; at < 4; at++) out[at] = ((packed >> (8 * at)) & 0xFF) / 255.0;
}

}  // namespace meltygui
