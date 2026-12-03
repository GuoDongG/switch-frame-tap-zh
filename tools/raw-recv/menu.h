/* menu.h - v0.5: the viewer's text and drawing basics, and the home screen's
 * state (v0.7.12: the screen itself is drawn in ui.h). Drawn with SDL2 alone:
 * on Windows, UTF-8 glyphs are rasterized on demand via Win32 GDI (Microsoft
 * YaHei UI) into a linear-filtered SDL_Texture atlas; other platforms keep the
 * built-in DejaVu Sans atlas (tools/raw-recv/gen_font.py).
 *
 * Modified 2026-12-03: UTF-8 decoder and Win32 GDI Simplified Chinese glyph cache.
 */
#ifndef _WIN32
#include "font_dejavu.h"
#endif

enum { MENU_WAITING = 0, MENU_NODRIVER, MENU_WRONG_DEVICE, MENU_CONNECTED, MENU_PAUSED };

static int g_menu = 0;                 /* the menu is on screen (not a frame) */
static int g_menu_state = MENU_WAITING;
static char g_menu_err[64] = "";       /* the libusb error for MENU_NODRIVER */
static char g_menu_other[64] = "";     /* the other USB program (SysDVR) for MENU_WRONG_DEVICE */
static SDL_Texture *g_font_tex = NULL;
static SDL_Renderer *g_font_ren = NULL;

static int utf8_next(const char **sp, uint32_t *out)
{
    const unsigned char *s = (const unsigned char *)*sp;
    if (!s || !*s) return 0;
    uint32_t cp;
    if (s[0] < 0x80) {
        cp = s[0];
        *sp += 1;
    } else if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        cp = ((uint32_t)(s[0] & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
        *sp += 2;
    } else if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (uint32_t)(s[2] & 0x3F);
        *sp += 3;
    } else if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        cp = ((uint32_t)(s[0] & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) | ((uint32_t)(s[2] & 0x3F) << 6) | (uint32_t)(s[3] & 0x3F);
        *sp += 4;
    } else {
        cp = '?';
        *sp += 1;
    }
    *out = cp;
    return 1;
}

#ifdef _WIN32
enum { ZH_ATLAS_W = 2048, ZH_ATLAS_H = 2048, ZH_HASH_CAP = 8192, ZH_DIB_W = 192, ZH_DIB_H = 112, ZH_MIN_PX = 10, ZH_MAX_PX = 72 };

typedef struct {
    uint64_t key;
    unsigned short ax, ay, gw, gh;
    short xoff, adv;
    unsigned char has_tex;
} zh_glyph_t;

static zh_glyph_t g_zh_tab[ZH_HASH_CAP];
static int g_zh_ax = 0, g_zh_ay = 0, g_zh_row_h = 0;
static HDC g_zh_dc = NULL;
static HBITMAP g_zh_bmp = NULL;
static Uint32 *g_zh_bits = NULL;
static HFONT g_zh_fonts[ZH_MAX_PX + 1][2];
static short g_zh_ytrim[ZH_MAX_PX + 1][2];
static short g_zh_cellh[ZH_MAX_PX + 1][2];
static const wchar_t *g_zh_face = NULL;

static int zh_dc_ready(void)
{
    if (g_zh_dc && g_zh_bits && g_zh_face) return 1;
    if (!g_zh_dc) {
        g_zh_dc = CreateCompatibleDC(NULL);
        if (!g_zh_dc) return 0;
        BITMAPINFO bi;
        memset(&bi, 0, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = ZH_DIB_W;
        bi.bmiHeader.biHeight = -ZH_DIB_H;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        g_zh_bmp = CreateDIBSection(g_zh_dc, &bi, DIB_RGB_COLORS, (void **)&g_zh_bits, NULL, 0);
        if (!g_zh_bmp || !g_zh_bits) return 0;
        SelectObject(g_zh_dc, g_zh_bmp);
        SetBkMode(g_zh_dc, TRANSPARENT);
        SetTextColor(g_zh_dc, RGB(255, 255, 255));
    }
    if (!g_zh_face) {
        static const wchar_t *const faces[] = { L"Microsoft YaHei UI", L"Microsoft YaHei", L"SimHei" };
        g_zh_face = faces[0];
        for (int f = 0; f < 3; f++) {
            HFONT probe = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, faces[f]);
            if (!probe) continue;
            SelectObject(g_zh_dc, probe);
            wchar_t actual[64] = L"";
            GetTextFaceW(g_zh_dc, 64, actual);
            DeleteObject(probe);
            if (_wcsicmp(actual, faces[f]) == 0) { g_zh_face = faces[f]; break; }
        }
    }
    return 1;
}

static int zh_font_for(int rpx, int bold)
{
    if (!zh_dc_ready()) return 0;
    if (rpx < ZH_MIN_PX) rpx = ZH_MIN_PX;
    if (rpx > ZH_MAX_PX) rpx = ZH_MAX_PX;
    bold = bold ? 1 : 0;
    if (!g_zh_fonts[rpx][bold]) {
        HFONT f = CreateFontW(-rpx, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                              ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, g_zh_face);
        if (!f) return 0;
        SelectObject(g_zh_dc, f);
        TEXTMETRICW tm;
        GetTextMetricsW(g_zh_dc, &tm);
        int ytrim = (int)tm.tmInternalLeading / 2;
        int cellh = (int)tm.tmHeight - ytrim;
        if (cellh < 1) cellh = 1;
        if (ytrim + cellh > ZH_DIB_H) cellh = ZH_DIB_H - ytrim;
        g_zh_fonts[rpx][bold] = f;
        g_zh_ytrim[rpx][bold] = (short)ytrim;
        g_zh_cellh[rpx][bold] = (short)cellh;
    }
    return 1;
}

static int zh_clamp_px(int px) { return px < ZH_MIN_PX ? ZH_MIN_PX : px > ZH_MAX_PX ? ZH_MAX_PX : px; }

static const zh_glyph_t *zh_glyph(uint32_t cp, int rpx, int bold, int upload)
{
    if (cp < 0x20) return NULL;
    rpx = zh_clamp_px(rpx);
    bold = bold ? 1 : 0;
    if (!zh_font_for(rpx, bold)) return NULL;

    const uint64_t key = ((uint64_t)cp << 8) | ((uint64_t)rpx << 1) | (uint64_t)bold;
    uint32_t idx = (uint32_t)((key * 11400714819323198485ull) >> 51) & (ZH_HASH_CAP - 1);
    zh_glyph_t *slot = NULL;
    for (int step = 0; step < ZH_HASH_CAP; step++) {
        zh_glyph_t *e = &g_zh_tab[idx];
        if (e->key == key) {
            if (!upload || e->has_tex || !g_font_tex) return e;
            slot = e;
            break;
        }
        if (e->key == 0) { slot = e; break; }
        idx = (idx + 1) & (ZH_HASH_CAP - 1);
    }
    if (!slot) return NULL;

    wchar_t w[2];
    int wlen = 0;
    if (cp <= 0xFFFF) {
        w[0] = (wchar_t)cp;
        wlen = 1;
    } else if (cp <= 0x10FFFF) {
        uint32_t u = cp - 0x10000;
        w[0] = (wchar_t)(0xD800 + (u >> 10));
        w[1] = (wchar_t)(0xDC00 + (u & 0x3FF));
        wlen = 2;
    } else {
        w[0] = L'?';
        wlen = 1;
    }

    SelectObject(g_zh_dc, g_zh_fonts[rpx][bold]);
    int adv = 0, abc_a = 0;
    ABC abc;
    if (wlen == 1 && GetCharABCWidthsW(g_zh_dc, w[0], w[0], &abc)) {
        abc_a = abc.abcA;
        adv = abc.abcA + (int)abc.abcB + abc.abcC;
    } else {
        SIZE sz = { 0, 0 };
        GetTextExtentPoint32W(g_zh_dc, w, wlen, &sz);
        adv = sz.cx;
    }
    if (adv < 0) adv = 0;

    if (slot->key == 0) {
        slot->key = key;
        slot->adv = (short)adv;
        slot->has_tex = 0;
    }
    if (!upload || !g_font_tex) return slot;

    const int ch = g_zh_cellh[rpx][bold];
    const int y0 = g_zh_ytrim[rpx][bold];
    const int clear_rows = y0 + ch < ZH_DIB_H ? y0 + ch : ZH_DIB_H;
    memset(g_zh_bits, 0, (size_t)ZH_DIB_W * clear_rows * sizeof(Uint32));
    const int draw_x = abc_a < 0 ? (-abc_a + 4) : 4;
    ExtTextOutW(g_zh_dc, draw_x, 0, 0, NULL, w, wlen, NULL);
    GdiFlush();

    int min_x = ZH_DIB_W, max_x = -1;
    for (int y = 0; y < ch && y + y0 < ZH_DIB_H; y++) {
        const Uint32 *row = g_zh_bits + (size_t)(y + y0) * ZH_DIB_W;
        for (int x = 0; x < ZH_DIB_W; x++) {
            if (row[x] & 0xFFu) {
                if (x < min_x) min_x = x;
                if (x > max_x) max_x = x;
            }
        }
    }
    if (min_x > max_x) {
        slot->ax = slot->ay = slot->gw = slot->gh = 0;
        slot->xoff = 0;
        slot->has_tex = 1;
        return slot;
    }

    const int gw = max_x - min_x + 1;
    const int gh = ch;
    const int cw = gw + 2, rh = gh + 2;
    if (g_zh_ax + cw > ZH_ATLAS_W) {
        g_zh_ax = 0;
        g_zh_ay += g_zh_row_h;
        g_zh_row_h = 0;
    }
    if (g_zh_ay + rh > ZH_ATLAS_H) {
        memset(g_zh_tab, 0, sizeof(g_zh_tab));
        g_zh_ax = 0; g_zh_ay = 0; g_zh_row_h = 0;
        idx = (uint32_t)((key * 11400714819323198485ull) >> 51) & (ZH_HASH_CAP - 1);
        slot = &g_zh_tab[idx];
        slot->key = key;
        slot->adv = (short)adv;
    }

    static Uint32 patch[(ZH_DIB_W + 2) * ZH_DIB_H];
    memset(patch, 0, (size_t)cw * rh * sizeof(Uint32));
    for (int ry = 0; ry < gh && ry + y0 < ZH_DIB_H; ry++) {
        const Uint32 *src_row = g_zh_bits + (size_t)(ry + y0) * ZH_DIB_W;
        Uint32 *dst_row = patch + (size_t)(ry + 1) * cw;
        for (int rx = 0; rx < gw; rx++) {
            const unsigned a = src_row[min_x + rx] & 0xFFu;
            if (a) dst_row[rx + 1] = (a << 24) | 0xFFFFFFu;
        }
    }
    SDL_Rect r = { g_zh_ax, g_zh_ay, cw, rh };
    SDL_UpdateTexture(g_font_tex, &r, patch, cw * 4);

    slot->ax = (unsigned short)(g_zh_ax + 1);
    slot->ay = (unsigned short)(g_zh_ay + 1);
    slot->gw = (unsigned short)gw;
    slot->gh = (unsigned short)gh;
    slot->xoff = (short)(min_x - draw_x);
    slot->has_tex = 1;

    g_zh_ax += cw;
    if (rh > g_zh_row_h) g_zh_row_h = rh;
    return slot;
}

static int text_init(SDL_Renderer *ren)
{
    if (g_font_tex && g_font_ren == ren) return 0;
    if (g_font_tex) SDL_DestroyTexture(g_font_tex);
    g_font_tex = NULL;
    g_font_ren = ren;
    if (!zh_dc_ready()) return -1;
    g_font_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, ZH_ATLAS_W, ZH_ATLAS_H);
    if (!g_font_tex) return -1;
    Uint32 *blank = calloc((size_t)ZH_ATLAS_W * ZH_ATLAS_H, sizeof(Uint32));
    if (blank) {
        SDL_UpdateTexture(g_font_tex, NULL, blank, ZH_ATLAS_W * 4);
        free(blank);
    }
    SDL_SetTextureBlendMode(g_font_tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(g_font_tex, SDL_ScaleModeLinear);
    for (int i = 0; i < ZH_HASH_CAP; i++) g_zh_tab[i].has_tex = 0;
    g_zh_ax = 0; g_zh_ay = 0; g_zh_row_h = 0;
    return 0;
}

static int text_width_rpx(const char *s, int px, int rpx, int bold)
{
    if (!s) return 0;
    rpx = zh_clamp_px(rpx);
    bold = bold ? 1 : 0;
    int w = 0;
    uint32_t cp;
    while (utf8_next(&s, &cp)) {
        const zh_glyph_t *g = zh_glyph(cp, rpx, bold, 0);
        if (g) w += g->adv;
    }
    return rpx == px ? w : (w * px / rpx);
}

static int text_width(const char *s, int px, int bold)
{
    return text_width_rpx(s, px, px, bold);
}

/* align: 0 left, 1 centre, 2 right; y is the top of the line */
static void text_draw(SDL_Renderer *ren, const char *s, int x, int y, int px, int bold, SDL_Color col, int align)
{
    if (!g_font_tex || !s || !*s) return;
    bold = bold ? 1 : 0;
    float sx = 1.f, sy = 1.f;
    SDL_RenderGetScale(ren, &sx, &sy);
    const int scaled = (fabsf(sx - 1.f) > 0.02f || fabsf(sy - 1.f) > 0.02f);
    const int rpx = zh_clamp_px((int)((float)px * (scaled ? sy : 1.0f) + 0.5f));
    if (align) x -= text_width_rpx(s, px, rpx, bold) / (align == 1 ? 2 : 1);
    SDL_SetTextureColorMod(g_font_tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(g_font_tex, col.a);
    float pen_scr = floorf((float)x * sx + 0.5f);
    const float sy_pos = floorf((float)y * sy + 0.5f);
    const float adv_scale = ((float)px * sx) / (float)rpx;
    uint32_t cp;
    while (utf8_next(&s, &cp)) {
        const zh_glyph_t *g = zh_glyph(cp, rpx, bold, 1);
        if (!g) continue;
        if (g->gw > 0 && g->gh > 0) {
            SDL_Rect src = { g->ax, g->ay, g->gw, g->gh };
            if (!scaled && rpx == px) {
                SDL_Rect dst = { (int)pen_scr + (int)g->xoff, y, g->gw, g->gh };
                SDL_RenderCopy(ren, g_font_tex, &src, &dst);
            } else {
                const float gx_scr = floorf(pen_scr + (float)g->xoff * adv_scale + 0.5f);
                SDL_FRect dst = {
                    gx_scr / sx,
                    sy_pos / sy,
                    (float)g->gw / sx,
                    (float)g->gh / sy
                };
                SDL_RenderCopyF(ren, g_font_tex, &src, &dst);
            }
        }
        pen_scr += (float)g->adv * adv_scale;
    }
}
#else
static int text_init(SDL_Renderer *ren)
{
    if (g_font_tex && g_font_ren == ren) return 0;
    if (g_font_tex) SDL_DestroyTexture(g_font_tex);
    g_font_tex = NULL;
    g_font_ren = ren;
    Uint32 *px = malloc((size_t)FONT_ATLAS_W * FONT_ATLAS_H * 4);
    if (!px) return -1;
    for (int i = 0; i < FONT_ATLAS_W * FONT_ATLAS_H; i++) {
        const unsigned b = font_atlas[i >> 1];
        const unsigned a = ((i & 1) ? (b & 15) : (b >> 4)) * 17;
        px[i] = (a << 24) | 0xFFFFFFu;             /* white, the colour comes from the mod */
    }
    g_font_tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, FONT_ATLAS_W, FONT_ATLAS_H);
    if (g_font_tex) {
        SDL_UpdateTexture(g_font_tex, NULL, px, FONT_ATLAS_W * 4);
        SDL_SetTextureBlendMode(g_font_tex, SDL_BLENDMODE_BLEND);
        /* DPI-aware windows scale the 720p UI; nearest sampling made glyphs look
         * pixelated/garbled after per-monitor DPI (v0.7.13). Linear matches gear/disc. */
        SDL_SetTextureScaleMode(g_font_tex, SDL_ScaleModeLinear);
    }
    free(px);
    return g_font_tex ? 0 : -1;
}

static int text_width(const char *s, int px, int bold)
{
    int w = 0;
    uint32_t cp;
    while (utf8_next(&s, &cp)) {
        if (cp < FONT_FIRST || cp > FONT_LAST) continue;
        w += font_glyphs[bold][cp - FONT_FIRST][2];
    }
    return w * px / font_px[bold];
}

/* align: 0 left, 1 centre, 2 right; y is the top of the line */
static void text_draw(SDL_Renderer *ren, const char *s, int x, int y, int px, int bold, SDL_Color col, int align)
{
    if (!g_font_tex) return;
    if (align) x -= text_width(s, px, bold) / (align == 1 ? 2 : 1);
    SDL_SetTextureColorMod(g_font_tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(g_font_tex, col.a);
    const int fp = font_px[bold];
    int pen = x * fp;                               /* in font pixels * px, to keep fractions */
    uint32_t cp;
    while (utf8_next(&s, &cp)) {
        if (cp < FONT_FIRST || cp > FONT_LAST) continue;
        const unsigned short *g = font_glyphs[bold][cp - FONT_FIRST];
        if (cp != ' ') {
            SDL_Rect src = { g[0], font_top[bold], g[1], font_h[bold] };
            SDL_Rect dst = { pen / fp, y, g[1] * px / fp + 1, font_h[bold] * px / fp };
            SDL_RenderCopy(ren, g_font_tex, &src, &dst);
        }
        pen += g[2] * px;
    }
}
#endif

static void fill(SDL_Renderer *ren, int x, int y, int w, int h, SDL_Color c)
{
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    SDL_Rect r = { x, y, w, h };
    SDL_RenderFillRect(ren, &r);
}

/* v0.7.12: rounded panels - a smooth (anti-aliased) disc made once per
 * renderer, its quarters for the corners, plain rectangles for the rest.
 * Coordinates in the current units (float: the overlay draws scaled). */
static SDL_Texture *g_ui_disc = NULL;
static SDL_Renderer *g_ui_disc_ren = NULL;

static void ui_disc_init(SDL_Renderer *ren)
{
    if (g_ui_disc && g_ui_disc_ren == ren) return;
    if (g_ui_disc && g_ui_disc_ren != ren) g_ui_disc = NULL;   /* went with its renderer */
    enum { D = 96 };
    static Uint32 px[D * D];
    for (int y = 0; y < D; y++)
        for (int x = 0; x < D; x++) {
            /* 4x4 samples a pixel: the coverage of the disc */
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    const float fx = x + (sx + 0.5f) / 4 - D / 2.0f, fy = y + (sy + 0.5f) / 4 - D / 2.0f;
                    in += fx * fx + fy * fy <= (D / 2.0f) * (D / 2.0f);
                }
            px[y * D + x] = ((Uint32)(in * 255 / 16) << 24) | 0xFFFFFFu;
        }
    g_ui_disc = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, D, D);
    g_ui_disc_ren = ren;
    if (g_ui_disc) {
        SDL_UpdateTexture(g_ui_disc, NULL, px, D * 4);
        SDL_SetTextureBlendMode(g_ui_disc, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(g_ui_disc, SDL_ScaleModeLinear);
    }
}

/* v0.7.12: the settings icon - a gear (8 teeth, a hole), smooth like the disc */
static SDL_Texture *g_ui_gear = NULL;
static SDL_Renderer *g_ui_gear_ren = NULL;
/* Always-on-top pin (map-pin silhouette, same AA style as the gear). */
static SDL_Texture *g_ui_pin = NULL;
static SDL_Renderer *g_ui_pin_ren = NULL;

static void ui_gear_init(SDL_Renderer *ren)
{
    if (g_ui_gear && g_ui_gear_ren == ren) return;
    enum { D = 96 };
    static Uint32 px[D * D];
    const float c = D / 2.0f, rb = D * 0.34f, rt = D * 0.47f, rh = D * 0.15f;
    for (int y = 0; y < D; y++)
        for (int x = 0; x < D; x++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    const float fx = x + (sx + 0.5f) / 4 - c, fy = y + (sy + 0.5f) / 4 - c;
                    const float r = sqrtf(fx * fx + fy * fy);
                    if (r < rh) continue;                      /* the hole */
                    if (r <= rb) { in++; continue; }           /* the body */
                    if (r > rt) continue;
                    /* a tooth: 8 of them, a little narrower at the tip */
                    float a = atan2f(fy, fx) / (2 * 3.14159265f) * 8.0f;
                    a -= floorf(a);                            /* 0..1 within one tooth period */
                    const float half = 0.25f - 0.07f * (r - rb) / (rt - rb);
                    if (fabsf(a - 0.5f) < half) in++;
                }
            px[y * D + x] = ((Uint32)(in * 255 / 16) << 24) | 0xFFFFFFu;
        }
    g_ui_gear = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, D, D);
    g_ui_gear_ren = ren;
    if (g_ui_gear) {
        SDL_UpdateTexture(g_ui_gear, NULL, px, D * 4);
        SDL_SetTextureBlendMode(g_ui_gear, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(g_ui_gear, SDL_ScaleModeLinear);
    }
}

static void ui_pin_init(SDL_Renderer *ren)
{
    if (g_ui_pin && g_ui_pin_ren == ren) return;
    enum { D = 96 };
    static Uint32 px[D * D];
    /* Upright map pin: round head with a hole, tapered point below.
     * Coords are relative to the head centre (slightly above texture mid). */
    const float c = D / 2.0f;
    const float hy = -D * 0.08f;                /* head centre above mid */
    const float hr = D * 0.27f, hole = D * 0.105f;
    const float tip = D * 0.52f;                /* tip distance below head */
    for (int y = 0; y < D; y++)
        for (int x = 0; x < D; x++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    const float fx = x + (sx + 0.5f) / 4 - c;
                    const float fy = y + (sy + 0.5f) / 4 - c - hy;
                    const float r = sqrtf(fx * fx + fy * fy);
                    int hit = 0;
                    if (r <= hr) hit = 1;                      /* head disc */
                    else if (fy > 0.f && fy <= tip) {
                        /* Tapered point: width shrinks from head to tip. */
                        const float t = fy / tip;
                        const float half = hr * (1.f - t);
                        if (fabsf(fx) <= half) hit = 1;
                    }
                    if (hit && !(r < hole && fy < hr * 0.35f)) in++;
                }
            px[y * D + x] = ((Uint32)(in * 255 / 16) << 24) | 0xFFFFFFu;
        }
    g_ui_pin = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, D, D);
    g_ui_pin_ren = ren;
    if (g_ui_pin) {
        SDL_UpdateTexture(g_ui_pin, NULL, px, D * 4);
        SDL_SetTextureBlendMode(g_ui_pin, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(g_ui_pin, SDL_ScaleModeLinear);
    }
}

/* v0.7.20: the Controller menu's icon - a gamepad: body, two grips, a d-pad
 * and two buttons cut out */
static SDL_Texture *g_ui_pad = NULL;
static SDL_Renderer *g_ui_pad_ren = NULL;

static int ui_pad_rr(float x, float y, float x0, float y0, float x1, float y1, float r)
{
    const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    float dx = fabsf(x - cx) - ((x1 - x0) / 2 - r), dy = fabsf(y - cy) - ((y1 - y0) / 2 - r);
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    return dx * dx + dy * dy <= r * r;
}

static int ui_pad_disc(float x, float y, float cx, float cy, float r)
{
    return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}

static void ui_pad_init(SDL_Renderer *ren)
{
    if (g_ui_pad && g_ui_pad_ren == ren) return;
    enum { D = 96 };
    static Uint32 px[D * D];
    for (int y = 0; y < D; y++)
        for (int x = 0; x < D; x++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    const float fx = x + (sx + 0.5f) / 4, fy = y + (sy + 0.5f) / 4;
                    const int body = ui_pad_rr(fx, fy, 9, 22, 87, 58, 17) || ui_pad_disc(fx, fy, 26, 60, 15) ||
                                     ui_pad_disc(fx, fy, 70, 60, 15);
                    if (!body) continue;
                    if (ui_pad_rr(fx, fy, 31 - 3.3f, 40 - 9, 31 + 3.3f, 40 + 9, 1.2f) ||          /* the d-pad */
                        ui_pad_rr(fx, fy, 31 - 9, 40 - 3.3f, 31 + 9, 40 + 3.3f, 1.2f) ||
                        ui_pad_disc(fx, fy, 62, 45, 4.4f) || ui_pad_disc(fx, fy, 72, 36, 4.4f))      /* the buttons */
                        continue;
                    in++;
                }
            px[y * D + x] = ((Uint32)(in * 255 / 16) << 24) | 0xFFFFFFu;
        }
    g_ui_pad = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, D, D);
    g_ui_pad_ren = ren;
    if (g_ui_pad) {
        SDL_UpdateTexture(g_ui_pad, NULL, px, D * 4);
        SDL_SetTextureBlendMode(g_ui_pad, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(g_ui_pad, SDL_ScaleModeLinear);
    }
}

static void ui_rrect(SDL_Renderer *ren, float x, float y, float w, float h, float r, SDL_Color c)
{
    if (w <= 0 || h <= 0) return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    ui_disc_init(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
    if (!g_ui_disc || r < 1) { SDL_FRect f = { x, y, w, h }; SDL_RenderFillRectF(ren, &f); return; }
    const SDL_FRect mid = { x, y + r, w, h - 2 * r }, top = { x + r, y, w - 2 * r, r }, bot = { x + r, y + h - r, w - 2 * r, r };
    SDL_RenderFillRectF(ren, &mid);
    SDL_RenderFillRectF(ren, &top);
    SDL_RenderFillRectF(ren, &bot);
    SDL_SetTextureColorMod(g_ui_disc, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(g_ui_disc, c.a);
    const int H = 48;   /* half the disc texture */
    const SDL_Rect q[4] = { { 0, 0, H, H }, { H, 0, H, H }, { 0, H, H, H }, { H, H, H, H } };
    const SDL_FRect d[4] = { { x, y, r, r }, { x + w - r, y, r, r }, { x, y + h - r, r, r }, { x + w - r, y + h - r, r, r } };
    for (int i = 0; i < 4; i++) SDL_RenderCopyF(ren, g_ui_disc, &q[i], &d[i]);
}


static const char *rec_dir_for_menu(void);
static const char *net_peer_for_menu(void);
static int status_for_menu(char *head, size_t hn, char *detail, size_t dn, uint32_t *reason);

static void menu_draw(SDL_Renderer *ren);   /* v0.7.12: ui.h - the home screen */
