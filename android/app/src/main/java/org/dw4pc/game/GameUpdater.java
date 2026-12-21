package org.dw4pc.game;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

import javax.net.ssl.HttpsURLConnection;

/**
 * Check and stage in the background. Only an explicit Install in the game's
 * menu opens Android UI. No external storage, shared download or URI grant.
 */
final class GameUpdater {
    private static volatile String status = "";
    private static boolean busy;
    private static GameRelease staged;

    // Main looper only: a settings return is part of the player's Install
    // request. Never open a confirmation over a different app after HOME.
    private static Activity foreground;
    private static boolean awaitingPermission;
    private static volatile int installing = -1;

    static String status() {
        return status;
    }

    static synchronized boolean ready() {
        return !busy && staged != null;
    }

    private static synchronized void finish(GameRelease release, String message) {
        staged = release;
        status = message;
        busy = false;
    }

    private static File apk(Context context) {
        return new File(context.getCacheDir(), "dw4-update.apk");
    }

    static synchronized void check(Context context, String current) {
        if (busy) {
            return;
        }
        if ((context.getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0
                || !Arrays.asList(Build.SUPPORTED_ABIS).contains("arm64-v8a")
                || !GameRelease.PACKAGE.equals(context.getPackageName())) {
            status = "Updates require the Android arm64 release.";
            return;
        }
        busy = true;
        status = "Checking for updates...";
        new Thread(() -> {
            try {
                GameRelease release = latest(current);
                File file = apk(context);
                if (release == null) {
                    file.delete();
                    finish(null, "Up to date.");
                    return;
                }
                status = "Downloading " + release.version + "...";
                if (!cached(file, release)) {
                    try (InputStream input = open(release.url, release.size, true);
                            OutputStream out = new FileOutputStream(file)) {
                        release.copyVerified(input, out);
                    }
                }
                if (!compatible(context.getPackageManager(), file)) {
                    file.delete();
                    finish(null, "APK is not a compatible update.");
                    return;
                }
                finish(release, "Update " + release.version + " ready.");
            } catch (IOException | JSONException | PackageManager.NameNotFoundException | RuntimeException e) {
                finish(null, "Update check or download failed. Try again.");
            }
        }, "DW4 update check").start();
    }

    private static boolean cached(File file, GameRelease release) {
        if (file.length() != release.size) {
            return false;
        }
        try (InputStream input = new FileInputStream(file)) {
            release.copyVerified(input, null);
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    private static InputStream open(String url, long limit, boolean allowRedirect) throws IOException {
        HttpsURLConnection connection = (HttpsURLConnection) URI.create(url).toURL().openConnection();
        connection.setInstanceFollowRedirects(false);
        connection.setUseCaches(false);
        connection.setConnectTimeout(5000);
        connection.setReadTimeout(15000);
        connection.setRequestProperty("User-Agent", "DW4_PC Android updater");
        connection.setRequestProperty("Accept-Encoding", "identity");
        try {
            int code = connection.getResponseCode();
            if (allowRedirect && (code == 301 || code == 302 || code == 303 || code == 307 || code == 308)) {
                String location = connection.getHeaderField("Location");
                connection.disconnect();
                return open(GameRelease.redirect(location).toString(), limit, false);
            }
            if (code != 200 || connection.getContentLengthLong() > limit) {
                throw new IOException("Unexpected GitHub response");
            }
            return connection.getInputStream();
        } catch (IOException | RuntimeException e) {
            connection.disconnect();
            throw e;
        }
    }

    private static GameRelease latest(String current) throws IOException, JSONException {
        final int limit = 512 * 1024;
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (InputStream input = open(GameRelease.LATEST, limit, false)) {
            byte[] buffer = new byte[8192];
            for (int n; (n = input.read(buffer)) != -1;) {
                if (n > limit - bytes.size()) {
                    throw new IOException("Oversized metadata");
                }
                bytes.write(buffer, 0, n);
            }
        }
        JSONObject json = new JSONObject(new String(bytes.toByteArray(), StandardCharsets.UTF_8));
        if (!Boolean.FALSE.equals(json.get("draft")) || !Boolean.FALSE.equals(json.get("prerelease"))) {
            throw new IOException("Not a public stable release");
        }
        String version = GameRelease.newer(current, json.getString("tag_name"));
        if (version == null) {
            return null;
        }
        JSONArray assets = json.getJSONArray("assets");
        GameRelease found = null;
        for (int i = 0; i < assets.length(); i++) {
            JSONObject asset = assets.getJSONObject(i);
            if (GameRelease.apkName(version).equals(asset.getString("name"))) {
                if (found != null || !"uploaded".equals(asset.getString("state"))
                        || !(asset.get("size") instanceof Integer)) {
                    throw new IOException("Invalid APK entry");
                }
                found = new GameRelease(version, asset.getString("browser_download_url"),
                        asset.getLong("size"), asset.getString("digest"));
            }
        }
        if (found == null) {
            throw new IOException("Missing Android asset");
        }
        return found;
    }

    private static byte[] signer(PackageInfo info) {
        if (info.signingInfo == null) {
            return null;
        }
        Signature[] signers = info.signingInfo.getApkContentsSigners();
        return signers != null && signers.length == 1 ? signers[0].toByteArray() : null;
    }

    private static boolean compatible(PackageManager packages, File file)
            throws PackageManager.NameNotFoundException {
        PackageManager.PackageInfoFlags flags = PackageManager.PackageInfoFlags.of(PackageManager.GET_SIGNING_CERTIFICATES);
        PackageInfo installed = packages.getPackageInfo(GameRelease.PACKAGE, flags);
        PackageInfo candidate = packages.getPackageArchiveInfo(file.getAbsolutePath(), flags);
        return candidate != null && GameRelease.accepts(candidate.packageName,
                installed.getLongVersionCode(), candidate.getLongVersionCode(), signer(installed), signer(candidate));
    }

    static void onResume(Activity activity) {
        foreground = activity;
        if (awaitingPermission) {
            awaitingPermission = false;
            requestInstall(activity, false);
        }
    }

    static void onPause() {
        foreground = null;
    }

    static synchronized void install(Activity activity) {
        if (activity != foreground || !ready()) {
            return;
        }
        busy = true;
        requestInstall(activity, true);
    }

    private static void requestInstall(Activity activity, boolean ask) {
        try {
            if (!activity.getPackageManager().canRequestPackageInstalls()) {
                if (!ask) {
                    finish(staged, "Permission denied. Update still ready.");
                    return;
                }
                status = "Allow updates from DW4 PC in Settings.";
                awaitingPermission = true;
                activity.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                        Uri.parse("package:" + GameRelease.PACKAGE)));
                return;
            }
            status = "Preparing installer...";
            Context context = activity.getApplicationContext();
            new Thread(() -> submit(context), "DW4 update install").start();
        } catch (RuntimeException e) {
            awaitingPermission = false;
            finish(staged, "Could not open Android installer.");
        }
    }

    private static void submit(Context context) {
        try {
            PackageInstaller installer = context.getPackageManager().getPackageInstaller();
            PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(
                    PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            params.setAppPackageName(GameRelease.PACKAGE);
            params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_REQUIRED);
            params.setSize(staged.size);
            int id = installer.createSession(params);
            try (PackageInstaller.Session session = installer.openSession(id)) {
                try (InputStream input = new FileInputStream(apk(context));
                        OutputStream out = session.openWrite("base.apk", 0, staged.size)) {
                    staged.copyVerified(input, out);
                    session.fsync(out);
                }
                // API 35 requires mutable status callbacks. The explicit
                // receiver is private, with a different token per session.
                Intent result = new Intent(context, InstallResult.class).putExtra("dw4.session", id);
                PendingIntent callback = PendingIntent.getBroadcast(context, id, result,
                        PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE);
                installing = id;
                session.commit(callback.getIntentSender());
            } catch (IOException | RuntimeException e) {
                abandon(installer, id);
                throw e;
            }
        } catch (IOException | RuntimeException e) {
            installing = -1;
            finish(null, "Could not prepare installer. Check again.");
        }
    }

    private static void abandon(PackageInstaller installer, int id) {
        try {
            installer.abandonSession(id);
        } catch (RuntimeException ignored) {
            // The session may already have ended.
        }
    }

    public static final class InstallResult extends BroadcastReceiver {
        @Override
        public void onReceive(Context context, Intent result) {
            int id = result.getIntExtra("dw4.session", -1);
            if (id < 0 || installing != id) {
                return;
            }
            int code = result.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
            if (code == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                Intent confirm = result.getParcelableExtra(Intent.EXTRA_INTENT, Intent.class);
                if (foreground != null && confirm != null) {
                    try {
                        status = "Confirm update in Android.";
                        foreground.startActivity(confirm);
                        return;
                    } catch (RuntimeException ignored) {
                        // Allow another attempt from the menu.
                    }
                }
                abandon(context.getPackageManager().getPackageInstaller(), id);
            }
            installing = -1;
            if (code == PackageInstaller.STATUS_SUCCESS) {
                finish(null, "Update installed.");
            } else {
                finish(staged, "Update not installed. Try again.");
            }
        }
    }
}
