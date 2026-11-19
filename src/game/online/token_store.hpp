#pragma once

// The remembered login (docs/SEAMLESS.md 10): the server's session token,
// protected by the platform with the server and the account as extra
// entropy, in saves/online/ next to the program (Android: the app's own
// folder). A token of another server or account never decrypts.
//
//   Windows: DPAPI in user scope (only this Windows account can read it
//            back; the entropy is DPAPI's optional entropy). Format 1.
//   Android: AES-256-GCM with a key of the Android Keystore that never leaves
//            it (only this app on this device can use it; the entropy is the
//            GCM's associated data), android/.../OnlineTokens.java through
//            JNI (platform_android.cpp registers it). Format 2.
//   Elsewhere, and an Android build without Java (dw4_det): nothing is
//            remembered (tokens_remembered() is false, save_token fails).
//
// File: "DW4TOKEN" | u32 format | u32 length (both little endian) | the
// platform's blob. A file of another platform's format is not read (it could
// never decrypt there).
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dw4::game::online {

// The file for one account (account names are ASCII lower case on the
// server; anything else is folded to '_').
std::filesystem::path token_file(const std::filesystem::path& folder, const std::string& account);

bool save_token(const std::filesystem::path& folder, const std::string& server, const std::string& account, const std::string& token);
std::optional<std::string> load_token(const std::filesystem::path& folder, const std::string& server, const std::string& account);
void forget_token(const std::filesystem::path& folder, const std::string& account);

// The token files' formats.
inline constexpr std::uint32_t kTokenFormatDpapi = 1;
inline constexpr std::uint32_t kTokenFormatAndroidKeystore = 2;

// A platform's protection: the file format it writes and its two calls
// (protect: the blob, or nothing on failure; unprotect: the secret, or
// nothing when the blob does not open with this entropy).
struct TokenProtector {
    std::uint32_t format = 0;
    std::optional<std::vector<unsigned char>> (*protect)(const std::string& secret, const std::string& entropy) = nullptr;
    std::optional<std::string> (*unprotect)(const std::vector<unsigned char>& blob, const std::string& entropy) = nullptr;
};
// The platform's own protector (Windows: DPAPI; elsewhere none).
TokenProtector platform_token_protector();
// Replaces the protector in use (the Android app at start; tests); one
// without both calls means "nothing is remembered".
void set_token_protector(const TokenProtector& protector);
// Whether this build can remember a login ("Remember me" is offered).
bool tokens_remembered();

// The protection itself with the protector in use (tests).
std::optional<std::vector<unsigned char>> protect(const std::string& secret, const std::string& entropy);
std::optional<std::string> unprotect(const std::vector<unsigned char>& blob, const std::string& entropy);

} // namespace dw4::game::online
