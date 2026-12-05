/* RecompLauncher's achievements (Recomp Achievements: third_party/rl_achievements).
 *
 * Started by RecompLauncher (RL_SESSION in the environment, or on Android an
 * extra of the intent that opened the app), the game tells the launcher
 * about its trophies over the launcher's channel: each trophy as it is
 * earned, the ones earned before, a save's load and the cheats. Started any
 * other way, none of this does anything. */
#pragma once

/* main.cpp, once, before the cheats are installed: connects when RL_SESSION
 * is given, and says so if a cheat is on. */
void dod3_achievements_start();

/* kernel/hle.cpp, from ps3_load_prx_modules: hears the save's load. */
void dod3_achievements_hle();

/* ui/overlay.cpp's trophy listener: a trophy was earned (or shown by
 * PS3_TROPHY_PREVIEW, which is passed on only with DOD3_RL_ACH_PREVIEW=1). */
void dod3_achievements_trophy(int id, bool preview);

/* The launcher shows its own pop-up for the trophies in its list: the
 * game's own is left out then. */
bool dod3_achievements_quiet();
