/*
 * The app's activity: SDL's, with what the device setup needs of Android
 * (src/os/android/device_android.cpp) -- the system's document picker for
 * files and for a folder, and the documents it hands out read through the
 * Storage Access Framework. Every document is named by its content:// URI;
 * a folder the player picked is kept (a persisted grant), so the setup can
 * look in it again after the app is started again.
 *
 * Called from native code through JNI (static methods, any thread); the
 * picks answer through nativePicked on the UI thread.
 */
package io.github.soyjxck.dod3recomp;

import android.app.PendingIntent;
import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.UriPermission;
import android.content.pm.PackageInstaller;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.Settings;
import android.util.Log;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.concurrent.atomic.AtomicInteger;

public class Dod3Activity extends SDLActivity {
    private static final String TAG = "dod3";
    private static final String ACTION_INSTALL_STATUS = "io.github.soyjxck.dod3recomp.INSTALL_STATUS";
    /* request codes: SDL's own file dialog counts up from 1 */
    private static final int PICK_FILES = 0x0D03;
    private static final int PICK_FOLDER = 0x0D04;

    private static final String[] COLUMNS = {
        Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
        Document.COLUMN_SIZE, Document.COLUMN_FLAGS,
    };

    /* kind: 0 files, 1 folder; uris: what was picked, null if the picker was closed */
    static native void nativePicked(int kind, String[] uris);

    private static Dod3Activity self() { return (Dod3Activity) mSingleton; }

    private static ContentResolver resolver()
    {
        Dod3Activity a = self();
        return a == null ? null : a.getContentResolver();
    }

    /* ---- the picks ------------------------------------------------------------ */

    /* The document picker, for one or more files of any kind (a file is told
     * by its bytes, and providers do not agree on a .pkg's type) or for a
     * folder. False if it could not be opened. */
    public static boolean pick(final int kind)
    {
        final Dod3Activity a = self();
        if (a == null) return false;
        a.runOnUiThread(() -> {
            Intent in;
            if (kind == 1) {
                in = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                in.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                            | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            } else {
                in = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                in.addCategory(Intent.CATEGORY_OPENABLE);
                in.setType("*/*");
                in.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            }
            try {
                a.startActivityForResult(in, kind == 1 ? PICK_FOLDER : PICK_FILES);
            } catch (ActivityNotFoundException e) {
                Log.e(TAG, "no document picker", e);
                nativePicked(kind, null);
            }
        });
        return true;
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data)
    {
        if (requestCode != PICK_FILES && requestCode != PICK_FOLDER) {
            super.onActivityResult(requestCode, resultCode, data);   /* SDL's own */
            return;
        }
        final int kind = requestCode == PICK_FOLDER ? 1 : 0;
        if (resultCode != RESULT_OK || data == null) {
            nativePicked(kind, null);
            return;
        }
        ArrayList<String> out = new ArrayList<>();
        if (kind == 1) {
            Uri tree = data.getData();
            if (tree != null) {
                try {   /* kept, so the folder is looked in again at the next start */
                    getContentResolver().takePersistableUriPermission(
                        tree, Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                } catch (SecurityException e) {
                    Log.w(TAG, "the folder's grant could not be kept", e);
                }
                out.add(folderOf(tree).toString());
            }
        } else if (data.getClipData() != null) {
            for (int i = 0; i < data.getClipData().getItemCount(); i++)
                out.add(data.getClipData().getItemAt(i).getUri().toString());
        } else if (data.getData() != null) {
            out.add(data.getData().toString());
        }
        nativePicked(kind, out.toArray(new String[0]));
    }

    /* A tree's own folder as a document: the form its children's URIs take too. */
    private static Uri folderOf(Uri tree)
    {
        return DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
    }

    /* The folders picked in earlier runs whose grants are still held. */
    public static String[] keptFolders()
    {
        ContentResolver r = resolver();
        if (r == null) return new String[0];
        ArrayList<String> out = new ArrayList<>();
        for (UriPermission p : r.getPersistedUriPermissions()) {
            if (!p.isReadPermission()) continue;
            try {
                if (DocumentsContract.isTreeUri(p.getUri())) out.add(folderOf(p.getUri()).toString());
            } catch (IllegalArgumentException e) {
                /* not a tree after all */
            }
        }
        return out.toArray(new String[0]);
    }

    /* ---- documents ------------------------------------------------------------- */

    /* One entry: its URI, name, "d" or "f", size, and whether it may be deleted ("1"). */
    private static void add(ArrayList<String> out, Uri uri, Cursor c)
    {
        final String mime = c.getString(2);
        final boolean dir = Document.MIME_TYPE_DIR.equals(mime);
        final long size = c.isNull(3) ? 0 : c.getLong(3);
        final int flags = c.isNull(4) ? 0 : c.getInt(4);
        out.add(uri.toString());
        out.add(c.isNull(1) ? "" : c.getString(1));
        out.add(dir ? "d" : "f");
        out.add(Long.toString(size));
        out.add((flags & Document.FLAG_SUPPORTS_DELETE) != 0 ? "1" : "0");
    }

    /* The document itself: 5 strings as add() gives them, or null if it is not there. */
    public static String[] stat(String uri)
    {
        ContentResolver r = resolver();
        if (r == null) return null;
        Uri u = Uri.parse(uri);
        try (Cursor c = r.query(u, COLUMNS, null, null, null)) {
            if (c == null || !c.moveToFirst()) return null;
            ArrayList<String> out = new ArrayList<>();
            add(out, u, c);
            return out.toArray(new String[0]);
        } catch (Exception e) {
            Log.w(TAG, "stat " + uri + ": " + e);
            return null;
        }
    }

    /* A folder's children, 5 strings each; null if it cannot be read. Only a
     * folder inside a picked tree has children to list. */
    public static String[] list(String uri)
    {
        ContentResolver r = resolver();
        if (r == null) return null;
        Uri u = Uri.parse(uri);
        Uri kids;
        try {
            kids = DocumentsContract.buildChildDocumentsUriUsingTree(u, DocumentsContract.getDocumentId(u));
        } catch (IllegalArgumentException e) {
            return null;
        }
        try (Cursor c = r.query(kids, COLUMNS, null, null, null)) {
            if (c == null) return null;
            ArrayList<String> out = new ArrayList<>();
            while (c.moveToNext())
                add(out, DocumentsContract.buildDocumentUriUsingTree(u, c.getString(0)), c);
            return out.toArray(new String[0]);
        } catch (Exception e) {
            Log.w(TAG, "list " + uri + ": " + e);
            return null;
        }
    }

    /* A file descriptor for reading, the caller's to close; -1 if there is none. */
    public static int open(String uri)
    {
        ContentResolver r = resolver();
        if (r == null) return -1;
        try {
            ParcelFileDescriptor pfd = r.openFileDescriptor(Uri.parse(uri), "r");
            return pfd == null ? -1 : pfd.detachFd();
        } catch (Exception e) {
            Log.w(TAG, "open " + uri + ": " + e);
            return -1;
        }
    }

    public static boolean delete(String uri)
    {
        ContentResolver r = resolver();
        if (r == null) return false;
        try {
            return DocumentsContract.deleteDocument(r, Uri.parse(uri));
        } catch (Exception e) {
            Log.w(TAG, "delete " + uri + ": " + e);
            return false;
        }
    }

    /* ---- self-update APK install ---------------------------------------------- */

    // The launcher can retry while Android still has an earlier session.
    private static volatile String installNonce;
    private static final AtomicInteger activeInstall = new AtomicInteger(-1);
    private static native void nativeInstallResult(int id, boolean success, boolean cancelled);

    // Return the session ID, -1 for the Settings prompt or -2 on failure.
    public static int installApk(final String path)
    {
        final Dod3Activity a = self();
        if (a == null) return -2;
        if (!a.getPackageManager().canRequestPackageInstalls()) {
            final Intent s = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                                        Uri.parse("package:" + a.getPackageName()));
            s.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            a.runOnUiThread(() -> {
                try {
                    a.startActivity(s);
                } catch (ActivityNotFoundException e) {
                    Log.e(TAG, "no unknown app sources settings", e);
                }
            });
            return -1;
        }
        PackageInstaller.Session session = null;
        try {
            File f = new File(path);
            PackageInstaller pi = a.getPackageManager().getPackageInstaller();
            PackageInstaller.SessionParams params =
                new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            int sessionId = pi.createSession(params);
            session = pi.openSession(sessionId);
            try (InputStream in = new FileInputStream(f);
                 OutputStream out = session.openWrite("base.apk", 0, f.length())) {
                byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) >= 0) {
                    if (n > 0) out.write(buf, 0, n);
                }
                session.fsync(out);
            }
            String nonce = java.util.UUID.randomUUID().toString();
            Intent statusIntent = new Intent(a, a.getClass()).setAction(ACTION_INSTALL_STATUS)
                .putExtra("installNonce", nonce);
            PendingIntent piSender = PendingIntent.getActivity(
                a, sessionId, statusIntent,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE);
            installNonce = nonce;
            activeInstall.set(sessionId);
            session.commit(piSender.getIntentSender());
            session.close();
            session = null;
            return sessionId;
        } catch (Exception e) {
            activeInstall.set(-1);
            installNonce = null;
            Log.e(TAG, "installApk failed", e);
            if (session != null) {
                try {
                    session.abandon();
                } catch (Exception ignored) {
                }
            }
            return -2;
        }
    }

    @Override
    protected void onNewIntent(Intent intent)
    {
        super.onNewIntent(intent);
        if (intent == null || !ACTION_INSTALL_STATUS.equals(intent.getAction())) return;
        final int id = intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1);
        if (id < 0 || id != activeInstall.get()) return;
        String nonce = installNonce;
        if (nonce == null || !nonce.equals(intent.getStringExtra("installNonce"))) return;
        int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
            if (confirm != null) {
                try {
                    startActivity(confirm);
                    return;
                } catch (ActivityNotFoundException e) {
                    Log.e(TAG, "no package installer", e);
                }
            }
            status = PackageInstaller.STATUS_FAILURE;
        }
        if (!activeInstall.compareAndSet(id, -1)) return;
        installNonce = null;
        Log.i(TAG, "Android install session " + id + " finished with status " + status);
        nativeInstallResult(id, status == PackageInstaller.STATUS_SUCCESS,
                            status == PackageInstaller.STATUS_FAILURE_ABORTED);
    }
}
