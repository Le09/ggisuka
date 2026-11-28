# Reverse-engineering notes — ggdx.exe

Target: `ggdx.exe`, SHA-256 `1ef0cd31548c5e208d85ed7e99da5d264f87e8cea9dce1778259d1a132151ac6`.
Every address here is a virtual address (VA) in that build.

## Executable facts (confirmed)
- PE32, i386, GUI. No packer, no Steam DRM wrapper, no `steam_api` import.
- ImageBase `0x00400000`, `DllCharacteristics = 0`, so there's **no ASLR**.
  Addresses are fixed.
- Entry point RVA `0x000F0187` (VA `0x004F0187`). Link timestamp 2006-03-02.
- Sections:

  | Name   | VA         | Size      |
  |--------|------------|-----------|
  | .text  | 0x00401000 | 0x111F35  |
  | .rdata | 0x00513000 | 0x0640F6  |
  | .data  | 0x00578000 | 0x088000  |
  | .rsrc  | 0x0066B000 | 0x000C88  |

- Imports: KERNEL32, USER32, GDI32, ole32, WINMM, d3d8, DSOUND, DINPUT8, DDRAW.
  - From DINPUT8 it imports only `DirectInput8Create` (IAT slot at VA `0x00513008`).
- Data: `cddata00.bin` … `cddata06.bin` (~60 MB each). Each starts with a table
  of little-endian u32 offsets (`0x70, 0xA7F0, 0x16B10, …`), so they look like
  archives. Format not yet analysed. Character scripts probably live here.

## Targets to find (P1)
Status: ☐ not found · ◐ partial · ☑ confirmed

| # | What                                                              | Status | VA / offset | Notes |
|---|-------------------------------------------------------------------|--------|-------------|-------|
| 1 | DirectInput device creation + `GetDeviceState` / `GetDeviceData` call | ☑ | init `0x4EB520`, poll `0x4EB7C0` | Follow xrefs to IAT `0x00513008` |
| 2 | Per-player input word (after button config mapping)              | ☑ | raw `0x661B60`, gameplay `0x661DA0` (stride 0x14) | config.exe writes the mapping; find where it's read |
| 3 | TURN button bit in that word                                      | ☑ | KEY CONFIG mask at ext+0x4C (P1 default 0x08) |  |
| 4 | Player object base / array (4 players)                            | ☑ | `*(0x669C60) + i*0x144` |  |
| 5 | Facing flag in player struct                                      | ☑ | player+0x02 (1 = right), +0x03 lags 1 frame |  |
| 6 | Position X / lane in player struct                                | ☐ |  |  |
| 7 | Current action / state ID (walk, backdash, guard, hitstun…)       | ☑ | player+0x10 (u16), ids in game.h | Needed for S2, S6, Q4 |
| 8 | Code that runs the TURN action                                    | ☐ | act 0x11; not `0x4897B0` (that is ext+0x50) | TURN pressed helper `0x481010` → callers `0x441580`, `0x441A00` |  |
| 9 | Backdash input detection                                          | ◐ | native double-tap back → act 0x10 | Not needed: spec reuses it |
| 10 | Guard decision: "is holding back?" + front/back attack side check | ☑ | 0x47FFF0 (back from 0x47F7E0, call at 0x480009 hooked). No side check exists in the game (no cross-ups); the mod adds one, scanning attacks like 0x44BC80 | Core of S3/S4 |
| 11 | Proximity guard trigger                                           | ◐ | FUN_0044BC80 scans enemy objects: team +0x12F, attack flags +0xE0 (0x2000 active), lane +0x10C, x +0xAC; distance flipped by facing | S4, Q7 |
| 12 | Faultless Defense visual effect spawn                             | ☑ | effect 0x73 via `0x444D40`, draw `0x45A880` | Template for S6 indicator |
| 13 | Boost mode quick-dash input                                       | ◐ | scene `DAT_0060BFB4 == 0x25`; JUMP = pressed & ext+0x50 (6th button, FUN_00481090) -> FUN_00489AF0 (fwd 0x1C=9 / back 10 / neutral 7), air jump FUN_00489BF0. Dash = native T + direction (path not traced) | S5 |
| 14 | Per-frame game update (a good place for the mod hook)             | ☑ | tick `0x4EBFD0`, hooked call at `0x4EBFD9` |  |

## Method
- Static: Ghidra (`/usr/bin/ghidra`). Put the project in `ghidra/` (gitignored).
  Import `ggdx.exe` as x86:LE:32 default, base `0x400000`, and run auto-analysis.
- Dynamic: the mod DLL itself. Add temporary logging/dumping of memory regions
  per frame to `isuka_mod.log`, then diff while doing actions in game (turn,
  walk, guard) to find struct fields.
- Hooks are written as call-site patches (`patch_call`) or 5-byte `jmp` detours
  (`patch_jmp`) with hand-written trampolines. See `src/patch.h`.

## Findings log
(Date — finding — how it was confirmed.)

- 2026-11-28 — Initial exe triage (table above), from `objdump -p` and the PE header.
- 2026-11-28 — **Input pipeline** (static, Ghidra):
  - `0x4EB7C0` reads the DInput keyboard (key map `0x60E4C0`, 16 keys × 4 players, stride 0x18,
    same layout as `setting.cfg`) and joysticks into one 64-bit mask, 16 bits per player.
    Opposite directions held together cancel.
  - `0x4839C0` splits it into `RAW_PAD[4]` at `0x661B60` (held/prev/prev_press/pressed/released, stride 0x14).
  - Pad bits are PS2-style: high byte `0x100` SELECT, `0x800` START, `0x1000` U, `0x2000` R,
    `0x4000` D, `0x8000` L; low byte is the face/shoulder buttons.
  - `0x47F5E0` (player in EAX/ESI) builds `GP_PAD[slot]` at `0x661DA0` from `RAW_PAD[player+0x1F]`.
    If `player+0x02 == 0` it swaps `0x2000`/`0x8000`, so in GP_PAD `0x2000` = forward and `0x8000` = back.
    Called from ~40 sites (one per character state). `0x47F7E0` does the same on the fly and returns it.
  - In-game KEY CONFIG: `*(player+0x24)` ext struct, masks at +0x3C,+0x40,+0x44,+0x48,+0x4C,+0x50
    (defaults 0x80,0x40,0x10,0x20,0x08,0x04 = P,K,S,H,?,?), shortcut macros at +0x5C…+0x7C
    (expanded into the pad by `0x47D7F0`). Set by `0x456DA0`.
  - Button-history counters for the command interpreter: `0x604BA0 + p*0xC` (u16 × 6),
    helpers `0x4810F0`/`0x4811C0`/`0x4812A0`. Per-button "pressed/held" helpers: `0x480CF0…0x4810B0`.
  - ext+0x50 pressed/held → `0x4897B0`: calls `0x47F5E0`, sets ext+0x86=1, ext+0x9C=0x21, ext+0x20=player+2.
    Candidate for TURN or lane change.
  - "GGB Mode" string → GG Boost is the side-scrolling mode (Q5).
- 2026-11-28 — **Probe session** (Training, P1, default keys). Confirmed: TURN = ext+0x4C mask 0x08,
  ext+0x50 = 0 (unassigned). Facing +2: 1 = right; +3 copies it a frame later.
  Action ids: neutral 0x00, walk 0x05/0x06, dash 0x0E→0x0F, backdash 0x10 (facing kept),
  turn 0x11, 5P/5K/5S/5H 0x18/0x19/0x1A/0x1C, TURN+P 0xB3 (or 0x7B, which hit the dummy),
  TURN+S 0xB6. Dummy hitstun 0x27 / 0x29. Flags bit 0x40000 only in neutral.
  The ext+0x86 / ext+0x9C reads stayed 0 throughout.
- 2026-11-28 — **Faultless Defense** (probe + static):
  - FD = act 0x35 (standing, back + macro). Tension u16 at ext+0x00 (10000 = full), FD handlers
    (`0x43B570`, `0x43B5D0`) drain 25/frame. Per-character action handler tables indexed by
    player+0x10 (dispatch switch on object id at `0x4522C0`, jump table `0x45300C`/`0x4531D4`).
  - player+0x22: bit 0x08 = FD buttons held (`0x444DA0`), bit 0x40 = FD with tension (`0x444D70`).
  - Barrier effect id 0x73 spawned by `0x444D40` → `0x4517B0` (EAX=id, ECX=owner, [esp+4]=params,
    params[0] flags: 1 abs pos, 2 offset, 4 ..., 8 unique-per-owner, 0x80 mirrored facing).
    Effect obj: +0x18 owner, +0x28 draw callback (cdecl obj), +0x04 |= 0x80000000 kills it.
  - Barrier tick `0x450A60` (table `0x5D1E98`): follows owner (per-char offsets `0x51B854/70/8C`),
    ends when owner+0x22 & 8 clears by spawning 0x74 (fade, draw `0x45A8D0`).
  - Barrier draw `0x45A880`: `0x483FA0(ax=1)` blend mode, then `0x45A660(obj,0x200,0x500,1,
    0xE0FF60FF,0x00FF80FF)` and `(obj,0x100,0x280,-1,0xE06060FF,0x000080FF)`. Fade colour
    `or eax,0x9960FF` at `0x45A9B7`. Colours are ARGB immediates → patched to green.
  - Object pools (`0x454FB0`): `*0x669C60` 12 objs (players first), `*0x669C64` 48, `*0x669E3C` 224.

## Guard decision (2026-11-28)

- `FUN_0047FFF0` (ESI = player) runs every frame from the player update
  `0x45EBD0` (arg 1) and from `FUN_00441AA0` (guard entry in neutral/walk
  states). `back = (FUN_0047F7E0() | GP_PAD.held) & 0x8000`; if back and the state
  is guardable (`+0x30 & 0x100` or `+4 & 0x200`), it sets `+0x22` bits:
  1 = stand guard, 2 = crouch guard (down held), 4 = air guard; 8 = FD (with `+0x22 & 0x40`).
- `FUN_0047F7E0` (EAX = player): facing-relative pad from RAW_PAD, using `+2`
  facing (or the `+3` lagging copy when `DAT_00661F0C`).
- The mod redirects the call at `0x480009` to `_guard_dir_thunk`, which ORs in
  "back" while Guard is held, or clears it when walking back with an active
  enemy attack behind.
- `FUN_0044BC80` (EDI = player) is the proximity-guard scan. It iterates objects with
  `FUN_0044A250` (main pool via the order table, then the 48 pool-B objects, alive = `+4 & 1`)
  and filters on team `+0x12F`, attack active `+0xE0 & 0x2000`, overlapping lane mask
  `+0x10C`, and distance `my x - their x` (`+0xAC`), negated when facing right.
- The Dustloop FAQ confirms there are no cross-ups in Isuka: back blocks from every side.
- Hit resolution is `FUN_00458930(defender)`, which is cdecl. It runs per character and does
  nothing unless a hit is pending (`+0x56`). The hitter is `+0x60`, falling back to the main pool at
  `+0x12E` (see `FUN_00446530`). It reads the guard bits at `+0x22` (`& 3` = stand/crouch guard path).
  The mod jumps from its entry, which has 5 clean bytes `83 EC 08 53 55`, to `_hit_entry_thunk`.
  When the defender is walking back with Guard and the hitter's x (`+0xAC`) is behind it, the
  thunk clears `+0x22 & 7`. The meanings of `+0x56`, `+0x60` and `+0x12E` are inferred.
  Each check logs a `hit P..` line for verification.
