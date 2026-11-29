/* GG Boost start point: stage and section ("checkpoint").
 *
 * Every Boost stage has 5 sections, the 5th being the boss (per-stage table
 * at 0x5F0274; the stage 5 / section 5 ending check). The game:
 *   - new run (scene 0x28, 0x4A0B00): `mov eax,1; call set_stage (0x4661E0)`
 *   - each stage start (scene 0x21, 0x4A0BB0): `mov [0x650214],eax` (eax = 1)
 *     sets the current section.
 * Patched to:
 *   - `mov eax,[g_boost_stage]`, and the call goes through boost_newrun_thunk,
 *     which arms g_section_once with the chosen section;
 *   - the section write goes through boost_section_thunk, which writes
 *     g_section_once and resets it to 1, so later stages start at section 1.
 *
 * In the main menu, with the cursor on GG Boost, a hint shows; Select (or F7)
 * opens a grid of stages x sections over it. Saved as [boost] start_stage /
 * start_section in isuka_mod.ini, used by every run until changed. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "boost.h"
#include "game.h"
#include "log.h"
#include "patch.h"
#include "remap.h"

/* Read by the patched code and thunks.S. */
int g_boost_stage = 1;
int g_boost_section = 1;
int g_section_once = 1;
uint32_t g_set_stage_fn = GGDX_FN_SET_STAGE;
void boost_newrun_thunk(void);  /* thunks.S */
void boost_section_thunk(void); /* thunks.S */

static int g_ok;
static int g_f7_down;
static int g_block_until_release; /* keep the game's input off until all released */
static int g_block_tail;          /* ...and this many frames more */
static uint32_t g_prev_held;
static int g_repeat;              /* frames a direction has been held */
static int g_on_boost;            /* main menu cursor on GG Boost */

/* ---- Menu ---- */
static int g_open;
static int g_cur_stage, g_cur_section; /* cursor */
static int g_img_version;              /* bumped when the picture changes */

#define CELL_W 64
#define CELL_H 30
#define ROW_LBL 96
#define PAD 16
#define TITLE_H 40
#define FOOT_H 34
#define MENU_W (PAD * 2 + ROW_LBL + CELL_W * BOOST_SECTIONS)
#define MENU_H (PAD * 2 + TITLE_H + CELL_H * BOOST_STAGES + FOOT_H)
static uint8_t g_px[MENU_W * MENU_H * 4];

static void save_choice(void)
{
    char path[MAX_PATH], v[8];
    ini_path(path, sizeof path);
    if (!path[0])
        return;
    snprintf(v, sizeof v, "%d", g_boost_stage);
    WritePrivateProfileStringA("boost", "start_stage", v, path);
    snprintf(v, sizeof v, "%d", g_boost_section);
    WritePrivateProfileStringA("boost", "start_section", v, path);
}

static const char *section_name(int s)
{
    static const char *names[BOOST_SECTIONS] = {"1", "2", "3", "4", "Boss"};
    return names[s - 1];
}

static void fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    RECT r = {x, y, x + w, y + h};
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static void text(HDC dc, int x, int y, int w, int h, const char *s, COLORREF c, UINT align)
{
    RECT r = {x, y, x + w, y + h};
    SetTextColor(dc, c);
    DrawTextA(dc, s, -1, &r, align | DT_VCENTER | DT_SINGLELINE);
}

/* Draw the menu with GDI into g_px (BGRA, top row first). */
static void render_menu(void)
{
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = MENU_W;
    bi.bmiHeader.biHeight = -MENU_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp) {
        DeleteDC(dc);
        return;
    }
    HGDIOBJ old_bmp = SelectObject(dc, bmp);
    HFONT title_font = CreateFontA(-20, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                   ANTIALIASED_QUALITY, 0, "Tahoma");
    HFONT font = CreateFontA(-15, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             ANTIALIASED_QUALITY, 0, "Tahoma");
    HFONT small = CreateFontA(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                              ANTIALIASED_QUALITY, 0, "Tahoma");
    SetBkMode(dc, TRANSPARENT);

    const COLORREF bg = RGB(16, 20, 34), line = RGB(52, 92, 160), cell = RGB(30, 38, 60);
    const COLORREF sel = RGB(40, 200, 230), chosen = RGB(60, 110, 200);
    const COLORREF white = RGB(240, 244, 250), dim = RGB(150, 160, 180);

    fill(dc, 0, 0, MENU_W, MENU_H, line);
    fill(dc, 2, 2, MENU_W - 4, MENU_H - 4, bg);

    SelectObject(dc, title_font);
    text(dc, PAD, PAD, MENU_W - 2 * PAD, TITLE_H - 8, "GG BOOST  -  START POINT", white,
         DT_CENTER);

    int gx = PAD + ROW_LBL, gy = PAD + TITLE_H;
    for (int st = 1; st <= BOOST_STAGES; st++) {
        int y = gy + (st - 1) * CELL_H;
        char lbl[16];
        snprintf(lbl, sizeof lbl, "Stage %d", st);
        SelectObject(dc, font);
        text(dc, PAD, y, ROW_LBL - 8, CELL_H, lbl, st == g_cur_stage ? white : dim, DT_LEFT);
        for (int se = 1; se <= BOOST_SECTIONS; se++) {
            int x = gx + (se - 1) * CELL_W;
            int is_sel = st == g_cur_stage && se == g_cur_section;
            int is_chosen = st == g_boost_stage && se == g_boost_section;
            COLORREF c = is_sel ? sel : is_chosen ? chosen : cell;
            fill(dc, x + 3, y + 3, CELL_W - 6, CELL_H - 6, c);
            text(dc, x, y, CELL_W, CELL_H, section_name(se), is_sel ? RGB(8, 20, 30) : white,
                 DT_CENTER);
        }
    }

    SelectObject(dc, small);
    text(dc, PAD, MENU_H - PAD - FOOT_H + 6, MENU_W - 2 * PAD, FOOT_H - 6,
         "Arrows: move    Start: choose    Select: close", dim, DT_CENTER);

    GdiFlush();
    memcpy(g_px, bits, sizeof g_px);
    for (size_t i = 3; i < sizeof g_px; i += 4)
        g_px[i] = 235; /* GDI leaves alpha at 0: the whole panel, slightly see-through */

    SelectObject(dc, old_bmp);
    DeleteObject(title_font);
    DeleteObject(font);
    DeleteObject(small);
    DeleteObject(bmp);
    DeleteDC(dc);
    g_img_version++;
}

/* Hint under the main menu while GG Boost is highlighted. */
#define HINT_W 400
#define HINT_H 26
static uint8_t g_hint_px[HINT_W * HINT_H * 4];
static int g_hint_version;

static void render_hint(void)
{
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = HINT_W;
    bi.bmiHeader.biHeight = -HINT_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp) {
        DeleteDC(dc);
        return;
    }
    HGDIOBJ old_bmp = SelectObject(dc, bmp);
    HFONT font = CreateFontA(-14, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                             ANTIALIASED_QUALITY, 0, "Tahoma");
    SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    fill(dc, 0, 0, HINT_W, HINT_H, RGB(52, 92, 160));
    fill(dc, 1, 1, HINT_W - 2, HINT_H - 2, RGB(16, 20, 34));
    char s[80];
    snprintf(s, sizeof s, "SELECT:  start point   (Stage %d - %s)", g_boost_stage,
             section_name(g_boost_section));
    text(dc, 0, 0, HINT_W, HINT_H, s, RGB(240, 244, 250), DT_CENTER);
    GdiFlush();
    memcpy(g_hint_px, bits, sizeof g_hint_px);
    for (size_t i = 3; i < sizeof g_hint_px; i += 4)
        g_hint_px[i] = 225;
    SelectObject(dc, old_bmp);
    DeleteObject(font);
    DeleteObject(bmp);
    DeleteDC(dc);
    g_hint_version++;
}

int boost_hint_image(const uint8_t **px, unsigned *w, unsigned *h)
{
    if (!g_ok || !g_on_boost || g_open)
        return 0;
    if (!g_hint_version)
        render_hint();
    *px = g_hint_px;
    *w = HINT_W;
    *h = HINT_H;
    return g_hint_version;
}

int boost_menu_image(const uint8_t **px, unsigned *w, unsigned *h)
{
    if (!g_open)
        return 0;
    *px = g_px;
    *w = MENU_W;
    *h = MENU_H;
    return g_img_version;
}

static void menu_open(int open)
{
    g_open = open;
    g_repeat = 0;
    if (open) {
        g_cur_stage = g_boost_stage;
        g_cur_section = g_boost_section;
        render_menu();
    }
}

/* Pads (keyboard included) as the game sees them, then hidden from it. */
static uint32_t take_pads(void)
{
    uint32_t held = 0;
    for (int i = 0; i < 4; i++)
        held |= RAW_PAD[i].held;
    for (int i = 0; i < 4; i++)
        memset((void *)&RAW_PAD[i], 0, sizeof RAW_PAD[i]);
    return held;
}

/* Our own edges (the game's are useless once we clear its pads), with key
 * repeat on directions: 16 frames, then every 5. */
static uint32_t edges(uint32_t held)
{
    uint32_t pressed = held & ~g_prev_held;
    uint32_t dirs = held & PAD_DIRS;
    if (dirs && (dirs & g_prev_held) == dirs) {
        if (++g_repeat >= 16 && (g_repeat - 16) % 5 == 0)
            pressed |= dirs;
    } else {
        g_repeat = 0;
    }
    g_prev_held = held;
    return pressed;
}

static void menu_input(void)
{
    uint32_t pressed = edges(take_pads());
    if (pressed & ~PAD_DIRS)
        log_msg("boost menu: buttons %04x", pressed & ~PAD_DIRS);
    int moved = 0;
    if (pressed & PAD_UP) {
        g_cur_stage = g_cur_stage > 1 ? g_cur_stage - 1 : BOOST_STAGES;
        moved = 1;
    }
    if (pressed & PAD_DOWN) {
        g_cur_stage = g_cur_stage < BOOST_STAGES ? g_cur_stage + 1 : 1;
        moved = 1;
    }
    if (pressed & PAD_LEFT) {
        g_cur_section = g_cur_section > 1 ? g_cur_section - 1 : BOOST_SECTIONS;
        moved = 1;
    }
    if (pressed & PAD_RIGHT) {
        g_cur_section = g_cur_section < BOOST_SECTIONS ? g_cur_section + 1 : 1;
        moved = 1;
    }
    if (pressed & PAD_CONFIRM) {
        g_boost_stage = g_cur_stage;
        g_boost_section = g_cur_section;
        save_choice();
        render_hint();
        log_msg("boost: runs start at stage %d section %s", g_boost_stage,
                section_name(g_boost_section));
        menu_open(0);
        return;
    }
    if (pressed & PAD_SELECT) {
        menu_open(0);
        return;
    }
    if (moved)
        render_menu();
}

/* Main menu (task 0x4B2A50, loop FUN_004B2DC0): its data block is
 * 0x607038-0x6070BC. Which word is the cursor, and which value is GG Boost,
 * isn't known yet: log every change there to find out. */
static void track_main_menu(void)
{
    int on = *(const int *)GGDX_SCENE == SCENE_RUN &&
             *(const int *)GGDX_MENU_STATE == MENU_STATE_MAIN &&
             *(const int *)GGDX_MENU_CURSOR == MENU_ITEM_BOOST;
    if (on && !g_on_boost)
        g_prev_held = ~0u; /* a button held while arriving is not a press */
    g_on_boost = on;
}

void boost_frame(void)
{
    if (!g_ok)
        return;
    track_main_menu();
    int key = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
    int f7 = key && !g_f7_down;
    g_f7_down = key;

    int scene = *(const int *)GGDX_SCENE;
    int in_match = scene == SCENE_VS || scene == SCENE_BOOST;
    if (g_open) {
        if (f7 || in_match) {
            menu_open(0);
        } else {
            menu_input();
            if (!g_open) {
                g_block_until_release = 1;
                g_block_tail = 10;
            }
            return;
        }
        g_block_until_release = 1;
        g_block_tail = 10;
    }
    if (g_block_until_release) {
        if (take_pads() == 0 && --g_block_tail <= 0)
            g_block_until_release = 0;
        else if (g_block_tail < 1)
            g_block_tail = 1;
        g_prev_held = 0;
        return;
    }
    if (f7 && !in_match) {
        take_pads();
        menu_open(1);
        return;
    }
    if (!g_on_boost)
        return;
    uint32_t held = 0;
    for (int i = 0; i < 4; i++)
        held |= RAW_PAD[i].held;
    int select = (held & PAD_SELECT) && !(g_prev_held & PAD_SELECT);
    g_prev_held = held;
    if (select) {
        take_pads();
        g_prev_held = held; /* Select still held: not a press inside the menu */
        menu_open(1);
    }
}

static int patch_call_checked(uintptr_t site, uintptr_t expect, void *to)
{
    const uint8_t *p = (const uint8_t *)site;
    int32_t rel;
    memcpy(&rel, p + 1, 4);
    return p[0] == 0xE8 && site + 5 + (uintptr_t)rel == expect && patch_call(site, to, NULL);
}

void boost_install(void)
{
    char path[MAX_PATH];
    ini_path(path, sizeof path);
    if (path[0]) {
        g_boost_stage = (int)GetPrivateProfileIntA("boost", "start_stage", 1, path);
        g_boost_section = (int)GetPrivateProfileIntA("boost", "start_section", 1, path);
    }
    if (g_boost_stage < 1 || g_boost_stage > BOOST_STAGES)
        g_boost_stage = 1;
    if (g_boost_section < 1 || g_boost_section > BOOST_SECTIONS)
        g_boost_section = 1;

    /* mov eax,1 -> mov eax,[g_boost_stage] (A1 imm32, same length). */
    static const uint8_t stage_expect[5] = {0xB8, 0x01, 0x00, 0x00, 0x00};
    uint8_t stage_code[5] = {0xA1};
    uint32_t addr = (uint32_t)(uintptr_t)&g_boost_stage;
    memcpy(stage_code + 1, &addr, 4);

    /* mov [0x650214],eax -> call boost_section_thunk (both 5 bytes). */
    static const uint8_t sect_expect[5] = {0xA3, 0x14, 0x02, 0x65, 0x00};
    uint8_t sect_code[5] = {0xE8};
    int32_t rel = (int32_t)((uintptr_t)boost_section_thunk - (GGDX_BOOST_SECTION_WRITE + 5));
    memcpy(sect_code + 1, &rel, 4);

    g_ok = !memcmp((const void *)GGDX_BOOST_FIRST_STAGE, stage_expect, 5) &&
           !memcmp((const void *)GGDX_BOOST_SECTION_WRITE, sect_expect, 5) &&
           patch_call_checked(GGDX_CALL_BOOST_SET_STAGE, GGDX_FN_SET_STAGE,
                              (void *)boost_newrun_thunk) &&
           patch_bytes(GGDX_BOOST_FIRST_STAGE, stage_code, 5, stage_expect) &&
           patch_bytes(GGDX_BOOST_SECTION_WRITE, sect_code, 5, sect_expect);
    log_msg("boost start point: %s (stage %d section %s, F7 menu)", g_ok ? "on" : "FAILED",
            g_boost_stage, section_name(g_boost_section));
}
