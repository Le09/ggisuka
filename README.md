# Isuka Controls Mod

A control-scheme overhaul for **Guilty Gear Isuka** (Steam PC version). It
replaces the TURN button with a **Guard** button and changes how facing,
walking and guarding work. The goal is a game that plays more like a normal
fighting game without losing its 4-player, two-lane design.

The mod ships as a proxy `dinput8.dll` that sits next to `ggdx.exe`. The game
already imports `DINPUT8.dll`, so it loads our DLL, which forwards DirectInput
to the real system DLL and then patches and hooks game code in memory. No game
files are modified on disk.

> Status: **in development.** Working (tested): TURN → Guard, Guard + attack =
> lane moves, S1/S1b turning after holding back, S2 (native), guard indicator
> (purple), FD barrier (green), button mapping + mapper. Built, untested:
> Guard blocks standing/crouching (guard-decision hook), Guard + forward = no
> walk, S4 (tested OK). Built, untested: S5 Boost dashes (Guard + direction
> = native T + direction; S1 turn sent as T alone). Boost Jump = 6th KEY CONFIG
> button, mappable as `JUMP`.
> Tunables in `src/controls.h`. Reverse-engineering notes in
> [`docs/re-notes.md`](docs/re-notes.md).

---

## Spec

This is the target behaviour. It's a working spec: if a rule turns out not to
work in practice, or two systems interact badly, we change the spec (and record
why under *Spec changelog*).

Terms: **front** / **forward** = the direction the character faces,
**back** = away from it. "Guard" is the button that replaces TURN.

### S1 — Facing follows input (no auto-facing)
- No auto-facing: the game never turns a character toward an opponent on its own.
- When you aren't holding Guard, you go in the direction you input. Pressing
  left or right turns the character to face that way and walks that way.
- The original TURN action is removed; facing comes from direction input only.

### S2 — Backdash keeps orientation
- A backdash moves you backward and **doesn't** change which way you face.

### S3 — Guard button (replaces TURN)
- The physical TURN button becomes **Guard**.
- **Guard + back**: walk backward while **keeping your current orientation**
  (S1's turn doesn't happen).
- **Guard + forward** does nothing (no walk; still guarding). Forward still
  goes through with an attack button, for 6T+H (guard cancel line change).
- **Guard + one attack button = lane moves**, same as the original TURN + attack:
  Guard+P lane switch, Guard+H lane switch + attack, Guard+S lane attack.
- **Guard + two attack buttons = Faultless Defense** (3-button input, closest
  to standard GG's guard + P+K). A single attack press waits
  `LANE_WAIT_FRAMES` (2) for a second button before committing to a lane move.
- Holding the Guard button is the **only** way to block (back no longer
  guards), apart from the short S1b window.

### S4 — What Guard protects against
| Situation                    | Attacks from the front              | Attacks from behind |
|------------------------------|-------------------------------------|---------------------|
| Guard held, not moving       | blocked                             | **blocked**         |
| Guard held, walking back     | blocked (proximity guard as normal) | **hit**             |

- "Proximity guard as normal": the character goes into guard when an attack
  comes close, using the game's existing proximity-guard rules.

### S5 — Boost mode
- In Boost mode, **TURN (now Guard) + direction** performs the quick dashes.

### S1b — Turn delay = short guard window (cross-up protection)
- When you press the direction opposite your facing (no Guard held), the
  character doesn't turn on the first frame. During a short window
  (N frames, to tune) it stays facing the same way and **guards**, like
  cross-up protection in modern fighters.
- Second tap of back within the window → **backdash** (S2, orientation kept).
- Still holding back after the window → turn and walk that way (S1).
- This window is the only exception to "Guard is the only way to block" (S3).

### S6 — Guard indicator
- While Guard is **active**, the character shows a visual indicator. It's
  clearly visible but **less strong than the Faultless Defense** effect.
- Implementation: the FD barrier effect. Guard = **purple** (the game's
  original FD colour, at lower alpha); real FD = **green** (recoloured).
- "Active" means the guard can actually work right now, not just that the
  button is held. Example: during a backdash the indicator is **off** (and
  guard doesn't work), even with Guard pressed.

### Open questions
Things the spec doesn't settle yet. We'll answer them as we learn how the
engine works.

- **Q3 — Guard + forward / Guard + down.** Does Guard + forward walk forward
  while guarding? Does Guard + down give crouch guard (needed for lows)?
  Does air guard work with Guard held in the air?
- **Q4 — Which states make Guard "active"** (S6)? Backdash is excluded. Probably
  also excluded: attacking, hitstun, blockstun, dashes, throws, knockdown.
  To be listed precisely once the state/action IDs are known.
- **Q5 — Boost mode.** Confirm which mode "Boost mode" means and what the
  original quick-dash input is, so S5 maps cleanly. Does Guard still guard in
  Boost mode, or is it only the dash modifier there?
- **Q7 — Proximity guard while walking back (S4).** Should a character walking
  back with Guard held stop and go into guard when a front attack comes close?
  Or keep walking and block only if hit?

### Spec changelog
- *2026-11-28* — Initial spec (S1–S6).
- *2026-11-28* — Answered Q1 → new rule S1b (turn delay doubles as a guard
  window). Answered Q2 → Guard button is the only way to block (folded into S3).
- *2026-11-28* — Answered Q8 → FD = Guard + two attack buttons (S3); indicator
  colours: guard purple, FD green (S6).
- *2026-11-28* — Answered Q6 → lane switch stays TURN (now Guard) + attack (folded into S3).
- *2026-11-28* — S5: in Boost the S1b turn is instant (no delay) and sent as T alone (T + direction is the dash); Guard + direction sends T +
  direction (native dash). The 6th button is Boost's Jump (`JUMP` in the mapper/ini).
- *2026-11-28* — Turn delay (S1b) 10 → 5 frames. Guard + forward does nothing (S3).
  Note: Isuka has no cross-ups natively (holding back blocks from every side,
  per the Dustloop FAQ), so S4's "hit from behind" is a check the mod adds.

---

## Project layout

```
README.md            this file: spec, build, install
isuka_mod.ini.example  button mapping template
Makefile             cross-compiles build/dinput8.dll, installs it into the game dir
src/
  dinput8.def        exports: DirectInput8Create (the only one ggdx.exe imports)
  main.c             DllMain, real-dinput8 forwarding, exe version check
  log.c / log.h      log file (isuka_mod.log next to ggdx.exe)
  patch.c / patch.h  memory patching + call/jmp hook helpers
  game.h             known addresses / struct offsets for ggdx.exe (fill as RE progresses)
  mod.c / mod.h      hook installation (frame hook at 0x4EBFD9)
  controls.c / .h    S1/S1b/S3 input rewriting, run every frame
  indicator.c / .h   S6 guard barrier (purple) + FD barrier recolour (green)
  thunks.S           asm glue: effect spawn call, guard barrier draw callback
  remap.c / .h       isuka_mod.ini button mapping (physical button -> P K S H T ...)
  probe.c / .h       diagnostic logger (state changes per player, F9 = MARK)
tools/mapper/
  mapper.c           isuka_mapper.exe: interactive button mapping -> isuka_mod.ini
tools/ghidra/
  DumpDecomp.java    headless script: decompiles all functions to ghidra/out/
docs/
  re-notes.md        reverse-engineering notes: findings, addresses, method
  dustloop-faq-summary.md   summary of the Dustloop GGI FAQ (https://www.dustloop.com/w/GGI/FAQ)
ghidra/              (gitignored) local Ghidra project
game -> ~/.local/share/Steam/steamapps/common/GUILTY GEAR ISUKA   (gitignored symlink)
build/               (gitignored) build output
```

## Building

The build needs the 32-bit MinGW-w64 cross compiler (`ggdx.exe` is 32-bit):

```sh
sudo pacman -S mingw-w64-gcc     # Manjaro/Arch
make                             # -> build/dinput8.dll
```

## Installing / running (Linux, Steam + Proton)

Players and testers: see [`INSTALL.md`](INSTALL.md) (prebuilt package from
`make dist`, Windows and Linux). The rest of this section is for building from
source.

```sh
make install      # copies build/dinput8.dll next to ggdx.exe
make uninstall    # removes it again
```

`GAME_DIR` defaults to
`~/.local/share/Steam/steamapps/common/GUILTY GEAR ISUKA`. Override it with
`make install GAME_DIR=...`.

Proton uses its own built-in `dinput8` unless told otherwise, so set this in
the game's Steam **Properties → Launch Options**:

```
WINEDLLOVERRIDES="dinput8=n,b" %command%
```

### Button mapping (`isuka_mod.ini`)

The game's own mapping is two-stage and limited: `config.exe` maps physical
buttons to a virtual PS2 pad, then the in-game KEY CONFIG maps P/K/S/H/T onto
PS2 buttons. Start/Select (and L3/R3) can't be assigned to game actions.

With `isuka_mod.ini` next to `ggdx.exe`, the mod reads the joystick itself and
maps physical buttons **directly to P K S H T, START, SELECT** (and one-button
macros such as `P+K`), replacing both stages. See `isuka_mod.ini.example`;
`make install` copies it if no ini exists. Pressed buttons are logged as
`joystick N button M pressed`, to find their numbers.

Easiest: press **F10** in game. Or **`make map`** runs `isuka_mapper.exe` (installed next to the game)
with Proton in the game's prefix, so its numbers match what the game sees. It
asks for each action in turn (press the button you want; Esc skips,
Backspace goes back, Enter saves and quits) and writes the `[playerN]`
sections. Run it again any time to remap. Without `make`, add
`isuka_mapper.exe` to Steam as a non-Steam game, forced to the same Proton
version as Isuka (9.0 Beta).

In game: **F10** opens the mapper (the mapping reloads when it closes), **F8**
toggles the new controls on/off (original controls when off),
**F9** writes a MARK line to the log (and dumps live effect objects).

Each run writes `isuka_mod.log` next to `ggdx.exe`. If that file appears, the
mod loaded.

## Supported game version

Addresses are only valid for this exact executable. The DLL checks it at
startup and turns off all patches (input still works) if it doesn't match.

| File       | SHA-256                                                            | PE TimeDateStamp | SizeOfImage |
|------------|--------------------------------------------------------------------|------------------|-------------|
| `ggdx.exe` | `1ef0cd31548c5e208d85ed7e99da5d264f87e8cea9dce1778259d1a132151ac6` | `0x4406B5DB`     | `0x26C000`  |

## Caveats
- The game has no netplay. Over Remote Play Together or Parsec only the host
  needs the mod, and it applies to every player (see `INSTALL.md`).
- It works on your own installed copy and doesn't redistribute any game data.

## Roadmap
1. **P0** ✅ Toolchain; proxy DLL loads under Proton and writes its log.
2. **P1** ◐ Reverse engineering: input path, TURN bit, player struct, facing flag,
   action/state IDs, guard check, FD effect. (Tracked in `docs/re-notes.md`.)
3. **P2** ◐ TURN → Guard remap (disable the original turn), lane switch kept. Built, needs testing.
4. **P3** ◐ S1/S1b facing follows input + turn-delay guard window, S2 backdash orientation.
5. **P4** S3/S4 guard walk-back and front/back guard coverage.
6. **P5** S5 Boost mode dashes.
7. **P6** ◐ S6 guard indicator (built, untested).
