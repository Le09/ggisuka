# Installing the Isuka controls mod

Works only with the **Steam version** of Guilty Gear Isuka (`ggdx.exe`). If the
exe doesn't match, the mod does nothing (check `isuka_mod.log`).

The package contains:

| File                    | What it is                                                  |
|-------------------------|-------------------------------------------------------------|
| `dinput8.dll`           | the mod (the game loads it on start)                        |
| `isuka_mapper.exe`      | button mapping tool, writes `isuka_mod.ini`                 |
| `isuka_mod.ini.example` | commented example of the mapping file (optional)            |

Find the game folder in Steam: right-click Guilty Gear Isuka → **Manage →
Browse local files**. It's the folder with `ggdx.exe`.

## Windows

1. Copy `dinput8.dll` and `isuka_mapper.exe` into the game folder.
2. Double-click `isuka_mapper.exe`. Press a button on your controller, then
   the button you want for each action (Esc skips, Backspace goes back).
   Press Enter to save.
3. Start the game from Steam.

## Linux / Steam Deck (Proton)

1. Copy `dinput8.dll` and `isuka_mapper.exe` into the game folder.
2. In Steam, right-click the game → **Properties → General → Launch Options**
   and enter:
   ```
   WINEDLLOVERRIDES="dinput8=n,b" %command%
   ```
   Without this, Proton ignores the mod.
3. Run the mapper inside the game's Proton prefix, so it sees the
   controllers the same way the game does. Pick one of these options:
   - With [protontricks](https://github.com/Matoking/protontricks), run this
     from the game folder:
     `protontricks-launch --appid 267900 isuka_mapper.exe`
   - Without it, run this from the game folder, using the Proton version the
     game uses:
     ```sh
     WINEDLLOVERRIDES="dinput8=b" \
     STEAM_COMPAT_DATA_PATH=~/.local/share/Steam/steamapps/compatdata/267900 \
     STEAM_COMPAT_CLIENT_INSTALL_PATH=~/.local/share/Steam \
     ~/.local/share/Steam/steamapps/common/"Proton 9.0 (Beta)"/proton run isuka_mapper.exe
     ```
   - Or skip the mapper. Copy `isuka_mod.ini.example` to `isuka_mod.ini` and
     edit it by hand. In game, each button press is logged as
     `joystick N button M pressed` in `isuka_mod.log`.
4. Start the game from Steam.

## Checking that it works

- `isuka_mod.log` appears in the game folder after a run.
- In a match, holding Turn (now **Guard**) shows a purple ring around
  the character.
- **F8** (keyboard) toggles the mod's controls on and off, to compare.

## Controls in short

- **Guard** (the old Turn button): blocks front and back while standing or
  crouching. Guard + back walks back keeping your facing, but you get hit
  from behind.
- **Directions**: you go and face where you press. Holding back walks back
  for a few frames (it blocks) and then turns.
- **Guard + P / H / S**: the lane moves (the old Turn + button).
- **Guard + two attack buttons**: Faultless Defense (green ring).
- **GG Boost mode**: Guard + direction = quick dash. Jump is its own button
  (`JUMP` in the mapper).

## Uninstalling

Delete `dinput8.dll` from the game folder, and remove the launch option on
Linux. You can also delete `isuka_mapper.exe`, `isuka_mod.ini` and
`isuka_mod.log`.

## Online

The game has no netplay of its own, so the mod only matters on the PC that
runs the game:

- **Steam Remote Play Together or Parsec.** Only the host needs the mod. The
  host's mod applies the new controls to every player, guests included.
  Guests' controllers show up on the host as extra joysticks, numbered by the
  host. Their buttons follow the host's `[player2]`… sections, or the game's
  own mapping when there's no section for them. Guests can't run the mapper.
  The host can either fill in the guests' sections from the
  `joystick N button M pressed` lines in the log, or leave them out and let
  guests use the in-game KEY CONFIG.
- Changing the mod's settings, or toggling **F8**, affects everyone in the
  match.
