#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "log.h"

static HANDLE g_log = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_lock;

void log_open(void)
{
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return;
    char *slash = strrchr(path, '\\');
    if (!slash || (size_t)(slash - path) + sizeof("\\isuka_mod.log") > MAX_PATH)
        return;
    strcpy(slash, "\\isuka_mod.log");

    InitializeCriticalSection(&g_lock);
    g_log = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

void log_close(void)
{
    if (g_log != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log);
        g_log = INVALID_HANDLE_VALUE;
        DeleteCriticalSection(&g_lock);
    }
}

static void log_write(const char *buf, int len)
{
    DWORD written;
    WriteFile(g_log, buf, (DWORD)len, &written, NULL);
    FlushFileBuffers(g_log);
}

void log_msg(const char *fmt, ...)
{
    if (g_log == INVALID_HANDLE_VALUE)
        return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(buf, sizeof buf - 1, fmt, ap);
    va_end(ap);
    if (len < 0)
        return;
    if (len > (int)sizeof buf - 2)
        len = (int)sizeof buf - 2;
    buf[len++] = '\n';

    EnterCriticalSection(&g_lock);
    log_write(buf, len);
    LeaveCriticalSection(&g_lock);
}

void log_hex(const char *label, const void *addr, unsigned len)
{
    const unsigned char *p = addr;
    char line[128];
    log_msg("%s @ %p (%u bytes)", label, addr, len);
    for (unsigned off = 0; off < len; off += 16) {
        int n = snprintf(line, sizeof line, "  %04x:", off);
        for (unsigned i = off; i < off + 16 && i < len; i++)
            n += snprintf(line + n, sizeof line - n, " %02x", p[i]);
        log_msg("%s", line);
    }
}
