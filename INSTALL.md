# Isuka controls mod: install

For the **Steam version** of Guilty Gear Isuka.

## Windows

1. Open the game folder: in Steam, right-click Guilty Gear Isuka → **Manage →
   Browse local files**.
2. Copy `dinput8.dll` and `isuka_mapper.exe` into it.
3. Start the game. The title screen shows a blue +R logo when the mod
   is loaded.

## Linux / Steam Deck

1. Open a terminal in this folder and run `./install.sh`.
2. In Steam, right-click Guilty Gear Isuka → **Properties → General → Launch
   Options**, and paste:
   ```
   WINEDLLOVERRIDES="dinput8=n,b" %command%
   ```
3. Start the game. The title screen shows a blue +R logo when the mod
   is loaded.

## Setting up your buttons

Press **F10** in the game. The mapper opens. Press a button on your
controller, then the button you want for each action. Press **Enter** to save
and close the mapper. The new buttons work right away.

## Controls

- **Guard** (the old Turn button): blocks front and back. Guard + back walks
  back keeping your facing, but attacks from behind hit you.
- **Directions**: you walk and face where you press.
- **Guard + P / S / H**: lane moves.
- **Guard + K**: Back Attack.
- **Guard + two attack buttons**: Faultless Defense.
- **GG Boost mode**: Guard + forward = quick dash. Guard + back walks back;
  tap back twice for the back dash. Jump has its own button.
- **GG Boost start point**: in the main menu, on GG Boost, press **Select**
  (or **F7** in any menu) to pick the stage and section a run starts on.
- **F8** turns the new controls on and off, to compare.

## If something goes wrong

Send `isuka_mod.log` from the game folder. It records what the mod did, and
why the game closed if it crashed.

To uninstall: delete `dinput8.dll`, or run `./install.sh --uninstall` on
Linux, and clear the launch option.

## Playing online (Remote Play Together, Parsec)

Only the host needs the mod, and it applies to everyone. The host sets up
guests' buttons. When guests press their buttons in a match, the button
numbers are logged in `isuka_mod.log`. Without a setup, guests use the game's
own KEY CONFIG.
