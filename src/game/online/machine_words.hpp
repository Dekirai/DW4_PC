#pragma once

// What the online texts call the machine the game runs on and another machine
// of the same account, and the device name the server keeps for a login, a
// registration and a cloud upload (its session and revision lists show it).
// A phone or handheld is no PC (app_paths.hpp's kThisMachine says the same
// for the menus; this header has no SDL, the online library's tests use it).
namespace dw4::game::online {

#ifdef __ANDROID__
inline constexpr const char* kThisMachineText = "this device";
inline constexpr const char* kThisMachineTextStart = "This device";
inline constexpr const char* kDeviceName = "DW4_PC Android";
#else
inline constexpr const char* kThisMachineText = "this PC";
inline constexpr const char* kThisMachineTextStart = "This PC";
inline constexpr const char* kDeviceName = "DW4_PC";
#endif
// (The account's other machine may be either.)
inline constexpr const char* kOtherMachineText = "another PC or device";

} // namespace dw4::game::online
