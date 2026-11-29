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
#include "version.h" /* build/version.h, from git describe */

#define VERSION_TEXT "+R." MOD_VERSION

extern const uint32_t g_logo_img[]; /* assets.S: width, height, BGRA pixels */

static int g_show_logo = 1, g_show_version = 1;
static int g_cx = 470, g_cy = 330, g_width = 240;
static int g_last_scene = -1, g_setup_scene = -1;
static int g_fade;     /* frames the logo has been visible, for the fade-in */
static int g_dismissed; /* a button was pressed on this title screen */

typedef struct {
    IDirect3DTexture8 *tex;
    IDirect3DDevice8 *dev; /* the device it was made for */
    unsigned w, h;         /* image size */
    float tu, tv;          /* image size inside the (power-of-two) texture */
    int failed;
} image_t;
static image_t g_logo, g_ver;

typedef int(__cdecl *render_fn)(void);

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

/* The render states we change, saved and put back afterwards. */
static const D3DRENDERSTATETYPE k_rs[] = {
    D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND,
    D3DRS_DESTBLEND, D3DRS_ALPHATESTENABLE, D3DRS_CULLMODE, D3DRS_FOGENABLE,
};
static const D3DTEXTURESTAGESTATETYPE k_ts[] = {
    D3DTSS_COLOROP, D3DTSS_COLORARG1, D3DTSS_COLORARG2, D3DTSS_ALPHAOP,
    D3DTSS_ALPHAARG1, D3DTSS_ALPHAARG2, D3DTSS_MINFILTER, D3DTSS_MAGFILTER,
    D3DTSS_ADDRESSU, D3DTSS_ADDRESSV,
};
#define N(a) (sizeof(a) / sizeof((a)[0]))
static DWORD g_rs[N(k_rs)], g_ts[N(k_ts)], g_vs;
static IDirect3DBaseTexture8 *g_old_tex;

static void states_push(IDirect3DDevice8 *dev)
{
    for (unsigned i = 0; i < N(k_rs); i++)
        IDirect3DDevice8_GetRenderState(dev, k_rs[i], &g_rs[i]);
    for (unsigned i = 0; i < N(k_ts); i++)
        IDirect3DDevice8_GetTextureStageState(dev, 0, k_ts[i], &g_ts[i]);
    IDirect3DDevice8_GetVertexShader(dev, &g_vs);
    g_old_tex = NULL;
    IDirect3DDevice8_GetTexture(dev, 0, &g_old_tex);

    IDirect3DDevice8_SetRenderState(dev, D3DRS_ZENABLE, FALSE);
    IDirect3DDevice8_SetRenderState(dev, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice8_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, TRUE);
    IDirect3DDevice8_SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    IDirect3DDevice8_SetRenderState(dev, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    IDirect3DDevice8_SetRenderState(dev, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice8_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice8_SetRenderState(dev, D3DRS_FOGENABLE, FALSE);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    IDirect3DDevice8_SetVertexShader(dev, VTX_FVF);
}

static void states_pop(IDirect3DDevice8 *dev)
{
    IDirect3DDevice8_SetTexture(dev, 0, g_old_tex);
    if (g_old_tex)
        IDirect3DBaseTexture8_Release(g_old_tex);
    IDirect3DDevice8_SetVertexShader(dev, g_vs);
    for (unsigned i = 0; i < N(k_rs); i++)
        IDirect3DDevice8_SetRenderState(dev, k_rs[i], g_rs[i]);
    for (unsigned i = 0; i < N(k_ts); i++)
        IDirect3DDevice8_SetTextureStageState(dev, 0, k_ts[i], g_ts[i]);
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

/* Title screen: the screen task that scene 06 (boot) or 08 (back to title)
 * starts, while scene 01 runs it. */
static int on_title(int scene)
{
    if (scene != g_last_scene) {
        log_msg("scene %02x", scene);
        g_last_scene = scene;
        if (scene != SCENE_RUN)
            g_setup_scene = scene;
    }
    return (scene == SCENE_RUN || scene == SCENE_TITLE_BOOT || scene == SCENE_TITLE) &&
           (g_setup_scene == SCENE_TITLE_BOOT || g_setup_scene == SCENE_TITLE);
}

/* Any button (not a direction) pressed on any pad this frame. */
static int button_pressed(void)
{
    for (int i = 0; i < 4; i++)
        if (RAW_PAD[i].pressed & ~PAD_DIRS & 0xFFFF)
            return 1;
    return 0;
}

static int __cdecl render_hook(void)
{
    int ret = ((render_fn)GGDX_FN_RENDER)(); /* game sprites, scene still open */
    IDirect3DDevice8 *dev = *(IDirect3DDevice8 **)GGDX_D3D_DEVICE;

    /* The logo goes away as soon as a button is pressed on the title: the
     * title's exit effect reuses the last frames, which ghosted it. */
    int logo = 0;
    if (!on_title(*(const int *)GGDX_SCENE)) {
        g_fade = 0;
        g_dismissed = 0;
    } else {
        if (button_pressed())
            g_dismissed = 1;
        logo = g_show_logo && !g_dismissed;
        if (logo && g_fade < 20)
            g_fade++;
    }
    int ver = g_show_version;
    if (!dev || !(logo || ver))
        return ret;

    D3DVIEWPORT8 vp;
    if (FAILED(IDirect3DDevice8_GetViewport(dev, &vp)))
        return ret;
    float sx = vp.Width / 640.0f, sy = vp.Height / 480.0f;
    if (logo && !logo_ready(dev))
        logo = 0;
    if (ver && !version_ready(dev))
        ver = 0;
    if (!(logo || ver))
        return ret;

    states_push(dev);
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

    const uint8_t *p = (const uint8_t *)GGDX_CALL_RENDER;
    int32_t rel;
    memcpy(&rel, p + 1, 4);
    if (p[0] != 0xE8 || GGDX_CALL_RENDER + 5 + (uintptr_t)rel != GGDX_FN_RENDER) {
        log_msg("overlay: unexpected render call at %08x, not installed", GGDX_CALL_RENDER);
        return;
    }
    if (patch_call(GGDX_CALL_RENDER, (void *)render_hook, NULL))
        log_msg("overlay: %s, logo %s, version label %s", VERSION_TEXT, g_show_logo ? "on" : "off",
                g_show_version ? "on" : "off");
}
