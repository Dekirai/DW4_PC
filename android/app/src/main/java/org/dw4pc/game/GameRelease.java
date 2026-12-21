package org.dw4pc.game;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.URI;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Arrays;

/** The public release tag, asset and Android package have independent identities. */
final class GameRelease {
    static final String LATEST = "https://api.github.com/repos/Dekirai/DW4_PC/releases/latest";
    static final String PACKAGE = "org.dw4pc.game";
    private static final String DOWNLOAD = "https://github.com/Dekirai/DW4_PC/releases/download/";
    private static final String NUMBER = "(0|[1-9][0-9]{0,8})";
    private static final int MAX_BYTES = 128 * 1024 * 1024;

    final String version;
    final String url;
    final long size;
    private final byte[] digest = new byte[32];

    private static String[] parts(String version) throws IOException {
        if (!version.matches(NUMBER + "\\." + NUMBER + "\\." + NUMBER)) {
            throw new IOException("Invalid release number");
        }
        return version.split("\\.");
    }

    /** null also covers a local build ahead of the published release. */
    static String newer(String installed, String tag) throws IOException {
        if (!tag.startsWith("v")) {
            throw new IOException("Invalid release tag");
        }
        String version = tag.substring(1);
        String[] local = parts(installed);
        String[] remote = parts(version);
        for (int i = 0; i < 3; i++) {
            int a = Integer.parseInt(local[i]);
            int b = Integer.parseInt(remote[i]);
            if (a != b) {
                return b > a ? version : null;
            }
        }
        return null;
    }

    static String apkName(String version) {
        return "DW4_PC-" + version + "-android-arm64.apk";
    }

    GameRelease(String version, String downloadUrl, long size, String hash) throws IOException {
        parts(version);
        this.version = version;
        url = DOWNLOAD + "v" + version + "/" + apkName(version);
        this.size = size;
        if (!url.equals(downloadUrl) || size <= 0 || size > MAX_BYTES || !hash.matches("sha256:[0-9a-f]{64}")) {
            throw new IOException("Invalid APK metadata");
        }
        for (int i = 0, pos = 7; i < digest.length; i++, pos += 2) {
            digest[i] = (byte) Integer.parseInt(hash.substring(pos, pos + 2), 16);
        }
    }

    /** Only the APK request may leave github.com, once for GitHub's signed download. */
    static URI redirect(String location) throws IOException {
        if (location == null) {
            throw new IOException("Missing download location");
        }
        URI uri;
        try {
            uri = URI.create(location);
        } catch (IllegalArgumentException e) {
            throw new IOException("Bad download location");
        }
        if (!"https".equals(uri.getScheme()) || uri.getRawFragment() != null
                || !("release-assets.githubusercontent.com".equals(uri.getRawAuthority())
                  || "objects.githubusercontent.com".equals(uri.getRawAuthority()))) {
            throw new IOException("Unexpected download location");
        }
        return uri;
    }

    /** Called both while staging and while writing the Android installation session. */
    void copyVerified(InputStream input, OutputStream output) throws IOException {
        MessageDigest sha;
        try {
            sha = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new IOException("SHA-256 unavailable", e);
        }
        byte[] buffer = new byte[65536];
        long count = 0;
        for (int n; (n = input.read(buffer)) != -1;) {
            count += n;
            if (count > size) {
                throw new IOException("Oversized APK");
            }
            sha.update(buffer, 0, n);
            if (output != null) {
                output.write(buffer, 0, n);
            }
        }
        if (count != size || !MessageDigest.isEqual(digest, sha.digest())) {
            throw new IOException("APK verification failed");
        }
    }

    static boolean accepts(String packageName, long installed, long candidate,
            byte[] installedCert, byte[] candidateCert) {
        return PACKAGE.equals(packageName) && candidate > installed && installedCert != null
                && installedCert.length != 0 && Arrays.equals(installedCert, candidateCert);
    }
}
