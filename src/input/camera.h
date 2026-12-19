/* The camera's stick on its way from the script to the pawn: src/input/camera.cpp. */
#pragma once

/* The script's calls (tools/menu_patch.py; the bridge in src/ui/settings_menu.cpp). */
/* 11: SendOrder's fDelta, before the rest; is the pawn the dragon; the title's
 * up/down camera sensitivity, negative when inverted (0: not known) */
void dod3_camera_frame(float delta, int dragon, float pitch_gain);
int dod3_camera_active(); /* 12: is the mouse turning the camera? */
float dod3_camera_axis(int axis, float stick); /* 13: the camera stick's X (0) or Y (1) -> the value to use */
void dod3_camera_view(int pitch, int yaw, int gameplay); /* 14: the view's rotation, Unreal units */

/* When the mouse last turned the camera (dod3_now_us), for whoever asks
 * whether the player is on the keyboard and mouse. */
unsigned long long dod3_camera_mouse_time();
/* When the script last handed over the camera's stick (dod3_now_us): the
 * player has the pawn's control, in play -- not in a menu, a cutscene or a
 * loading screen. */
unsigned long long dod3_camera_frame_time();
/* DOD3_MOUSE_SENS or DOD3_CAMERA_SPEED may have changed (the settings page). */
void dod3_camera_reload();
/* The mouse's counts since the last call, DOD3_MOUSE_TEST_FILE's added: the
 * free camera's look while it flies (src/input/freecam.cpp). */
void dod3_camera_take_mouse(int* dx, int* dy);

/* The dragon's shooting cursor (src/patches/dragon_cursor.cpp), once a frame
 * while it is on screen: the mouse's motion since the last frame as a move of
 * the cursor, in fractions of the screen's width and height (false: none, or
 * no mouse look). The view gets nothing of it meanwhile, except what the
 * cursor hands back with dod3_camera_cursor_spill: the part of a move that
 * went past the screen's edge. */
bool dod3_camera_cursor_motion(float* dx, float* dy);
void dod3_camera_cursor_spill(float dx, float dy);
