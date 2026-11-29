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

/* Guard decision (0x47FFF0) reads "back held" from FUN_0047F7E0 (EAX = player,
 * returns facing-relative pad bits). The call at 0x480009 is redirected here:
 * run the original, then let the mod add "back" while Guard is held. */
    .globl _guard_dir_thunk
_guard_dir_thunk:
    mov     ecx, 0x0047F7E0
    call    ecx
    push    esi                  /* player (ESI in the caller) */
    push    eax
    call    _guard_back_bits
    add     esp, 8
    ret

/* Entry of FUN_00458930 (cdecl, [esp+4] = defender): pending-hit resolution,
 * which reads the guard bits (+0x22). Patched with a 5-byte jmp here; we run
 * the mod's side check, then the 5 replaced bytes, then continue. */
    .globl _hit_entry_thunk
_hit_entry_thunk:
    pushad
    push    dword ptr [esp+36]   /* defender (8 regs + return address) */
    call    _hit_guard_side
    add     esp, 4
    popad
    sub     esp, 8               /* replaced: 83 EC 08 */
    push    ebx                  /*           53 */
    push    ebp                  /*           55 */
    jmp     dword ptr [_g_hit_cont]


/* Replaces the two `call 0x4794B0` in the PRESS START loop (FUN_004C92C0):
 * count the pass, then go on to the original with every register intact. */
    .globl _title_thunk
_title_thunk:
    inc     dword ptr [_g_title_calls]
    jmp     dword ptr [_g_title_target]  /* not via a register: EAX may be an argument */

/* Replaces `call 0x4661E0` (EAX = stage) in the Boost new run (0x4A0B30):
 * arm the chosen start section for this run's first stage. */
    .globl _boost_newrun_thunk
_boost_newrun_thunk:
    push    eax
    mov     eax, [_g_boost_section]
    mov     [_g_section_once], eax
    pop     eax
    jmp     dword ptr [_g_set_stage_fn]

/* Replaces `mov [0x650214],eax` (eax = 1) at each stage start (0x4A0BEC):
 * write the armed section instead, then disarm (back to 1). */
    .globl _boost_section_thunk
_boost_section_thunk:
    push    eax
    mov     eax, [_g_section_once]
    mov     [0x00650214], eax
    mov     dword ptr [_g_section_once], 1
    pop     eax
    ret
