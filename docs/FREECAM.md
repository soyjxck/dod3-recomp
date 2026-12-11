# The free camera

Press F5 in play or in a cutscene, and the camera comes loose: fly it
anywhere, look around, hold the world still, take your picture. F5 again
gives the view back to the game.

The free camera is a real camera to the engine, not a picture moved about:
the game culls, lights, shadows and post-processes the scene from where the
free camera is (it replaces the point of view that the game's own camera
script, `Sqex03GameCamera.UpdateViewTarget`, hands the engine). It works the
same on every renderer.

F6 is the photo mode: this camera with a panel for the look of the picture,
Zero's pose and face, and more ([PHOTOMODE.md](PHOTOMODE.md)).

## Keys

| Key | What it does |
|---|---|
| F5 | Free camera on and off |
| W A S D | Forward, back, left, right |
| E or Space / Q or C | Up / down (along the view's own up; `DOD3_FREECAM_WORLD_UP = 1` for the world's) |
| Mouse | Look around |
| Mouse wheel | Faster or slower (15% a notch) |
| Left Shift / Left Ctrl, held | Four times as fast / a fifth of the speed |
| Z / X | Roll left / right |
| Minus / Equals | Narrow / widen the view (2 degrees a press) |
| R | Back to where the camera started |
| F8 | Hold the world still, and let it go again |

While the free camera flies, nothing you press reaches the game: Zero
stands where you left him. The keys are only read while the game's window
is in front, even with the port's keyboard switched off
(`DOD3_KEYBOARD = 0`). Every key can be changed in dod3.ini.

## Controller

While the free camera flies:

| Button | What it does |
|---|---|
| Left stick | Move |
| Right stick | Look around |
| R2 / L2 | Up / down |
| R1 / L1, held | Twice as fast / half the speed |
| D-pad left / right | Roll |
| D-pad up / down | Narrow / widen the view |
| Square | Hold the world still, and let it go again |
| Circle | Back to where the camera started |

To switch the free camera on and off from the controller, **hold Select
and press Start**. On a computer set `DOD3_FREECAM_PAD = 1` in dod3.ini
first: it is off there unless you ask for it, because every button
already does something in play and F5 is at hand. On the Switch, the
PlayStation 5 and Android it is on (`DOD3_FREECAM_PAD = 0` turns it off).
With it on, the game gets Select a moment later than usual (up to a fifth
of a second), while the port waits to see whether Start follows. Press
Start first and the game pauses as usual.

In the photo mode, while its panel shows, the D-pad, Cross, Circle, L1 and
R1 work the panel instead ([PHOTOMODE.md](PHOTOMODE.md)).

## What it does by itself

- When the level changes (a new area, a retry, the title screen), the free
  camera lets go and the game's camera is back. A frozen world starts
  running again, and the next level never starts frozen.
- During a load, a movie, or a menu that stops the game's camera, keys and
  buttons go to the game as usual. If that lasts more than about two
  seconds, the free camera lets go.
- Leaving the free camera always lets a frozen world run again.

Holding the world still uses the engine's own pause for everything but the
player (`bPlayersOnly`), and also stops Zero's or the dragon's own
movement and animation on the frame they were in. Sound is not held: a
cutscene's voices go on while its picture is frozen.

## Settings (dod3.ini)

```ini
DOD3_FREECAM = 0            # leave the free camera out
DOD3_FREECAM_PAD = 1        # Select, then Start, switches it on and off (on by default on the consoles and Android)
DOD3_FREECAM_CUTSCENES = 0  # F5 works in play only, not in cutscenes
DOD3_FREECAM_SPEED = 600    # starting speed, units a second (5 to 40000)
DOD3_FREECAM_SENS = 1       # look sensitivity, mouse and stick (0.05 to 20)
DOD3_FREECAM_SMOOTH = 0.35  # look smoothing (0 is none, up to 0.9)
DOD3_FREECAM_ACCEL = 14     # how quickly it gets up to speed (1 to 60)
DOD3_FREECAM_FOV_STEP = 2   # degrees per Minus or Equals
DOD3_FREECAM_MOUSE = 0      # the mouse does not look
DOD3_FREECAM_WORLD_UP = 1   # up and down follow the world, not the view
DOD3_FREECAM_LOG = 1        # dod3.log: where the camera is, twice a second
```

The keys are `DOD3_FREECAM_KEY`, `_FREEZE_KEY`, `_RESET_KEY`, `_FORWARD`,
`_BACK`, `_LEFT`, `_RIGHT`, `_UP`, `_DOWN`, `_ROLL_LEFT`, `_ROLL_RIGHT`,
`_FAST`, `_SLOW`, `_FOV_IN` and `_FOV_OUT`, each a list of key names as for
the game's own keys.

## For developers

The camera needs the port's script patch (`tools/menu_patch.py`, bridges 20
to 23 in `Sqex03GameCamera.UpdateViewTarget`). A mod that brings its own
script package gets that function from the port too, unless the mod has
changed it itself ([PLAYING.md](PLAYING.md#mods)): then F5 and F6 do nothing
while the mod is on, and dod3.log's `[menu]` lines say what was left out.
`DOD3_FREECAM_TEST_FILE=<path>` counts the key names written in that file as
held, without the window in front, for scripted tests;
`DOD3_MOUSE_TEST_FILE` moves its look the same way.
