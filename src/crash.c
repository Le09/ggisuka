/* Diagnostics for testers: log why the game went away.
 *
 * - Unhandled exceptions (crashes): code, address, registers, top of stack.
 * - ExitProcess called by the game itself: the caller's address, through an
 *   import-table hook on ggdx.exe. A "crash" that is really the game quitting
 *   on purpose shows up here, with where it was decided. */
#include <windows.h>
#include <stdint.h>
#include <string.h>

#include "crash.h"
#include "log.h"

typedef VOID(WINAPI *exit_fn)(UINT);
static exit_fn g_real_exit;

static void log_stack(const DWORD *sp)
{
    /* Return-address-looking values near the top of the stack (game code). */
    int n = 0;
    for (int k = 0; k < 64 && n < 12; k++) {
        DWORD v;
        if (IsBadReadPtr(sp + k, 4))
            break;
        v = sp[k];
        if (v >= 0x00401000 && v < 0x00580000) {
            log_msg("  stack[%02x] = %08lx", k * 4, (unsigned long)v);
            n++;
        }
    }
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *ep)
{
    const EXCEPTION_RECORD *er = ep->ExceptionRecord;
    const CONTEXT *c = ep->ContextRecord;
    log_msg("CRASH: exception %08lx at %08lx", (unsigned long)er->ExceptionCode,
            (unsigned long)(uintptr_t)er->ExceptionAddress);
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
        log_msg("  %s address %08lx", er->ExceptionInformation[0] ? "writing" : "reading",
                (unsigned long)er->ExceptionInformation[1]);
    log_msg("  eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx ebp=%08lx esp=%08lx",
            c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    log_stack((const DWORD *)(uintptr_t)c->Esp);
    return EXCEPTION_CONTINUE_SEARCH;
}

static VOID WINAPI exit_hook(UINT code)
{
    void *ret = __builtin_return_address(0);
    log_msg("game called ExitProcess(%u) from %08lx", code, (unsigned long)(uintptr_t)ret);
    DWORD *sp = (DWORD *)__builtin_frame_address(0);
    log_stack(sp);
    g_real_exit(code);
}

/* Replace one KERNEL32 import of the exe. */
static int hook_import(const char *dll, const char *name, void *hook, void **orig)
{
    uint8_t *base = (uint8_t *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir->VirtualAddress)
        return 0;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress);
         d->Name; d++) {
        if (lstrcmpiA((const char *)(base + d->Name), dll))
            continue;
        IMAGE_THUNK_DATA32 *names =
            (IMAGE_THUNK_DATA32 *)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk
                                                                 : d->FirstThunk));
        IMAGE_THUNK_DATA32 *iat = (IMAGE_THUNK_DATA32 *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG32)
                continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (strcmp((const char *)ibn->Name, name))
                continue;
            DWORD old;
            if (!VirtualProtect(&iat->u1.Function, 4, PAGE_READWRITE, &old))
                return 0;
            *orig = (void *)(uintptr_t)iat->u1.Function;
            iat->u1.Function = (DWORD)(uintptr_t)hook;
            VirtualProtect(&iat->u1.Function, 4, old, &old);
            return 1;
        }
    }
    return 0;
}

void crash_install(void)
{
    SetUnhandledExceptionFilter(on_crash);
    if (hook_import("KERNEL32.dll", "ExitProcess", (void *)exit_hook, (void **)&g_real_exit))
        log_msg("diagnostics: crash + ExitProcess logging on");
    else
        log_msg("diagnostics: crash logging on (ExitProcess import not found)");
}
