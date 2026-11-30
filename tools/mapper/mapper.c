/* isuka_mapper.exe -- interactive button mapping for the Isuka mod.
 *
 * Asks for each action in turn; you press the button you want on the
 * controller, and it writes the [playerN] sections of isuka_mod.ini next to
 * itself. Uses DirectInput8 exactly like the game (game-controller class,
 * attached only, same enumeration order), so joystick and button numbers
 * match what the mod reads in game.
 *
 * Keys: Esc = skip action, Backspace = back one step, Enter = save and quit,
 *       closing the window = quit without saving. Click an action to
 *       (re)assign just that one.
 *
 * UI: plain GDI, drawn at 2x into a back buffer and scaled down with
 * HALFTONE, which smooths the circles and rounded cards. */
#define DIRECTINPUT_VERSION 0x0800
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dinput.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_JOYS 4
#define MAX_PLAYERS 4
#define NBUTTONS 32

/* ---- actions ---- */

typedef struct {
    const char *key;   /* ini key */
    const char *badge; /* text in the circle */
    const char *name;
    const char *hint;
    COLORREF col;
} action_t;

#define RGBX(h) RGB(((h) >> 16) & 0xFF, ((h) >> 8) & 0xFF, (h) & 0xFF)

static const action_t g_act[] = {
    {"P", "P", "Punch", "", RGBX(0xFF6FA8)},
    {"K", "K", "Kick", "", RGBX(0x4FA3FF)},
    {"S", "S", "Slash", "", RGBX(0x4FD18B)},
    {"H", "H", "Heavy Slash", "", RGBX(0xFF5A5A)},
    {"T", "T", "Guard", "The old Turn button. Lane moves: Guard + P / S / H. Back Attack: Guard + K", RGBX(0xFFD34D)},
    {"JUMP", "J", "Jump", "GG Boost mode only (6th KEY CONFIG button)", RGBX(0xB27CFF)},
    {"START", "ST", "Start", "Pause / menus", RGBX(0x9AA3B2)},
    {"SELECT", "SE", "Select", "Shows your player wing", RGBX(0x9AA3B2)},
};
#define NACTIONS (int)(sizeof g_act / sizeof g_act[0])

/* ---- colours ---- */

#define C_BG      RGBX(0x121318)
#define C_CARD    RGBX(0x1C1E26)
#define C_CARD_HI RGBX(0x242733)
#define C_EDGE    RGBX(0x2C2F3B)
#define C_TEXT    RGBX(0xECEDF2)
#define C_DIM     RGBX(0x8B90A0)
#define C_FAINT   RGBX(0x4A4E5C)
#define C_ACCENT  RGBX(0xFFD34D)
#define C_OK      RGBX(0x4FD18B)
#define C_WARN    RGBX(0xFFB14D)

/* ---- state ---- */

typedef struct {
    int joy;              /* -1: player not configured */
    int button[NACTIONS]; /* 1-based, 0 = unassigned */
} player_t;

static IDirectInput8A *g_di;
static IDirectInputDevice8A *g_dev[MAX_JOYS];
static char g_dev_name[MAX_JOYS][MAX_PATH];
static int g_ndev;
static BYTE g_held[MAX_JOYS][NBUTTONS];
static DWORD g_last_activity[MAX_JOYS];

static player_t g_pl[MAX_PLAYERS];
static int g_player; /* player being configured */
static int g_step;   /* -1: waiting for the controller, else action index */
static int g_done;   /* all 4 players configured */
static int g_single; /* reassigning one clicked action: resume afterwards */
static int g_resume_step;
static int g_saved = -1; /* >= 0: saved that many players, closing */
static DWORD g_flash_tick;
static int g_flash_action = -1;
static char g_status[256];
static char g_ini[MAX_PATH];

/* ---- logic ---- */

static BOOL CALLBACK enum_cb(LPCDIDEVICEINSTANCEA inst, LPVOID ctx)
{
    HWND hwnd = (HWND)ctx;
    if (g_ndev >= MAX_JOYS)
        return DIENUM_STOP;
    IDirectInputDevice8A *dev;
    if (FAILED(IDirectInput8_CreateDevice(g_di, &inst->guidInstance, &dev, NULL)))
        return DIENUM_CONTINUE;
    if (FAILED(IDirectInputDevice8_SetDataFormat(dev, &c_dfDIJoystick)) ||
        FAILED(IDirectInputDevice8_SetCooperativeLevel(dev, hwnd,
                                                       DISCL_BACKGROUND | DISCL_NONEXCLUSIVE))) {
        IDirectInputDevice8_Release(dev);
        return DIENUM_CONTINUE;
    }
    IDirectInputDevice8_Acquire(dev);
    lstrcpynA(g_dev_name[g_ndev], inst->tszProductName, MAX_PATH);
    g_dev[g_ndev++] = dev;
    return DIENUM_CONTINUE;
}

static int init_input(HWND hwnd)
{
    if (FAILED(DirectInput8Create(GetModuleHandleA(NULL), DIRECTINPUT_VERSION,
                                  &IID_IDirectInput8A, (void **)&g_di, NULL)))
        return 0;
    IDirectInput8_EnumDevices(g_di, DI8DEVCLASS_GAMECTRL, enum_cb, hwnd, DIEDFL_ATTACHEDONLY);
    return 1;
}

static void reset_player(int p)
{
    g_pl[p].joy = -1;
    memset(g_pl[p].button, 0, sizeof g_pl[p].button);
}

static void next_player(void)
{
    g_player++;
    g_step = -1;
    if (g_player >= MAX_PLAYERS) {
        g_player = MAX_PLAYERS - 1;
        g_done = 1;
    }
}

static void advance(void)
{
    if (g_single) {
        g_single = 0;
        g_step = g_resume_step;
        if (g_step >= NACTIONS)
            next_player();
        return;
    }
    if (++g_step >= NACTIONS)
        next_player();
}

static void back(void)
{
    g_single = 0;
    if (g_done) {
        g_done = 0;
        g_step = NACTIONS - 1;
        return;
    }
    if (g_step > 0) {
        g_step--;
    } else if (g_step == 0) {
        reset_player(g_player);
        g_step = -1;
    } else if (g_player > 0) {
        g_player--;
        g_step = NACTIONS - 1;
    }
}

static void on_press(int j, int b)
{
    if (g_done || g_saved >= 0)
        return;
    if (g_step < 0) {
        for (int p = 0; p < g_player; p++)
            if (g_pl[p].joy == j) {
                snprintf(g_status, sizeof g_status,
                         "That controller is already player %d. Use another one, or press "
                         "Enter to save.", p + 1);
                return;
            }
        g_pl[g_player].joy = j;
        g_status[0] = 0;
        g_step = 0;
        return;
    }
    if (j != g_pl[g_player].joy)
        return;
    g_pl[g_player].button[g_step] = b + 1;
    g_status[0] = 0;
    for (int a = 0; a < NACTIONS; a++)
        if (a != g_step && g_pl[g_player].button[a] == b + 1)
            snprintf(g_status, sizeof g_status, "Button %d is also %s.", b + 1, g_act[a].name);
    g_flash_action = g_step;
    g_flash_tick = GetTickCount();
    advance();
}

static void poll(void)
{
    for (int j = 0; j < g_ndev; j++) {
        DIJOYSTATE js;
        IDirectInputDevice8_Poll(g_dev[j]);
        HRESULT hr = IDirectInputDevice8_GetDeviceState(g_dev[j], sizeof js, &js);
        if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
            IDirectInputDevice8_Acquire(g_dev[j]);
            continue;
        }
        if (FAILED(hr))
            continue;
        for (int b = 0; b < NBUTTONS; b++) {
            BYTE down = js.rgbButtons[b] & 0x80;
            if (down) {
                g_last_activity[j] = GetTickCount();
                if (!g_held[j][b])
                    on_press(j, b);
            }
            g_held[j][b] = down;
        }
    }
}

static int save(void)
{
    int wrote = 0;
    for (int p = 0; p < MAX_PLAYERS; p++) {
        player_t *pl = &g_pl[p];
        if (pl->joy < 0)
            continue;
        char sect[16], v[16];
        snprintf(sect, sizeof sect, "player%d", p + 1);
        WritePrivateProfileStringA(sect, NULL, NULL, g_ini); /* drop the old section */
        snprintf(v, sizeof v, "%d", pl->joy + 1);
        if (!WritePrivateProfileStringA(sect, "joystick", v, g_ini))
            return 0;
        for (int a = 0; a < NACTIONS; a++) {
            if (!pl->button[a])
                continue;
            snprintf(v, sizeof v, "%d", pl->button[a]);
            WritePrivateProfileStringA(sect, g_act[a].key, v, g_ini);
        }
        wrote++;
    }
    WritePrivateProfileStringA(NULL, NULL, NULL, g_ini); /* flush */
    return wrote;
}

/* ---- drawing (logical coordinates, 1x; everything is drawn at SS x) ---- */

#define SS 2
#define WIN_W 760
#define WIN_H 676

enum { F_SMALL, F_BODY, F_BODY_B, F_TITLE, F_BIG, F_HUGE, F_BADGE, F_BADGE_SM, F_COUNT };
static HFONT g_fonts[F_COUNT];

static HFONT mkfont(int px, int weight)
{
    return CreateFontA(-px * SS, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS,
                       "Tahoma");
}

static void make_fonts(void)
{
    g_fonts[F_SMALL] = mkfont(12, FW_NORMAL);
    g_fonts[F_BODY] = mkfont(14, FW_NORMAL);
    g_fonts[F_BODY_B] = mkfont(14, FW_BOLD);
    g_fonts[F_TITLE] = mkfont(22, FW_BOLD);
    g_fonts[F_BIG] = mkfont(30, FW_BOLD);
    g_fonts[F_HUGE] = mkfont(40, FW_BOLD);
    g_fonts[F_BADGE] = mkfont(16, FW_BOLD);
    g_fonts[F_BADGE_SM] = mkfont(12, FW_BOLD);
}

static COLORREF mix(COLORREF a, COLORREF b, double t)
{
    if (t < 0)
        t = 0;
    if (t > 1)
        t = 1;
    return RGB((int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t),
               (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t),
               (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t));
}

static void rrect(HDC dc, int x, int y, int w, int h, int r, COLORREF fill, COLORREF edge,
                  int edge_w)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = edge_w ? CreatePen(PS_SOLID, edge_w * SS, edge) : CreatePen(PS_NULL, 0, 0);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    RoundRect(dc, x * SS, y * SS, (x + w) * SS, (y + h) * SS, 2 * r * SS, 2 * r * SS);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

static void circle(HDC dc, int cx, int cy, int r, COLORREF fill, COLORREF edge, int edge_w)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = edge_w ? CreatePen(PS_SOLID, edge_w * SS, edge) : CreatePen(PS_NULL, 0, 0);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    Ellipse(dc, (cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

static void text(HDC dc, int x, int y, int w, int h, const char *s, int font, COLORREF col,
                 UINT flags)
{
    RECT r = {x * SS, y * SS, (x + w) * SS, (y + h) * SS};
    SelectObject(dc, g_fonts[font]);
    SetTextColor(dc, col);
    DrawTextA(dc, s, -1, &r, flags | DT_NOPREFIX);
}

#define T_LEFT (DT_LEFT | DT_VCENTER | DT_SINGLELINE)
#define T_CENTER (DT_CENTER | DT_VCENTER | DT_SINGLELINE)
#define T_RIGHT (DT_RIGHT | DT_VCENTER | DT_SINGLELINE)

static void badge(HDC dc, int cx, int cy, int r, int a, int dim)
{
    COLORREF c = dim ? mix(g_act[a].col, C_CARD, 0.65) : g_act[a].col;
    circle(dc, cx, cy, r, c, 0, 0);
    int font = strlen(g_act[a].badge) > 1 ? F_BADGE_SM : F_BADGE;
    if (r > 30)
        font = strlen(g_act[a].badge) > 1 ? F_BIG : F_HUGE;
    text(dc, cx - r, cy - r, 2 * r, 2 * r, g_act[a].badge, font, C_BG, T_CENTER);
}

static void keycap(HDC dc, int *x, int y, const char *key, const char *label)
{
    SIZE sz;
    SelectObject(dc, g_fonts[F_SMALL]);
    GetTextExtentPoint32A(dc, key, (int)strlen(key), &sz);
    int w = sz.cx / SS + 16;
    rrect(dc, *x, y, w, 22, 5, C_CARD_HI, C_EDGE, 1);
    text(dc, *x, y, w, 22, key, F_SMALL, C_TEXT, T_CENTER);
    *x += w + 8;
    SelectObject(dc, g_fonts[F_SMALL]);
    GetTextExtentPoint32A(dc, label, (int)strlen(label), &sz);
    text(dc, *x, y, sz.cx / SS + 4, 22, label, F_SMALL, C_DIM, T_LEFT);
    *x += sz.cx / SS + 22;
}

/* Action card grid: 2 columns x 4 rows. */
#define GRID_X 24
#define GRID_Y 262
#define CARD_W 350
#define CARD_H 54
#define GAP 12

static void card_rect(int a, int *x, int *y)
{
    *x = GRID_X + (a % 2) * (CARD_W + GAP);
    *y = GRID_Y + (a / 2) * (CARD_H + GAP);
}

static void draw(HDC dc, double t)
{
    RECT all = {0, 0, WIN_W * SS, WIN_H * SS};
    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(dc, &all, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);
    double pulse = 0.5 + 0.5 * sin(t * 4.0);
    player_t *pl = &g_pl[g_player];

    /* Header + player tabs. */
    text(dc, 24, 18, 300, 16, "GUILTY GEAR ISUKA  -  CONTROLS MOD", F_SMALL, C_ACCENT, T_LEFT);
    text(dc, 24, 34, 400, 30, "Button mapping", F_TITLE, C_TEXT, T_LEFT);
    for (int p = 0; p < MAX_PLAYERS; p++) {
        int x = WIN_W - 24 - (MAX_PLAYERS - p) * 62 + 8, y = 28;
        int cur = p == g_player && !g_done, set = g_pl[p].joy >= 0;
        COLORREF fill = cur ? C_ACCENT : set ? C_CARD_HI : C_CARD;
        COLORREF edge = cur ? C_ACCENT : set ? C_OK : C_EDGE;
        rrect(dc, x, y, 54, 30, 15, fill, edge, 1);
        char s[8];
        snprintf(s, sizeof s, set && !cur ? "P%d +" : "P%d", p + 1);
        text(dc, x, y, 54, 30, s, F_BODY_B, cur ? C_BG : set ? C_TEXT : C_FAINT, T_CENTER);
    }

    /* Prompt card. */
    int px = 24, py = 84, pw = WIN_W - 48, ph = 160;
    COLORREF pedge = C_EDGE;
    if (g_saved >= 0)
        pedge = C_OK;
    else if (!g_done)
        pedge = mix(C_EDGE, g_step >= 0 ? g_act[g_step].col : C_ACCENT, 0.35 + 0.65 * pulse);
    rrect(dc, px, py, pw, ph, 14, C_CARD, pedge, 2);
    char line[256];
    if (g_saved >= 0) {
        circle(dc, px + 80, py + ph / 2, 46, C_OK, 0, 0);
        text(dc, px + 34, py + ph / 2 - 46, 92, 92, "OK", F_BIG, C_BG, T_CENTER);
        snprintf(line, sizeof line, "Saved %d player%s", g_saved, g_saved == 1 ? "" : "s");
        text(dc, px + 150, py + 40, pw - 170, 40, line, F_BIG, C_TEXT, T_LEFT);
        text(dc, px + 150, py + 84, pw - 170, 40, g_ini, F_SMALL, C_DIM,
             DT_LEFT | DT_WORDBREAK | DT_PATH_ELLIPSIS);
    } else if (g_done) {
        text(dc, px + 30, py + 40, pw - 60, 40, "All four players are set", F_BIG, C_TEXT, T_LEFT);
        text(dc, px + 30, py + 88, pw - 60, 24, "Press Enter to save.", F_BODY, C_DIM, T_LEFT);
    } else if (g_step < 0) {
        /* Controller icon: a ring of dots. */
        int cx = px + 80, cy = py + ph / 2;
        circle(dc, cx, cy, 46, mix(C_CARD_HI, C_ACCENT, 0.15 * pulse), C_EDGE, 1);
        for (int k = 0; k < 8; k++) {
            double ang = k * 3.14159265 / 4 + t * 1.5;
            circle(dc, cx + (int)(28 * cos(ang)), cy + (int)(28 * sin(ang)), k == 0 ? 7 : 5,
                   k == 0 ? C_ACCENT : C_FAINT, 0, 0);
        }
        snprintf(line, sizeof line, "PLAYER %d", g_player + 1);
        text(dc, px + 150, py + 30, 300, 20, line, F_BODY_B, C_ACCENT, T_LEFT);
        text(dc, px + 150, py + 52, pw - 170, 40, "Press any button on your controller",
             F_BIG, C_TEXT, T_LEFT);
        text(dc, px + 150, py + 96, pw - 170, 40,
             g_player ? "Or press Enter to save with the players set so far."
                      : "That controller becomes player 1. Then you pick each button.",
             F_BODY, C_DIM, DT_LEFT | DT_WORDBREAK);
    } else {
        const action_t *a = &g_act[g_step];
        badge(dc, px + 80, py + ph / 2, 46, g_step, 0);
        snprintf(line, sizeof line, "PLAYER %d  -  %s %d OF %d", g_player + 1,
                 g_single ? "CHANGE" : "STEP", g_step + 1, NACTIONS);
        text(dc, px + 150, py + 26, pw - 170, 20, line, F_BODY_B, a->col, T_LEFT);
        snprintf(line, sizeof line, "Press the button for %s", a->name);
        text(dc, px + 150, py + 48, pw - 170, 44, line, F_BIG, C_TEXT, T_LEFT);
        text(dc, px + 150, py + 94, pw - 170, 40, *a->hint ? a->hint : " ", F_BODY, C_DIM,
             DT_LEFT | DT_WORDBREAK);
    }

    /* Action cards for the current player. */
    for (int a = 0; a < NACTIONS; a++) {
        int x, y;
        card_rect(a, &x, &y);
        int cur = !g_done && g_saved < 0 && g_step == a;
        int btn = pl->button[a];
        double flash = 0;
        if (a == g_flash_action) {
            DWORD dt = GetTickCount() - g_flash_tick;
            if (dt < 600)
                flash = 1.0 - dt / 600.0;
        }
        COLORREF fill = mix(cur ? C_CARD_HI : C_CARD, g_act[a].col, 0.18 * flash);
        COLORREF edge = cur ? mix(C_EDGE, g_act[a].col, 0.5 + 0.5 * pulse)
                            : mix(C_EDGE, g_act[a].col, flash);
        rrect(dc, x, y, CARD_W, CARD_H, 10, fill, edge, cur ? 2 : 1);
        badge(dc, x + 30, y + CARD_H / 2, 17, a, !btn && !cur);
        text(dc, x + 58, y, 180, CARD_H, g_act[a].name, F_BODY_B, btn || cur ? C_TEXT : C_DIM,
             T_LEFT);
        /* Assigned button pill. */
        int bx = x + CARD_W - 104, by = y + (CARD_H - 28) / 2;
        if (cur) {
            rrect(dc, bx, by, 92, 28, 14, mix(C_CARD_HI, g_act[a].col, 0.25 * pulse),
                  g_act[a].col, 1);
            text(dc, bx, by, 92, 28, "press...", F_SMALL, g_act[a].col, T_CENTER);
        } else if (btn) {
            snprintf(line, sizeof line, "Button %d", btn);
            rrect(dc, bx, by, 92, 28, 14, C_BG, C_EDGE, 1);
            text(dc, bx, by, 92, 28, line, F_BODY_B, C_TEXT, T_CENTER);
        } else {
            text(dc, bx, by, 92, 28, "not set", F_SMALL, C_FAINT, T_CENTER);
        }
    }

    /* Live controller strip. */
    int sy = GRID_Y + 4 * (CARD_H + GAP) + 6;
    int j = pl->joy;
    if (g_ndev == 0) {
        text(dc, 24, sy, WIN_W - 48, 20,
             "No controller found. Plug one in and restart the mapper.", F_BODY_B, C_WARN,
             T_LEFT);
    } else {
        char devs[512] = "";
        int n = 0;
        for (int k = 0; k < g_ndev; k++) {
            int live = GetTickCount() - g_last_activity[k] < 150;
            n += snprintf(devs + n, sizeof devs - n, "%s%d: %s%s", k ? "     " : "", k + 1,
                          g_dev_name[k], live ? " *" : "");
        }
        text(dc, 24, sy, WIN_W - 48, 18, devs, F_SMALL, C_DIM, T_LEFT | DT_END_ELLIPSIS);
        int dy = sy + 28;
        for (int b = 0; b < NBUTTONS; b++) {
            int on = 0;
            if (j >= 0)
                on = g_held[j][b] != 0;
            else
                for (int k = 0; k < g_ndev; k++)
                    on |= g_held[k][b] != 0;
            int used = -1;
            for (int a = 0; a < NACTIONS; a++)
                if (pl->button[a] == b + 1)
                    used = a;
            int cx = 24 + 11 + b * 22, cy = dy + 11;
            COLORREF fill = on ? C_TEXT : used >= 0 ? mix(C_CARD, g_act[used].col, 0.55) : C_CARD;
            circle(dc, cx, cy, 9, fill, on ? C_TEXT : C_EDGE, 1);
            if (b % 4 == 3 || b == 0) {
                char nb[4];
                snprintf(nb, sizeof nb, "%d", b + 1);
                text(dc, cx - 11, cy + 10, 22, 14, nb, F_SMALL, C_FAINT, T_CENTER);
            }
        }
    }

    /* Status + footer. */
    int fy = WIN_H - 44;
    if (g_status[0])
        text(dc, 24, fy - 26, WIN_W - 48, 20, g_status, F_BODY_B, C_WARN, T_LEFT);
    int kx = 24;
    keycap(dc, &kx, fy, "Esc", "Skip");
    keycap(dc, &kx, fy, "Backspace", "Back");
    keycap(dc, &kx, fy, "Enter", "Save and quit");
    keycap(dc, &kx, fy, "Click", "Change one action");
}

static void paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, WIN_W * SS, WIN_H * SS);
    HGDIOBJ old = SelectObject(mem, bmp);
    draw(mem, GetTickCount() / 1000.0);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, NULL);
    StretchBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, WIN_W * SS, WIN_H * SS, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static void click(HWND hwnd, int mx, int my)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0)
        return;
    int x = mx * WIN_W / rc.right, y = my * WIN_H / rc.bottom;
    if (g_saved >= 0 || g_done || g_pl[g_player].joy < 0)
        return;
    for (int a = 0; a < NACTIONS; a++) {
        int cx, cy;
        card_rect(a, &cx, &cy);
        if (x >= cx && x < cx + CARD_W && y >= cy && y < cy + CARD_H) {
            if (!g_single)
                g_resume_step = g_step;
            g_single = 1;
            g_step = a;
            g_status[0] = 0;
            return;
        }
    }
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_TIMER:
        if (wp == 2) {
            DestroyWindow(hwnd);
            return 0;
        }
        poll();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        click(hwnd, (short)LOWORD(lp), (short)HIWORD(lp));
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (g_saved >= 0)
            return 0;
        if (wp == VK_ESCAPE) {
            if (g_step >= 0 && !g_done)
                advance();
        } else if (wp == VK_BACK) {
            back();
            g_status[0] = 0;
        } else if (wp == VK_RETURN) {
            int n = save();
            if (n <= 0) {
                DestroyWindow(hwnd);
                return 0;
            }
            g_saved = n;
            g_status[0] = 0;
            SetTimer(hwnd, 2, 1400, NULL);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = WIN_W / 2;
        mm->ptMinTrackSize.y = WIN_H / 2;
        return 0;
    }
    case WM_PAINT:
        paint(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

/* --shot FILE.bmp [state]: render one frame to a BMP and exit (UI preview).
 * state: 0 = waiting for controller, 1 = mapping, 2 = saved. */
static int shot(const char *args)
{
    char file[MAX_PATH];
    int state = 1;
    if (sscanf(args, "--shot %259s %d", file, &state) < 1)
        return 1;
    if (state >= 1) {
        g_pl[0].joy = 0;
        int demo[] = {3, 1, 4, 6};
        for (int a = 0; a < 4; a++)
            g_pl[0].button[a] = demo[a];
        g_step = 4;
        g_held[0][8] = 0x80;
        snprintf(g_status, sizeof g_status, "Button 6 is also Heavy Slash.");
        if (state == 2) {
            g_status[0] = 0;
            g_saved = 1;
        }
    }
    g_ndev = 1;
    lstrcpynA(g_dev_name[0], "Haute42 (demo)", MAX_PATH);
    HDC scr = GetDC(NULL);
    HDC big = CreateCompatibleDC(scr), small = CreateCompatibleDC(scr);
    HBITMAP bb = CreateCompatibleBitmap(scr, WIN_W * SS, WIN_H * SS);
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = WIN_W;
    bi.bmiHeader.biHeight = WIN_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    void *bits;
    HBITMAP sb = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    SelectObject(big, bb);
    SelectObject(small, sb);
    draw(big, 0.3);
    SetStretchBltMode(small, HALFTONE);
    SetBrushOrgEx(small, 0, 0, NULL);
    StretchBlt(small, 0, 0, WIN_W, WIN_H, big, 0, 0, WIN_W * SS, WIN_H * SS, SRCCOPY);
    GdiFlush();
    DWORD stride = (WIN_W * 3 + 3) & ~3u, size = stride * WIN_H;
    BITMAPFILEHEADER fh = {0x4D42, sizeof fh + sizeof bi.bmiHeader + size, 0, 0,
                           sizeof fh + sizeof bi.bmiHeader};
    FILE *f = fopen(file, "wb");
    if (!f)
        return 1;
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f);
    fwrite(bits, size, 1, f);
    fclose(f);
    return 0;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)prev;
    DWORD len = GetModuleFileNameA(NULL, g_ini, sizeof g_ini);
    char *slash = (len && len < sizeof g_ini) ? strrchr(g_ini, '\\') : NULL;
    if (!slash || (size_t)(slash - g_ini) + sizeof "\\isuka_mod.ini" > sizeof g_ini)
        return 1;
    strcpy(slash, "\\isuka_mod.ini");
    for (int p = 0; p < MAX_PLAYERS; p++)
        reset_player(p);
    g_step = -1;
    make_fonts();
    if (cmd && !strncmp(cmd, "--shot", 6))
        return shot(cmd);

    WNDCLASSA wc = {0};
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(C_BG);
    wc.lpszClassName = "IsukaMapper";
    RegisterClassA(&wc);

    RECT r = {0, 0, WIN_W, WIN_H};
    DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRect(&r, style, FALSE);
    HWND hwnd = CreateWindowA("IsukaMapper", "Isuka mod - button mapping", style, CW_USEDEFAULT,
                              CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst,
                              NULL);
    if (!hwnd)
        return 1;
    if (!init_input(hwnd))
        snprintf(g_status, sizeof g_status, "DirectInput8 is unavailable.");
    if (cmd && strstr(cmd, "--from-game")) {
        /* Opened with F10 over a (possibly fullscreen) game: stay on top. */
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        show = SW_SHOWNORMAL;
    }
    ShowWindow(hwnd, show);
    SetForegroundWindow(hwnd);
    SetTimer(hwnd, 1, 16, NULL);

    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    for (int j = 0; j < g_ndev; j++) {
        IDirectInputDevice8_Unacquire(g_dev[j]);
        IDirectInputDevice8_Release(g_dev[j]);
    }
    if (g_di)
        IDirectInput8_Release(g_di);
    return 0;
}
