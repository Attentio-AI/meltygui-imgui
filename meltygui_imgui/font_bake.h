#pragma once
// Fonts made off the render thread, and stand-ins drawn while they are (core.pyx: FontAtlas, font_stand_in).
//
// - A stand-in (ImFontStandIn, imgui_draw.cpp) is a font of a size that is not baked yet: the glyph
//   bitmaps of a baked font of the atlas, the metrics a bake of its own size will have.
// - A bake (atlas_bake) fills and builds an atlas of its own with no GIL and no ImGui context, then
//   hints it (hint_font). The live atlas takes its contents between frames (atlas_adopt), and the
//   old contents are freed on a thread (atlas_release).
// - Each atlas keeps what its fonts point into (AtlasKeep): the font bytes and glyph ranges a bake
//   copied, and the stand-ins made over its fonts. They go with its contents: freed by
//   ImFontAtlas::Clear (its hook calls atlas_forget), swapped by atlas_adopt.
#include "imgui.h"
#include "relative_style.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// FreeType's public headers give the layout of its faces and glyph slots; its functions are looked up
// in the library set_freetype opens (dlopen), so nothing links it. Without the headers (macOS, iOS)
// nothing is hinted. Lever: setup.py lists where they are looked for.
#if defined(__has_include)
#if __has_include(<ft2build.h>) && __has_include(<dlfcn.h>)
#include <dlfcn.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_LCD_FILTER_H
#define MELTY_HINTS 1
#endif
#endif

// imgui_draw.cpp: they use its stb_truetype.
// A font drawn with the glyph bitmaps of `src` and the metrics of a bake of `target[0..count)`.
ImFont* ImFontStandIn(const ImFont* src, const ImFontConfig* target, int count);
// Whether stb_truetype can read `size` bytes of `data` as a font: its table directory lies inside them.
bool ImFontDataUsable(const void* data, int size);
// imgui.cpp: set on a thread that builds or frees an atlas of its own; MemAlloc counts nothing in GImGui there.
extern thread_local bool GImBakeThread;

namespace meltygui {

struct BakeThread {
    bool was = GImBakeThread;
    BakeThread() { GImBakeThread = true; }
    ~BakeThread() { GImBakeThread = was; }
};

// --- What an atlas keeps -------------------------------------------------------------------------
struct AtlasKeep {
    std::vector<std::vector<unsigned char>> data;   // font files, one copy per file of a bake
    std::vector<std::vector<ImWchar>> ranges;       // glyph ranges, one per entry that has them
    std::vector<ImFont*> stand_ins;
};
// Taken by the render thread (stand-ins, adopt) and a bake or release thread, so held under a lock.
// Never destroyed: a bake thread abandoned at exit may still reach it.
struct AtlasKeeps {
    std::mutex lock;
    std::unordered_map<const ImFontAtlas*, AtlasKeep> by_atlas;
};
inline AtlasKeeps& atlas_keeps() { static AtlasKeeps* value = new AtlasKeeps(); return *value; }

inline AtlasKeep keep_take(const ImFontAtlas* atlas) {
    AtlasKeeps& keeps = atlas_keeps();
    std::lock_guard<std::mutex> hold(keeps.lock);
    auto found = keeps.by_atlas.find(atlas);
    if (found == keeps.by_atlas.end()) return AtlasKeep();
    AtlasKeep kept = std::move(found->second);
    keeps.by_atlas.erase(found);
    return kept;
}
inline void keep_put(const ImFontAtlas* atlas, AtlasKeep&& kept) {
    if (kept.data.empty() && kept.ranges.empty() && kept.stand_ins.empty()) return;
    AtlasKeeps& keeps = atlas_keeps();
    std::lock_guard<std::mutex> hold(keeps.lock);
    AtlasKeep& into = keeps.by_atlas[atlas];
    for (auto& data : kept.data) into.data.push_back(std::move(data));
    for (auto& ranges : kept.ranges) into.ranges.push_back(std::move(ranges));
    into.stand_ins.insert(into.stand_ins.end(), kept.stand_ins.begin(), kept.stand_ins.end());
}

// Frees stand-ins, and what the binding was told of them and answered with them (relative_style.h).
// On the render thread, between frames: the font maps are its own.
inline void stand_ins_free(const std::vector<ImFont*>& fonts) {
    if (fonts.empty()) return;
    std::unordered_set<ImFont*> gone(fonts.begin(), fonts.end());
    for (ImFont* font : fonts) { font_faces().erase(font); fonts_untold().erase(font); }
    auto& found = fonts_found();
    for (auto it = found.begin(); it != found.end();) it = gone.count(it->second) ? found.erase(it) : std::next(it);
    ++fonts_told();
    for (ImFont* font : fonts) IM_DELETE(font);
}

// Between frames the host can retire temporary sizes without rebuilding the atlas.
inline void discard_stand_ins(const ImFontAtlas* atlas, const std::vector<ImFont*>& expired) {
    std::unordered_set<ImFont*> remove(expired.begin(), expired.end());
    std::vector<ImFont*> gone;
    {
        AtlasKeeps& keeps = atlas_keeps();
        std::lock_guard<std::mutex> hold(keeps.lock);
        auto found = keeps.by_atlas.find(atlas);
        if (found == keeps.by_atlas.end()) return;
        auto& fonts = found->second.stand_ins;
        auto first = std::partition(fonts.begin(), fonts.end(), [&](ImFont* font) { return !remove.count(font); });
        gone.assign(first, fonts.end());
        fonts.erase(first, fonts.end());
    }
    stand_ins_free(gone);
}
// ImFontAtlas::Clear has freed the contents of `atlas`: so go its copies and its stand-ins.
inline void atlas_forget(const ImFontAtlas* atlas) {
    AtlasKeep kept = keep_take(atlas);
    stand_ins_free(kept.stand_ins);
}

inline unsigned char* atlas_alpha(const ImFontAtlas* atlas) { return atlas->TexPixelsAlpha8; }

inline int stand_ins_of(const ImFontAtlas* atlas) {
    AtlasKeeps& keeps = atlas_keeps();
    std::lock_guard<std::mutex> hold(keeps.lock);
    auto found = keeps.by_atlas.find(atlas);
    return found == keeps.by_atlas.end() ? 0 : (int)found->second.stand_ins.size();
}

// --- Stand-ins -----------------------------------------------------------------------------------
// One source of a stand-in's metrics, as the bake of its size will add it: the base file first,
// then each merge. `data` and `ranges` are the caller's for the call only.
struct StandInTarget {
    const unsigned char* data; int bytes;
    float size;
    const ImWchar* ranges;      // pairs then 0, or null: ImGui's default
    bool snap; float spacing_x;
};

inline ImFont* stand_in_make(const ImFont* source, const StandInTarget* targets, int count) {
    std::vector<ImFontConfig> configs(count);
    for (int i = 0; i < count; i++) {
        ImFontConfig& cfg = configs[i];
        cfg.FontData = (void*)targets[i].data;
        cfg.FontDataSize = targets[i].bytes;
        cfg.FontDataOwnedByAtlas = false;
        cfg.SizePixels = targets[i].size;
        cfg.GlyphRanges = targets[i].ranges;
        cfg.MergeMode = i > 0;
        cfg.PixelSnapH = targets[i].snap;
        cfg.GlyphExtraSpacing.x = targets[i].spacing_x;
    }
    ImFont* font = ImFontStandIn(source, configs.data(), count);
    AtlasKeep kept;
    kept.stand_ins.push_back(font);
    keep_put(source->ContainerAtlas, std::move(kept));
    return font;
}

// --- FreeType ------------------------------------------------------------------------------------
#ifdef MELTY_HINTS
struct FreeType {
    FT_Error (*init)(FT_Library*);
    FT_Error (*done)(FT_Library);
    FT_Error (*memory_face)(FT_Library, const FT_Byte*, FT_Long, FT_Long, FT_Face*);
    FT_Error (*done_face)(FT_Face);
    FT_Error (*char_size)(FT_Face, FT_F26Dot6, FT_F26Dot6, FT_UInt, FT_UInt);
    FT_UInt (*char_index)(FT_Face, FT_ULong);
    FT_Error (*load_char)(FT_Face, FT_ULong, FT_Int32);
    FT_Error (*render)(FT_GlyphSlot, FT_Render_Mode);
    FT_Error (*lcd_filter)(FT_Library, FT_LcdFilter);   // optional: freetype-py sets the default filter
    bool ready() const { return init && done && memory_face && done_face && char_size && char_index && load_char && render; }
};
#else
struct FreeType { bool ready() const { return false; } };
#endif
// Set once, before the first bake (set_freetype); a bake copies it.
inline FreeType& freetype() { static FreeType value = {}; return value; }

// Opens the library at `path` and looks up FreeType's functions in it (core.pyx: set_freetype).
// Returns whether a bake hints. When it does not open, `error` gets dlerror's message and nothing changes.
inline bool freetype_load(const char* path, const char** error) {
#ifdef MELTY_HINTS
    void* library = dlopen(path, RTLD_NOW | RTLD_LOCAL);       // never closed: a bake may be calling it
    if (!library) { *error = dlerror(); return false; }
    auto find = [library](const char* name) { return dlsym(library, name); };
    FreeType& ft = freetype();
    ft.init = (decltype(ft.init))find("FT_Init_FreeType");
    ft.done = (decltype(ft.done))find("FT_Done_FreeType");
    ft.memory_face = (decltype(ft.memory_face))find("FT_New_Memory_Face");
    ft.done_face = (decltype(ft.done_face))find("FT_Done_Face");
    ft.char_size = (decltype(ft.char_size))find("FT_Set_Char_Size");
    ft.char_index = (decltype(ft.char_index))find("FT_Get_Char_Index");
    ft.load_char = (decltype(ft.load_char))find("FT_Load_Char");
    ft.render = (decltype(ft.render))find("FT_Render_Glyph");
    ft.lcd_filter = (decltype(ft.lcd_filter))find("FT_Library_SetLcdFilter");
    return ft.ready();
#else
    (void)path; (void)error;
    return false;
#endif
}

// Lever: the texels of empty room stb leaves left of and above each glyph in the atlas of a bake
// with an entry to hint (ImFontAtlas::TexGlyphPadding, ImGui's 1 otherwise): what its hinted bitmap
// may grow into. 4 holds every glyph of the UI ranges of DejaVu Sans (regular, bold, extralight) and
// JetBrains Mono from 6 to 32 px.
const int GLYPH_ROOM = 4;

#ifdef MELTY_HINTS
// stb_truetype has no hinter: a 1.3 px stem or an x-height at 8.25 px lands where the outline puts
// it and smears over two rows. FreeType's light autohinter grid-fits the outline vertically, and its
// LCD render gives 3 subpixel coverages a pixel: the layout the LCD text shader reads from the 3x
// atlas. Horizontally the outline takes the x of the autohinter's mono fit on a grid three times as
// fine, one step a subpixel: every stem edge is on a subpixel at every size (light and LCD fits leave
// x as the outline has it, so a stem's subpixels changed with the size). The hinted bitmap goes in
// the glyph's place, its stb rect with the room stb left of and above it, after an empty first
// column and row, and the glyph's quad and UVs move to it: thirds of a pixel across and whole rows,
// so it stays on the grid. The quad holds the ink and a texel more on a side whose outermost ink is
// a pixel's far subpixel (a blue first, a red last): every pixel the glyph inks runs the shader, and
// its taps a texel past the quad read the empty first column, or the next place's. One that does
// not fit keeps stb's (`kept`).
// It is the Python pass of tests/test_font_hint.py (the oracle), byte for byte: each codepoint of
// the font's ranges as its probe drew it (FindGlyph with the fallback, one glyph once), the baseline
// and the 26.6 size in double precision. Lever: the load flags.
inline void hint_font(const FreeType& ft, FT_Face face, ImFontAtlas* atlas, const ImFont* font,
                      const ImWchar* ranges, double size, int* hinted, int* kept) {
    const int box = face->ascender - face->descender;
    if (box <= 0) return;
    const double scale = size / box;
    const int baseline = (int)std::floor(face->ascender * scale + 1);
    const FT_F26Dot6 em = (FT_F26Dot6)std::nearbyint(size * face->units_per_EM / box * 64);
    if (ft.char_size(face, 0, em, 72, 72)) return;
    const int width = atlas->TexWidth, height = atlas->TexHeight, room = atlas->TexGlyphPadding;
    unsigned char* alpha = atlas->TexPixelsAlpha8;
    const FT_Int32 flags = FT_LOAD_TARGET_LIGHT | FT_LOAD_FORCE_AUTOHINT | FT_LOAD_NO_BITMAP;
    const FT_Int32 subpixel = FT_LOAD_TARGET_MONO | FT_LOAD_FORCE_AUTOHINT | FT_LOAD_NO_BITMAP;
    std::vector<FT_Pos> xs;
    std::unordered_set<const ImFontGlyph*> seen;
    for (const ImWchar* range = ranges; range[0]; range += 2)
        for (unsigned int c = range[0]; c <= range[1]; c++) {
            const ImFontGlyph* glyph = font->FindGlyph((ImWchar)c);
            if (!glyph || !glyph->Visible)
                continue;
            const int tx0 = (int)std::nearbyint((double)glyph->U0 * width), ty0 = (int)std::nearbyint((double)glyph->V0 * height);
            const int tx1 = (int)std::nearbyint((double)glyph->U1 * width), ty1 = (int)std::nearbyint((double)glyph->V1 * height);
            if (!seen.insert(glyph).second)
                continue;                                   // the fallback glyph again
            if (!ft.char_index(face, c))
                continue;
            xs.clear();
            if (!ft.char_size(face, 0, em, 216, 72) && !ft.load_char(face, c, subpixel))
                for (int i = 0; i < face->glyph->outline.n_points; i++) xs.push_back(face->glyph->outline.points[i].x);
            if (ft.char_size(face, 0, em, 72, 72) || ft.load_char(face, c, flags))
                continue;
            FT_Outline& outline = face->glyph->outline;
            if ((int)xs.size() == outline.n_points)
                for (int i = 0; i < outline.n_points; i++)
                    outline.points[i].x = (FT_Pos)std::floor(xs[i] / 3.0 + 0.5);
            if (ft.render(face->glyph, FT_RENDER_MODE_LCD))
                continue;
            const FT_GlyphSlot slot = face->glyph;
            const FT_Bitmap& bitmap = slot->bitmap;
            const int rows = (int)bitmap.rows, columns = (int)bitmap.width, pitch = std::abs(bitmap.pitch);
            int i0 = rows, i1 = 0, j0 = columns, j1 = 0;     // the ink: rows [i0, i1), columns [j0, j1)
            for (int r = 0; r < rows; r++)
                for (int j = 0; j < columns; j++)
                    if (bitmap.buffer[(size_t)r * pitch + j]) {
                        i0 = std::min(i0, r); i1 = std::max(i1, r + 1);
                        j0 = std::min(j0, j); j1 = std::max(j1, j + 1);
                    }
            if (i1 <= i0)
                continue;
            // Column j of the bitmap is at x = bitmap_left + j / 3: its subpixel is j % 3.
            // A fractional pen can put either edge on the far stripe. Include a clear texel
            // on both sides so every covered pixel centre stays inside the quad at all phases.
            const bool phases = !font->ConfigData->PixelSnapH;
            const int left = phases || j0 % 3 == 2, right = phases || (j1 - 1) % 3 == 0;
            const int quad = j1 - j0 + left + right;
            const int px0 = tx0 - room, py0 = ty0 - room;            // the place: [px0, tx1) x [py0, ty1)
            const int beyond = tx1 == width;                        // nothing past the atlas to tap: keep a column
            if (1 + quad + beyond > tx1 - px0 || 1 + i1 - i0 > ty1 - py0) { ++*kept; continue; }
            for (int y = ty0; y < ty1; y++)
                memset(alpha + (size_t)y * width + tx0, 0, (size_t)(tx1 - tx0));
            for (int r = i0; r < i1; r++)
                memcpy(alpha + (size_t)(py0 + 1 + r - i0) * width + px0 + 1 + left, bitmap.buffer + (size_t)r * pitch + j0, (size_t)(j1 - j0));
            ImFontGlyph* placed = const_cast<ImFontGlyph*>(glyph);
            const double x0 = slot->bitmap_left + (j0 - left) / 3.0, y0 = baseline - slot->bitmap_top + i0;
            placed->X0 = (float)x0; placed->X1 = (float)(x0 + quad / 3.0);
            placed->Y0 = (float)y0; placed->Y1 = (float)(y0 + (i1 - i0));
            placed->U0 = (float)(px0 + 1) / width; placed->U1 = (float)(px0 + 1 + quad) / width;
            placed->V0 = (float)(py0 + 1) / height; placed->V1 = (float)(py0 + 1 + i1 - i0) / height;
            ++*hinted;
        }
}
#endif

// --- A bake --------------------------------------------------------------------------------------
// One font of a bake, as AddFont takes them (a merge folds into the latest base). `data` and
// `ranges` are the caller's until atlas_bake returns; the atlas keeps copies.
struct BakeEntry {
    const unsigned char* data; int bytes;
    double size;                // pixels; stb gets it as a float, the hint as given
    const ImWchar* ranges;      // pairs then 0, or null: ImGui's default
    bool merge; int oversample; bool snap; float spacing_x, spacing_y; bool hint;
};
// A width to try (0: ImGui's own choice) and the horizontal oversampling it caps each entry at.
struct BakeRung { int width, oversample; };
struct BakeResult {
    int rung = -1;                      // the rung used, -1: none fit (the last build stays)
    std::vector<ImFont*> fonts;         // per entry, the font it was added into, or null when skipped
    std::vector<int> hinted, kept;      // per entry, glyphs hinted and glyphs left as stb made them
    double build_ms = 0.0, hint_ms = 0.0;
};

inline double ms_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// Fills and builds `atlas` (no GIL, no ImGui context), then hints the entries marked `hint` whose
// oversampling is 3 (the LCD layout). A rung the first build's texel count already rules out
// (texels * cap > width * max_texture * 3) is skipped. An entry stb cannot read is skipped with its merges.
// With nothing to add the atlas holds ImGui's default font, as get_tex_data_as_alpha8 makes it.
inline void atlas_bake(ImFontAtlas* atlas, const BakeEntry* entries, int count, const BakeRung* rungs, int rung_count,
                       int max_texture, BakeResult* out) {
    BakeThread here;
    const auto start = std::chrono::steady_clock::now();
    AtlasKeep kept;
    std::vector<const unsigned char*> copies(count);
    std::vector<const ImWchar*> ranges(count);
    std::vector<bool> added(count);
    std::unordered_map<const unsigned char*, const unsigned char*> copied;
    bool base = false;
    for (int i = 0; i < count; i++) {
        const BakeEntry& entry = entries[i];
        auto found = copied.find(entry.data);
        if (found == copied.end()) {
            kept.data.emplace_back(entry.data, entry.data + entry.bytes);
            found = copied.emplace(entry.data, kept.data.back().data()).first;
        }
        copies[i] = found->second;
        if (entry.ranges) {
            const ImWchar* end = entry.ranges;
            while (*end) end++;
            kept.ranges.emplace_back(entry.ranges, end + 1);
            ranges[i] = kept.ranges.back().data();
        }
        const bool usable = entry.size > 0.0 && ImFontDataUsable(copies[i], entry.bytes);
        base = entry.merge ? base : usable;
        added[i] = usable && base;
    }
    int room = 1;
    for (int i = 0; i < count; i++)
        if (added[i] && entries[i].hint && !entries[i].merge)
            room = std::max(room, GLYPH_ROOM + (entries[i].snap ? 0 : 2));
    out->fonts.assign(count, nullptr);
    out->hinted.assign(count, 0);
    out->kept.assign(count, 0);
    out->rung = -1;
    long long texels = 0;
    int cap = 0;                            // the oversampling cap of the rung built last
    for (int r = 0; r < rung_count; r++) {
        const BakeRung& rung = rungs[r];
        if (texels * rung.oversample > (long long)rung.width * max_texture * 3)
            continue;
        atlas->Clear();
        atlas->TexDesiredWidth = rung.width;
        atlas->TexGlyphPadding = room;
        cap = rung.oversample;
        for (int i = 0; i < count; i++) {
            if (!added[i])
                continue;
            const BakeEntry& entry = entries[i];
            ImFontConfig cfg;
            // Owned, so AddFont takes the pointer instead of copying it; then not owned, so Clear
            // leaves the copy to the keep.
            cfg.FontData = (void*)copies[i];
            cfg.FontDataSize = entry.bytes;
            cfg.FontDataOwnedByAtlas = true;
            cfg.SizePixels = (float)entry.size;
            cfg.GlyphRanges = ranges[i];
            cfg.MergeMode = entry.merge;
            cfg.OversampleH = std::min(entry.oversample, rung.oversample);
            cfg.OversampleV = 1;
            cfg.PixelSnapH = entry.snap;
            cfg.GlyphExtraSpacing = ImVec2(entry.spacing_x, entry.spacing_y);
            out->fonts[i] = atlas->AddFont(&cfg);
            atlas->ConfigData.back().FontDataOwnedByAtlas = false;
        }
        if (atlas->ConfigData.empty())
            atlas->AddFontDefault();
        if (!atlas->Build())
            throw std::runtime_error("FontAtlas.bake: stb_truetype could not read a font");
        if (atlas->TexHeight <= max_texture) {
            out->rung = r;
            break;
        }
        if (!texels)
            texels = (long long)atlas->TexWidth * atlas->TexHeight;
    }
    keep_put(atlas, std::move(kept));
    out->build_ms = ms_since(start);
    const auto hint_start = std::chrono::steady_clock::now();
#ifdef MELTY_HINTS
    const FreeType ft = freetype();
    bool wanted = false;
    for (int i = 0; i < count; i++)
        wanted |= entries[i].hint && !entries[i].merge && out->fonts[i] && atlas->TexPixelsAlpha8;
    FT_Library library = nullptr;
    if (wanted && ft.ready() && !ft.init(&library)) {
        if (ft.lcd_filter)
            ft.lcd_filter(library, FT_LCD_FILTER_DEFAULT);     // as freetype-py's library; failure is fine
        std::unordered_map<const unsigned char*, FT_Face> faces;
        for (int i = 0; i < count; i++) {
            const BakeEntry& entry = entries[i];
            const ImFont* font = out->fonts[i];
            // A font with no glyph in its ranges is left unloaded by the build (no ContainerAtlas).
            if (!entry.hint || entry.merge || !font || !font->IsLoaded() || std::min(entry.oversample, cap) != 3)
                continue;
            FT_Face& face = faces[copies[i]];
            if (!face && ft.memory_face(library, copies[i], entry.bytes, 0, &face))
                continue;
            hint_font(ft, face, atlas, font, ranges[i] ? ranges[i] : atlas->GetGlyphRangesDefault(), entry.size,
                      &out->hinted[i], &out->kept[i]);
        }
        for (auto& face : faces)
            if (face.second) ft.done_face(face.second);
        ft.done(library);
    }
#endif
    out->hint_ms = ms_since(hint_start);
}

// Frees the contents of an atlas of its own: on any thread, with no GIL.
inline void atlas_release(ImFontAtlas* atlas) {
    BakeThread here;
    atlas->Clear();
}

inline ImFontAtlas* atlas_new() { BakeThread here; return IM_NEW(ImFontAtlas)(); }   // counted in no context, as its contents
inline void atlas_delete(ImFontAtlas* atlas) { BakeThread here; IM_DELETE(atlas); }

// Between frames: `live` takes the contents `baked` built and `baked` takes the old ones; TexID
// stays with each. Its fonts and every font pointer told the binding stay valid until baked is
// released. The stand-ins made over the old contents are freed, and what the binding was told is
// forgotten: the host tells the new fonts (set_style_fonts).
inline void atlas_adopt(ImFontAtlas* live, ImFontAtlas* baked) {
    IM_ASSERT(!live->Locked && !baked->Locked && "Cannot adopt into a locked ImFontAtlas between NewFrame() and Render()!");
    std::swap(live->TexPixelsUseColors, baked->TexPixelsUseColors);
    std::swap(live->TexPixelsAlpha8, baked->TexPixelsAlpha8);
    std::swap(live->TexPixelsRGBA32, baked->TexPixelsRGBA32);
    std::swap(live->TexWidth, baked->TexWidth);
    std::swap(live->TexHeight, baked->TexHeight);
    std::swap(live->TexUvScale, baked->TexUvScale);
    std::swap(live->TexUvWhitePixel, baked->TexUvWhitePixel);
    live->Fonts.swap(baked->Fonts);
    live->CustomRects.swap(baked->CustomRects);
    live->ConfigData.swap(baked->ConfigData);
    for (int i = 0; i < IM_ARRAYSIZE(live->TexUvLines); i++)
        std::swap(live->TexUvLines[i], baked->TexUvLines[i]);
    std::swap(live->PackIdMouseCursors, baked->PackIdMouseCursors);
    std::swap(live->PackIdLines, baked->PackIdLines);
    for (ImFont* font : live->Fonts) font->ContainerAtlas = live;
    for (ImFont* font : baked->Fonts) font->ContainerAtlas = baked;
    AtlasKeep old = keep_take(live), fresh = keep_take(baked);
    for (ImFont* font : fresh.stand_ins) font->ContainerAtlas = live;
    std::vector<ImFont*> gone = std::move(old.stand_ins);
    old.stand_ins.clear();
    keep_put(live, std::move(fresh));
    keep_put(baked, std::move(old));
    fonts_forget();
    stand_ins_free(gone);
}

} // namespace meltygui
