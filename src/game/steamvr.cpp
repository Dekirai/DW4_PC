#include "steamvr.hpp"
#include "vr_labels.hpp"
#include "vr_holsters.hpp"
#include "hud_charge_bar.hpp"
#include "gestures.hpp"

#include "gl_renderer.hpp"
#include "camera_clearance.hpp"
#include "vr_touch_runtime.hpp"
#include "vr_performance.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/strike.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <openvr.h>

#ifdef _MSC_VER
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <delayimp.h>
#include <filesystem>
#ifdef DW4_VR_ADDON
#include "vr_bundle.hpp"
#endif
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace dw4::game {
bool steamvr_start_key() {
#ifdef _MSC_VER
    return (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
#else
    return false;
#endif
}

namespace {
#ifdef _MSC_VER
#ifdef DW4_VR_ADDON
const VrBundle& vr_files() {
    static const VrBundle files;
    return files;
}
#endif

// Resolve every delayed import before entering OpenVR. Check for missing
// exports even when Windows can load the DLL.
bool resolve_openvr_imports() {
    __try {
        return SUCCEEDED(__HrLoadAllImportsForDll("openvr_api.dll"));
    } __except (GetExceptionCode() == VcppException(ERROR_SEVERITY_ERROR, ERROR_PROC_NOT_FOUND) ||
                GetExceptionCode() == VcppException(ERROR_SEVERITY_ERROR, ERROR_MOD_NOT_FOUND)
                    ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool load_openvr() {
#ifdef DW4_VR_ADDON
    const auto dll = vr_files().dll();
#else
    std::wstring exe(32768, L'\0');
    const auto n = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size()));
    if (!n || n >= exe.size()) return false;
    exe.resize(n);
    const auto dll = std::filesystem::path(exe).parent_path() / L"openvr_api.dll";
#endif
    // Load the exact path with only system dependencies. The delay loader
    // takes its own reference by name, so reject a conflicting module first.
    const auto module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return false;
    const bool ready = GetModuleHandleW(L"openvr_api.dll") == module && resolve_openvr_imports();
    FreeLibrary(module);
    return ready;
}
#endif

float setting(const char* key, float fallback, float low, float high) {
    const char* text = std::getenv(key);
    if (!text || !*text) return fallback;
    char* end = nullptr;
    const float value = std::strtof(text, &end);
    return end != text && !*end && std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

constexpr vr::EVREye side(int eye) { return eye == 0 ? vr::Eye_Left : vr::Eye_Right; }

bool finite(const engine::Mat4& m) {
    return std::all_of(m.m.begin(), m.m.end(), [](float v) { return std::isfinite(v); });
}
} // namespace

struct SteamVr::Runtime {
    VrTouchRuntime touch;
    bool focused = false;
    VrPerformance perf;
    bool submitted = false;
    vr::IVRSystem* system = nullptr;
    vr::IVRCompositor* compositor = nullptr;
    ~Runtime() {
        if (system) vr::VR_Shutdown();
    }

    void optics(VrTracking& tracking) const {
        constexpr float near_z = .12f, far_z = 4000.f;
        for (int i = 0; i < 2; ++i) {
            tracking.eye_to_head[i] = vr_matrix(system->GetEyeToHeadTransform(side(i)).m);
            auto& projection = tracking.projection[i];
            projection = vr_matrix(system->GetProjectionMatrix(side(i), near_z, far_z).m);
            // Preserve the headset's asymmetric frustum, use GL's [-1,1] clip depth.
            projection(2, 2) = (far_z + near_z) / (near_z - far_z);
            projection(3, 2) = 2.f * far_z * near_z / (near_z - far_z);
            if (!finite(projection) || !finite(tracking.eye_to_head[i]) ||
                projection(0, 0) <= 0 || projection(1, 1) <= 0)
                throw std::runtime_error("SteamVR returned invalid display calibration.");
        }
    }
};

SteamVr::SteamVr() = default;
SteamVr::~SteamVr() = default;

bool SteamVr::start(bool smoke) {
    const char* mode = std::getenv("DW4_VR_MODE");
    if (!mode || !*mode || std::string_view(mode) == "off") return false;
#ifdef DW4_VR_ADDON
    if (smoke && std::string_view(mode) == "verify") {
        if (!load_openvr()) throw std::runtime_error("Cannot load the bundled OpenVR DLL or its imports.");
        std::cout << "VR: verified bundled OpenVR DLL, input manifests and delay imports\n";
        return false; // Continue the monitor smoke test without contacting SteamVR.
    }
#endif
    preview_ = std::string_view(mode) == "preview" && smoke;
    if (!preview_ && std::string_view(mode) != "steamvr")
        throw std::runtime_error("Choose DW4_VR_MODE=steamvr for a headset or off for a monitor.");
    scale_ = setting("DW4_VR_UNITS_PER_METRE", 8.f, 4.f, 16.f);
    if (const auto* view = std::getenv("DW4_VR_VIEW")) first_ = std::string_view(view) != "third";
    if (preview_) {
        preview_stroke_ = int(setting("DW4_VR_TEST_SWING", 0, 0, 100000));
        // Scripted display for finite graphics tests. Never initialise a real headset here.
        width_ = 1000;
        height_ = 1100;
        for (int i = 0; i < 2; ++i) {
            tracking_.eye_to_head[i] = engine::translation(i ? .032f : -.032f, 0, 0);
            tracking_.projection[i] = engine::perspective(1.7f, float(width_) / height_, .12f, 4000.f);
            tracking_.projection[i](2, 0) = i ? .045f : -.045f;
        }
        if (const char* path = std::getenv("DW4_VR_DUMP")) capture_ = path;
    } else {
#ifdef _MSC_VER
        if (!load_openvr())
            throw std::runtime_error("Cannot load openvr_api.dll. Restart the game without VR to play on the monitor.");
#endif
        runtime_ = std::make_unique<Runtime>();
        auto& api = *runtime_;
        vr::EVRInitError error = vr::VRInitError_None;
        api.system = vr::VR_Init(&error, vr::VRApplication_Scene);
        if (!api.system || error != vr::VRInitError_None)
            throw std::runtime_error(std::string("SteamVR: ") + vr::VR_GetVRInitErrorAsEnglishDescription(error) +
                                     "\nConnect your headset and start SteamVR before launching in VR.");
        api.compositor = vr::VRCompositor();
        if (!api.compositor) throw std::runtime_error("SteamVR compositor unavailable. Start SteamVR and check the headset.");
        api.compositor->SetTrackingSpace(vr::TrackingUniverseSeated);
#ifdef DW4_VR_ADDON
        api.touch.init(vr_files().manifest());
#else
        api.touch.init();
#endif
        std::uint32_t w{}, h{};
        api.system->GetRecommendedRenderTargetSize(&w, &h);
        if (!w || !h) throw std::runtime_error("SteamVR returned an empty render target.");
        const float factor = vr_render_scale(w, h, setting("DW4_VR_RESOLUTION", 0.f, 0.f, 1.3f));
        width_ = std::max(1, int(std::lround(float(w) * factor)));
        height_ = std::max(1, int(std::lround(float(h) * factor)));
        const float hz = api.system->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_DisplayFrequency_Float);
        if (hz >= 30 && hz < 300) hz_ = hz;
        api.optics(tracking_);
        api.perf.start(width_, height_, hz_);
    }
    ceiling_width_ = width_;
    ceiling_height_ = height_;
    rebuild();
    std::cout << "VR: " << (preview_ ? "synthetic" : "SteamVR") << " " << width_ << "x" << height_
              << " per eye, " << hz_ << " Hz, " << scale_ << " units/metre\n";
    return true;
}

void SteamVr::rebuild() {
    SDL_GL_SetSwapInterval(0);
    if (!targets_.init(width_, height_)) throw std::runtime_error("VR eye framebuffer setup failed.");
}

void SteamVr::recenter() {
    camera_.recenter();
    controls_.reset();
    centered_ = false;
}

bool SteamVr::input_focused() const {
    return valid_ && runtime_ && runtime_->focused;
}

bool SteamVr::begin() {
    avatar_.clear();
    hands_ = {};
    valid_ = world_ = rendered_ = false;
    outgoing_ = {};
    ++seq_;
    spectator_ok_=false;
    laser_.reset();
    if (runtime_) {
        // Recreate both eye targets together only after the previous submission.
        const int percent=resolution_.percent();
        const int w=std::max(1,ceiling_width_*percent/100), h=std::max(1,ceiling_height_*percent/100);
        if (w!=width_ || h!=height_) {
            if (targets_.init(w,h)) {
                width_=w; height_=h;
                runtime_->perf.start(w,h,hz_);
            } else {
                resolution_={};
                width_=ceiling_width_; height_=ceiling_height_;
                rebuild();
            }
        }
        auto& api = *runtime_;
        vr::VREvent_t event{};
        while (api.system->PollNextEvent(&event, sizeof(event))) {
            if (event.eventType == vr::VREvent_Quit || event.eventType == vr::VREvent_DriverRequestedQuit) {
                api.system->AcknowledgeQuit_Exiting();
                return false;
            }
            if (event.eventType == vr::VREvent_SeatedZeroPoseReset ||
                event.eventType == vr::VREvent_ChaperoneUniverseHasChanged) recenter();
            if (event.eventType == vr::VREvent_IpdChanged || event.eventType == vr::VREvent_TrackedDeviceUpdated)
                api.optics(tracking_);
        }
        std::array<vr::TrackedDevicePose_t, vr::k_unMaxTrackedDeviceCount> poses{};
        const auto err = api.compositor->WaitGetPoses(poses.data(), vr::k_unMaxTrackedDeviceCount, nullptr, 0);
        const auto& pose = poses[vr::k_unTrackedDeviceIndex_Hmd];
        const bool tracked = err == vr::VRCompositorError_None && pose.bDeviceIsConnected && pose.bPoseIsValid;
        const bool unfocused = err == vr::VRCompositorError_DoNotHaveFocus;
        api.perf.poses(tracked, unfocused);
        if (!tracked) {
            if (!unfocused) SDL_Delay(8);
            return true;
        }
        tracking_.head = vr_matrix(pose.mDeviceToAbsoluteTracking.m);
        hands_ = api.touch.poll(*api.system, poses.data(), api.focused);
    } else if (seq_ > 1) {
        const auto rotation = [](const char* key, float x, float y, float z) {
            const float half = setting(key, 0, -180, 180) * .00872664626f;
            const float s = std::sin(half);
            return engine::quaternion_matrix(s*x, s*y, s*z, std::cos(half));
        };
        tracking_.head = rotation("DW4_VR_TEST_ROLL", 0, 0, 1) * rotation("DW4_VR_TEST_PITCH", 1, 0, 0) *
                         rotation("DW4_VR_TEST_YAW", 0, 1, 0) *
                         engine::translation(setting("DW4_VR_TEST_X", 0, -1, 1), setting("DW4_VR_TEST_Y", 0, -1, 1),
                                             setting("DW4_VR_TEST_Z", 0, -1, 1));
        if (preview_stroke_ || setting("DW4_VR_TEST_HANDS", 0, 0, 1) != 0) {
            // Exercise the real menu path without an SDL pad, keyboard,
            // live account or title driver. Only available in smoke preview.
            const auto at = [&](unsigned first, unsigned duration = 4) {
                return seq_ >= first && seq_ < first + duration;
            };
            const auto test = int(setting("DW4_VR_TEST_MENU", 0, 0, 3));
            if (test == 1) {
                hands_[1].click = at(10, 70) || at(210, 70);
                hands_[0].stick_y = at(100) ? -1.f : 0.f;
                hands_[1].primary = at(130);
                hands_[1].secondary = at(170);
            } else if (test == 2) {
                hands_[1].primary = at(890, 85);
                hands_[0].stick_y = at(990) || at(1070) ? -1.f : 0.f;
                hands_[1].trigger = at(1150) ? 1.f : 0.f;
            } else if (test == 3) {
                // A blank, logged-out loopback login. Never submit the form.
                hands_[1].primary = at(300) || at(420) || at(530);
                hands_[0].stick_x = at(475) ? 1.f : 0.f;
                hands_[1].secondary = at(620);
            }
            // Room-space fixtures are independent of synthetic head motion.
            for (std::size_t i = 0; i < hands_.size(); ++i) {
                auto& hand = hands_[i];
                hand.connected = hand.tracked = true;
                if (!i && seq_ >= 500 && seq_ < 590) {
                    hand.stick_x = setting("DW4_VR_TEST_MOVE_X", 0, -1, 1);
                    hand.stick_y = setting("DW4_VR_TEST_MOVE_Y", 0, -1, 1);
                }
                if (i && seq_ >= 500 && seq_ < 590)
                    hand.stick_x = setting("DW4_VR_TEST_TURN", 0, -1, 1);
                const float t = i && preview_stroke_ ? std::clamp((float(seq_) - preview_stroke_) / 6.f, 0.f, 1.f) : 0.f;
                const float half = (39.4f - 43.f * t) * .00872664626f;
                const int wrist = int(setting("DW4_VR_TEST_WRIST", 0, 0, 3));
                const float roll = wrist & (1 << i) ? (i ? .60f : -.60f) : 0.f;
                hand.pose = engine::quaternion_matrix(0, 0, std::sin(roll), std::cos(roll)) *
                            engine::quaternion_matrix(std::sin(half), 0, 0, std::cos(half)) *
                            engine::translation(i ? .20f - .22f * t : -.20f, -.16f - .06f * t, -.50f - .08f * t);
            }
        }
    }
    if (!finite(tracking_.head)) {
        hands_ = {};
        return true;
    }
    valid_ = true;
    if (!centered_) {
        // Rebase on the first *tracked* pose even if the title is still up.
        camera_.recenter();
        centered_ = true;
    }
    stage_ = camera_.center({}, tracking_, 1.f);
    return true;
}

HostPadInput SteamVr::read(VrPlace place, double now, VrComfort& cfg, engine::Engine& game, int slot,
                          online::OnlineLobby* lobby, online::Session* session, bool& changed) {
    comfort_ = cfg;
    if (preview_) now = double(seq_) / hz_;
    engine::Mat4 to_head;
    if (!immersive() || place == VrPlace::blocked || !engine::invert(tracking_.head, to_head)) {
        watches_ = {};
        wrists_ = {};
    } else {
        for (std::size_t i = 0; i < wrists_.size(); ++i)
            wrists_[i] = watches_[i].read(hands_[i], to_head, now);
    }
    if (!valid_ || (runtime_ && !runtime_->focused)) {
        haptics_.reset();
        controls_.reset();
        device_ = {};
        return {};
    }
    const auto actor=gesture_standing(game,slot);
    const auto* sys=game.get<engine::GameSystem>();
    shooting_=sys && slot>=0 && slot<4 && sys->players[slot].stats.weapon_skill_no==4;
    charge_=player_charge(game,slot).phase==ChargeState::Phase::full;
    can_start_=actor.sequence=="SQ_WAIT" || actor.sequence=="SQ_WALK" || actor.sequence=="SQ_RUN";
    const auto* models = game.get<engine::ModelCtrlManager>();
    const auto* ram = models && slot>=0 && slot<4 ? models->player(slot) : nullptr;
    can_start_ = can_start_ && ram && (!ram->attack_delay || engine::timer_expired(*ram->attack_delay, game.time()));
    if (preview_ && seq_==480)
        device_.preview(int(setting("DW4_VR_TEST_DEVICE",0,0,9)), int(setting("DW4_VR_TEST_ITEM",0,0,4)));
    const bool device=device_.update(game,slot,place,now,cfg,hands_,tracking_.head,wrists_,lobby,session,changed);
    if (runtime_ && !device && (place==VrPlace::field || place==VrPlace::quick))
        haptics_.update(game,slot,hands_,comfort_,now,runtime_->touch,*runtime_->system,controls_.shooting_hand());
    else haptics_.reset();
    return controls_.read(hands_, tracking_.head, now, device?VrPlace::blocked:place, comfort_,
                          device_.can_interact(),device_.technique(),session!=nullptr,
                          [&](int i) { return vr_holster_button(game,slot,i); }, shooting_);
}

float SteamVr::sample(PadSample& pad,bool can_fight,bool advance) {
    const auto snap=controls_.sample(pad,can_fight,advance,charge_,can_start_);
    aiming_gun_=controls_.aiming() && shooting_ && comfort_.gun_aim;
    return snap;
}

float SteamVr::attack_heading() const {
    const auto direction=heading();
    if(!aiming_gun_ || !first_person()) return direction;
    return direction + vr_hand_heading(hands_[aim_hand()],tracking_.head).value_or(0.f);
}

std::optional<float> SteamVr::attack_pitch() const {
    if (!aiming_gun_ || !first_person()) return {};
    return vr_hand_pitch(hands_[aim_hand()], tracking_.head);
}

void SteamVr::prepare(engine::Engine& game, int slot, engine::PictureOverrides& picture) {
    if (!immersive() || !picture.camera) return;
    auto& base = *picture.camera;
    center_ = camera_.center(base, tracking_, scale_);
    if(comfort_.spectator) {
        spectator_camera_=base;
        engine::Mat4 orbit;
        if(first_ && engine::invert(base.view,orbit)) {
            const auto focus=engine::transform_point({},orbit);
            const auto end=engine::transform_point({0,5,28},orbit);
            const auto arm=end-focus;
            float distance=engine::length(arm);
            if(auto* land=game.get<engine::HitLandManager>()) distance=std::min(distance,camera_detail::clear_distance(land->world(),focus,end));
            if(distance>3.f) {
                spectator_camera_.view=engine::look_at(focus+engine::normalize(arm)*distance,focus,{0,1,0});
                spectator_ok_=true;
            }
        } else spectator_ok_=!first_;
    }
    auto hands = hands_;
    if (first_) {
        engine::Mat4 anchor, head;
        if (!engine::invert(base.view, anchor) || !engine::invert(center_.view, head)) return;
        // Leaning towards a wall cannot look straight through it. Move both
        // controllers with the head correction to preserve physical reach.
        const auto start = engine::transform_point({}, anchor);
        const auto end = engine::transform_point({}, head);
        const float distance = engine::length(end - start);
        if (auto* land = game.get<engine::HitLandManager>(); land && distance > .001f) {
            const float allowed = camera_detail::clear_distance(land->world(), start, end);
            if (allowed < distance) {
                const auto shift = (end - start) * (allowed / distance - 1.f);
                const auto fix = engine::translation(shift.x, shift.y, shift.z);
                anchor = anchor * fix;
                if (!engine::invert(head * fix, center_.view)) return;
            }
        }
        for (auto& hand : hands)
            if (hand.tracked) hand.pose = camera_.world_pose(hand.pose, anchor, scale_);
    }
    // Express the tracked devices in the player's facing, not the room
    // or follow orbit. The actor looks down local +Z, OpenVR down -Z.
    if (const auto* models = game.get<engine::ModelCtrlManager>(); models && slot >= 0 && slot < 4) {
        const auto* actor = models->player(slot);
        engine::Mat4 orbit;
        if ((!runtime_ || runtime_->focused) && actor && actor->node && engine::invert(base.view, orbit)) {
            const auto& body = actor->node->matrix;
            const auto axes = vr_facing(orbit, body);
            outgoing_.pose[0] = camera_.world_pose(tracking_.head, axes, 1.f);
            outgoing_.mask = 1;
            for (std::size_t n = 0; n < hands_.size(); ++n) {
                if (!hands_[n].connected || !hands_[n].tracked) continue;
                outgoing_.pose[n+1] = camera_.world_pose(hands_[n].pose, axes, 1.f);
                outgoing_.mask |= 2u << n;
            }
        }
    }
    base = center_;
    // The third-person spectator can see scenery behind both eyes.
    base.projection = spectator_ok_ ? engine::scaling(0,0,0) : VrCamera::cull_projection(center_, tracking_, scale_);
    if (first_ && shooting_ && comfort_.gun_aim && comfort_.laser_sight) {
        const auto i = aim_hand();
        if (const auto pitch = vr_hand_pitch(hands_[i], tracking_.head)) {
            // The guide uses the same discrete elevation as the projectile.
            // Only its local -Z ray changes, never the tracked hand.
            const float angle = engine::strike::elevation_step(*pitch) * engine::strike::increment;
            auto ray = hands[i].pose;
            const float factor = std::cos(angle) / std::hypot(ray(2, 0), ray(2, 2));
            ray(2, 0) *= factor;
            ray(2, 1) = -std::sin(angle);
            ray(2, 2) *= factor;
            laser_ = ray;
        }
    }
    scene_.inspect(device_.inspect()>=0,device_.inspect());
    scene_.prepare(game,slot,picture,hands,scale_,first_,comfort_,double(seq_)/hz_,
                   preview_ && setting("DW4_VR_TEST_MIRROR",0,0,1)>0);
    if (first_ && !scene_.tracked_body()) avatar_.prepare(game, slot, picture, hands, scale_);
    world_ = true;
}

void SteamVr::restore(engine::FrameCamera& view) const {
    // Smooth actor motion can interpolate the game tick, never the tracked head pose.
    if (world_) view = center_;
}

bool SteamVr::draw(GlRenderer& renderer, const std::vector<engine::DrawItem>& raw, const engine::Vec4f& clear,
                   int width, int height, VrLabels labels) {
    if (!world_) return false;
    if (preview_ && setting("DW4_VR_TEST_LABEL", 0, 0, 1) > 0) labels.add_preview(center_);
    const auto& items=scene_.compose(raw);
    labels.laser=laser_;
    renderer.prepare_vr_scene(items);
    for (int i = 0; i < 2; ++i) {
        targets_.bind(i);
        const auto eye = camera_.eye(center_, tracking_, scale_, i);
        renderer.render_vr_eye(items, eye, clear, width_, height_, tracking_.eye_to_head[i](3, 0), comfort_,scene_.cut());
        scene_.overlay(eye,width_,height_,tracking_.eye_to_head[i],labels.font);
        labels.draw(eye, width_, height_, tracking_.eye_to_head[i], comfort_);
    }
    targets_.unbind();
    rendered_ = true;
    // Submit before window-only work. The monitor reuses the finished eye.
    submit();
    if(spectator_ok_ && width>0 && height>0) {
        spectator_camera_.projection=engine::perspective(1.05f,float(width)/height,.2f,4000.f);
        renderer.render_vr_eye(raw,spectator_camera_,clear,width,height,0.f,comfort_);
    }
    renderer.end_picture();
    if(!spectator_ok_) targets_.mirror(width, height);
    return true;
}

void SteamVr::finish(int width, int height) {
    if (!valid_ || rendered_ || width < 1 || height < 1) return;
    targets_.capture(width, height);
    for (int i = 0; i < 2; ++i) {
        const auto eye = camera_.eye(stage_, tracking_, 1.f, i);
        targets_.bind(i);
        targets_.panel(eye.view * eye.projection, float(width) / height);
    }
    targets_.unbind();
    submit();
}

void SteamVr::submit() {
    if (preview_) {
        if (!capture_.empty() && seq_ == static_cast<unsigned long long>(setting("DW4_VR_DUMP_FRAME", 1, 1, 1.e7f))) {
            for (int i = 0; i < 2; ++i)
                if (!targets_.dump(i, capture_ + (i ? "-right.png" : "-left.png"))) throw std::runtime_error("VR capture failed");
            std::cout << "VR capture: " << seq_ << (rendered_ ? " stereo world" : " virtual screen") << '\n';
        }
        return;
    }
    bool focused = true;
    for (int i = 0; i < 2; ++i) {
        vr::Texture_t image{reinterpret_cast<void*>(static_cast<std::uintptr_t>(targets_.texture(i))),
                            vr::TextureType_OpenGL, vr::ColorSpace_Gamma};
        const auto error = runtime_->compositor->Submit(side(i), &image);
        if (error == vr::VRCompositorError_DoNotHaveFocus) focused = false;
        else if (error != vr::VRCompositorError_None)
            throw std::runtime_error("SteamVR texture submission failed (" + std::to_string(int(error)) +
                                     "). Check SteamVR and the game's graphics adapter.");
    }
    glFlush();
    runtime_->submitted = focused;
    if (focused) runtime_->perf.submitted(rendered_);
    else runtime_->perf.poses(false, true);
}

void SteamVr::after_swap() {
    if (runtime_ && runtime_->submitted) {
        runtime_->submitted = false;
        runtime_->compositor->PostPresentHandoff();
        // Sample an already presented frame, outside the render deadline.
        if (seq_ % 15 == 0) {
            vr::Compositor_FrameTiming timing{};
            timing.m_nSize = sizeof(timing);
            if (runtime_->compositor->GetFrameTiming(&timing, 2)) {
                runtime_->perf.gpu(timing.m_flPreSubmitGpuMs, timing.m_flPostSubmitGpuMs);
                if (rendered_ || !comfort_.dynamic_resolution)
                    resolution_.sample(comfort_.dynamic_resolution,hz_,timing.m_flPreSubmitGpuMs+timing.m_flPostSubmitGpuMs);
            }
        }
    }
}

} // namespace dw4::game
