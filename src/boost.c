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
#define CELL_H 26
#define ROW_LBL 112
#define PAD 16
#define TITLE_H 34
#define FOOT_H 30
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
    static const char *names[BOOST_SECTIONS] = {"1", "2", "3", "4", "BOSS"};
    return names[s - 1];
}

/* ---- Drawing, in the style of the game's CONTROLLER SETTINGS screen ----
 * Dark teal panels with a lighter teal edge, mint capitals in a square 5x7
 * pixel font drawn at 2x with a dark outline, a teal bar under the cursor.
 * Drawn in software into BGRA (top row first), so no system font is needed. */
typedef struct { uint8_t *px; int w, h; } canvas_t;

#define RGBA(r, g, b, a) ((uint32_t)(a) << 24 | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (b))
#define C_CLEAR     RGBA(0, 0, 0, 0)
#define C_PANEL     RGBA(9, 38, 33, 242)
#define C_EDGE      RGBA(40, 98, 84, 255)
#define C_EDGE_DARK RGBA(0, 22, 18, 255)
#define C_BAR       RGBA(16, 100, 80, 255)
#define C_BAR_TOP   RGBA(40, 150, 120, 255)
#define C_CELL      RGBA(12, 52, 44, 255)
#define C_TEXT      RGBA(30, 190, 145, 255)
#define C_TEXT_DIM  RGBA(20, 120, 95, 255)
#define C_WHITE     RGBA(236, 252, 250, 255)
#define C_OUTLINE   RGBA(0, 20, 16, 255)

static void put(canvas_t *c, int x, int y, uint32_t col)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h)
        return;
    memcpy(c->px + ((size_t)y * c->w + x) * 4, &col, 4);
}

static void rect(canvas_t *c, int x, int y, int w, int h, uint32_t col)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            put(c, i, j, col);
}

/* Filled panel with a 2 px edge and cut corners, like the game's frames. */
static void panel(canvas_t *c, int x, int y, int w, int h, uint32_t fill_col, uint32_t edge)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int dx = i < w - 1 - i ? i : w - 1 - i, dy = j < h - 1 - j ? j : h - 1 - j;
            if (dx + dy < 3)
                continue; /* corner cut */
            put(c, x + i, y + j, dx < 2 || dy < 2 || dx + dy < 5 ? edge : fill_col);
        }
}

/* 5x7 glyphs, one byte per row, bit 4 = left column. Square, techno style. */
static const char FONT_CHARS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-:()/";
static const uint8_t FONT[][7] = {
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},
    {0x0F, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0F}, {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E},
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},
    {0x0F, 0x10, 0x10, 0x13, 0x11, 0x11, 0x0F}, {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F}, {0x01, 0x01, 0x01, 0x01, 0x01, 0x11, 0x0E},
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11},
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04},
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}, {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},
    {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x1E, 0x01, 0x01, 0x0E, 0x10, 0x10, 0x1F}, {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E},
    {0x11, 0x11, 0x11, 0x1F, 0x01, 0x01, 0x01}, {0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x1E},
    {0x0E, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x01, 0x02, 0x04, 0x04, 0x04},
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x0E},
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00},
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08},
    {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10},
};
#define GLYPH_S 2                  /* font pixel size */
#define GLYPH_ADV (6 * GLYPH_S)    /* advance per character */
#define GLYPH_H (7 * GLYPH_S)

static const uint8_t *glyph(char ch)
{
    const char *p = ch ? strchr(FONT_CHARS, ch) : NULL;
    return p ? FONT[p - FONT_CHARS] : NULL;
}

static int text_w(const char *s)
{
    return (int)strlen(s) * GLYPH_ADV - GLYPH_S;
}

/* Text with its top left at (x, y). metal = the title's white-to-grey
 * gradient instead of the flat colour. */
static void text(canvas_t *c, int x, int y, const char *s, uint32_t col, int metal)
{
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; s[k]; k++) {
            const uint8_t *g = glyph(s[k]);
            if (!g)
                continue;
            int gx = x + k * GLYPH_ADV;
            for (int r = 0; r < 7; r++)
                for (int b = 0; b < 5; b++) {
                    if (!(g[r] >> (4 - b) & 1))
                        continue;
                    int px = gx + b * GLYPH_S, py = y + r * GLYPH_S;
                    if (pass == 0) { /* outline */
                        rect(c, px - 1, py - 1, GLYPH_S + 2, GLYPH_S + 2, C_OUTLINE);
                        continue;
                    }
                    for (int j = 0; j < GLYPH_S; j++) {
                        uint32_t cc = col;
                        if (metal) {
                            int t = (r * GLYPH_S + j) * 100 / (GLYPH_H - 1);
                            int v = 250 - t * 110 / 100;
                            cc = RGBA(v - 8, v, v, 255);
                        }
                        rect(c, px, py + j, GLYPH_S, 1, cc);
                    }
                }
        }
}

static void text_center(canvas_t *c, int x, int y, int w, int h, const char *s, uint32_t col)
{
    text(c, x + (w - text_w(s)) / 2, y + (h - GLYPH_H) / 2, s, col, 0);
}

/* The cursor bar: teal with a lighter top line. */
static void bar(canvas_t *c, int x, int y, int w, int h)
{
    rect(c, x, y, w, h, C_BAR);
    rect(c, x, y, w, 2, C_BAR_TOP);
}

static void render_menu(void)
{
    canvas_t c = {g_px, MENU_W, MENU_H};
    rect(&c, 0, 0, MENU_W, MENU_H, C_CLEAR);
    panel(&c, 0, 0, MENU_W, MENU_H, C_PANEL, C_EDGE);

    text(&c, PAD + 4, PAD, "GG BOOST START POINT", 0, 1);

    int gx = PAD + ROW_LBL, gy = PAD + TITLE_H;
    panel(&c, gx - 6, gy - 6, CELL_W * BOOST_SECTIONS + 12, CELL_H * BOOST_STAGES + 12,
          C_PANEL, C_EDGE);
    for (int st = 1; st <= BOOST_STAGES; st++) {
        int y = gy + (st - 1) * CELL_H;
        char lbl[16];
        snprintf(lbl, sizeof lbl, "STAGE %d", st);
        if (st == g_cur_stage)
            bar(&c, PAD, y + 2, ROW_LBL - 14, CELL_H - 4);
        text(&c, PAD + 4, y + (CELL_H - GLYPH_H) / 2, lbl,
             st == g_cur_stage ? C_WHITE : C_TEXT, 0);
        for (int se = 1; se <= BOOST_SECTIONS; se++) {
            int x = gx + (se - 1) * CELL_W;
            int is_sel = st == g_cur_stage && se == g_cur_section;
            int is_chosen = st == g_boost_stage && se == g_boost_section;
            if (is_sel)
                bar(&c, x + 2, y + 2, CELL_W - 4, CELL_H - 4);
            else
                rect(&c, x + 2, y + 2, CELL_W - 4, CELL_H - 4, C_CELL);
            if (is_chosen) { /* the saved start point: a mint frame */
                rect(&c, x + 2, y + 2, CELL_W - 4, 2, C_TEXT);
                rect(&c, x + 2, y + CELL_H - 4, CELL_W - 4, 2, C_TEXT);
                rect(&c, x + 2, y + 2, 2, CELL_H - 4, C_TEXT);
                rect(&c, x + CELL_W - 4, y + 2, 2, CELL_H - 4, C_TEXT);
            }
            text_center(&c, x, y, CELL_W, CELL_H, section_name(se),
                        is_sel ? C_WHITE : is_chosen ? C_WHITE : C_TEXT);
        }
    }

    text_center(&c, 0, MENU_H - PAD - FOOT_H, MENU_W, FOOT_H, "START: OK    SELECT: BACK",
                C_TEXT_DIM);
    g_img_version++;
}

/* Hint under the main menu while GG Boost is highlighted. */
#define HINT_W 468
#define HINT_H 28
static uint8_t g_hint_px[HINT_W * HINT_H * 4];
static int g_hint_version;

static void render_hint(void)
{
    canvas_t c = {g_hint_px, HINT_W, HINT_H};
    rect(&c, 0, 0, HINT_W, HINT_H, C_CLEAR);
    panel(&c, 0, 0, HINT_W, HINT_H, C_PANEL, C_EDGE);
    char s[64];
    snprintf(s, sizeof s, "SELECT: START POINT (STAGE %d - %s)", g_boost_stage,
             section_name(g_boost_section));
    text_center(&c, 0, 0, HINT_W, HINT_H, s, C_TEXT);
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
