/* Glue for calling game functions that use register arguments, and for game
 * callbacks we replace. 32-bit MinGW: C symbols carry a leading underscore. */
    .intel_syntax noprefix
    .text

/* void *game_spawn(uint32_t id, void *owner, const void *params)
 * -> FUN_004517B0: EAX = effect id, ECX = owner, [esp+4] = params (nullable).
 *    Returns the new object or NULL. Callee-saved regs are preserved by it. */
    .globl _game_spawn
_game_spawn:
    mov     eax, [esp+4]
    mov     ecx, [esp+8]
    mov     edx, [esp+12]
    push    edx
    mov     edx, 0x004517B0
    call    edx
    add     esp, 4
    ret

/* void guard_draw(void *obj)  -- draw callback (obj+0x28), cdecl.
 * Same as the FD barrier's 0x45A880 but with colours from g_guard_col[4]. */
    .globl _guard_draw
_guard_draw:
    push    esi
    mov     eax, 1
    mov     edx, 0x00483FA0      /* set blend mode (AX) */
    call    edx
    mov     esi, [esp+8]
    push    dword ptr [_g_guard_col+4]
    push    dword ptr [_g_guard_col+0]
    push    1
    push    0x500
    push    0x200
    push    esi
    mov     edx, 0x0045A660      /* draw barrier ring */
    call    edx
    push    dword ptr [_g_guard_col+12]
    push    dword ptr [_g_guard_col+8]
    push    -1
    push    0x280
    push    0x100
    push    esi
    mov     edx, 0x0045A660
    call    edx
    add     esp, 0x30
    pop     esi
    ret
