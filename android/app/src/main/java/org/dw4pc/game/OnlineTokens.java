package org.dw4pc.game;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Log;

import java.io.IOException;
import java.security.GeneralSecurityException;
import java.security.KeyStore;

import javax.crypto.AEADBadTagException;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/**
 * The remembered online login on Android (src/game/online/token_store.hpp,
 * format 2): the server's session token sealed with AES-256-GCM under a key
 * of the Android Keystore, which never leaves the Keystore and only this app
 * can use (a copied token file opens on no other device and in no other
 * app). The server and the account are the GCM's associated data, so a
 * token of another server or account never opens, as the PC's DPAPI
 * entropy. Blob: the 12-byte IV the Keystore chose, then the ciphertext
 * with its 16-byte tag. Called through JNI (platform_android.cpp); nothing
 * here logs a token.
 */
final class OnlineTokens {
    private static final String TAG = "DW4";
    private static final String KEYSTORE = "AndroidKeyStore";
    private static final String ALIAS = "dw4online-login";
    private static final String CIPHER = "AES/GCM/NoPadding";
    private static final int IV_BYTES = 12;
    private static final int TAG_BITS = 128;

    private OnlineTokens() {
    }

    /** The sealed blob, or null when the Keystore refuses. */
    static byte[] protect(byte[] secret, byte[] associated) {
        try {
            final Cipher cipher = Cipher.getInstance(CIPHER);
            cipher.init(Cipher.ENCRYPT_MODE, key(true));
            cipher.updateAAD(associated);
            final byte[] sealed = cipher.doFinal(secret);
            final byte[] iv = cipher.getIV();
            if (iv == null || iv.length != IV_BYTES) {
                Log.w(TAG, "online: the Keystore chose an IV of another size; the login is not remembered");
                return null;
            }
            final byte[] blob = new byte[IV_BYTES + sealed.length];
            System.arraycopy(iv, 0, blob, 0, IV_BYTES);
            System.arraycopy(sealed, 0, blob, IV_BYTES, sealed.length);
            return blob;
        } catch (GeneralSecurityException | IOException | RuntimeException e) {
            Log.w(TAG, "online: the login could not be sealed with the Android Keystore: " + e.getClass().getSimpleName());
            return null;
        }
    }

    /** The token, or null when the blob does not open (another server or account, damaged, no key). */
    static byte[] unprotect(byte[] blob, byte[] associated) {
        if (blob == null || blob.length < IV_BYTES + TAG_BITS / 8) {
            return null;
        }
        try {
            final SecretKey key = key(false);
            if (key == null) {
                return null;
            }
            final Cipher cipher = Cipher.getInstance(CIPHER);
            cipher.init(Cipher.DECRYPT_MODE, key, new GCMParameterSpec(TAG_BITS, blob, 0, IV_BYTES));
            cipher.updateAAD(associated);
            return cipher.doFinal(blob, IV_BYTES, blob.length - IV_BYTES);
        } catch (AEADBadTagException e) {
            return null; // (another server's or account's token, or a damaged file)
        } catch (GeneralSecurityException | IOException | RuntimeException e) {
            Log.w(TAG, "online: a remembered login could not be opened with the Android Keystore: " + e.getClass().getSimpleName());
            return null;
        }
    }

    /** The app's key (made at the first login kept; null without one and create == false). */
    private static synchronized SecretKey key(boolean create) throws GeneralSecurityException, IOException {
        final KeyStore store = KeyStore.getInstance(KEYSTORE);
        store.load(null);
        final KeyStore.Entry entry = store.getEntry(ALIAS, null);
        if (entry instanceof KeyStore.SecretKeyEntry) {
            return ((KeyStore.SecretKeyEntry) entry).getSecretKey();
        }
        if (!create) {
            return null;
        }
        final KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEYSTORE);
        generator.init(new KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .setRandomizedEncryptionRequired(true)
                .build());
        Log.i(TAG, "online: a key for remembered logins was made in the Android Keystore");
        return generator.generateKey();
    }
}
