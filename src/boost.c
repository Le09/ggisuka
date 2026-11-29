/* GG Boost start-stage select.
 *
 * Boost's new-game code does `mov eax,1; call set_stage (0x4661E0)`; that
 * becomes `mov eax,[g_boost_start]`. F7 cycles 1-5, saved as
 * [boost] start_stage in isuka_mod.ini. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "boost.h"
#include "game.h"
#include "log.h"
#include "patch.h"
#include "remap.h"

int g_boost_start = 1; /* read by the patched code */
static int g_ok;
static int g_f7_down;

void boost_frame(void)
{
    int key = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
    if (key && !g_f7_down && g_ok) {
        g_boost_start = g_boost_start % BOOST_STAGES + 1;
        char path[MAX_PATH], v[8];
        ini_path(path, sizeof path);
        snprintf(v, sizeof v, "%d", g_boost_start);
        if (path[0])
            WritePrivateProfileStringA("boost", "start_stage", v, path);
        log_msg("boost: new runs start on stage %d", g_boost_start);
    }
    g_f7_down = key;
}

void boost_install(void)
{
    char path[MAX_PATH];
    ini_path(path, sizeof path);
    if (path[0])
        g_boost_start = (int)GetPrivateProfileIntA("boost", "start_stage", 1, path);
    if (g_boost_start < 1 || g_boost_start > BOOST_STAGES)
        g_boost_start = 1;

    /* mov eax,1 -> mov eax,[g_boost_start] (A1 imm32, same length). */
    static const uint8_t expect[5] = {0xB8, 0x01, 0x00, 0x00, 0x00};
    uint8_t code[5] = {0xA1};
    uint32_t addr = (uint32_t)(uintptr_t)&g_boost_start;
    memcpy(code + 1, &addr, 4);
    g_ok = patch_bytes(GGDX_BOOST_FIRST_STAGE, code, 5, expect);
    log_msg("boost stage select: %s (start stage %d)", g_ok ? "on" : "FAILED", g_boost_start);
}
