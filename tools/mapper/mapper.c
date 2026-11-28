/* isuka_mapper.exe -- interactive button mapping for the Isuka mod.
 *
 * Asks for each action (P K S H T Start Select) in turn, you press the
 * button you want on the controller, and it writes the [playerN] sections of
 * isuka_mod.ini next to itself. Uses DirectInput8 exactly like the game
 * (game-controller class, attached only, same enumeration order), so the
 * joystick and button numbers match what the mod reads in game.
 *
 * Keys: Esc = skip this action, Backspace = back one step,
 *       Enter = save and quit, window close = quit without saving. */
#define DIRECTINPUT_VERSION 0x0800
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dinput.h>
#include <stdio.h>
#include <string.h>

#define MAX_JOYS 4
#define MAX_PLAYERS 4
#define NBUTTONS 32

static const char *const g_actions[] = {"P", "K", "S", "H", "T", "JUMP", "START", "SELECT"};
static const char *const g_hints[] = {
    "Punch", "Kick", "Slash", "Heavy Slash", "Turn = Guard (lane moves: T + attack)",
    "Jump in GG Boost mode (6th KEY CONFIG button)",
    "Start (pause)", "Select",
};
#define NACTIONS (int)(sizeof g_actions / sizeof g_actions[0])

typedef struct {
    int joy;                /* -1: player not configured */
    int button[NACTIONS];   /* 1-based, 0 = unassigned */
} player_t;

static IDirectInput8A *g_di;
static IDirectInputDevice8A *g_dev[MAX_JOYS];
static char g_dev_name[MAX_JOYS][MAX_PATH];
static int g_ndev;
static BYTE g_prev[MAX_JOYS][NBUTTONS];

static player_t g_pl[MAX_PLAYERS];
static int g_player;     /* player being configured */
static int g_step;       /* -1: waiting for the controller, else action index */
static int g_done;       /* all players done (or 4 configured) */
static char g_status[256];
static HFONT g_font;
static char g_ini[MAX_PATH];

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
    if (++g_step >= NACTIONS)
        next_player();
}

static void back(void)
{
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

/* A button press on joystick j. */
static void on_press(int j, int b)
{
    if (g_done)
        return;
    if (g_step < 0) {
        for (int p = 0; p < g_player; p++)
            if (g_pl[p].joy == j) {
                snprintf(g_status, sizeof g_status,
                         "Joystick %d is already player %d. Use another controller, "
                         "or press Enter to save.", j + 1, p + 1);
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
    for (int a = 0; a < g_step; a++)
        if (g_pl[g_player].button[a] == b + 1)
            snprintf(g_status, sizeof g_status, "Note: button %d is also %s.", b + 1,
                     g_actions[a]);
    advance();
}

static int poll(void)
{
    int changed = 0;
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
            if (down && !g_prev[j][b]) {
                on_press(j, b);
                changed = 1;
            }
            g_prev[j][b] = down;
        }
    }
    return changed;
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
            WritePrivateProfileStringA(sect, g_actions[a], v, g_ini);
        }
        wrote++;
    }
    WritePrivateProfileStringA(NULL, NULL, NULL, g_ini); /* flush */
    return wrote;
}

static void paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    FillRect(dc, &rc, (HBRUSH)(COLOR_WINDOW + 1));
    SelectObject(dc, g_font);
    SetBkMode(dc, TRANSPARENT);

    char buf[4096];
    int n = 0;
    n += snprintf(buf + n, sizeof buf - n, "Controllers found: %d\n", g_ndev);
    for (int j = 0; j < g_ndev; j++)
        n += snprintf(buf + n, sizeof buf - n, "  joystick %d: %s\n", j + 1, g_dev_name[j]);
    if (!g_ndev)
        n += snprintf(buf + n, sizeof buf - n, "  (none -- plug one in and restart)\n");
    n += snprintf(buf + n, sizeof buf - n, "\n");

    if (g_done)
        n += snprintf(buf + n, sizeof buf - n, ">> Done. Enter: save and quit.\n");
    else if (g_step < 0)
        n += snprintf(buf + n, sizeof buf - n,
                      ">> PLAYER %d: press any button on that player's controller.\n"
                      "   (Enter: save and quit, without configuring player %d)\n",
                      g_player + 1, g_player + 1);
    else
        n += snprintf(buf + n, sizeof buf - n, ">> PLAYER %d: press the button for  %s\n"
                      "   %s\n", g_player + 1, g_actions[g_step], g_hints[g_step]);
    n += snprintf(buf + n, sizeof buf - n, "   %s\n\n", g_status);

    for (int p = 0; p < MAX_PLAYERS; p++) {
        player_t *pl = &g_pl[p];
        if (pl->joy < 0)
            continue;
        n += snprintf(buf + n, sizeof buf - n, "[player%d]  joystick %d\n", p + 1, pl->joy + 1);
        for (int a = 0; a < NACTIONS; a++) {
            const char *mark = (p == g_player && a == g_step && !g_done) ? "<--" : "";
            if (pl->button[a])
                n += snprintf(buf + n, sizeof buf - n, "   %-7s button %-3d %s\n", g_actions[a],
                              pl->button[a], mark);
            else
                n += snprintf(buf + n, sizeof buf - n, "   %-7s -          %s\n", g_actions[a],
                              mark);
        }
    }
    n += snprintf(buf + n, sizeof buf - n,
                  "\nEsc: skip action    Backspace: back    Enter: save and quit\n"
                  "Writes: %s", g_ini);

    InflateRect(&rc, -16, -12);
    DrawTextA(dc, buf, -1, &rc, DT_LEFT | DT_TOP | DT_EXPANDTABS);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_TIMER:
        if (poll())
            InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            if (g_step >= 0 && !g_done)
                advance();
        } else if (wp == VK_BACK) {
            back();
            g_status[0] = 0;
        } else if (wp == VK_RETURN) {
            int n = save();
            char msgbuf[MAX_PATH + 64];
            if (n > 0)
                snprintf(msgbuf, sizeof msgbuf, "Saved %d player(s) to\n%s", n, g_ini);
            else
                snprintf(msgbuf, sizeof msgbuf, "Nothing configured, nothing saved.");
            MessageBoxA(hwnd, msgbuf, "Isuka mapper", MB_OK);
            DestroyWindow(hwnd);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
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

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)prev;
    (void)cmd;
    DWORD len = GetModuleFileNameA(NULL, g_ini, sizeof g_ini);
    char *slash = (len && len < sizeof g_ini) ? strrchr(g_ini, '\\') : NULL;
    if (!slash || (size_t)(slash - g_ini) + sizeof "\\isuka_mod.ini" > sizeof g_ini)
        return 1;
    strcpy(slash, "\\isuka_mod.ini");
    for (int p = 0; p < MAX_PLAYERS; p++)
        reset_player(p);
    g_step = -1;

    WNDCLASSA wc = {0};
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "IsukaMapper";
    RegisterClassA(&wc);
    HWND hwnd = CreateWindowA("IsukaMapper", "Isuka mod - button mapping",
                              WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 720, 640, NULL,
                              NULL, inst, NULL);
    if (!hwnd)
        return 1;
    g_font = CreateFontA(-18, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0,
                         FIXED_PITCH | FF_MODERN, "Courier New");
    if (!init_input(hwnd))
        snprintf(g_status, sizeof g_status, "DirectInput8 unavailable.");
    ShowWindow(hwnd, show);
    SetTimer(hwnd, 1, 10, NULL);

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
