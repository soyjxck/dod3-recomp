# Free Cam (Photomode / Debug Camera)

`dod3-recomp` includes a native 6-DOF Free Cam that hooks directly into Unreal Engine 3's `Sqex03GameCamera.UpdateViewTarget` pipeline. Because the free camera supplies UE3's `OutVT.POV` (`Location`, `Rotation`, `FOV`) before `FillCameraCache`, frustum culling, LODs, shadow cascades, and post-processing all evaluate from the free camera's true position.

Free Cam works in gameplay (Zero and Mikhail) and during in-engine cutscenes.

## Controls

### Keyboard & Mouse

| Action | Default Key(s) | `dod3.ini` Setting |
|---|---|---|
| Toggle Free Cam | `F5` | `DOD3_FREECAM_KEY` |
| Open / Close Photomode Panel | `Tab` | `DOD3_FREECAM_MENU_KEY` |
| Freeze / Unfreeze World | `F6` | `DOD3_FREECAM_FREEZE_KEY` |
| Hide / Show Game HUD | `F7` | `DOD3_FREECAM_HUD_KEY` |
| Reset Camera (Position, Angles & FOV) | `R` | `DOD3_FREECAM_RESET_KEY` |
| Move Forward / Back | `W` / `S` | `DOD3_FREECAM_FORWARD`, `DOD3_FREECAM_BACK` |
| Strafe Left / Right | `A` / `D` | `DOD3_FREECAM_LEFT`, `DOD3_FREECAM_RIGHT` |
| Move Up / Down | `E`, `Space` / `Q`, `C` | `DOD3_FREECAM_UP`, `DOD3_FREECAM_DOWN` |
| Look Around | Mouse (or Right-Click Drag in Panel) | `DOD3_FREECAM_MOUSE` (`0` to disable) |
| Roll Left / Right | `Z` / `X` | `DOD3_FREECAM_ROLL_LEFT`, `DOD3_FREECAM_ROLL_RIGHT` |
| Fast / Slow Speed Modifier | `LShift` (4×) / `LCtrl` (0.2×) | `DOD3_FREECAM_FAST`, `DOD3_FREECAM_SLOW` |
| Adjust Fly Speed | Mouse Wheel (±15% / notch) | `DOD3_FREECAM_SPEED` |
| Zoom FOV In / Out | `-` (`Minus`) / `=` (`Equals`) | `DOD3_FREECAM_FOV_IN`, `DOD3_FREECAM_FOV_OUT` |

### Controller

| Action | Button / Stick |
|---|---|
| Toggle Free Cam | `L1 + D-Pad Left` |
| Open / Close Photomode Panel | `Triangle` |
| Move Forward / Strafe | Left Stick |
| Look Around | Right Stick |
| Move Up / Down | `R2` / `L2` |
| Faster / Slower | `R1` (2×) / `L1` (0.5×) |
| Roll Left / Right | D-Pad Left / Right |
| FOV Wider / Narrower | D-Pad Up / Down |

While Free Cam is active, all keyboard, mouse, and controller inputs are isolated from the game so Zero/Mikhail will not walk, attack, or rotate the gameplay camera underneath.

## Configuration (`dod3.ini` / Environment Variables)

```ini
DOD3_FREECAM = 1            # 0 disables Free Cam completely
DOD3_FREECAM_CUTSCENES = 1  # 0 restricts Free Cam to gameplay camera only
DOD3_FREECAM_OVERLAY = 1    # 0 disables the D3D12 Photomode panel (Tab)
DOD3_FREECAM_AUTO_FREEZE = 1 # 0 does not auto-freeze the world on F5
DOD3_FREECAM_SPEED = 600    # Initial fly speed in Unreal units/sec (5..40000)
DOD3_FREECAM_SENS = 1       # Mouse/stick look sensitivity (0.05..20)
DOD3_FREECAM_SMOOTH = 0.35  # Look smoothing (0 = instant, up to 0.9)
DOD3_FREECAM_ACCEL = 14     # Movement acceleration in 1/s (1..60)
DOD3_FREECAM_FOV_STEP = 2   # Degrees per FOV key press (0.5..30)
DOD3_FREECAM_FREEZE = 0.0001 # World time dilation while frozen (F6)
DOD3_FREECAM_WORLD_UP = 0   # 1 moves Up/Down along world Z instead of camera up
DOD3_FREECAM_LOG = 0        # 1 logs camera coordinates/angles every 0.5s
```

## Photomode Panel & Post-Processing

The interactive **Photomode** side panel opens automatically when you enter Free Cam on Windows (Direct3D 12); press `Tab` (or `Triangle` on a controller) to close or reopen it at any time. Closing the panel (`Tab`) or hiding the HUD (`F7`) keeps all active post-processing edits intact so you can continue flying or take clean screenshots; exiting Free Cam (`F5`) restores the game's original post-processing settings.

- **Presets**: Quick one-click looks (`Default`, `Clean`, `Portrait`, `Noir`, `Dreamy`, `Vibrant`).
- **Camera & Framing**: Live sliders for FOV, Roll (with one-click `Level`), Fly Speed, World Freeze (`F6`), **Player Control** (unfreezes the world and routes keyboard/controller input to your character while keeping the camera fixed), Hide HUD (`F7`), Composition Grid (`Rule of Thirds`, `Golden Ratio`, `Crosshair` — hidden on `F7`), Cinematic Letterbox (`2.35:1`, `1.85:1`, `1:1`, `4:5` — persists on `F7`), and `Hide Screen Blood`. While the panel is open, **hold Right-Click and drag** outside the panel to orbit/look around, or keep flying with `WASD`/`QE`.
- **Pose** *(EBOOT 1.01)*: Change the player character's current animation live (works both while the world is frozen or unfrozen). Automatically lists all animations from the character's loaded `AnimSets` with an **Anim Set** filter, `< Prev` / `Next >` cycling, **Play / Pause**, **-1f / +1f** frame stepping, **Loop**, **Time** scrubbing, **Speed** (`0.05×`–`2.00×`), and **Restore Game Pose** (automatically restored when enabling `Player Control`, clicking `Reset All`, or exiting Free Cam).
- **Face** *(EBOOT 1.01)*: Adjust the player character's facial expression live on top of any body pose (even while frozen). Includes 10 cutscene-calibrated expression presets (`Neutral`, `Smile`, `Smirk`, `Happy`, `Angry`, `Sad`, `Surprised`, `Disgusted`, `Shout`, `Serene`) with an **Intensity** slider, native **Wink / Blink** morph control, fine sliders for **Mouth Open**, **Smile / Frown**, and **Brow Mood**, plus **Eye Gaze (H/V)** and **Head Turn / Pitch / Tilt** controls. Automatically restored on **Restore Game Face**, **Reset All**, or exiting Free Cam.
- **DOF (Depth of Field)** *(EBOOT 1.01)*: Switch between `Game Default`, `Off`, or `Manual` to tune `Focus Distance`, `Focus Radius`, `Blur Size`, `Near Blur`, `Far Blur`, and `Falloff`. Includes **Focus Now** and **Auto-Focus Character** to track the active character automatically.
- **Bloom** *(EBOOT 1.01)*: Switch between `Game Default`, `Off`, or `Manual` to adjust `Intensity`, `Threshold`, `Spread`, and `Bloom Tint`.
- **Color & Tone** *(EBOOT 1.01)*: Override UE3's `UberPostProcessEffect` color grading (`Game Grade` strength blending the area's built-in color grade/LUT toward neutral, `Exposure` in EV, `Contrast`, `Shadow Lift`, `Saturation` from 0% B&W to 200%, `Temperature`, `Tint`) and `Motion Blur` (`Game Default` / `Off` / `On`).
- **Logo**: Overlay the Drakengard 3 logo on screen with adjustable `Position X`, `Position Y`, `Scale`, `Rotation`, and `Opacity`, plus 9 one-click transform presets (`Top Left`, `Top Center`, `Top Right`, `Bottom Left`, `Bottom Center`, `Bottom Right`, `Center Hero`, `Tilted Left`, `Vertical Edge`). Persists when the Photomode panel (`Tab`) or game HUD (`F7`) is hidden.

## Notes

- **Clean Screenshots (`F7` / `Tab`)**: `F7` toggles the game's own HUD independently of the Photomode panel, and `Tab` (or `Triangle`) toggles the Photomode panel and composition grid. Any enabled letterbox bars and logo overlay remain visible when both are hidden.
- **Pause Menu**: If you open the Pause/Settings menu while the HUD is hidden (`F7`), the Pause menu renders normally and hides again when you resume.
- **World Freeze (`F6`)**: Toggles UE3's native `AWorldInfo::bPlayersOnly` flag, which completely freezes all world actors, AI, animations, physics, and cutscenes while `PlayerController` and `Camera` continue ticking at full speed. Exiting Free Cam (`F5`) automatically resumes the world.

## Regenerating the 1.01 Script Patch (Developers)

```sh
python tools/menu_patch.py --eboot=101 --game="path/to/game/disc" --header=src/patches/menu_patch_data_101.h --show
```
