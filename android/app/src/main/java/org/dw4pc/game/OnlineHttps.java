package org.dw4pc.game;

import android.util.Log;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.InetAddress;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.net.UnknownHostException;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.CertificateExpiredException;
import java.security.cert.CertificateNotYetValidException;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Base64;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.ScheduledThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

import javax.net.ssl.HostnameVerifier;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLHandshakeException;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;
import javax.net.ssl.TrustManager;
import javax.net.ssl.X509TrustManager;

/**
 * The online client's HTTPS exchange on Android (docs/ANDROID.md, "The
 * online transport"): the backend of HttpWorker (src/game/online/http.hpp),
 * called through JNI on the worker's own thread (platform_android.cpp). The
 * platform's own HttpsURLConnection, no library of its own, with the rules
 * of the PC's WinHTTP path:
 *
 * - TLS 1.2 or 1.3 only; the system's proxy (the default ProxySelector);
 *   connect 5 s, every wait for answer bytes 15 s (the native side passes
 *   them, http.hpp kHttpConnectTimeoutMs / kHttpTransferTimeoutMs); an
 *   answer cut at 8 MB. HttpURLConnection has no limit of its own for the
 *   name lookup and for sending (its write timeout is none): a watchdog
 *   closes the connection when the lookup and connect take longer than
 *   WinHTTP's resolve + connect limits (2 x 5 s) or sending the body longer
 *   than its send limit (15 s), and the request ends "the server did not
 *   answer in time" as on the PC.
 * - Pinned (the server's self-signed certificate, the IP phase): the
 *   TrustManager takes the leaf certificate whatever its issuer and name,
 *   never an expired one, and only when the SHA-256 of its
 *   SubjectPublicKeyInfo (base64, "DW4Online.Server tls-pin") is one of the
 *   pins; it runs inside the TLS handshake, so on a mismatch the handshake
 *   fails and no byte of the request (token, password) leaves the device.
 *   The answer says so (pinMismatch, the key the server showed). Not pinned
 *   (the domain phase): the system's trust store and host name check.
 * - The app's lifecycle: while the activity is stopped (SDL pauses the game
 *   there, DW4Activity.onStop) the requests that run are cancelled (their
 *   connection closed, the request ends with an error) and new ones are
 *   refused; onStart lets them through again. The callers take it as a
 *   network error (a login, the backup: the player tries again). A request
 *   whose connection was not made yet when onStop came (disconnect() does
 *   nothing before that) looks at the flag again once it is connected and
 *   ends there, before any byte of the request is written.
 *
 * Nothing here logs a request's contents (tokens, passwords, saves).
 */
final class OnlineHttps {
    private static final String TAG = "DW4";

    /** What request() hands back to the native side (its fields are read through JNI). */
    static final class Result {
        int status;                       // 0: no answer (error says why)
        byte[] body = new byte[0];
        byte[] error = new byte[0];       // UTF-8
        boolean pinMismatch;              // the key matched no pin: nothing was sent
        byte[] serverPin = new byte[0];   // the key the server showed (ASCII base64)
    }

    static final String MISMATCH_TEXT = "the server's certificate key is not the pinned one; nothing was sent";
    static final String BACKGROUND_TEXT = "the request was cancelled: the app went to the background";

    private static final Object sLock = new Object();
    private static boolean sBackground;
    private static final Set<HttpURLConnection> sActive = new HashSet<>();
    /**
     * The pinned path's name check: the pin replaces it (as WinHTTP's ignored
     * CN). One instance, so the connection pool can reuse a connection (it
     * compares the verifiers).
     */
    private static final HostnameVerifier PIN_NAMES = (host, session) -> true;
    /** One socket factory (one SSLContext, one TLS session cache) per pin list. */
    private static final Map<String, SSLSocketFactory> sPinnedFactories = new HashMap<>();
    private static SSLSocketFactory sChainFactory;

    /** The pin check of the handshake on this thread (the handshake runs on the requesting thread). */
    private static final ThreadLocal<String> sSeenPin = new ThreadLocal<>();
    private static final ThreadLocal<Boolean> sMismatch = new ThreadLocal<>();

    /** The watchdog's one daemon thread (see the class comment). */
    private static final ScheduledThreadPoolExecutor sWatchdog = new ScheduledThreadPoolExecutor(1, runnable -> {
        final Thread thread = new Thread(runnable, "DW4 HTTPS watchdog");
        thread.setDaemon(true);
        return thread;
    });

    static {
        sWatchdog.setRemoveOnCancelPolicy(true);
    }

    /** Closes the connection when a step outlasts its limit (timedOut tells the caller why it broke). */
    private static ScheduledFuture<?> watch(HttpURLConnection connection, int limitMs, AtomicBoolean timedOut) {
        return sWatchdog.schedule(() -> {
            timedOut.set(true);
            connection.disconnect();
        }, limitMs, TimeUnit.MILLISECONDS);
    }

    private OnlineHttps() {
    }

    /**
     * One exchange. fields: NUL-terminated UTF-8 strings in this order: the
     * method, the URL (https only), the user agent, the bearer token ("":
     * none), "1" when pinned, the pins separated by ',', then header name and
     * value pairs. body: the request body (may be empty). A bodyLimit of zero
     * marks a best-effort notice. Do not follow redirects or read a response body.
     */
    static Result request(byte[] fields, byte[] body, int connectTimeoutMs, int readTimeoutMs, int bodyLimit) {
        final Result result = new Result();
        sSeenPin.remove();
        sMismatch.remove();
        HttpURLConnection connection = null;
        boolean finished = false;
        final AtomicBoolean timedOut = new AtomicBoolean(false);
        try {
            final List<String> f = split(fields);
            if (f.size() < 6 || (f.size() - 6) % 2 != 0) {
                result.error = utf8("the request's fields are malformed");
                return result;
            }
            final String method = f.get(0);
            final URL url = new URL(f.get(1));
            if (!"https".equalsIgnoreCase(url.getProtocol())) {
                result.error = utf8("only https requests are sent");
                return result;
            }
            final boolean pinned = "1".equals(f.get(4));
            final List<String> pins = new ArrayList<>();
            for (String pin : f.get(5).split(",")) {
                if (!pin.trim().isEmpty()) {
                    pins.add(pin.trim());
                }
            }
            if (pinned && pins.isEmpty()) {
                result.error = utf8("this build has no pin for the server's certificate");
                return result;
            }
            final HttpsURLConnection https = (HttpsURLConnection) url.openConnection();
            connection = https;
            if (bodyLimit == 0) {
                connection.setInstanceFollowRedirects(false);
            }
            if (pinned) {
                https.setSSLSocketFactory(pinnedFactory(pins));
                https.setHostnameVerifier(PIN_NAMES);
            } else {
                https.setSSLSocketFactory(chainFactory());
            }
            synchronized (sLock) {
                if (sBackground) {
                    result.error = utf8(BACKGROUND_TEXT);
                    return result;
                }
                sActive.add(connection);
            }
            connection.setConnectTimeout(connectTimeoutMs);
            connection.setReadTimeout(readTimeoutMs);
            connection.setUseCaches(false);
            connection.setRequestMethod(method);
            if (!f.get(2).isEmpty()) {
                connection.setRequestProperty("User-Agent", f.get(2));
            }
            for (int i = 6; i + 1 < f.size(); i += 2) {
                connection.setRequestProperty(f.get(i), f.get(i + 1));
            }
            if (!f.get(3).isEmpty()) {
                connection.setRequestProperty("Authorization", "Bearer " + f.get(3));
            }
            final int length = body != null ? body.length : 0;
            final boolean sends = length > 0 || "POST".equals(method) || "PUT".equals(method);
            if (sends) {
                connection.setDoOutput(true);
                connection.setFixedLengthStreamingMode(length);
            }
            // The connection first (the name lookup, TCP, the TLS handshake with the pin check), under the watchdog.
            final ScheduledFuture<?> connecting = watch(connection, 2 * connectTimeoutMs, timedOut);
            try {
                connection.connect();
            } finally {
                connecting.cancel(false);
            }
            synchronized (sLock) {
                // (onStop between sActive.add and connect(): its disconnect() found no connection to close.)
                if (sBackground) {
                    throw new IOException(BACKGROUND_TEXT);
                }
            }
            if (sends) {
                final ScheduledFuture<?> sending = watch(connection, readTimeoutMs, timedOut);
                try (OutputStream out = connection.getOutputStream()) {
                    if (length > 0) {
                        out.write(body);
                    }
                } finally {
                    sending.cancel(false);
                }
            }
            result.status = connection.getResponseCode();
            if (bodyLimit == 0) {
                return result;
            }
            final InputStream in = result.status >= 400 ? connection.getErrorStream() : connection.getInputStream();
            if (in != null) {
                try (InputStream stream = in) {
                    result.body = readLimited(stream, bodyLimit);
                }
            }
            finished = true;
        } catch (SSLHandshakeException e) {
            result.status = 0;
            if (Boolean.TRUE.equals(sMismatch.get())) {
                result.pinMismatch = true;
                result.error = utf8(MISMATCH_TEXT);
                // (The key is a public value; the request's contents never left the device.)
                Log.w(TAG, "online: the server's certificate key " + sSeenPin.get() + " is not pinned: the request was not sent");
            } else {
                // (The watchdog's close in the middle of the handshake breaks it too.)
                result.error = utf8(timedOut.get() ? "the server did not answer in time" : describe(e));
            }
        } catch (IOException | GeneralSecurityException | RuntimeException e) {
            result.status = 0;
            final boolean cancelled;
            synchronized (sLock) {
                cancelled = sBackground;
            }
            result.error = utf8(cancelled ? BACKGROUND_TEXT : timedOut.get() ? "the server did not answer in time" : describe(e));
        } finally {
            final String seen = sSeenPin.get();
            if (seen != null) {
                result.serverPin = seen.getBytes(StandardCharsets.US_ASCII);
            }
            sSeenPin.remove();
            sMismatch.remove();
            if (connection != null) {
                synchronized (sLock) {
                    sActive.remove(connection);
                }
                // (A finished exchange leaves its connection to the pool for
                // the next request; a broken one is closed.)
                if (!finished) {
                    connection.disconnect();
                }
            }
        }
        return result;
    }

    /**
     * The activity stopped (true: the requests that run are cancelled, new
     * ones refused) or started again (false). DW4Activity.onStop / onStart.
     */
    static void setBackground(boolean background) {
        final List<HttpURLConnection> cancel;
        synchronized (sLock) {
            if (sBackground == background) {
                return;
            }
            sBackground = background;
            cancel = background ? new ArrayList<>(sActive) : new ArrayList<>();
        }
        for (HttpURLConnection connection : cancel) {
            // (Closes the socket: a blocked connect, write or read ends with an IOException.)
            connection.disconnect();
        }
        if (background) {
            Log.i(TAG, "online: the app went to the background: HTTPS requests are cancelled until it is back ("
                    + cancel.size() + " running)");
        } else {
            Log.i(TAG, "online: the app is in front again: HTTPS requests go out again");
        }
    }

    /** The base64 SHA-256 of a certificate's SubjectPublicKeyInfo (DER). */
    static String pinOf(X509Certificate certificate) throws GeneralSecurityException {
        final byte[] spki = certificate.getPublicKey().getEncoded();
        if (spki == null) {
            throw new CertificateException("the certificate's key has no encoding");
        }
        return Base64.getEncoder().encodeToString(MessageDigest.getInstance("SHA-256").digest(spki));
    }

    /** The pinned check (see the class comment); it never trusts a client. */
    private static final class PinTrustManager implements X509TrustManager {
        private final Set<String> mPins;

        PinTrustManager(List<String> pins) {
            mPins = new HashSet<>(pins);
        }

        @Override
        public void checkClientTrusted(X509Certificate[] chain, String authType) throws CertificateException {
            throw new CertificateException("no client certificates");
        }

        @Override
        public void checkServerTrusted(X509Certificate[] chain, String authType) throws CertificateException {
            if (chain == null || chain.length == 0 || chain[0] == null) {
                sMismatch.set(Boolean.TRUE);
                throw new CertificateException("the server showed no certificate");
            }
            final X509Certificate leaf = chain[0];
            final String pin;
            try {
                pin = pinOf(leaf);
            } catch (GeneralSecurityException e) {
                sMismatch.set(Boolean.TRUE);
                throw new CertificateException("the server's key could not be read", e);
            }
            sSeenPin.set(pin);
            // (Never an expired certificate, as WinHTTP: a date error, not a pin mismatch.)
            leaf.checkValidity();
            if (!mPins.contains(pin)) {
                sMismatch.set(Boolean.TRUE);
                throw new CertificateException("the server's key is not pinned");
            }
        }

        @Override
        public X509Certificate[] getAcceptedIssuers() {
            return new X509Certificate[0];
        }
    }

    private static SSLSocketFactory pinnedFactory(List<String> pins) throws GeneralSecurityException {
        final String key = String.join(",", pins);
        synchronized (sLock) {
            SSLSocketFactory factory = sPinnedFactories.get(key);
            if (factory == null) {
                final SSLContext context = SSLContext.getInstance("TLS");
                context.init(null, new TrustManager[] {new PinTrustManager(pins)}, null);
                factory = new Tls12Or13(context.getSocketFactory());
                sPinnedFactories.put(key, factory);
            }
            return factory;
        }
    }

    private static SSLSocketFactory chainFactory() {
        synchronized (sLock) {
            if (sChainFactory == null) {
                sChainFactory = new Tls12Or13(HttpsURLConnection.getDefaultSSLSocketFactory());
            }
            return sChainFactory;
        }
    }

    /** The sockets of a factory with TLS 1.2 and 1.3 enabled only (WinHTTP's SECURE_PROTOCOLS). */
    private static final class Tls12Or13 extends SSLSocketFactory {
        private static final String[] PROTOCOLS = {"TLSv1.3", "TLSv1.2"};
        private final SSLSocketFactory mBase;

        Tls12Or13(SSLSocketFactory base) {
            mBase = base;
        }

        private Socket restrict(Socket socket) {
            if (socket instanceof SSLSocket) {
                final SSLSocket ssl = (SSLSocket) socket;
                final List<String> supported = Arrays.asList(ssl.getSupportedProtocols());
                final List<String> wanted = new ArrayList<>();
                for (String protocol : PROTOCOLS) {
                    if (supported.contains(protocol)) {
                        wanted.add(protocol);
                    }
                }
                ssl.setEnabledProtocols(wanted.toArray(new String[0]));
            }
            return socket;
        }

        @Override
        public String[] getDefaultCipherSuites() {
            return mBase.getDefaultCipherSuites();
        }

        @Override
        public String[] getSupportedCipherSuites() {
            return mBase.getSupportedCipherSuites();
        }

        @Override
        public Socket createSocket(Socket s, String host, int port, boolean autoClose) throws IOException {
            return restrict(mBase.createSocket(s, host, port, autoClose));
        }

        @Override
        public Socket createSocket() throws IOException {
            return restrict(mBase.createSocket());
        }

        @Override
        public Socket createSocket(String host, int port) throws IOException {
            return restrict(mBase.createSocket(host, port));
        }

        @Override
        public Socket createSocket(String host, int port, InetAddress localHost, int localPort) throws IOException {
            return restrict(mBase.createSocket(host, port, localHost, localPort));
        }

        @Override
        public Socket createSocket(InetAddress host, int port) throws IOException {
            return restrict(mBase.createSocket(host, port));
        }

        @Override
        public Socket createSocket(InetAddress address, int port, InetAddress localAddress, int localPort) throws IOException {
            return restrict(mBase.createSocket(address, port, localAddress, localPort));
        }
    }

    private static byte[] readLimited(InputStream in, int limit) throws IOException {
        final ByteArrayOutputStream out = new ByteArrayOutputStream();
        final byte[] buffer = new byte[16384];
        for (int n; (n = in.read(buffer)) > 0; ) {
            out.write(buffer, 0, n);
            if (out.size() > limit) {
                break; // (answers are small; a runaway body stops here, as the PC's)
            }
        }
        return out.toByteArray();
    }

    private static List<String> split(byte[] fields) {
        final List<String> out = new ArrayList<>();
        if (fields == null) {
            return out;
        }
        int start = 0;
        for (int i = 0; i < fields.length; ++i) {
            if (fields[i] == 0) {
                out.add(new String(fields, start, i - start, StandardCharsets.UTF_8));
                start = i + 1;
            }
        }
        return out;
    }

    private static byte[] utf8(String text) {
        return text.getBytes(StandardCharsets.UTF_8);
    }

    /** A short reason without the request's contents. */
    private static String describe(Exception e) {
        if (e instanceof SocketTimeoutException) {
            return "the server did not answer in time";
        }
        if (e instanceof UnknownHostException) {
            return "the server's address is unknown";
        }
        Throwable cause = e;
        while (cause.getCause() != null && cause.getCause() != cause) {
            cause = cause.getCause();
        }
        if (cause instanceof CertificateExpiredException || cause instanceof CertificateNotYetValidException) {
            return "the server's certificate is out of its validity dates";
        }
        final String message = e.getMessage();
        return e.getClass().getSimpleName() + (message != null && !message.isEmpty() ? ": " + message : "");
    }
}
