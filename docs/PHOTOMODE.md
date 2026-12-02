# Photomode

`dod3-recomp` includes an interactive **Photomode** suite (`F6` / `L1 + D-Pad Right`) built on top of the native 6-DOF Free Cam engine (see `docs/FREECAM.md`). Entering Photomode detaches the camera, freezes the world (configurable), and opens the interactive Direct3D 12 side panel on Windows.

## Controls

### Keyboard & Mouse

| Action | Default Key(s) | `dod3.ini` Setting |
|---|---|---|
| Toggle Photomode | `F6` | `DOD3_PHOTOMODE_KEY` |
| Open / Close Photomode Panel | `Tab` | `DOD3_PHOTOMODE_MENU_KEY` |
| Switch to Lightweight Free Cam | `F5` | `DOD3_FREECAM_KEY` |
| Hide / Show Game HUD | `F7` | `DOD3_FREECAM_HUD_KEY` |
| Freeze / Unfreeze World | `F8` | `DOD3_FREECAM_FREEZE_KEY` |
| Reset Camera (Position, Angles & FOV) | `R` | `DOD3_FREECAM_RESET_KEY` |
| Move / Strafe / Up / Down | `WASD`, `E`/`Space`, `Q`/`C` | `DOD3_FREECAM_*` |
| Look Around | Mouse (or Right-Click Drag with panel open) | `DOD3_FREECAM_MOUSE` |
| Roll Left / Right | `Z` / `X` | `DOD3_FREECAM_ROLL_LEFT`, `DOD3_FREECAM_ROLL_RIGHT` |
| Zoom FOV In / Out | `-` / `=` | `DOD3_FREECAM_FOV_IN`, `DOD3_FREECAM_FOV_OUT` |

### Controller

| Action | Button / Stick |
|---|---|
| Toggle Photomode | `L1 + D-Pad Right` |
| Open / Close Photomode Panel | `Triangle` |
| Move / Look / Up-Down / Speed / Roll / FOV | Same as Free Cam (`docs/FREECAM.md`) |

## Configuration (`dod3.ini` / Environment Variables)

```ini
DOD3_PHOTOMODE = 1             # 0 disables Photomode (F6)
DOD3_PHOTOMODE_OVERLAY = 1     # 0 disables the D3D12 Photomode panel
DOD3_PHOTOMODE_AUTO_FREEZE = 1 # 0 does not auto-freeze the world on F6
DOD3_PHOTOMODE_KEY = F6        # Toggle Photomode
DOD3_PHOTOMODE_MENU_KEY = Tab  # Toggle Photomode panel visibility
```

Photomode shares camera flight speed, sensitivity, smoothing, and movement bindings with `DOD3_FREECAM_*` (see `docs/FREECAM.md`). Setting `DOD3_FREECAM = 0` disables standalone `F5` Free Cam without disabling `F6` Photomode.

## Photomode Panel & Features

Closing the panel (`Tab` / `Triangle`) or hiding the game HUD (`F7`) keeps all active post-processing, pose, face, letterbox, and logo edits intact so you can frame and capture clean screenshots. Exiting Photomode (`F6`) restores the game's original post-processing, pose, face, HUD, world time, and camera. Pressing `F5` while in Photomode closes Photomode (restoring edits) while keeping the free camera flying in place.

- **Presets**: Quick one-click looks (`Default`, `Clean`, `Portrait`, `Noir`, `Dreamy`, `Vibrant`).
- **Camera & Framing**: Live sliders for FOV, Roll (with one-click `Level`), Fly Speed, World Freeze (`F8`), **Player Control** (unfreezes the world and routes keyboard/controller input to your character while keeping the camera fixed), Hide HUD (`F7`), Composition Grid (`Rule of Thirds`, `Golden Ratio`, `Crosshair` — hidden when panel is closed), Cinematic Letterbox (`2.35:1`, `1.85:1`, `1:1`, `4:5` — persists when panel/HUD is hidden), and `Hide Screen Blood`. While the panel is open, **hold Right-Click and drag** outside the panel to orbit/look around, or keep flying with `WASD`/`QE`.
- **Pose** *(EBOOT 1.01)*: Change the player character's current animation live (works both while the world is frozen or unfrozen). Automatically lists all animations from the character's loaded `AnimSets` with an **Anim Set** filter, `< Prev` / `Next >` cycling, **Play / Pause**, **-1f / +1f** frame stepping, **Loop**, **Time** scrubbing, **Speed** (`0.05×`–`2.00×`), and **Restore Game Pose** (automatically restored when enabling `Player Control`, clicking `Reset All`, or exiting Photomode).
- **Face** *(EBOOT 1.01)*: Adjust the player character's facial expression live on top of any body pose (even while frozen) using Access Games' authored FaceFX bone poses (mirrored symmetrically for all 2-eyed Intoners). Includes 10 expression presets (`Neutral`, `Smile 1`, `Smile 2`, `Laugh`, `Angry`, `Sad`, `Surprised`, `Disgusted`, `Shout`, `Serene`) with an **Intensity** slider, mix-and-match **Eye Pose** (`Angry`, `Disgust`, `Sad`, `Surprise`, `Happy`, `Blink Both`, `Wink Left`, `Wink Right`) and **Mouth Pose** (`Smile 1–3`, `Laugh 1–2`, `Shout`, `Clench`, `Disgust`) overrides, native **Wink / Blink** morph control, authentic FACS fine sliders (**Mouth Open**, **Smile / Frown**, **Brow Mood**), **Eye Gaze (H/V)**, and **Head Turn / Pitch / Tilt** controls. Automatically restored on **Restore Game Face**, **Reset All**, or exiting Photomode.
- **DOF (Depth of Field)** *(EBOOT 1.01)*: Switch between `Game Default`, `Off`, or `Manual` to tune `Focus Distance`, `Focus Radius`, `Blur Size`, `Near Blur`, `Far Blur`, and `Falloff`. Includes **Focus Now** and **Auto-Focus Character** to track the active character automatically.
- **Bloom** *(EBOOT 1.01)*: Switch between `Game Default`, `Off`, or `Manual` to adjust `Intensity`, `Threshold`, `Spread`, and `Bloom Tint`.
- **Color & Tone** *(EBOOT 1.01)*: Override UE3's `UberPostProcessEffect` color grading (`Game Grade` strength blending the area's built-in color grade/LUT toward neutral, `Exposure` in EV, `Contrast`, `Shadow Lift`, `Saturation` from 0% B&W to 200%, `Temperature`, `Tint`) and `Motion Blur` (`Game Default` / `Off` / `On`).
- **Logo**: Overlay the Drakengard 3 logo on screen with adjustable `Position X`, `Position Y`, `Scale`, `Rotation`, and `Opacity`, plus 9 one-click transform presets (`Top Left`, `Top Center`, `Top Right`, `Bottom Left`, `Bottom Center`, `Bottom Right`, `Center Hero`, `Tilted Left`, `Vertical Edge`). Persists when the Photomode panel (`Tab`) or game HUD (`F7`) is hidden.
