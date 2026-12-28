// The debug APK's --rollback-probe mode (docs/SEAMLESS.md 6.13.6):
// built into libmain.so only with the CMake option DW4_ROLLBACK_PROBE, which
// android/app/build.gradle passes to debug and profile builds only when
// -Pdw4.rollbackProbe=true is given (never to a release build).
//
// SDLActivity calls SDL_main; in this build the game's own main is compiled
// as dw4_game_main (cmake/android.cmake renames SDL_main for game_main.cpp
// alone) and this SDL_main runs first. Without --rollback-probe among the
// arguments (the dw4args extra, docs/ANDROID.md) it hands over to the game
// unchanged. With it, it runs tests/rollback_probe.cpp's measurement on the
// memfd arena (src/rollback/state_arena_android.cpp) and returns, which ends
// the activity:
//  - the game data: --data PATH, else the app's disc copy
//    (app_root()/data/dw4.iso), read only;
//  - the memory cards: a fresh folder rbprobe_cards in the app's internal
//    folder (the player's saves are never touched);
//  - the results: app_root()/rbprobe/results.txt (truncated first) and
//    app_root()/rbprobe/exit.txt with the exit code once the probe is done;
//    stdout and stderr also go to logcat (tag DW4).
// Every other argument goes to the probe (--stage, --ticks, --depths, ...);
// --env NAME=VALUE is set first, --mute is dropped.
#include "../game/app_paths.hpp"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

extern "C" int dw4_game_main(int argc, char* argv[]);
int dw4_rollback_probe_main(int argc, char** argv);

namespace {

int run_probe(int argc, char** argv) {
    dw4::game::route_output_to_logcat();
    const std::filesystem::path root = dw4::game::app_root();
    const std::filesystem::path folder = root / "rbprobe";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    std::filesystem::remove(folder / "exit.txt", ec);
    const auto results = folder / "results.txt";
    std::ofstream(results, std::ios::trunc).close();
    const auto cards = dw4::game::private_root() / "rbprobe_cards";
    std::filesystem::remove_all(cards, ec);
    std::filesystem::create_directories(cards / "Card A", ec);
    std::filesystem::create_directories(cards / "Card B", ec);

    std::vector<std::string> args = {"dw4_rollback_probe"};
    std::string data;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--rollback-probe" || a == "--mute") continue;
        if (a == "--env" && i + 1 < argc) {
            const std::string value = argv[++i];
            if (const auto eq = value.find('='); eq != std::string::npos) setenv(value.substr(0, eq).c_str(), value.substr(eq + 1).c_str(), 1);
            continue;
        }
        if (a == "--data" && i + 1 < argc) {
            data = argv[++i];
            continue;
        }
        args.push_back(a);
    }
    if (data.empty()) data = (root / "data" / "dw4.iso").string();
    args.push_back(data);
    args.push_back("--card-dir");
    args.push_back(cards.string());
    args.push_back("--out");
    args.push_back(results.string());
    std::vector<char*> raw;
    for (auto& a : args) raw.push_back(a.data());
    raw.push_back(nullptr);
    const int code = dw4_rollback_probe_main(int(args.size()), raw.data());
    std::ofstream(folder / "exit.txt") << code << '\n';
    std::filesystem::remove_all(cards, ec);
    return code;
}

} // namespace

extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i)
        if (argv[i] && std::strcmp(argv[i], "--rollback-probe") == 0) return run_probe(argc, argv);
    return dw4_game_main(argc, argv);
}
