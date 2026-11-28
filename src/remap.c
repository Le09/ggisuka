/* Button remapping owned by the mod: physical joystick buttons -> game
 * actions (P K S H T, Start, Select), read from isuka_mod.ini next to the exe.
 *
 * Runs right after the game's pad poll. For a controller with an [playerN]
 * section, the game's own button bits (from config.exe's mapping) are
 * replaced by ours; directions are left as the game read them. Game actions
 * are emitted as whatever pad bit that player's in-game KEY CONFIG assigns to
 * them (defaults outside of a match), so KEY CONFIG no longer matters. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "game.h"
#include "log.h"
#include "remap.h"

enum {
    A_P = 1 << 0, A_K = 1 << 1, A_S = 1 << 2, A_H = 1 << 3, A_T = 1 << 4, A_B6 = 1 << 5,
    A_START = 1 << 6, A_SELECT = 1 << 7,
};

static const struct { const char *name; uint16_t bit; } g_names[] = {
    {"P", A_P}, {"K", A_K}, {"S", A_S}, {"H", A_H}, {"T", A_T}, {"TURN", A_T},
    {"GUARD", A_T}, {"B6", A_B6}, {"JUMP", A_B6}, {"START", A_START}, {"SELECT", A_SELECT},
};

/* Default KEY CONFIG pad bits (0x456DA0), used outside a match. */
static const uint32_t g_default_masks[6] = {0x80, 0x40, 0x10, 0x20, 0x08, 0x04};

#define MAX_BUTTONS 32

typedef struct {
    int active;
    int joy;                         /* game joystick slot 0..3 */
    uint16_t actions[MAX_BUTTONS];   /* per physical button: A_* bits */
} map_t;

static map_t g_map[4];
static uint8_t g_prev_buttons[4][MAX_BUTTONS];

typedef struct {
    LONG lX, lY, lZ, lRx, lRy, lRz;
    LONG rglSlider[2];
    DWORD rgdwPOV[4];
    BYTE rgbButtons[32];
} dijoystate_t; /* c_dfDIJoystick, 0x50 bytes, as the game sets it up */

typedef HRESULT(__stdcall *get_state_fn)(void *dev, DWORD size, void *data);

static uint16_t parse_action(const char *key)
{
    /* "P", "T", "P+K" ... */
    uint16_t bits = 0;
    char buf[64];
    lstrcpynA(buf, key, sizeof buf);
    for (char *tok = strtok(buf, "+ "); tok; tok = strtok(NULL, "+ ")) {
        int found = 0;
        for (size_t i = 0; i < sizeof g_names / sizeof g_names[0]; i++)
            if (!lstrcmpiA(tok, g_names[i].name)) {
                bits |= g_names[i].bit;
                found = 1;
            }
        if (!found)
            return 0;
    }
    return bits;
}

static void ini_path(char *out, size_t n)
{
    DWORD len = GetModuleFileNameA(NULL, out, (DWORD)n);
    char *slash = (len && len < n) ? strrchr(out, '\\') : NULL;
    if (slash && (size_t)(slash - out) + sizeof("\\isuka_mod.ini") <= n)
        strcpy(slash, "\\isuka_mod.ini");
    else
        out[0] = 0;
}

void remap_load(void)
{
    char path[MAX_PATH];
    ini_path(path, sizeof path);
    if (!path[0] || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
        log_msg("remap: no isuka_mod.ini, using the game's button mapping");
        return;
    }
    for (int p = 0; p < 4; p++) {
        char sect[16], keys[2048], val[128];
        snprintf(sect, sizeof sect, "player%d", p + 1);
        map_t *m = &g_map[p];
        memset(m, 0, sizeof *m);
        m->joy = (int)GetPrivateProfileIntA(sect, "joystick", p + 1, path) - 1;
        if (m->joy < 0 || m->joy > 3)
            m->joy = p;
        DWORD n = GetPrivateProfileStringA(sect, NULL, "", keys, sizeof keys, path);
        for (char *k = keys; k < keys + n && *k; k += strlen(k) + 1) {
            if (!lstrcmpiA(k, "joystick"))
                continue;
            uint16_t act = parse_action(k);
            if (!act) {
                log_msg("remap: [%s] unknown action '%s'", sect, k);
                continue;
            }
            GetPrivateProfileStringA(sect, k, "", val, sizeof val, path);
            /* value: physical button numbers, 1-based (as Windows shows them) */
            for (char *tok = strtok(val, ", ;\t"); tok; tok = strtok(NULL, ", ;\t")) {
                int b = atoi(tok);
                if (b >= 1 && b <= MAX_BUTTONS) {
                    m->actions[b - 1] |= act;
                    m->active = 1;
                } else {
                    log_msg("remap: [%s] %s: bad button '%s'", sect, k, tok);
                }
            }
        }
        if (m->active) {
            log_msg("remap: player%d <- joystick %d", p + 1, m->joy + 1);
            for (int b = 0; b < MAX_BUTTONS; b++)
                if (m->actions[b])
                    log_msg("remap:   button %d -> actions %03x", b + 1, m->actions[b]);
        }
    }
}

static void action_masks(int pad, uint32_t masks[6])
{
    memcpy(masks, g_default_masks, sizeof g_default_masks);
    uint8_t *base = *(uint8_t **)GGDX_PLAYER_BASE_PTR;
    if (!base)
        return;
    for (int i = 0; i < 4; i++) {
        if (!((const uint8_t *)GGDX_PLAYER_ACTIVE)[i])
            continue;
        uint8_t *pl = base + i * GGDX_PLAYER_STRIDE;
        uint8_t *ext = player_ext(pl);
        if (ext && pl[PL_OFF_PAD_INDEX] == pad) {
            memcpy(masks, ext + EXT_OFF_BTN0, 6 * sizeof(uint32_t));
            return;
        }
    }
}

/* F10 in game: open isuka_mapper.exe (it runs in the game's own Wine/Proton
 * prefix this way, nothing to set up), and reload the mapping when it closes. */
static HANDLE g_mapper;
static int g_f10_down;

static void mapper_frame(void)
{
    if (g_mapper && WaitForSingleObject(g_mapper, 0) == WAIT_OBJECT_0) {
        CloseHandle(g_mapper);
        g_mapper = NULL;
        log_msg("remap: mapper closed, reloading isuka_mod.ini");
        remap_load();
    }
    int key = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;
    if (key && !g_f10_down && !g_mapper) {
        char exe[MAX_PATH], dir[MAX_PATH], cmd[MAX_PATH + 32];
        DWORD len = GetModuleFileNameA(NULL, exe, sizeof exe);
        char *slash = (len && len < sizeof exe) ? strrchr(exe, '\\') : NULL;
        if (slash && (size_t)(slash - exe) + sizeof "\\isuka_mapper.exe" <= sizeof exe) {
            *slash = 0;
            lstrcpynA(dir, exe, sizeof dir);
            strcpy(slash, "\\isuka_mapper.exe");
            snprintf(cmd, sizeof cmd, "\"%s\" --from-game", exe);
            STARTUPINFOA si;
            memset(&si, 0, sizeof si);
            si.cb = sizeof si;
            PROCESS_INFORMATION pi;
            if (CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
                CloseHandle(pi.hThread);
                g_mapper = pi.hProcess;
                log_msg("remap: mapper opened (F10)");
            } else {
                log_msg("remap: can't start %s (error %lu)", exe, GetLastError());
            }
        }
    }
    g_f10_down = key;
}

void remap_frame(void)
{
    mapper_frame();
    void **devs = (void **)GGDX_JOYSTICKS;
    for (int p = 0; p < 4; p++) {
        map_t *m = &g_map[p];
        void *dev = devs[m->joy];
        if (!dev)
            continue;
        dijoystate_t js;
        get_state_fn get_state = (get_state_fn)(*(void ***)dev)[9];
        if (FAILED(get_state(dev, sizeof js, &js)))
            continue;

        /* Discovery: log physical button presses, to fill in the ini. */
        for (int b = 0; b < MAX_BUTTONS; b++) {
            uint8_t down = js.rgbButtons[b] & 0x80;
            if (down && !g_prev_buttons[p][b])
                log_msg("joystick %d button %d pressed", m->joy + 1, b + 1);
            g_prev_buttons[p][b] = down;
        }
        if (!m->active)
            continue;

        uint32_t masks[6];
        action_masks(p, masks);
        uint32_t out = 0;
        for (int b = 0; b < MAX_BUTTONS; b++) {
            if (!(js.rgbButtons[b] & 0x80))
                continue;
            uint16_t a = m->actions[b];
            for (int k = 0; k < 6; k++)
                if (a & (1 << k))
                    out |= masks[k];
            if (a & A_START)
                out |= PAD_START;
            if (a & A_SELECT)
                out |= PAD_SELECT;
        }

        volatile pad_state_t *ps = &RAW_PAD[p];
        uint32_t held = (ps->held & PAD_DIRS) | out;
        uint32_t prev = ps->prev_held;
        ps->held = held;
        ps->pressed = held & ~prev;
        ps->released = prev & ~held;
    }
}
