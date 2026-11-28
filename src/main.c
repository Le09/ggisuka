/* Proxy dinput8.dll for Guilty Gear Isuka (ggdx.exe).
 * Forwards DirectInput8Create to the real system DLL and installs the mod. */
#include <windows.h>
#include <string.h>

#include "game.h"
#include "log.h"
#include "mod.h"

typedef HRESULT(WINAPI *DirectInput8Create_t)(HINSTANCE, DWORD, REFIID, LPVOID *, LPUNKNOWN);

static HMODULE g_real;
static DirectInput8Create_t g_real_create;

/* Loaded lazily (not in DllMain) to avoid LoadLibrary under the loader lock. */
static int load_real_dinput8(void)
{
    if (g_real_create)
        return 1;
    char path[MAX_PATH];
    UINT n = GetSystemDirectoryA(path, MAX_PATH);
    if (n == 0 || n + sizeof("\\dinput8.dll") > MAX_PATH)
        return 0;
    lstrcatA(path, "\\dinput8.dll");
    g_real = LoadLibraryA(path);
    if (!g_real) {
        log_msg("failed to load real %s (%lu)", path, GetLastError());
        return 0;
    }
    g_real_create = (DirectInput8Create_t)(void *)GetProcAddress(g_real, "DirectInput8Create");
    log_msg("real dinput8: %s -> %p", path, (void *)g_real_create);
    return g_real_create != NULL;
}

HRESULT WINAPI DirectInput8Create(HINSTANCE inst, DWORD ver, REFIID riid,
                                                       LPVOID *out, LPUNKNOWN outer)
{
    if (!load_real_dinput8())
        return E_FAIL;
    HRESULT hr = g_real_create(inst, ver, riid, out, outer);
    log_msg("DirectInput8Create(ver=%08lx) = %08lx", ver, (unsigned long)hr);
    return hr;
}

/* Checks that the host is the ggdx.exe build our addresses are for. */
/* The DLL also gets loaded by other programs in the game folder (e.g.
 * isuka_mapper.exe on Windows): stay a silent passthrough there. */
static int host_is_ggdx(void)
{
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
    if (!n || n >= sizeof path)
        return 0;
    const char *name = strrchr(path, '\\');
    return !lstrcmpiA(name ? name + 1 : path, "ggdx.exe");
}

static int exe_is_supported(void)
{
    const unsigned char *base = (const unsigned char *)GetModuleHandleA(NULL);
    if ((uintptr_t)base != GGDX_IMAGE_BASE)
        return 0;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS32 *nt = (const IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    log_msg("host exe: TimeDateStamp=%08lx SizeOfImage=%08lx",
         nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage);
    return nt->FileHeader.TimeDateStamp == GGDX_TIMEDATESTAMP &&
           nt->OptionalHeader.SizeOfImage == GGDX_SIZEOFIMAGE;
}

static int g_active;

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(inst);
        if (!host_is_ggdx())
            break;
        g_active = 1;
        log_open();
        log_msg("isuka mod loaded");
        if (exe_is_supported())
            mod_init();
        else
            log_msg("unsupported ggdx.exe build: patches disabled, input passthrough only");
        break;
    case DLL_PROCESS_DETACH:
        if (!g_active)
            break;
        log_msg("isuka mod unloading");
        log_close();
        break;
    }
    return TRUE;
}
