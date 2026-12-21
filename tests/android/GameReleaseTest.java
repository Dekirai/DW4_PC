package org.dw4pc.game;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

/**
 * Standalone JDK 17 test, from the checkout root:
 * javac -d build/update-test android/app/src/main/java/org/dw4pc/game/GameRelease.java tests/android/GameReleaseTest.java
 * java -cp build/update-test org.dw4pc.game.GameReleaseTest
 */
public final class GameReleaseTest {
    private static final String URL = "https://github.com/Dekirai/DW4_PC/releases/download/v0.2.10/"
            + "DW4_PC-0.2.10-android-arm64.apk";
    private static final String SHA = "sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    private static int checks;

    private static void check(boolean passed) {
        checks++;
        if (!passed) {
            throw new AssertionError("Check " + checks + " failed");
        }
    }

    private interface Operation {
        void run() throws IOException;
    }

    private static void refused(Operation op) {
        try {
            op.run();
            check(false);
        } catch (IOException expected) {
            check(true);
        }
    }

    private static ByteArrayInputStream input(String data) {
        return new ByteArrayInputStream(data.getBytes(StandardCharsets.US_ASCII));
    }

    public static void main(String[] args) throws IOException {
        check("0.2.10".equals(GameRelease.newer("0.2.9", "v0.2.10")));
        check("0.3.0".equals(GameRelease.newer("0.2.9", "v0.3.0")));
        check("1.0.0".equals(GameRelease.newer("0.2.9", "v1.0.0")));
        check(GameRelease.newer("0.2.9", "v0.2.9") == null);
        check(GameRelease.newer("0.2.10", "v0.2.9") == null);
        check(GameRelease.newer("0.3.0", "v0.2.10") == null);
        for (String tag : new String[] {"0.2.10", "v0.2.10-beta", "v0.2.010", "v0.2", "v-1.0.1",
                "v0.2.3000000000", "v0.2.10/..", "v0.2.10\n", "v0.2.10.1"}) {
            refused(() -> GameRelease.newer("0.2.9", tag));
        }

        GameRelease release = new GameRelease("0.2.10", URL, 3, SHA);
        refused(() -> new GameRelease("0.2.11", URL, 3, SHA));
        refused(() -> new GameRelease("0.2.10", URL.replace("Dekirai", "elsewhere"), 3, SHA));
        refused(() -> new GameRelease("0.2.10", URL.replace("arm64", "x86"), 3, SHA));
        refused(() -> new GameRelease("0.2.10", URL, 0, SHA));
        refused(() -> new GameRelease("0.2.10", URL, Long.MAX_VALUE, SHA));
        refused(() -> new GameRelease("0.2.10", URL, 3, SHA.substring(1)));
        refused(() -> new GameRelease("0.2.10", URL, 3, SHA.replace('d', 'g')));

        String redirect = "https://release-assets.githubusercontent.com/download?id=123";
        check(redirect.equals(GameRelease.redirect(redirect).toString()));
        for (String bad : new String[] {null, "/", "http://objects.githubusercontent.com/asset",
                "https://release-assets.githubusercontent.com.evil.example/asset",
                "https://release-assets.githubusercontent.com@elsewhere.example/asset",
                "https://user@release-assets.githubusercontent.com/asset",
                "https://objects.githubusercontent.com:8888/", "https://elsewhere.example/",
                "https://objects.githubusercontent.com/%", "https://objects.githubusercontent.com/#fragment"}) {
            refused(() -> GameRelease.redirect(bad));
        }

        ByteArrayOutputStream copy = new ByteArrayOutputStream();
        release.copyVerified(input("abc"), copy);
        check(Arrays.equals(copy.toByteArray(), "abc".getBytes(StandardCharsets.US_ASCII)));
        release.copyVerified(input("abc"), null);
        refused(() -> release.copyVerified(input("ab"), null));
        refused(() -> release.copyVerified(input("abd"), null));
        refused(() -> release.copyVerified(input("abcd"), null));

        String packageName = "org.dw4pc.game";
        byte[] cert = {1, 2, 3};
        check(GameRelease.accepts(packageName, 520000, 530000, cert, cert.clone()));
        check(!GameRelease.accepts(packageName, 520000, 520000, cert, cert));
        check(!GameRelease.accepts(packageName, 520000, 510100, cert, cert));
        check(!GameRelease.accepts("other.id", 520000, 530000, cert, cert));
        check(!GameRelease.accepts(packageName, 520000, 530000, cert, new byte[] {3, 2, 1}));
        check(!GameRelease.accepts(packageName, 520000, 530000, cert, null));
        check(!GameRelease.accepts(packageName, 520000, 530000, null, null));
        System.out.println("Android update checks passed: " + checks);
    }
}
