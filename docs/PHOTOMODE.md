# The photo mode

Press F6 in play or in a cutscene. The camera comes loose as with the free
camera (F5, [FREECAM.md](FREECAM.md)), the world holds still, and a panel
opens on the right with everything for a picture: the look of the image,
Zero's pose and face, guides for framing, your own logo. F6 again puts it
all back the way the game had it.

The panel is drawn by the in-game layer, so the photo mode works on Windows
with Direct3D 12 (the default) and on macOS (Metal). With Vulkan and on
Linux, F6 does nothing and dod3.log says why; the free camera (F5) works
there.

## Keys

| Key | What it does |
|---|---|
| F6 | Photo mode on and off |
| Tab | Show or hide the panel (the picture keeps the look you set) |
| F5 | Leave the photo mode but keep flying the free camera from where it is |
| W A S D, E, Q, mouse, wheel, Z, X, Minus, Equals, R, F8 | The free camera's keys ([FREECAM.md](FREECAM.md)) |
| Right mouse button, held, outside the panel | Look around while the panel is open |

While the panel is open, the mouse is yours to click on it. Hide the panel
(Tab) to look around with the mouse again.

On a controller: Triangle shows or hides the panel, and the free camera's
buttons move and look. With `DOD3_FREECAM_PAD = 1` in dod3.ini, hold Select
and press Triangle to switch the photo mode on and off.

## The panel

- **Presets**: Default, Clean, Portrait, Noir, Dreamy, Vibrant.
- **Camera**: field of view, roll (Level sets it back to 0), flying speed,
  Freeze World, Player Control, Reset Camera. Also a grid for framing
  (thirds, golden ratio, a cross in the middle), letterbox bars (2.35:1,
  1.85:1, 1:1, 4:5) and Hide Screen Blood. **Player Control** lets the world
  run and gives Zero back to you, keys and pad, while the camera stays where
  it is. The photo mode's own controls (F6, Tab, clicks on the panel,
  Triangle) still don't reach the game.
- **Pose**: Zero's animations, from the ones the game has loaded for him.
  Pick one, play or pause it, step a frame, loop it, move through it,
  change its speed. Restore Game Pose (or leaving the photo mode) gives
  the game's own animation back.
- **Face**: Zero's expression: ten presets with a strength slider, eye and
  mouth poses to mix, a wink, and sliders for the mouth, the smile, the
  brows, where the eyes look and how the head turns. The face poses are
  read from your own copy of the game (PL_ALL_SF.XXX) the first time you
  use the photo mode. If they can't be read, the tab says "Not available"
  and why. Restore Game Face (or leaving the photo mode) gives the game's
  own face back.
- **DOF**: depth of field as the game sets it, off, or set by hand (focus
  distance and radius, blur size, near and far blur, falloff). Focus Now and
  Auto-Focus keep Zero sharp.
- **Bloom**: as the game sets it, off, or set by hand (strength,
  threshold, spread, tint).
- **Color**: your own colour grading in place of the area's (how much of
  the area's own grade to keep, exposure, contrast, shadows, saturation,
  temperature, tint), and motion blur.
- **Logo**: a picture over the image, placed by nine presets or by hand
  (position, size, angle, opacity). The game comes with a placeholder,
  `photomode_logo.png` beside dod3.ini, that says "YOUR LOGO HERE": replace
  that file with your own PNG (keep the name; an update leaves it alone), or
  name another file in dod3.ini: `DOD3_PHOTOMODE_LOGO = mylogo.png` (or a
  full path).

Nothing is saved: each time the photo mode starts, it starts from the
game's own look.

## What it does by itself

The photo mode is the free camera with a panel, so it ends the same way:
when the level changes, or a load or a movie starts, it lets go. The world
runs again, and the look, pose and face are the game's again. Nothing of it
carries into the next level.

## Settings (dod3.ini)

```ini
DOD3_PHOTOMODE = 0              # no photo mode
DOD3_PHOTOMODE_KEY = F6         # its key
DOD3_PHOTOMODE_MENU_KEY = Tab   # the panel's key
DOD3_PHOTOMODE_AUTO_FREEZE = 0  # the world keeps moving when it starts
DOD3_PHOTOMODE_LOGO = mylogo.png
```

The camera's speed, sensitivity and keys are the free camera's
(`DOD3_FREECAM_*`). `DOD3_FREECAM = 0` leaves F5 out but not F6.

For scripted tests, `DOD3_PHOTOMODE_TEST_FILE=<path>` runs the commands in
that file each time it changes, one a line: `panel 0|1`, `preset N`,
`pose N`, `face N`, `logo N`, `dof N`, `bloom N`, `player 0|1`,
`freeze 0|1`, `look DX DY` (a turn, as a right-button drag of that many
pixels), `tab NAME`.
