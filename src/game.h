#pragma once
/* Known facts about ggdx.exe (SHA-256 1ef0cd31...51ac6).
 * No ASLR: everything is at a fixed VA. Keep in sync with docs/re-notes.md.
 * Status tags: [C] confirmed in code, [I] inferred, [?] guess to verify. */
#include <stdint.h>
#include <windows.h>

#define GGDX_IMAGE_BASE      0x00400000u
#define GGDX_TIMEDATESTAMP   0x4406B5DBu
#define GGDX_SIZEOFIMAGE     0x0026C000u

#define GGDX_IAT_DINPUT8CREATE 0x00513008u

/* ---- Frame loop ---- */
#define GGDX_FN_FRAME_TICK     0x004EBFD0u /* [C] per-frame: pad poll, then game logic */
#define GGDX_CALL_PAD_UPDATE   0x004EBFD9u /* [C] `call 0x4839C0` inside the frame tick */
#define GGDX_FN_PAD_UPDATE     0x004839C0u /* [C] polls DInput, fills RAW_PAD[] edges */
#define GGDX_FN_GUARD_DECIDE   0x0047FFF0u /* [C] ESI=player: back held + guardable -> +0x22 bits 1 stand/2 crouch/4 air (8 FD) */
#define GGDX_CALL_GUARD_DIR    0x00480009u /* [C] call FUN_0047F7E0 inside it: "back held" source */
#define GGDX_FN_GUARD_DIR      0x0047F7E0u /* [C] EAX=player: facing-relative pad bits (uses +2/+3 facing) */
#define GGDX_SCENE             0x0060BFB4u /* [C] int, scene switch in FUN_00487490: 0 = VS battle */
#define SCENE_BOOST            0x25        /* [C] GG Boost gameplay (FUN_004A1190) */
#define SCENE_VS               0x00        /* [C] VS battle */
#define SCENE_RUN              0x01        /* [C] runs the current screen task (title, menus...) */
#define SCENE_TITLE_BOOT       0x06        /* [C] starts the title task (0x4C8F30), first time */
#define SCENE_TITLE            0x08        /* [C] starts the title task again (back to title) */

/* "PRESS START BUTTON" screen: FUN_004C92C0, a task that loops one frame at a
 * time until Start (-> main menu task 0x4B2A50) or 900 frames (-> demo). */
#define GGDX_CALL_TITLE_LOOP1   0x004C9420u /* [C] `call 0x4794B0` (0x17C), first pass */
#define GGDX_CALL_TITLE_LOOP2   0x004C9466u /* [C] same, every later pass */
#define GGDX_FN_TITLE_LOOP_DRAW 0x004794B0u

/* Drawing. Sprites are queued during the frame and drawn, sorted, by
 * FUN_004D10D0, called from the frame tick (even frames). */
#define GGDX_CALL_RENDER       0x004EC01Cu /* [C] `call 0x4D10D0` in the frame tick */
#define GGDX_CALL_RENDER_PAINT 0x004EC0E8u /* [C] `call 0x4D10D0` in the window procedure
                                              (WM_PAINT): redraws and presents outside the
                                              frame tick */
#define GGDX_FN_RENDER         0x004D10D0u /* [C] BeginScene, sort + draw the queued sprites.
                                              The tick then jumps to 0x4E98B0: EndScene, Present. */
#define GGDX_D3D_DEVICE        0x0060C0FCu /* [C] IDirect3DDevice8 * */
#define GGDX_FN_TEXT           0x004D4420u /* [C] debug text: EAX = ASCII string; cdecl x, y,
                                              prio, float scale, font. Used by the DEV MENU. */

/* GG Boost stages. */
#define GGDX_STAGE             0x0060BFA4u /* [C] int, current stage; set by FUN_004661E0 (EAX) */
#define GGDX_BOOST_FIRST_STAGE 0x004A0B11u /* [C] `mov eax,1` before 0x4661E0 in Boost new game */
#define BOOST_STAGES           5           /* [C] stage 5 is the last (ending check) */
#define BOOST_SECTIONS         5           /* [C] per-stage table 0x5F0274: 5 entries, the 5th
                                              flagged 2 (boss) */
#define GGDX_CALL_BOOST_SET_STAGE 0x004A0B30u /* [C] `call 0x4661E0` in the Boost new run */
#define GGDX_FN_SET_STAGE      0x004661E0u /* [C] EAX = stage */
/* Main menu: one global menu object, state machine FUN_004BCD00. */
#define GGDX_MENU_STATE        0x0060706Cu /* [I] int, main menu task state (task 0x4B2A50) */
#define GGDX_MENU_CURSOR       0x00607084u /* [I] int, main menu cursor, 0.. left to right */
#define MENU_STATE_MAIN        4           /* [I] the mode list is up and takes input */
#define MENU_ITEM_BOOST        4           /* [I] cursor 4 -> GG Boost (log: 4, then scene 2f, 28) */
#define GGDX_BOOST_SECTION     0x00650214u /* [C] int, current section of the stage, 1-5 */
#define GGDX_BOOST_SECTION_WRITE 0x004A0BECu /* [C] `mov [0x650214],eax` (eax = 1), stage start
                                                (FUN_004A0BB0, scene 0x21) */
#define GGDX_FN_HIT_RESOLVE    0x00458930u /* [C] cdecl(defender): pending hit -> guard/hit, reads +0x22 guard bits */
#define GGDX_FN_BUILD_GP_PAD   0x0047F5E0u /* [C] EAX/ESI=player: RAW_PAD -> GP_PAD, L/R swapped by facing */

/* ---- DirectInput (game-owned) ---- */
#define GGDX_JOYSTICKS         0x0060E460u /* [C] IDirectInputDevice8*[4], DIJOYSTATE (0x50) */
#define GGDX_KEYBOARD          0x0060C108u /* [C] IDirectInputDevice8* */

/* ---- Raw pad (PS2-style, absolute directions), per controller ---- */
typedef struct {
    uint32_t held;       /* +0x00 */
    uint32_t prev_held;  /* +0x04 */
    uint32_t prev_press; /* +0x08 */
    uint32_t pressed;    /* +0x0C  rising edge */
    uint32_t released;   /* +0x10  falling edge */
} pad_state_t;           /* [C] stride 0x14 */
#define RAW_PAD ((volatile pad_state_t *)0x00661B60u) /* [C] [4], indexed by player+0x1F */

/* Gameplay pad: same bits, but RIGHT/LEFT replaced by FORWARD/BACK. */
#define GP_PAD  ((volatile pad_state_t *)0x00661DA0u) /* [C] [4], indexed by player+0x140 */

/* Pad bits (16-bit). Directions absolute in RAW_PAD, facing-relative in GP_PAD. */
#define PAD_SELECT 0x0100u /* [I] */
#define PAD_START  0x0800u /* [I] menus advance on it */
#define PAD_CONFIRM 0x0840u /* [C] what the DEV MENU accepts as "OK" (Start, or 0x40) */
#define PAD_UP     0x1000u /* [C] */
#define PAD_RIGHT  0x2000u /* [C] GP_PAD: FORWARD */
#define PAD_DOWN   0x4000u /* [C] */
#define PAD_LEFT   0x8000u /* [C] GP_PAD: BACK */
#define PAD_DIRS   (PAD_UP | PAD_RIGHT | PAD_DOWN | PAD_LEFT)
#define PAD_FWD    PAD_RIGHT
#define PAD_BACK   PAD_LEFT

/* ---- Player objects ---- */
#define GGDX_PLAYER_BASE_PTR  0x00669C60u /* [C] *(u32*) -> player[0] */
#define GGDX_PLAYER_STRIDE    0x144u      /* [C] */
#define GGDX_PLAYER_ACTIVE    0x00664608u /* [I] u8[4], nonzero if player slot in use */

/* ---- Effects ---- */
#define FX_OFF_OWNER          0x18 /* [C] ptr to owning object */
#define FX_OFF_DRAW           0x28 /* [C] draw callback, cdecl void(obj) */
#define FX_ID_FD_BARRIER      0x73 /* [C] spawned by 0x444D40 */
#define FX_ID_FD_FADE         0x74 /* [C] spawned by the barrier when FD ends */
#define FX_SPAWN_UNIQUE       0x08 /* [C] spawn param flag: one per owner */
#define FX_TICK_TABLE_FD_BARRIER 0x005D1E98u /* [C] handler ptr, id 0x73 act 0 */
#define FX_FN_FD_BARRIER_TICK 0x00450A60u /* [C] */
#define GGDX_FN_SPAWN         0x004517B0u /* [C] EAX=id ECX=owner [esp+4]=params -> obj */
#define GGDX_FN_DRAW_BARRIER  0x0045A880u /* [C] two rings via 0x45A660, colours immediate */

/* Object pools, all 0x144-byte objects, allocated by 0x454FB0. */
#define GGDX_POOL_MAIN_PTR    0x00669C60u /* [C] 12 objects, players first */
#define GGDX_POOL_MAIN_N      12
#define GGDX_POOL_B_PTR       0x00669C64u /* [C] 48 objects (projectiles?) */
#define GGDX_POOL_B_N         48
#define GGDX_POOL_FX_PTR      0x00669E3Cu /* [C] 224 objects (effects?) */
#define GGDX_POOL_FX_N        224

#define PL_OFF_CHAR_ID        0x00 /* [I] u16, indexes per-character tables */
#define PL_OFF_FACING         0x02 /* [C] u8: 1 = facing right, 0 = facing left (L/R swapped in GP_PAD) */
#define PL_OFF_FACING_ALT     0x03 /* [C] u8: follows +2 one frame later; used when 0x661F0C != 0 */
#define PL_OFF_FLAGS          0x04 /* [I] u32 */
#define PL_OFF_ACTION         0x10 /* [C] u16 current action id, see ACT_* */

/* Action ids (probe log 2026-11-28, Training mode). */
#define ACT_NEUTRAL      0x00 /* [C] */
#define ACT_WALK_FWD     0x05 /* [C] */
#define ACT_WALK_BACK    0x06 /* [C] guards natively */
#define ACT_DASH_FWD     0x0E /* [C] then 0x0F */
#define ACT_BACKDASH     0x10 /* [C] facing unchanged, flags |= 0x220010 */
#define ACT_TURN         0x11 /* [C] facing flips on frame 1 */
#define ACT_5P           0x18 /* [C] */
#define ACT_5K           0x19 /* [C] */
#define ACT_5S           0x1A /* [C] */
#define ACT_5H           0x1C /* [C] */
#define ACT_FD           0x35 /* [C] standing FD (back + FD buttons) */
#define ACT_HITSTUN_A    0x27 /* [I] dummy hit by 5H */
#define ACT_HITSTUN_B    0x29 /* [I] dummy hit by act 0x7B */
#define ACT_LANE_P       0xB3 /* [C] TURN+P together */
#define ACT_LANE_S       0xB6 /* [C] TURN+S together */
#define ACT_TURN_P_HIT   0x7B /* [?] TURN+P, hit the dummy; lane-switch attack? */
#define PL_FLAG_IDLE     0x00040000u /* [I] set only in neutral */
#define PL_OFF_FLAGS22        0x22 /* [C] u8 */
#define PL_F22_FD_BUTTONS     0x08 /* [C] FD buttons held (set by 0x444DA0); barrier lives while set */
#define PL_F22_FD_ACTIVE      0x40 /* [I] FD with tension (0x444D70) */
#define OBJ_FLAG_KILL         0x80000000u /* [C] obj+4: destroy at end of frame */
#define PL_OFF_PAD_INDEX      0x1F /* [C] u8 controller index -> RAW_PAD[] */
#define PL_OFF_EXT            0x24 /* [C] ptr to extended data (key config, ...) */
/* From the proximity-guard scan FUN_0044BC80 (players and pool-B objects alike). */
#define OBJ_FLAG_ALIVE        0x00000001u /* [C] obj+4: slot in use (iterator 0x44A250) */
#define OBJ_FLAG_SKIP         0x00010000u /* [C] obj+4: skipped by the iterator (main pool) */
#define OBJ_OFF_X             0xAC  /* [C] int, x position (my x - their x, flipped by facing) */
#define OBJ_OFF_ATK           0xE0  /* [C] u32 attack flags; 0x2000 = attack active */
#define OBJ_ATK_ACTIVE        0x2000u
#define OBJ_OFF_LANE          0x10C /* [C] u8 lane mask; overlapping = same lane */
#define OBJ_OFF_TEAM          0x12F /* [C] u8 side; same = friendly */
#define PL_OFF_HIT_PENDING    0x56  /* [I] u8, nonzero: hit to resolve this frame (FUN_00458930) */
#define PL_OFF_HITTER         0x60  /* [I] object that hit (FUN_00458930 local_4), may be NULL */
#define PL_OFF_ATTACKER_IDX   0x12E /* [I] u8, last attacker's main-pool index (FUN_00446530) */
#define PL_F22_GUARD_ANY      0x07  /* [C] +0x22: 1 stand / 2 crouch / 4 air guard */
#define PL_OFF_SLOT           0x140 /* [C] int, index into GP_PAD[] */

/* Extended data (*(player+0x24)): in-game KEY CONFIG, a pad mask per game button. */
#define EXT_OFF_BTN0   0x3C /* [I] P   (default 0x80) */
#define EXT_OFF_BTN1   0x40 /* [I] K   (default 0x40) */
#define EXT_OFF_BTN2   0x44 /* [I] S   (default 0x10) */
#define EXT_OFF_BTN3   0x48 /* [I] H   (default 0x20) */
#define EXT_OFF_BTN4   0x4C /* [C] TURN (default 0x08) */
#define EXT_OFF_TURN   EXT_OFF_BTN4
#define EXT_OFF_BTN5   0x50 /* [C] 6th button (default 0x04): Jump in Boost (FUN_00481090 -> FUN_00489AF0) */
#define EXT_OFF_TENSION 0x00 /* [C] u16, 10000 = full; FD drains 25/frame */
#define EXT_OFF_NO_TENSION 0xDC /* [C] u8, set: tension reads as 0 (0x460960) */
#define EXT_OFF_IS_CPU 0x9D /* [I] u8, nonzero takes the CPU/replay input path */

/* Player slots can stay "active" with garbage data (e.g. after a GG Boost game
 * over: ext pointer 0x3F800000 crashed the mod). Validate before following. */
static inline int mem_ok(const void *p, size_t n)
{
    return p && (uintptr_t)p >= 0x10000 && !IsBadReadPtr(p, n);
}

/* The player's ext data (key config...), or NULL if the slot isn't sane. */
static inline uint8_t *player_ext(const uint8_t *pl)
{
    if (!mem_ok(pl, 0x144))
        return NULL;
    uint8_t *ext = *(uint8_t *const *)(pl + PL_OFF_EXT);
    return mem_ok(ext, 0x100) ? ext : NULL;
}

