# Android (work in progress)

An arm64 Android build of the port, made the way the Linux build is: the same
lifted code, SDL3 for the activity, the window, controllers, touch and audio,
and the draw engine's Vulkan backend (`rsx_vulkan_engine.c`). From 0.7.3 a
release has it as an experimental download,
`dod3-recomp-<version>-android-arm64.apk` ([PLAYING.md](PLAYING.md#android-experimental)
is how a player installs it); this page is how it is built and tried. So far it plays: on a phone
(Snapdragon 8 Elite, Adreno 830, Android 16) a New Game goes through the
opening movie into the prologue battle at 140 fps at 1280x720 with Adreno
Turbo on ([Performance](#performance)); in the Android Emulator on an M1 Pro
(Android 16, arm64) the same fight runs at about 24 fps and the title at 30,
with a controller (or `PAD_FILE`).

## What it needs

- An arm64 device or emulator with Android 12 (API 31) or newer and
  **Vulkan 1.3**; on one whose Vulkan the
  engine cannot use, the game says so in a message box and closes. A GPU without BC texture
  compression (Arm's Mali among them) gets the game's compressed textures
  decoded on the CPU as they load, which takes four to eight times their
  memory. That path has run in the emulator with `RSX_VK_NO_BC=1`, not on a
  Mali device.
- The Android SDK with the NDK (r29), build-tools, platform-tools and the
  Android 16 (API 36) platform, and a JDK 17 or newer. On a Mac:
  `brew install openjdk@17`, Google's command-line tools in
  `~/Library/Android/sdk/cmdline-tools/latest`, then
  `android --no-metrics sdk install ndk/29.0.14206865 build-tools/36.1.0 platforms/android-36 platform-tools`
  (the `android` tool sends usage data unless told `--no-metrics`).
- The lifted code, as for any build (`README.md`): `recompiled_101/` and
  `spu/`.

## Custom GPU drivers

The launcher's **GPU Drivers** page installs a Vulkan driver that its game
uses instead of the system's (libadrenotools, BSD-2-Clause, in
`third_party/libadrenotools`). A package is a `.zip` with the AdrenoTools
format's `meta.json` and the driver's `.so` files; the page imports one with
the system's document picker, or downloads a release asset from the
repositories it lists (K11MCH1/AdrenoToolsDrivers, StevenMXZ, MrPurple666,
Droid-Deck, The412Banner, nihui, bmdhacks, faux123, sherft2607 and
AlexSanz0902). It keeps packages under the app's `files/drivers/<name>`, and
`RSX_VULKAN_DRIVER=<name>` in `dod3.ini` selects one; without it the system's
driver is used. A custom driver applies at the next start: the page's game
starts after the launcher, so Play uses the choice just made.

The package's hook libraries (`libmain_hook.so`, `libhook_impl.so`) must be in
the app's native library folder, where `libadrenotools` makes its linker
namespace. `tools/package_android.sh` puts them beside `libmain.so`, and
Android extracts them because the manifest sets `extractNativeLibs="true"`.
A test build (below) carries them the same way.

A package whose driver cannot be opened is reported in `dod3.log` and the
system driver is used instead, so a package the loader refuses does not keep
the title from starting. One that opens but whose Vulkan cannot start makes
the engine's initialisation fail: the message is in `dod3.log`, and choosing
the system driver on the page is the way back. The page shows the package's
`minApi`; a driver for a newer Android than the device's may still load, or
may not.

## Building

```sh
tools/build_android_deps.sh          # SDL3 and glslang for Android -> deps/android-arm64
NDK=~/Library/Android/sdk/ndk/29.0.14206865
cmake -S . -B build-android -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DDOD3_EBOOT=101 -DRECOMP_DIR=$PWD/recompiled_101 \
    -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-31 -DANDROID_STL=c++_shared \
    -DCMAKE_PREFIX_PATH=$PWD/deps/android-arm64 -DCMAKE_FIND_ROOT_PATH=$PWD/deps/android-arm64
cmake --build build-android -- -j2   # the lifted files need about 1.5 GB each; -j1 on a small machine
tools/package_android.sh             # -> dist/dod3-recomp-<version>-android-arm64-debug.apk
```

The game is `libmain.so`; the app's activity
(`io.github.soyjxck.dod3recomp.Dod3Activity`, SDL's with the setup's document
picker added: `src/os/android/java`) loads it and runs `SDL_main`, which is
`main()` in `src/main.cpp`. That APK is for testing: debuggable, and signed
with the SDK's debug key.

The app has a second activity, `LauncherActivity` (a `Dod3Activity` with
nothing added), in a process of its own (the manifest's
`android:process=":launcher"`): the guest cannot be unloaded, so EXIT TO MENU
on the game's drawer starts that activity and lets the game's process end,
and Play in the launcher's process starts `Dod3Activity` again in the default
one, with `dod3_boot_game` set so the game skips the launcher
(`src/os/android/device_android.cpp`, `src/os/linux/setup_linux.cpp`). An
activity start from the one in front is never a background start, so this
needs no alarm and none of Android's background-start exemptions.
A test build beside the release install is `tools/package_android.sh` with
`DOD3_ANDROID_PACKAGE`, `DOD3_ANDROID_LABEL` and `DOD3_ANDROID_NAME` set: a
package, label and output of its own, so the release install and its game
data are left alone.

`tools/package_android.sh --release` makes the one to publish,
`dist/dod3-recomp-<version>-android-arm64.apk`: not debuggable, and signed
with the release key, which is kept outside the repository and named by
`DOD3_ANDROID_KEYSTORE`, `DOD3_ANDROID_KEY_ALIAS` (default `dod3`) and
`DOD3_ANDROID_KS_PASS` (`env:<variable>` or `file:<path>`; asked for if not
given). It refuses to finish if the APK came out debuggable or signed with the
debug key. Android takes an update only when it is signed with the installed
app's key, so a test build and a release do not update each other: uninstall
one (which deletes the installed game) before installing the other.

## The game's files

The data folder is the app's internal storage,
`/data/data/io.github.soyjxck.dod3recomp/files`. It takes what the desktop
build keeps beside its executable and in its data folder: `dod3.ini`,
`game/`, `gamedata/` and `elf/`. The default `dod3.ini` and the controller
mappings are copied there from the APK on the first start. Not the app's
folder on the shared storage (`/sdcard/Android/data/...`): that file system
takes no symbolic links, which an installed game's data is made of, and the
app may not read what `adb push` writes there (the files are the shell's).

The app installs the game itself: with nothing installed it opens the
[device setup](CONSOLES.md#the-device-setup) (its Android side is
`src/os/android/device_android.cpp`). The player puts their files on the
phone and points at them with the system's document picker: **Look in Another
Folder** for a folder (its grant is kept, so it is looked in again at the next
start) or **Pick Files**. Android lets no app choose the whole storage, the
`Download` folder itself or `Android/data`, so the files go in a folder of
their own, `Download/Drakengard 3` say. A file on a cloud drive that cannot be
read at any offset is refused: it has to be copied onto the phone first. The
whole install must fit in the internal storage beside those files; the Done
page offers to delete them. With the game installed, Game Files in the
launcher opens the setup again (and `DOD3_SETUP=1` in `dod3.env` does, as the
desktop's `--setup`).

The app's folder on the shared storage, `Android/data/<the app>/files/install`,
is looked in too, but the player is not sent there: the Files app cannot open
`Android/data` from Android 13, nor the picker from Android 11, and files put
there by `adb push` could not be read by the app. Whether a computer's USB copy
(MTP) can is untested.

A debuggable build can also be given an install made by the desktop build,
streamed in as the app (which keeps the links):

```sh
cd <the install> && COPYFILE_DISABLE=1 tar --no-mac-metadata -cf - dod3.ini elf gamedata game |
    adb exec-in run-as io.github.soyjxck.dod3recomp sh -c 'mkdir -p files && cd files && tar xf -'
```

The disc's `MOVIES` folder (9.5 GB) can be left out of a copy made this way
while testing, except `STARTLOAD.BIK` (and `STARTLOAD_FR.BIK` for French),
which the game plays as it starts: without it, it stops at a disc read
error at once. Without the rest it stops at the first other movie it plays
(a logo of the intro, or the opening), with the same error, shown in a
message box (the in-game layer has no Vulkan side yet). The setup refuses
such a disc as incomplete; `DOD3_DISC_CHECK=0` in `dod3.env` makes it take
it all the same.

An app is started without an environment, so `dod3.env` in the data folder
gives it one: `KEY=VALUE` lines, `#` for comments, read before anything else.
The test switches in `docs/DEBUGGING.md` work through it. The data folder is
the app's internal storage, which only a debuggable build lets anything
outside the app write to (`adb exec-in run-as`, above): so in practice
`dod3.env` is for test builds, and a release takes its settings from
`dod3.ini` and the launcher alone.

The log is not in the data folder: `dod3.log` (and the run before,
`dod3.prev.log`) is in the app's folder on the shared storage,
`Android/data/io.github.soyjxck.dod3recomp/files`, so that it can be fetched
from a release too: `adb pull /sdcard/Android/data/io.github.soyjxck.dod3recomp/files/dod3.log`.
Whether a computer's USB copy (MTP) lists it on a phone is untested. A few
start-up lines (the data folder, `dod3.env`, the setup) go to the system log
as well: `adb logcat -s dod3`.

## The launcher

The port's own launcher opens at each start, as on the desktop: it is the
player's way to the settings and, through **Game Files** in its footer, back
to the setup (to add DLC or a mod, or to replace the game's files). It is the
desktop's (`src/ui/launcher.cpp`, drawn through SDL's renderer), and like the
setup it takes the whole screen with the system's bars hidden. A controller
works it, and so does a finger: a tap presses, a drag scrolls a list (one
that starts on a setting does not change it). Its Settings leave out what has
no meaning on a phone: the window's mode and size, V-Sync (always on), the
mouse and keyboard rows, and Launcher at Start, so `dod3.ini`'s
`DOD3_LAUNCHER` is not read here; `DOD3_LAUNCHER=0` in `dod3.env` goes
straight to the game (hands-off test runs).

### Updating the app

The launcher checks GitHub for a newer release with an arm64 APK. You can
turn this off under Settings → System → Check for Updates. When RecompLauncher
manages updates, the game skips its own check.

Choose **Install Update** to download the APK and check its size and SHA-256.
The first time, Android may open Settings. Allow installs from this app if
you want to use the updater, return to the launcher and choose **Retry**.
Android asks you to confirm the update. If you cancel, you can retry from
the same screen. You can also install a release APK over a previous release
by hand. Both routes keep the installed game and saves.

## On-screen controls

A finger plays the game: the port draws a pad of its own over the picture
(`src/os/android/touchpad/`), after Winlator's Ludashi layout — L2, L1 and L3
down the left edge, R2, R1 and R3 down the right, the d-pad and the left
stick under the left thumb, the PlayStation face buttons (triangle, circle,
cross, square) and the right stick under the right, Select and Start at the
bottom centre. A touch that starts on a button presses it and keeps it held
until the finger lifts; a drag that starts on a stick steers, and one that
starts on the right half of the picture turns the camera when Touch Camera
is on. The rest of the picture does nothing.

Settings -> Controls in the launcher has the pad's own page: On-Screen
Controls, Touch Camera and its sensitivity, Right Analog Stick,
Button Scale and Button Opacity, Reset Touch Layout and Edit Layout.
In Edit Layout, drag a control to move it or tap it to resize, hide or
show it. The toolbar sits at the top centre.

During play, the button at the top centre opens the drawer and pauses the
game. You can adjust the controls, edit the layout, change display settings
or return to the launcher. Res offers the launcher's eight
resolutions, 640x360 through 5120x2880. Upscale cycles through Off, FSR 3
(when built in), Built-in, FSR 1.0 and, on Adreno, SGSR2. The drawer also
shows the upscaler selected in the launcher. The layout lives in `touchpad.cfg`
beside `dod3.ini` in the data folder. While the pad is shown, the game's
button prompts are its own DualShock 3 art (not the keyboard's keys); a real
controller still chooses its own prompts while it is the one in use.

SGSR2 is offered only on an Adreno GPU: the drawer's Upscale row and the
Settings page leave it out elsewhere, and a settings file that still names it
falls back to FSR 1.0 (the log says why); [SGSR2.md](SGSR2.md) is how it
works. GPU Drivers has **Adreno Turbo Mode** where the kernel interface
exists (`/dev/kgsl-3d0`): it holds the GPU at its highest clocks for the next
run of the game, releases them in the background and reapplies the setting
when the game returns to the foreground.

## Performance

The game is drawn at an internal resolution and enlarged to the screen:
`RSX_SCALE` sets it (640x360 through 5120x2880; 1 is 1280x720), and the
drawer's Res row or the launcher's Settings changes it. The cost is close to
linear in pixels.

On a Snapdragon 8 Elite (Adreno 830, Android 16), the game's own graphics
settings -- the PS3 release's -- Adreno Turbo on, V-Sync off and the frame
rate uncapped, the prologue battle runs at:

| Internal resolution | RSX_SCALE | Frame rate |
| :--- | :--- | :--- |
| 1280x720 | 1 | 140 fps |
| 1920x1080 | 1.5 | 105 fps |
| 2560x1440 | 2 | 80 fps |
| 3840x2160 | 3 | 42 fps |
| 5120x2880 | 4 | 26 fps |

Without Adreno Turbo the same battle at 1280x720 averages about 70 fps: the
frame rate follows the GPU's clocks rather than its work, and Turbo holds
them at the top for as long as the game runs. With `RSX_DYNRES=1` the port
picks the rung itself, aiming at `DOD3_FPS` (or 60), and
upscaling is disabled while dynamic resolution is on. For a fixed resolution,
`RSX_UPSCALE` accepts `taa` (Built-in), `fsr3` (FSR 3), `fsr` (FSR 1.0)
and `sgsr2` ([SGSR2.md](SGSR2.md)).

Where Android supports performance hints, the game reports frame times
and the target frame duration to the system. Set `DOD3_ADPF=0` in
`dod3.env` to disable those hints for comparison.

| 1280x720, 140 fps | 1920x1080, 105 fps | 2560x1440, 80 fps | 3840x2160, 42 fps | 5120x2880, 26 fps |
| :---: | :---: | :---: | :---: | :---: |
| [![1280x720 at 140 fps](images/android-perf-720p.jpg)](images/android-perf-720p.jpg) | [![1920x1080 at 105 fps](images/android-perf-1080p.jpg)](images/android-perf-1080p.jpg) | [![2560x1440 at 80 fps](images/android-perf-1440p.jpg)](images/android-perf-1440p.jpg) | [![3840x2160 at 42 fps](images/android-perf-2160p.jpg)](images/android-perf-2160p.jpg) | [![5120x2880 at 26 fps](images/android-perf-2880p.jpg)](images/android-perf-2880p.jpg) |

## RecompLauncher

RecompLauncher for Android opens the app with `RL_SESSION` as a string extra
of its intent, `tcp:<port>:<key>`: a port on the device itself and a key for
that one start. The achievements library (`third_party/rl_achievements`)
reads it through SDL's activity, connects to `127.0.0.1:<port>` and sends
the key first, then the same messages as on the desktop
(`src/kernel/achievements.cpp`): `hello`, the trophies, the save's load. The
achievement connection stays on the device. The APK also uses the
`INTERNET` permission for the GitHub update check, APK downloads and
GPU driver downloads. To try the achievement connection
without the launcher, listen on a port of the computer, pass it to the
device with `adb reverse tcp:<port> tcp:<port>`, and open the app with
`adb shell am start -n io.github.soyjxck.dod3recomp/.Dod3Activity --es RL_SESSION tcp:<port>:<key>`.

## The Android Emulator

On a Mac the emulator runs arm64 images natively. Its host Vulkan is Mesa's
KosmicKrisp by default, which refuses the renderer's occlusion query pools;
start it on MoltenVK instead:
`ANDROID_EMU_VK_SELECT_ICD=moltenvk emulator -avd <avd> -gpu host`. The
emulator's guest then has Vulkan 1.3 with BC textures. Its data partition
(`disk.dataPartition.size`) must hold the game's files.

## Not done yet

- The setup has run in the emulator only (Android 16): a folder and files
  picked, update 1.01 installed from a picked folder, the picked file deleted
  on Done, the game started. Not on a phone, not from an SD card, not a whole
  game from an `.iso`.
- Touch controls: the on-screen pad has run on one phone (Snapdragon 8
  Elite, Adreno 830, Android 16) and in the emulator (0.8.1: L2 and R2, the
  drawer, Edit Layout, and the photo mode worked by the pad alone); other
  GPUs are untested. The photo mode's panel takes a finger: a touch on it
  works its controls, and it no longer presses the pad buttons drawn under
  it; its X hides it.
- The release APK (0.7.3) has not been run on a real phone or tablet
  either.
