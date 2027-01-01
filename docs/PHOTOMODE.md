# The photo mode

Press F6 in play or in a cutscene, or choose Photo Mode on the Select menu.
The camera comes loose as with the free
camera (F5, [FREECAM.md](FREECAM.md)), the world holds still, and a panel
opens on the right with everything for a picture: the look of the image,
Zero's pose and face, guides for framing, your own logo.

To return to the game, **hold Select and press Triangle** or press F6 again.
This works even with the panel hidden.

The panel is drawn by the in-game layer, so the photo mode works on every
platform and renderer. It is worked with the mouse (Windows, macOS, Linux)
or with a controller (everywhere, and the only way on the Switch, the
PlayStation 5 and Android). With `DOD3_VULKAN_LAYER = 0` (the consoles'
setting that keeps only the "Preparing shaders" bar) there is no panel:
F6 then does nothing and dod3.log says why; the free camera (F5) still
works.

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

## Controller

| Button | What it does |
|---|---|
| Hold Select and press Triangle | Exit Photo Mode on every platform. Entry depends on the setting below |
| Triangle | Show or hide the panel |
| D-pad | Move around the panel |
| Cross | Press a button, tick a box, open a list. On a slider: Cross, then left and right to change it, then Cross or Circle |
| Circle | Back: leave a slider or close a list |
| L1 / R1 | The tab before / after |
| Left stick, right stick, R2 / L2 | Move, look around, up / down |
| Square | Hold the world still, and let it go again |

While the panel shows, the D-pad, Cross, Circle, L1 and R1 are the panel's.
Hide it (Triangle) and they are the free camera's again: the D-pad rolls
and zooms, Circle puts the camera back where it started, R1 and L1 change
the speed ([FREECAM.md](FREECAM.md)). The game gets none of the panel's
buttons, even with Player Control on.

To **enter** Photo Mode with Select and Triangle on a computer, set
`DOD3_FREECAM_PAD = 1` in dod3.ini. On Switch, PlayStation 5 and Android
this shortcut is on by default. Setting `DOD3_FREECAM_PAD = 0` disables
entry from gameplay. To use the entry shortcut, press **Select** and keep
it held while you press **Triangle** within 200 ms. If the Select menu
opens, choose **Photo Mode** there. The exit shortcut always works and
has no timing limit.

On Linux the window hides the system's pointer, so the panel draws its own.

## The panel

- **Presets**: Default, Clean, Portrait, Noir, Dreamy, Vibrant.
- **Camera**: field of view, roll (Level sets it back to 0), flying speed,
  Freeze World, Player Control, Reset Camera. Also a grid for framing
  (thirds, golden ratio, a cross in the middle), letterbox bars (2.35:1,
  1.85:1, 1:1, 4:5) and Hide Screen Blood. **Player Control** lets the world
  run and gives Zero back to you, keys and pad, while the camera stays where
  it is. The photo mode's own controls (F6, Tab, clicks on the panel,
  Select, Triangle, and the panel's buttons while it shows) still don't reach the
  game.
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
  (position, size, angle, opacity). The game comes with a placeholder that
  says "YOUR LOGO HERE". Put your own PNG beside dod3.ini as
  `photomode_logo.png` (on Windows and Linux the placeholder is already
  there under that name: replace it; an update leaves it alone), or name
  another file in dod3.ini: `DOD3_PHOTOMODE_LOGO = mylogo.png` (or a full
  path). With no `photomode_logo.png` beside dod3.ini the placeholder comes
  from the release itself: the app's Resources on a Mac, the release's
  folder on Linux when your data is in `~/.local/share`, and
  `photomode_logo.default.png` in the title's folder on a console (so that
  a new version copied over the folder never replaces your own logo). On
  Android the placeholder is copied beside dod3.ini, in the app's storage,
  at the first start.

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
