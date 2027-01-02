#pragma once

#include "vr_controls.hpp"
#include "vr_training.hpp"
#include "vr_wrist.hpp"
#include <string>
#include <vector>

struct ImDrawList;
namespace dw4::engine { class Engine; }
struct ImFont;
namespace dw4::game {
namespace online { class OnlineLobby; class Session; }
class GlobalMap;
class VrDevice {
    enum class Tab { none, status, bag, map, quests, friends, mail, party, inspect, practice, count };
    Tab tab_ = Tab::none;
    VrTraining practice_;
    std::vector<std::string> lines_;
    int page_ = 0, selected_ = 0;
    bool edge_ = false, centered_ = false, cooling_ = false, practiced_ = false;
    bool has_prompt_ = false, technique_ = false, gesture_ = false;
    float zoom_ = 1.f;
    std::string stage_, hint_;
    void close();
public:
    void preview(int tab, int item) {
        if (tab > 0 && tab < int(Tab::count)) { tab_=Tab(tab); selected_=item; }
    }
    bool open() const { return tab_ != Tab::none; }
    bool mail_open() const { return tab_ == Tab::mail; }
    bool map_open() const { return tab_ == Tab::map; }
    int inspect() const { return tab_ == Tab::inspect ? selected_ : -1; }
    bool can_interact() const { return has_prompt_; }
    bool technique() const { return technique_; }
    bool update(engine::Engine& game, int slot, VrPlace place, double now, VrComfort& cfg,
                const std::array<VrHand,2>& hands, const engine::Mat4& head, const std::array<VrWrist,2>& watches,
                online::OnlineLobby* lobby, online::Session* session, bool& changed);
    void draw(ImDrawList& list, ImFont* font, const engine::FrameCamera& eye, const engine::Mat4& eye_to_head,
              int width, int height, const GlobalMap* map) const;
};
}
