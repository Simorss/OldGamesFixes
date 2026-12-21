# Close Combat: First to Fight Fix

**0.4.4 preview · Windows · ASI**

Adjust camera FOV and mouse sensitivity in-game. The fix also restores and aligns HUD elements when starting the game at an ultrawide resolution.

[Download the preview](https://github.com/Simorss/OldGamesFixes/releases/tag/firsttofight) · [Old Games Fixes website](https://simorss.github.io/OldGamesFixes/#firsttofight)

## Features

- Adjustable camera FOV, with an optional FOV override for aiming down sights.
- Mouse sensitivity in fixed 0.05 increments by default. The popup shows the shared multiplier with two decimal places.
- Remappable shortcuts, optional saving and an **OGF FIX ON** startup popup.
- Ultrawide HUD layout for the weapon and health row, fire-mode indicator, first-aid count, squad panels, support icons, radar and mission timer.

## Installation

1. Close the game and download **FirstToFight.FOVFix-v0.4.4-preview.zip** from [Releases](https://github.com/Simorss/OldGamesFixes/releases/tag/firsttofight).
2. Extract it into the directory containing `CCF2F.exe`, preserving the `scripts` folder. If a `dinput8.dll` is already installed, preserve it and check that it is a compatible x86 ASI loader.
3. Launch the game normally. Start at your preferred ultrawide resolution to use the HUD fix.

```text
Close Combat First to Fight/
    CCF2F.exe
    dinput8.dll
    scripts/
        FirstToFight.FOVFix.asi
        FirstToFight.FOVFix.ini
        LICENSE.txt
        ThirteenAG-LICENSE.txt
```

## Controls

| Setting | Decrease | Increase |
| --- | --- | --- |
| Camera FOV | F7 | F8 |
| Mouse sensitivity | F9 | F10 |

Use distinct keys in `[Keys]`. The INI accepts F1–F24, `Comma`, `Period`, decimal or hexadecimal Windows virtual-key codes, and `None` to disable a shortcut. Ctrl, Alt and Shift suspend the hotkeys.

## Configuration

Edit `scripts/FirstToFight.FOVFix.ini` with the game closed.

| Setting | Behavior |
| --- | --- |
| `[Main] Enabled` | Controls FOV, mouse, hotkeys and popup. |
| `[HUD] FixUltrawide` | Controls the ultrawide HUD independently. |
| `[FOV] BaseFOV` | Horizontal FOV at a 4:3 reference. Defaults to 80°. Set to 0 for the game's original FOV. |
| `[FOV] AimFOV` | Optional aimed FOV at the same reference. Set to 0 for the game's weapon-specific zoom. |
| `[FOV] Step` | Degrees per key press. Defaults to 1°. |
| `[Mouse] ScaleX`, `ScaleY` | Per-axis scale. Both default to 1.25. Set both to 1.00 and the shared multiplier to 1.00 for the original sensitivity. |
| `[Mouse] SensitivityMultiplier` | Shared multiplier adjusted by the mouse hotkeys. Defaults to 1.00. |
| `[Mouse] Step` | Amount added or subtracted per press. Defaults to 0.05. |
| `SaveFOV`, `SaveSensitivity` | Save hotkey adjustments to the INI when set to 1. |
| `[OSD] DurationMs`, `StartupDurationMs` | Display times in milliseconds. Defaults are 2200 and 4000. Set either to 0 to hide that popup. |

When upgrading from a preview, replace the ASI and keep your INI. Add `Step=0.05` under `[Mouse]` in place of the old `StepPercent` entry. Saved sensitivity is rounded to the nearest available step on startup.

To uninstall, remove the ASI, its INI and its log. Remove the bundled loader only if no other mod uses it.

## Compatibility and validation

Tested with the 32-bit Windows build of `CCF2F.exe` with SHA-256 `9171CC06DBBCA27876F68837058C873EF73E45FF8661A1814B31C8B90E41B2AC`. The plugin checks the executable and the expected instruction bytes before applying hooks. The log is at `scripts/FirstToFight.FOVFix.log`.

Local tests exercised the input hooks, sensitivity steps, startup popup rendering and HUD layout at 3440×1440. Visual confirmation of the mission timer in live gameplay is pending.

## Development

Build with x86 MinGW-w64. Pass a local path to the compatible game executable with `-GameExe` to run the runtime and D3D9 tests.

```powershell
pwsh -File ./FirstToFight/tools/Build.ps1 -Compiler 'C:\path\to\g++.exe' -GameExe 'C:\Games\First to Fight\CCF2F.exe'
```

[Changelog](CHANGELOG.md) · [MIT license](LICENSE)

Developed with Codex. [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) 9.7.4 x86 is by ThirteenAG and is distributed under its own license.

