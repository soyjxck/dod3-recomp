# Free Cam (Debug Camera)

`dod3-recomp` includes a native 6-DOF Free Cam that hooks directly into Unreal Engine 3's `Sqex03GameCamera.UpdateViewTarget` pipeline. Because the free camera supplies UE3's `OutVT.POV` (`Location`, `Rotation`, `FOV`) before `FillCameraCache`, frustum culling, LODs, shadow cascades, and post-processing all evaluate from the free camera's true position.

Free Cam works in gameplay (Zero and Mikhail) and during in-engine cutscenes. Unlike **Photomode** (`F6`, see `docs/PHOTOMODE.md`), Free Cam is a lightweight camera-only mode with no UI panel and no automatic world freeze.

## Controls

### Keyboard & Mouse

| Action | Default Key(s) | `dod3.ini` Setting |
|---|---|---|
| Toggle Free Cam | `F5` | `DOD3_FREECAM_KEY` |
| Hide / Show Game HUD | `F7` | `DOD3_FREECAM_HUD_KEY` |
| Freeze / Unfreeze World | `F8` | `DOD3_FREECAM_FREEZE_KEY` |
| Reset Camera (Position, Angles & FOV) | `R` | `DOD3_FREECAM_RESET_KEY` |
| Move Forward / Back | `W` / `S` | `DOD3_FREECAM_FORWARD`, `DOD3_FREECAM_BACK` |
| Strafe Left / Right | `A` / `D` | `DOD3_FREECAM_LEFT`, `DOD3_FREECAM_RIGHT` |
| Move Up / Down | `E`, `Space` / `Q`, `C` | `DOD3_FREECAM_UP`, `DOD3_FREECAM_DOWN` |
| Look Around | Mouse | `DOD3_FREECAM_MOUSE` (`0` to disable) |
| Roll Left / Right | `Z` / `X` | `DOD3_FREECAM_ROLL_LEFT`, `DOD3_FREECAM_ROLL_RIGHT` |
| Fast / Slow Speed Modifier | `LShift` (4×) / `LCtrl` (0.2×) | `DOD3_FREECAM_FAST`, `DOD3_FREECAM_SLOW` |
| Adjust Fly Speed | Mouse Wheel (±15% / notch) | `DOD3_FREECAM_SPEED` |
| Zoom FOV In / Out | `-` (`Minus`) / `=` (`Equals`) | `DOD3_FREECAM_FOV_IN`, `DOD3_FREECAM_FOV_OUT` |

### Controller

| Action | Button / Stick |
|---|---|
| Toggle Free Cam | `L1 + D-Pad Left` |
| Move Forward / Strafe | Left Stick |
| Look Around | Right Stick |
| Move Up / Down | `R2` / `L2` |
| Faster / Slower | `R1` (2×) / `L1` (0.5×) |
| Roll Left / Right | D-Pad Left / Right |
| FOV Wider / Narrower | D-Pad Up / Down |

While Free Cam is active, all keyboard, mouse, and controller inputs are isolated from the game so Zero/Mikhail will not walk, attack, or rotate the gameplay camera underneath.

## Configuration (`dod3.ini` / Environment Variables)

```ini
DOD3_FREECAM = 1            # 0 disables standalone Free Cam (F5)
DOD3_FREECAM_CUTSCENES = 1  # 0 restricts Free Cam to gameplay camera only
DOD3_FREECAM_SPEED = 600    # Initial fly speed in Unreal units/sec (5..40000)
DOD3_FREECAM_SENS = 1       # Mouse/stick look sensitivity (0.05..20)
DOD3_FREECAM_SMOOTH = 0.35  # Look smoothing (0 = instant, up to 0.9)
DOD3_FREECAM_ACCEL = 14     # Movement acceleration in 1/s (1..60)
DOD3_FREECAM_FOV_STEP = 2   # Degrees per FOV key press (0.5..30)
DOD3_FREECAM_MOUSE = 1      # 0 disables mouse look in Free Cam
DOD3_FREECAM_WORLD_UP = 0   # 1 moves Up/Down along world Z instead of camera up
DOD3_FREECAM_LOG = 0        # 1 logs camera coordinates/angles every 0.5s
```

## Notes

- **Switch to Photomode (`F6`)**: Pressing `F6` while flying in Free Cam seamlessly transitions into Photomode at your current camera position.
- **Hide HUD (`F7`)**: Works both inside and outside Free Cam. If you open the Pause/Settings menu while the HUD is hidden, the Pause menu renders normally and hides again when you resume.
- **World Freeze (`F8`)**: Toggles UE3's native `AWorldInfo::bPlayersOnly` flag, freezing all world actors, AI, animations, physics, and cutscenes while the free camera continues flying at full speed. Exiting Free Cam (`F5`) automatically resumes the world.

## Regenerating the 1.01 Script Patch (Developers)

```sh
python tools/menu_patch.py --eboot=101 --game="path/to/game/disc" --header=src/patches/menu_patch_data_101.h --show
```
