/* Things drawn over the game, so players (and bug reports) show the mod:
 *
 * - The +R logo on the title screen.
 * - "+R.<version>" in the lower right corner, on every screen.
 *
 * Both are drawn with Direct3D straight after the game's own sprites
 * (FUN_004D10D0, inside BeginScene/EndScene), so they are above everything.
 * The logo is embedded in the DLL (assets/plusr.png, see tools/logo/); the
 * version label is rendered once with GDI into a texture.
 *
 * isuka_mod.ini, [overlay]:
 *   logo    = 1        0 hides the title logo
 *   version = 1        0 hides the version label
 *   x, y    = 470, 330 logo centre, in 640x480 units
 *   width   = 240      logo width, in 640x480 units (height follows) */
#define COBJMACROS
#include <windows.h>
#include <d3d8.h>
#include <string.h>

#include "game.h"
#include "log.h"
#include "overlay.h"
#include "patch.h"
#include "remap.h"
#include "boost.h"
#include "version.h" /* build/version.h, from git describe */

#define VERSION_TEXT "+R." MOD_VERSION

extern const uint32_t g_logo_img[]; /* assets.S: width, height, BGRA pixels */

static int g_show_logo = 1, g_show_version = 1;
static int g_cx = 470, g_cy = 330, g_width = 240;
static int g_last_scene = -1;
static int g_fade;     /* frames the logo has been visible, for the fade-in */

typedef struct {
    IDirect3DTexture8 *tex;
    IDirect3DDevice8 *dev; /* the device it was made for */
    unsigned w, h;         /* image size */
    float tu, tv;          /* image size inside the (power-of-two) texture */
    int failed;
} image_t;
static image_t g_logo, g_ver, g_menu, g_hint;
static int g_menu_version, g_hint_version;

typedef int(__cdecl *render_fn)(void);

static int image_upload(image_t *img, IDirect3DDevice8 *dev, const uint8_t *px, unsigned w,
                        unsigned h);

/* (Re)upload a picture that changes (menu, hint) when its version moves. */
static int image_refresh(image_t *img, int *have, IDirect3DDevice8 *dev, int version,
                         const uint8_t *px, unsigned w, unsigned h)
{
    if (version == *have && img->dev == dev && img->tex)
        return 1;
    if (img->tex && img->dev == dev)
        IDirect3DTexture8_Release(img->tex);
    img->tex = NULL;
    *have = image_upload(img, dev, px, w, h) ? version : 0;
    return *have != 0;
}

static unsigned pow2(unsigned v)
{
    unsigned p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

/* Upload w*h BGRA pixels (top row first) into img's texture. */
static int image_upload(image_t *img, IDirect3DDevice8 *dev, const uint8_t *px, unsigned w,
                        unsigned h)
{
    unsigned tw = pow2(w), th = pow2(h);
    IDirect3DTexture8 *tex;
    D3DLOCKED_RECT lr;
    if (FAILED(IDirect3DDevice8_CreateTexture(dev, tw, th, 1, 0, D3DFMT_A8R8G8B8,
                                              D3DPOOL_MANAGED, &tex)))
        return 0;
    if (FAILED(IDirect3DTexture8_LockRect(tex, 0, &lr, NULL, 0))) {
        IDirect3DTexture8_Release(tex);
        return 0;
    }
    for (unsigned y = 0; y < th; y++) {
        uint8_t *row = (uint8_t *)lr.pBits + y * lr.Pitch;
        memset(row, 0, tw * 4);
        if (y < h)
            memcpy(row, px + y * w * 4, w * 4);
    }
    IDirect3DTexture8_UnlockRect(tex, 0);
    img->tex = tex;
    img->dev = dev;
    img->w = w;
    img->h = h;
    img->tu = (float)w / tw;
    img->tv = (float)h / th;
    return 1;
}

static int logo_ready(IDirect3DDevice8 *dev)
{
    if (g_logo.tex && g_logo.dev == dev)
        return 1;
    if (g_logo.failed)
        return 0;
    if (!image_upload(&g_logo, dev, (const uint8_t *)(g_logo_img + 2), g_logo_img[0],
                      g_logo_img[1])) {
        log_msg("overlay: logo texture failed");
        g_logo.failed = 1;
        return 0;
    }
    return 1;
}

/* Version label: white text with a dark outline, rendered with GDI. Drawn at
 * twice the size it is shown at, so it stays sharp when scaled. */
#define VER_PX 30
static int version_ready(IDirect3DDevice8 *dev)
{
    if (g_ver.tex && g_ver.dev == dev)
        return 1;
    if (g_ver.failed)
        return 0;
    g_ver.failed = 1; /* until it works */

    const char *s = VERSION_TEXT;
    int len = (int)strlen(s), ok = 0;
    HDC dc = CreateCompatibleDC(NULL);
    HFONT font = CreateFontA(-VER_PX, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             ANTIALIASED_QUALITY, 0, "Tahoma");
    HGDIOBJ old_font = SelectObject(dc, font);
    SIZE sz;
    GetTextExtentPoint32A(dc, s, len, &sz);
    const int pad = 3;
    unsigned w = (unsigned)sz.cx + 2 * pad, h = (unsigned)sz.cy + 2 * pad;

    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = (LONG)w;
    bi.bmiHeader.biHeight = -(LONG)h; /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    uint8_t *px = bmp ? HeapAlloc(GetProcessHeap(), 0, w * h * 4) : NULL;
    if (px) {
        HGDIOBJ old_bmp = SelectObject(dc, bmp);
        memset(bits, 0, w * h * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        TextOutA(dc, pad, pad, s, len);
        GdiFlush();
        /* Coverage = text; alpha = text, or outline (text grown by 2 px). */
        const uint8_t *cov = bits;
        for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) {
                unsigned c = cov[(y * w + x) * 4 + 1], o = 0;
                for (int dy = -2; dy <= 2; dy++)
                    for (int dx = -2; dx <= 2; dx++) {
                        int xx = (int)x + dx, yy = (int)y + dy;
                        if (xx >= 0 && yy >= 0 && xx < (int)w && yy < (int)h) {
                            unsigned v = cov[(yy * w + xx) * 4 + 1];
                            if (v > o)
                                o = v;
                        }
                    }
                uint8_t *d = px + (y * w + x) * 4;
                unsigned a = c > o * 3 / 4 ? c : o * 3 / 4;
                /* Colour over black: c/a of white, premultiplied by alpha later. */
                uint8_t lum = (uint8_t)(a ? c * 255 / a : 0);
                d[0] = d[1] = d[2] = lum;
                d[3] = (uint8_t)a;
            }
        SelectObject(dc, old_bmp);
        ok = image_upload(&g_ver, dev, px, w, h);
        HeapFree(GetProcessHeap(), 0, px);
    }
    if (bmp)
        DeleteObject(bmp);
    SelectObject(dc, old_font);
    DeleteObject(font);
    DeleteDC(dc);
    if (ok) {
        g_ver.failed = 0;
        log_msg("overlay: version label \"%s\"", s);
    } else {
        log_msg("overlay: version label failed");
    }
    return ok;
}

typedef struct {
    float x, y, z, rhw;
    DWORD col;
    float u, v;
} vtx_t;
#define VTX_FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)

/* Our drawing must not depend on what the game's last sprite left set (the
 * blinking "PRESS START BUTTON" left settings that garbled the logo), nor
 * leave anything changed: save the whole device state in a state block, set
 * everything that affects a textured quad, draw, restore the block. */
static DWORD g_block;

static int states_push(IDirect3DDevice8 *dev)
{
    if (FAILED(IDirect3DDevice8_CreateStateBlock(dev, D3DSBT_ALL, &g_block))) {
        static int s_logged;
        if (!s_logged++)
            log_msg("overlay: CreateStateBlock failed, not drawing");
        return 0;
    }
    static const DWORD rs[][2] = {
        {D3DRS_ZENABLE, FALSE},
        {D3DRS_ZWRITEENABLE, FALSE},
        {D3DRS_ALPHABLENDENABLE, TRUE},
        {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA},
        {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA},
        {D3DRS_BLENDOP, D3DBLENDOP_ADD},
        {D3DRS_ALPHATESTENABLE, FALSE},
        {D3DRS_CULLMODE, D3DCULL_NONE},
        {D3DRS_FOGENABLE, FALSE},
        {D3DRS_STENCILENABLE, FALSE},
        {D3DRS_COLORWRITEENABLE, 0xF},
        {D3DRS_FILLMODE, D3DFILL_SOLID},
        {D3DRS_SHADEMODE, D3DSHADE_GOURAUD},
        {D3DRS_SPECULARENABLE, FALSE},
        {D3DRS_LIGHTING, FALSE},
        {D3DRS_DITHERENABLE, FALSE},
        {D3DRS_WRAP0, 0},
    };
    for (unsigned i = 0; i < sizeof rs / sizeof rs[0]; i++)
        IDirect3DDevice8_SetRenderState(dev, (D3DRENDERSTATETYPE)rs[i][0], rs[i][1]);
    static const DWORD ts[][2] = {
        {D3DTSS_COLOROP, D3DTOP_MODULATE},
        {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_DIFFUSE},
        {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE},
        {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE},
        {D3DTSS_TEXCOORDINDEX, 0},
        {D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE},
        {D3DTSS_MINFILTER, D3DTEXF_LINEAR},
        {D3DTSS_MAGFILTER, D3DTEXF_LINEAR},
        {D3DTSS_MIPFILTER, D3DTEXF_NONE},
        {D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP},
        {D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP},
    };
    for (unsigned i = 0; i < sizeof ts / sizeof ts[0]; i++)
        IDirect3DDevice8_SetTextureStageState(dev, 0, (D3DTEXTURESTAGESTATETYPE)ts[i][0],
                                              ts[i][1]);
    IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    IDirect3DDevice8_SetTexture(dev, 1, NULL);
    IDirect3DDevice8_SetPixelShader(dev, 0);
    IDirect3DDevice8_SetVertexShader(dev, VTX_FVF);
    return 1;
}

static void states_pop(IDirect3DDevice8 *dev)
{
    IDirect3DDevice8_ApplyStateBlock(dev, g_block);
    IDirect3DDevice8_DeleteStateBlock(dev, g_block);
    g_block = 0;
}

/* Screen pixels. */
static void draw_image(IDirect3DDevice8 *dev, const image_t *img, float x0, float y0, float w,
                       float h, int alpha)
{
    DWORD col = (DWORD)alpha << 24 | 0xFFFFFF;
    x0 -= 0.5f;
    y0 -= 0.5f;
    vtx_t v[4] = {
        {x0, y0, 0, 1, col, 0, 0},
        {x0 + w, y0, 0, 1, col, img->tu, 0},
        {x0, y0 + h, 0, 1, col, 0, img->tv},
        {x0 + w, y0 + h, 0, 1, col, img->tu, img->tv},
    };
    IDirect3DDevice8_SetTexture(dev, 0, (IDirect3DBaseTexture8 *)img->tex);
    IDirect3DDevice8_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof v[0]);
}

/* "PRESS START BUTTON" screen: FUN_004C92C0 loops a frame at a time until
 * Start (main menu) or a timeout (demo), calling 0x4794B0(0x17C) each pass.
 * Those two calls go through title_thunk (thunks.S), which counts them. */
volatile uint32_t g_title_calls;
uint32_t g_title_target = GGDX_FN_TITLE_LOOP_DRAW;
void title_thunk(void); /* thunks.S */
static uint32_t g_title_seen;
static int g_title_left; /* renders left before the logo goes */

static int on_title(void)
{
    int scene = *(const int *)GGDX_SCENE;
    if (scene != g_last_scene) {
        log_msg("scene %02x", scene);
        g_last_scene = scene;
    }
    /* Still in the loop if it ran since the last render (a few renders of
     * slack: WM_PAINT also renders, between two passes of the loop). */
    if (g_title_calls != g_title_seen) {
        g_title_seen = g_title_calls;
        g_title_left = 4;
    } else if (g_title_left > 0) {
        g_title_left--;
    }
    return g_title_left > 0;
}

static int __cdecl render_hook(void)
{
    int ret = ((render_fn)GGDX_FN_RENDER)(); /* game sprites, scene still open */
    IDirect3DDevice8 *dev = *(IDirect3DDevice8 **)GGDX_D3D_DEVICE;

    int logo = 0;
    if (!on_title()) {
        g_fade = 0;
    } else {
        logo = g_show_logo;
        if (logo && g_fade < 20)
            g_fade++;
    }
    int ver = g_show_version;
    const uint8_t *menu_px;
    unsigned menu_w, menu_h;
    int menu = boost_menu_image(&menu_px, &menu_w, &menu_h);
    const uint8_t *hint_px;
    unsigned hint_w, hint_h;
    int hint = boost_hint_image(&hint_px, &hint_w, &hint_h);
    if (!dev || !(logo || ver || menu || hint))
        return ret;

    D3DVIEWPORT8 vp;
    if (FAILED(IDirect3DDevice8_GetViewport(dev, &vp)))
        return ret;
    float sx = vp.Width / 640.0f, sy = vp.Height / 480.0f;
    if (logo && !logo_ready(dev))
        logo = 0;
    if (ver && !version_ready(dev))
        ver = 0;
    if (menu && !image_refresh(&g_menu, &g_menu_version, dev, menu, menu_px, menu_w, menu_h))
        menu = 0;
    if (hint && !image_refresh(&g_hint, &g_hint_version, dev, hint, hint_px, hint_w, hint_h))
        hint = 0;
    if (!(logo || ver || menu || hint) || !states_push(dev))
        return ret;
    if (logo) {
        float w = g_width * sx, h = g_width * ((float)g_logo.h / g_logo.w) * sy;
        draw_image(dev, &g_logo, vp.X + g_cx * sx - w / 2, vp.Y + g_cy * sy - h / 2, w, h,
                   g_fade * 255 / 20);
    }
    if (ver) {
        /* Half the GDI size, in 640x480 units, 6 units from the corner. */
        float w = g_ver.w * 0.5f * sy, h = g_ver.h * 0.5f * sy;
        draw_image(dev, &g_ver, vp.X + vp.Width - w - 6 * sx, vp.Y + vp.Height - h - 4 * sy, w, h,
                   220);
    }
    if (hint) {
        /* 640x480 units, centred near the bottom. */
        float w = g_hint.w * sx, h = g_hint.h * sy;
        draw_image(dev, &g_hint, vp.X + (vp.Width - w) / 2, vp.Y + vp.Height - h - 34 * sy, w, h,
                   255);
    }
    if (menu) {
        /* Laid out in 640x480 units, centred. */
        float w = g_menu.w * sx, h = g_menu.h * sy;
        draw_image(dev, &g_menu, vp.X + (vp.Width - w) / 2, vp.Y + (vp.Height - h) / 2, w, h,
                   255);
    }
    states_pop(dev);
    return ret;
}

void overlay_install(void)
{
    char path[MAX_PATH];
    ini_path(path, sizeof path);
    if (path[0]) {
        g_show_logo = (int)GetPrivateProfileIntA("overlay", "logo", g_show_logo, path);
        g_show_version = (int)GetPrivateProfileIntA("overlay", "version", g_show_version, path);
        g_cx = (int)GetPrivateProfileIntA("overlay", "x", g_cx, path);
        g_cy = (int)GetPrivateProfileIntA("overlay", "y", g_cy, path);
        g_width = (int)GetPrivateProfileIntA("overlay", "width", g_width, path);
    }

    for (unsigned i = 0; i < 2; i++) {
        uintptr_t site = i ? GGDX_CALL_TITLE_LOOP2 : GGDX_CALL_TITLE_LOOP1;
        const uint8_t *p = (const uint8_t *)site;
        int32_t rel;
        memcpy(&rel, p + 1, 4);
        if (p[0] != 0xE8 || site + 5 + (uintptr_t)rel != GGDX_FN_TITLE_LOOP_DRAW ||
            !patch_call(site, (void *)title_thunk, NULL)) {
            log_msg("overlay: unexpected title call at %08x, logo off", site);
            g_show_logo = 0;
        }
    }

    /* Both places that draw the sprite list and present: the frame tick, and
     * WM_PAINT (without the second, frames drawn there miss the overlay and
     * it blinks). */
    static const uintptr_t sites[] = {GGDX_CALL_RENDER, GGDX_CALL_RENDER_PAINT};
    for (unsigned i = 0; i < sizeof sites / sizeof sites[0]; i++) {
        const uint8_t *p = (const uint8_t *)sites[i];
        int32_t rel;
        memcpy(&rel, p + 1, 4);
        if (p[0] != 0xE8 || sites[i] + 5 + (uintptr_t)rel != GGDX_FN_RENDER ||
            !patch_call(sites[i], (void *)render_hook, NULL)) {
            log_msg("overlay: unexpected render call at %08x, not installed", sites[i]);
            return;
        }
    }
    log_msg("overlay: %s, logo %s, version label %s", VERSION_TEXT, g_show_logo ? "on" : "off",
            g_show_version ? "on" : "off");
}
