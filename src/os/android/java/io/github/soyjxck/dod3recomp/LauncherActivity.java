/*
 * The launcher in a process of its own (the manifest's
 * android:process=":launcher"). The game's guest cannot be unloaded, so the
 * launcher never runs in the game's process: EXIT TO MENU on the drawer
 * starts this activity, the app's default process ends, and a new one runs
 * the launcher (src/os/android/device_android.cpp). Play here starts
 * Dod3Activity in the default process again, and this process ends
 * (src/os/linux/setup_linux.cpp).
 *
 * Everything else -- SDL, the document picker, the setup's JNI -- is
 * Dod3Activity's, unchanged.
 */
package io.github.soyjxck.dod3recomp;

public class LauncherActivity extends Dod3Activity {
}
