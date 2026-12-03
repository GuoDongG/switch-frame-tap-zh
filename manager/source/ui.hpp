/*
 * The manager's look (v0.7.14): the PC viewer's theme (tools/raw-recv/ui.h) -
 * dark surfaces, a sky-blue accent, rounded cards whose corners come from one
 * anti-aliased disc texture, pill switches. SDL2 and SDL2_ttf only, so the PC
 * preview (tools/manager-preview) draws the same screens.
 *
 * Extended with Simplified Chinese shared-font fallback and CJK UTF-8 line wrapping
 * (2026-12-03).
 */
#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace ui {

    constexpr int W = 1280, H = 720;

    constexpr SDL_Color Bg    = {  12,  14,  18, 255 };
    constexpr SDL_Color Surf  = {  21,  24,  30, 255 };
    constexpr SDL_Color Surf2 = {  31,  35,  43, 255 };
    constexpr SDL_Color Surf3 = {  44,  49,  59, 255 };
    constexpr SDL_Color Line  = { 255, 255, 255,  20 };
    constexpr SDL_Color Ink   = { 236, 238, 243, 255 };
    constexpr SDL_Color Dim   = { 152, 160, 175, 255 };
    constexpr SDL_Color Faint = { 100, 108, 122, 255 };
    constexpr SDL_Color Acc   = {  56, 189, 248, 255 };
    constexpr SDL_Color Good  = {  52, 211, 153, 255 };
    constexpr SDL_Color Warn  = { 251, 191,  36, 255 };
    constexpr SDL_Color Bad   = { 248, 113, 113, 255 };
    /* the brand mark's Joy-Con colours (docs/hbas-banner.png) */
    constexpr SDL_Color JoyBlue = {   0, 178, 230, 255 };
    constexpr SDL_Color JoyRed  = { 255,  76,  62, 255 };

    inline SDL_Color Alpha(SDL_Color c, Uint8 a) { c.a = a; return c; }
    inline bool Same(SDL_Color a, SDL_Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

    inline SDL_Renderer *g_ren = nullptr;

    /* ---- text ------------------------------------------------------------ */

    enum Size { Small, Body, Label, Title, Big, SizeCount };
    inline constexpr int FontPx[SizeCount] = { 17, 19, 22, 30, 40 };
    inline TTF_Font *g_font[SizeCount] = {};
    inline TTF_Font *g_font_cn[SizeCount] = {};
    inline TTF_Font *g_glyphs = nullptr;          /* the console's button glyphs (NintendoExt), if there */

    struct CachedText { SDL_Texture *tex; int w, h; };
    inline std::unordered_map<std::string, CachedText> g_cache;

    inline void LoadFonts(const void *std_data, size_t std_size, const void *ext_data, size_t ext_size,
                          const void *cn_data = nullptr, size_t cn_size = 0) {
        for (int i = 0; i < SizeCount; ++i) {
            if (std_data != nullptr && std_size > 0) {
                g_font[i] = TTF_OpenFontRW(SDL_RWFromConstMem(std_data, static_cast<int>(std_size)), 1, FontPx[i]);
            }
            if (cn_data != nullptr && cn_size > 0) {
                g_font_cn[i] = TTF_OpenFontRW(SDL_RWFromConstMem(cn_data, static_cast<int>(cn_size)), 1, FontPx[i]);
            }
        }
        if (ext_data != nullptr && ext_size > 0) {
            g_glyphs = TTF_OpenFontRW(SDL_RWFromConstMem(ext_data, static_cast<int>(ext_size)), 1, 24);
        }
    }

    inline void FreeAll() {
        for (auto &e : g_cache) { SDL_DestroyTexture(e.second.tex); }
        g_cache.clear();
        for (auto *&f : g_font) { if (f) { TTF_CloseFont(f); f = nullptr; } }
        for (auto *&f : g_font_cn) { if (f) { TTF_CloseFont(f); f = nullptr; } }
        if (g_glyphs) { TTF_CloseFont(g_glyphs); g_glyphs = nullptr; }
    }

    inline uint32_t Utf8Next(const char **sp) {
        const unsigned char *s = reinterpret_cast<const unsigned char *>(*sp);
        if (!s || !*s) { return 0; }
        uint32_t cp = 0xFFFD;
        if (s[0] < 0x80) {
            cp = s[0];
            *sp += 1;
        } else if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
            cp = (static_cast<uint32_t>(s[0] & 0x1F) << 6) | static_cast<uint32_t>(s[1] & 0x3F);
            *sp += 2;
        } else if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
            cp = (static_cast<uint32_t>(s[0] & 0x0F) << 12) | (static_cast<uint32_t>(s[1] & 0x3F) << 6) | static_cast<uint32_t>(s[2] & 0x3F);
            *sp += 3;
        } else if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
            cp = (static_cast<uint32_t>(s[0] & 0x07) << 18) | (static_cast<uint32_t>(s[1] & 0x3F) << 12) | (static_cast<uint32_t>(s[2] & 0x3F) << 6) | static_cast<uint32_t>(s[3] & 0x3F);
            *sp += 4;
        } else {
            *sp += 1;
        }
        return cp;
    }

    inline TTF_Font *PrimaryFont(int size) {
        return g_font_cn[size] != nullptr ? g_font_cn[size] : g_font[size];
    }

    inline TTF_Font *PickFont(int size, uint32_t cp) {
        TTF_Font *cn = g_font_cn[size];
        TTF_Font *st = g_font[size];
        if (cn != nullptr && (cp <= 0x20 || TTF_GlyphIsProvided32(cn, cp))) { return cn; }
        if (st != nullptr && (cp <= 0x20 || TTF_GlyphIsProvided32(st, cp))) { return st; }
        return cn != nullptr ? cn : st;
    }

    struct FontRun { std::string text; TTF_Font *font; };

    inline std::vector<FontRun> SplitRuns(int size, const std::string &line) {
        std::vector<FontRun> runs;
        const char *p = line.c_str();
        while (*p) {
            const char *prev = p;
            const uint32_t cp = Utf8Next(&p);
            TTF_Font *f = PickFont(size, cp);
            if (!runs.empty() && (runs.back().font == f || cp == ' ')) {
                runs.back().text.append(prev, static_cast<size_t>(p - prev));
            } else {
                runs.push_back({ std::string(prev, static_cast<size_t>(p - prev)), f });
            }
        }
        return runs;
    }

    inline void MeasureLine(int size, const std::string &line, int *w_out, int *h_out) {
        TTF_Font *base = PrimaryFont(size);
        if (base == nullptr) { *w_out = 0; *h_out = 0; return; }
        if (line.empty()) { *w_out = 0; *h_out = TTF_FontHeight(base); return; }
        if (g_font_cn[size] == nullptr || g_font[size] == nullptr) {
            TTF_SizeUTF8(base, line.c_str(), w_out, h_out);
            return;
        }
        const auto runs = SplitRuns(size, line);
        if (runs.size() == 1 && runs[0].font != nullptr) {
            TTF_SizeUTF8(runs[0].font, line.c_str(), w_out, h_out);
            return;
        }
        int total_w = 0, max_h = TTF_FontHeight(base);
        for (const auto &r : runs) {
            if (r.font == nullptr) { continue; }
            int rw = 0, rh = 0;
            TTF_SizeUTF8(r.font, r.text.c_str(), &rw, &rh);
            total_w += rw;
            if (rh > max_h) { max_h = rh; }
        }
        *w_out = total_w;
        *h_out = max_h;
    }

    inline SDL_Surface *RenderLineSurface(int size, const std::string &line, SDL_Color opaque) {
        TTF_Font *base = PrimaryFont(size);
        if (base == nullptr) { return nullptr; }
        if (line.empty()) {
            SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 1, std::max(1, TTF_FontHeight(base)), 32, SDL_PIXELFORMAT_ARGB8888);
            if (s != nullptr) { SDL_FillRect(s, nullptr, 0); }
            return s;
        }
        if (g_font_cn[size] == nullptr || g_font[size] == nullptr) {
            return TTF_RenderUTF8_Blended(base, line.c_str(), opaque);
        }
        const auto runs = SplitRuns(size, line);
        if (runs.size() == 1 && runs[0].font != nullptr) {
            return TTF_RenderUTF8_Blended(runs[0].font, line.c_str(), opaque);
        }
        int total_w = 0, max_asc = 0, max_desc = 0;
        for (const auto &r : runs) {
            if (r.font == nullptr) { continue; }
            int rw = 0, rh = 0;
            TTF_SizeUTF8(r.font, r.text.c_str(), &rw, &rh);
            total_w += rw;
            const int asc = TTF_FontAscent(r.font);
            const int desc = rh - asc;
            if (asc > max_asc) { max_asc = asc; }
            if (desc > max_desc) { max_desc = desc; }
        }
        const int total_h = std::max(1, max_asc + max_desc);
        SDL_Surface *out = SDL_CreateRGBSurfaceWithFormat(0, std::max(1, total_w), total_h, 32, SDL_PIXELFORMAT_ARGB8888);
        if (out == nullptr) { return nullptr; }
        SDL_FillRect(out, nullptr, 0);
        int x = 0;
        for (const auto &r : runs) {
            if (r.font == nullptr) { continue; }
            SDL_Surface *seg = TTF_RenderUTF8_Blended(r.font, r.text.c_str(), opaque);
            if (seg != nullptr) {
                SDL_SetSurfaceBlendMode(seg, SDL_BLENDMODE_NONE);
                SDL_Rect dst = { x, max_asc - TTF_FontAscent(r.font), seg->w, seg->h };
                SDL_BlitSurface(seg, nullptr, out, &dst);
                x += seg->w;
                SDL_FreeSurface(seg);
            }
        }
        SDL_SetSurfaceBlendMode(out, SDL_BLENDMODE_BLEND);
        return out;
    }

    inline bool IsNoBreakStart(uint32_t cp) {
        switch (cp) {
            case ',': case '.': case ';': case ':': case '!': case '?':
            case ')': case ']': case '}': case '%':
            case 0xFF0C: /* ， */ case 0x3002: /* 。 */ case 0x3001: /* 、 */
            case 0xFF1B: /* ； */ case 0xFF1A: /* ： */ case 0xFF01: /* ！ */
            case 0xFF1F: /* ？ */ case 0xFF09: /* ） */ case 0x300B: /* 》 */
            case 0x300D: /* 」 */ case 0x3011: /* 】 */ case 0x201D: /* ” */
            case 0x2019: /* ’ */
                return true;
            default:
                return false;
        }
    }

    inline bool IsCjkBreak(uint32_t cp) {
        return cp >= 0x2E80;
    }

    inline std::vector<std::string> WrapLines(int size, const std::string &s, int wrap) {
        std::vector<std::string> out;
        size_t p_start = 0;
        while (p_start <= s.size()) {
            size_t nl = s.find('\n', p_start);
            if (nl == std::string::npos) { nl = s.size(); }
            const std::string para = s.substr(p_start, nl - p_start);
            if (wrap <= 0 || para.empty()) {
                out.push_back(para);
            } else {
                size_t line_start = 0;
                while (line_start < para.size()) {
                    size_t pos = line_start;
                    size_t fit_end = line_start;
                    size_t good_break = std::string::npos;
                    bool good_is_space = false;
                    bool overflowed = false;
                    while (pos < para.size()) {
                        const char *base_ptr = para.c_str();
                        const char *cur = base_ptr + pos;
                        const uint32_t cp = Utf8Next(&cur);
                        const size_t next_pos = static_cast<size_t>(cur - base_ptr);
                        int w = 0, h = 0;
                        MeasureLine(size, para.substr(line_start, next_pos - line_start), &w, &h);
                        if (w > wrap && pos > line_start) {
                            overflowed = true;
                            break;
                        }
                        fit_end = next_pos;
                        if (cp == ' ') {
                            good_break = pos;
                            good_is_space = true;
                        } else if (next_pos < para.size()) {
                            const char *peek = base_ptr + next_pos;
                            const uint32_t next_cp = Utf8Next(&peek);
                            if (!IsNoBreakStart(next_cp) && (IsCjkBreak(cp) || IsCjkBreak(next_cp) || cp == '/' || cp == '-')) {
                                good_break = next_pos;
                                good_is_space = false;
                            }
                        }
                        pos = next_pos;
                    }
                    if (!overflowed) {
                        out.push_back(para.substr(line_start));
                        break;
                    }
                    if (good_break != std::string::npos && good_break > line_start) {
                        out.push_back(para.substr(line_start, good_break - line_start));
                        line_start = good_is_space ? good_break + 1 : good_break;
                    } else {
                        if (fit_end == line_start) {
                            const char *base_ptr = para.c_str();
                            const char *cur = base_ptr + line_start;
                            Utf8Next(&cur);
                            fit_end = static_cast<size_t>(cur - base_ptr);
                        }
                        out.push_back(para.substr(line_start, fit_end - line_start));
                        line_start = fit_end;
                    }
                }
            }
            if (nl == s.size()) { break; }
            p_start = nl + 1;
        }
        if (out.empty()) { out.emplace_back(); }
        return out;
    }

    inline const CachedText *Render(const std::string &s, int size, SDL_Color c, int wrap = 0, bool glyph = false) {
        if (s.empty()) { return nullptr; }
        TTF_Font *f = glyph ? g_glyphs : PrimaryFont(size);
        if (f == nullptr) { return nullptr; }
        char key[48];
        std::snprintf(key, sizeof(key), "%d|%d|%02x%02x%02x%02x|%d|", size, wrap, c.r, c.g, c.b, c.a, glyph ? 1 : 0);
        const std::string k = key + s;
        if (auto it = g_cache.find(k); it != g_cache.end()) { return &it->second; }
        if (g_cache.size() > 500) {
            for (auto &e : g_cache) { SDL_DestroyTexture(e.second.tex); }
            g_cache.clear();
        }
        SDL_Color opaque = c;
        opaque.a = 255;
        SDL_Surface *surf = nullptr;
        if (glyph) {
            surf = TTF_RenderUTF8_Blended(f, s.c_str(), opaque);
        } else if (wrap <= 0 && s.find('\n') == std::string::npos) {
            surf = RenderLineSurface(size, s, opaque);
        } else {
            const auto lines = WrapLines(size, s, wrap);
            std::vector<SDL_Surface *> line_surfs;
            line_surfs.reserve(lines.size());
            int wmax = 1;
            for (const auto &line : lines) {
                SDL_Surface *ls = RenderLineSurface(size, line, opaque);
                if (ls != nullptr && ls->w > wmax) { wmax = ls->w; }
                line_surfs.push_back(ls);
            }
            const int skip = std::max(1, TTF_FontLineSkip(f));
            const int line_h = std::max(1, TTF_FontHeight(f));
            const int total_h = skip * static_cast<int>(lines.size() - 1) + line_h;
            surf = SDL_CreateRGBSurfaceWithFormat(0, wmax, total_h, 32, SDL_PIXELFORMAT_ARGB8888);
            if (surf != nullptr) {
                SDL_FillRect(surf, nullptr, 0);
                for (size_t i = 0; i < line_surfs.size(); ++i) {
                    if (line_surfs[i] != nullptr) {
                        SDL_SetSurfaceBlendMode(line_surfs[i], SDL_BLENDMODE_NONE);
                        SDL_Rect dst = { 0, static_cast<int>(i) * skip, line_surfs[i]->w, line_surfs[i]->h };
                        SDL_BlitSurface(line_surfs[i], nullptr, surf, &dst);
                        SDL_FreeSurface(line_surfs[i]);
                    }
                }
                SDL_SetSurfaceBlendMode(surf, SDL_BLENDMODE_BLEND);
            } else {
                for (SDL_Surface *ls : line_surfs) { if (ls) { SDL_FreeSurface(ls); } }
            }
        }
        if (surf == nullptr) { return nullptr; }
        CachedText t = { SDL_CreateTextureFromSurface(g_ren, surf), surf->w, surf->h };
        SDL_FreeSurface(surf);
        if (t.tex != nullptr && c.a != 255) { SDL_SetTextureAlphaMod(t.tex, c.a); }
        return &g_cache.emplace(k, t).first->second;
    }

    inline int TextW(const std::string &s, int size) { const CachedText *t = Render(s, size, Ink); return t ? t->w : 0; }

    /* align: 0 left, 1 centre, 2 right; y is the top. Returns the height drawn. */
    inline int Text(const std::string &s, int x, int y, int size, SDL_Color c, int align = 0, int wrap = 0) {
        const CachedText *t = Render(s, size, c, wrap);
        if (t == nullptr) { return 0; }
        SDL_Rect r = { x - (align == 1 ? t->w / 2 : align == 2 ? t->w : 0), y, t->w, t->h };
        SDL_RenderCopy(g_ren, t->tex, nullptr, &r);
        return t->h;
    }

    /* the height a wrapped text takes */
    inline int TextH(const std::string &s, int size, int wrap) { const CachedText *t = Render(s, size, Dim, wrap); return t ? t->h : 0; }

    /* ---- shapes ---------------------------------------------------------- */

    inline void Fill(int x, int y, int w, int h, SDL_Color c) {
        SDL_SetRenderDrawColor(g_ren, c.r, c.g, c.b, c.a);
        SDL_Rect r = { x, y, w, h };
        SDL_RenderFillRect(g_ren, &r);
    }

    /* a 96 px disc, 4x4 supersampled: the corners of every rounded shape */
    inline SDL_Texture *g_disc = nullptr;
    inline void DiscInit() {
        if (g_disc != nullptr) { return; }
        constexpr int D = 96;
        static Uint32 px[D * D];
        const float c = D / 2.0f, rr = D / 2.0f;
        for (int y = 0; y < D; ++y) {
            for (int x = 0; x < D; ++x) {
                int in = 0;
                for (int sy = 0; sy < 4; ++sy) {
                    for (int sx = 0; sx < 4; ++sx) {
                        const float fx = x + (sx + 0.5f) / 4 - c, fy = y + (sy + 0.5f) / 4 - c;
                        if (fx * fx + fy * fy <= rr * rr) { ++in; }
                    }
                }
                px[y * D + x] = (static_cast<Uint32>(in * 255 / 16) << 24) | 0xFFFFFFu;
            }
        }
        g_disc = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, D, D);
        if (g_disc != nullptr) {
            SDL_UpdateTexture(g_disc, nullptr, px, D * 4);
            SDL_SetTextureBlendMode(g_disc, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(g_disc, SDL_ScaleModeLinear);
        }
    }

    /* whole pixels: fractional edges left seams where the pieces meet */
    inline void RRect(float xf, float yf, float wf, float hf, float rf, SDL_Color c) {
        const int x = static_cast<int>(std::lround(xf)), y = static_cast<int>(std::lround(yf));
        const int w = static_cast<int>(std::lround(wf)), h = static_cast<int>(std::lround(hf));
        if (w <= 0 || h <= 0) { return; }
        int r = static_cast<int>(std::lround(rf));
        if (r > w / 2) { r = w / 2; }
        if (r > h / 2) { r = h / 2; }
        DiscInit();
        SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(g_ren, c.r, c.g, c.b, c.a);
        if (g_disc == nullptr || r < 1) { const SDL_Rect f = { x, y, w, h }; SDL_RenderFillRect(g_ren, &f); return; }
        const SDL_Rect rects[3] = { { x, y + r, w, h - 2 * r }, { x + r, y, w - 2 * r, r }, { x + r, y + h - r, w - 2 * r, r } };
        for (const SDL_Rect &f : rects) { if (f.w > 0 && f.h > 0) { SDL_RenderFillRect(g_ren, &f); } }
        SDL_SetTextureColorMod(g_disc, c.r, c.g, c.b);
        SDL_SetTextureAlphaMod(g_disc, c.a);
        constexpr int Hf = 48;
        const SDL_Rect q[4] = { { 0, 0, Hf, Hf }, { Hf, 0, Hf, Hf }, { 0, Hf, Hf, Hf }, { Hf, Hf, Hf, Hf } };
        const SDL_Rect d[4] = { { x, y, r, r }, { x + w - r, y, r, r }, { x, y + h - r, r, r }, { x + w - r, y + h - r, r, r } };
        for (int i = 0; i < 4; ++i) { SDL_RenderCopy(g_ren, g_disc, &q[i], &d[i]); }
    }

    /* a rounded outline: the ring, then the inside again */
    inline void RRectRing(float x, float y, float w, float h, float r, float t, SDL_Color ring, SDL_Color inside) {
        RRect(x, y, w, h, r, ring);
        RRect(x + t, y + t, w - 2 * t, h - 2 * t, r - t, inside);
    }

    /* the whole disc in one copy (four quarters crossed where they met) */
    inline void Disc(float cx, float cy, float r, SDL_Color c) {
        DiscInit();
        if (g_disc == nullptr) { return; }
        SDL_SetTextureColorMod(g_disc, c.r, c.g, c.b);
        SDL_SetTextureAlphaMod(g_disc, c.a);
        const SDL_FRect d = { cx - r, cy - r, 2 * r, 2 * r };
        SDL_RenderCopyF(g_ren, g_disc, nullptr, &d);
    }

    inline void Triangle(float x1, float y1, float x2, float y2, float x3, float y3, SDL_Color c) {
        const SDL_Vertex v[3] = { { { x1, y1 }, c, { 0, 0 } }, { { x2, y2 }, c, { 0, 0 } }, { { x3, y3 }, c, { 0, 0 } } };
        SDL_RenderGeometry(g_ren, nullptr, v, 3, nullptr, 0);
    }

    /* a chevron pointing left (dir -1) or right (+1), centred on cx, cy */
    inline void Chevron(float cx, float cy, float s, int dir, SDL_Color c) {
        const float t = s * 0.28f;                 /* stroke */
        const float hx = s * 0.30f, hy = s * 0.5f;
        const float tip = cx + dir * hx, back = cx - dir * hx;
        /* two quads as four triangles */
        Triangle(back, cy - hy, back + dir * t, cy - hy, tip, cy, c);
        Triangle(back + dir * t, cy - hy, tip + dir * t, cy, tip, cy, c);
        Triangle(back, cy + hy, back + dir * t, cy + hy, tip, cy, c);
        Triangle(back + dir * t, cy + hy, tip + dir * t, cy, tip, cy, c);
    }

    /* an on/off switch, its right edge at xr, centred on cy */
    inline void Toggle(float xr, float cy, bool on, SDL_Color on_color = Acc) {
        const float w = 58, h = 32, knob = 24, inset = 4, x = xr - w, y = cy - h / 2;
        RRect(x, y, w, h, h / 2, on ? on_color : Surf3);
        Disc(on ? x + w - inset - knob / 2 : x + inset + knob / 2, cy, knob / 2, on ? Ink : Dim);
    }

    /* a small rounded label: text on a tinted pill. Returns its width. */
    inline int Chip(const std::string &s, int x, int y, SDL_Color c, int align = 0) {
        const int w = TextW(s, Small) + 22, h = 28;
        const int x0 = align == 2 ? x - w : x;
        RRect(x0, y, w, h, h / 2, Alpha(c, 38));
        Text(s, x0 + 11, y + 4, Small, c);
        return w;
    }

    /* a controller button: the console's own glyph when its font is there,
     * else a disc with the letter (the PC preview) */
    inline int Button(const char *glyph, char letter, int x, int cy) {
        if (g_glyphs != nullptr) {
            if (const CachedText *t = Render(glyph, 0, Ink, 0, true)) {
                SDL_Rect r = { x, cy - t->h / 2, t->w, t->h };
                SDL_RenderCopy(g_ren, t->tex, nullptr, &r);
                return t->w;
            }
        }
        Disc(x + 13, cy, 13, Ink);
        const char s[2] = { letter, 0 };
        Text(s, x + 13, cy - 11, Small, Bg, 1);
        return 26;
    }

    /* the brand mark: two Joy-Con with a screen and a play triangle between
     * (docs/hbas-banner.png), h tall */
    inline void Logo(float x, float y, float h) {
        const float jw = std::round(h * 0.30f), gap = std::max(1.0f, std::round(h * 0.05f)), sw = std::round(h * 0.92f);
        const float sh = std::round(h * 0.86f), sy = y + std::round((h - sh) / 2);
        RRect(x, y, jw, h, jw / 2, JoyBlue);
        RRect(x + jw + gap, sy, sw, sh, std::round(h * 0.12f), Surf3);
        RRect(x + jw + gap + sw + gap, y, jw, h, jw / 2, JoyRed);
        Disc(x + jw / 2, y + h * 0.30f, h * 0.075f, Bg);
        Disc(x + jw + gap + sw + gap + jw / 2, y + h * 0.66f, h * 0.075f, Bg);
        const float cx = x + jw + gap + sw / 2 + h * 0.04f, cy = y + h / 2, s = h * 0.22f;
        Triangle(cx - s * 0.8f, cy - s, cx - s * 0.8f, cy + s, cx + s, cy, Ink);
    }

}
