#include "vr_device.hpp"
#include "vr_interaction.hpp"
#include "global_map.hpp"
#include "online/lobby.hpp"
#include "online/session.hpp"
#include "dw4/engine/managers.hpp"
#include <imgui.h>
#include <algorithm>

namespace dw4::game {
namespace {
// Console item glyphs are pictures in the native font.
std::string plain_item(std::string name) {
    name=engine::game_text_utf8(name);
    for (const char* icon : {"\u2208", "\u220b", "\u2228", "\u2227"})
        if (name.starts_with(icon)) name.erase(0,std::string_view(icon).size());
    constexpr std::pair<std::string_view, std::string_view> elements[] = {
        {"\u2282","Fire "},{"\u2283","Ice "},{"\u222a","Thunder "},{"\u2229","Dark "}};
    for (const auto& [mark,element] : elements)
        if (name.starts_with(mark)) name.replace(0,mark.size(),element);
    return name;
}
constexpr const char* tabs[] = {"","Status","Inventory","Map","Quests","Friends","Mail","Party","Inspect","Training"};
std::string value(const char* label, int v) { return std::string(label) + "  " + std::to_string(v); }
}
void VrDevice::close() {
    tab_ = Tab::none;
    page_ = selected_ = 0;
    practiced_ = false;
    practice_.reset();
    lines_.clear();
    zoom_ = 1.f;
}

bool VrDevice::update(engine::Engine& game, int slot, VrPlace place, double now, VrComfort& cfg,
                      const std::array<VrHand,2>& hands, const engine::Mat4& head, const std::array<VrWrist,2>& watches,
                      online::OnlineLobby* lobby, online::Session* session, bool& changed) {
    auto* system = game.get<engine::GameSystem>();
    auto* db = game.get<engine::DatabaseManager>();
    auto* panels = game.get<engine::PanelManager>();
    const bool walking = place == VrPlace::lobby || place == VrPlace::field;
    // The native panel owns browsing and confirmation. A deliberate cast
    // gesture is available only while its technique list is browsable.
    technique_ = place == VrPlace::quick && panels && slot>=0 && slot<4 && panels->quick_panel_kind(slot)==0;
    const bool allowed = system && db && slot>=0 && slot<4 && walking;
    if (game.stage_name() != stage_) {
        stage_ = game.stage_name();
        close();
        edge_ = true;
    }
    const auto& left = hands[0];
    const auto& right = hands[1];
    const bool confirm = right.connected && (right.primary || right.trigger > .55f);
    const bool cancel = right.connected && right.secondary;
    const bool alt = left.connected && left.primary;
    const bool fresh = !edge_ && (confirm || cancel || alt);
    edge_ = confirm || cancel || alt;
    has_prompt_ = allowed && cfg.environment_gestures && vr_can_interact(game, slot);
    if (!allowed || !cfg.digivice || !right.connected) {
        if (open()) close();
        cooling_=false;
        return false;
    }
    if (cooling_) { cooling_=edge_; return true; }
    bool enter=false;
    const bool stretch=cfg.wrist_map && watches[1].visible && left.tracked && right.tracked &&
                        left.grip>.65f && right.grip>.65f;
    if (!open()) {
        // A watch alone must never open a menu or consume an ordinary swing.
        if (stretch || (fresh && alt && (watches[0].visible || watches[1].visible))) {
            tab_=(stretch || (!watches[0].visible && watches[1].visible)) ? Tab::map : Tab::status;
            enter=true; centered_=false;
        } else return false;
    }
    if (fresh && cancel) { close(); cooling_=true; return true; }
    const float x=right.stick_x, y=right.stick_y;
    const bool horizontal=std::abs(x)>std::abs(y);
    int vertical=0;
    if (std::hypot(x,y)<.28f) centered_=true;
    else if (centered_ && std::max(std::abs(x),std::abs(y))>.65f) {
        centered_=false;
        if (horizontal) {
            const int count=int(Tab::count)-1;
            tab_=Tab(1+(int(tab_)-1+(x>0?1:count-1))%count);
            practice_.reset(); practiced_=false;
            selected_=page_=0; enter=true;
        } else vertical=y>0?-1:1;
    }
    // Touch the opposite wrist to advance a page. A quick touch must
    // be released before another page can be selected.
    const float gap = engine::length(engine::transform_point({},left.pose)-engine::transform_point({},right.pose));
    if (left.tracked && right.tracked && gap>.23f) gesture_=true;
    if (gesture_ && !enter && left.tracked && right.tracked && gap<.115f && tab_!=Tab::practice && !(left.grip>.6f && right.grip>.6f)) {
        gesture_=false; enter=true; tab_=Tab(1+int(tab_)%(int(Tab::count)-1)); page_=selected_=0;
    }
    const auto& p=system->players[slot];
    const auto& s=p.stats;
    lines_.clear(); hint_.clear();
    const bool press=fresh && confirm && !enter;
    if (tab_==Tab::status) {
        lines_={value("Level",s.fight_level()),value("HP",p.hp)+" / "+std::to_string(p.max_hp),
                value("MP",p.mp)+" / "+std::to_string(p.max_mp), value("STR",s.tsuyosa)+"    "+value("DEF",s.mamori),
                value("WIS",s.kashikosa)+"    "+value("SPI",s.seishin),value("DEX",s.subayasa)};
    } else if (tab_==Tab::bag) {
        for (const auto& item:p.devices) {
            if(item.type<0 || item.type>3 || item.record<0) continue;
            const char* table[]={"weapon","armor1","armor2","chip"};
            const auto name=plain_item(db->text(table[item.type],item.record,"NAME"));
            if (!name.empty()) lines_.push_back(std::string(item.flag?"* ":"  ")+name);
        }
        for(const auto& item:p.disks) if(item.count>0) lines_.push_back(plain_item(db->text("conItem",item.record,"NAME"))+"   x"+std::to_string(item.count));
    } else if (tab_==Tab::map) {
        if(left.tracked && right.tracked && left.grip>.6f && right.grip>.6f) zoom_=std::clamp(gap*2.f,.6f,1.4f);
        else zoom_=std::clamp(zoom_-.1f*vertical,.6f,1.4f);
        hint_="Grip with both hands and spread to zoom";
    } else if (tab_==Tab::inspect) {
        selected_=(selected_+5+vertical+int(press))%5;
        const int type = selected_<3 ? 0 : selected_-2;
        const auto& sockets = type==1 ? p.main_slot : type==2 ? p.sub_slot : p.power_socket;
        const auto index = type ? 0u : unsigned(selected_);
        const auto* item = index < sockets.size() ? p.device(sockets[index]) : nullptr;
        hint_ = type==0 ? "Empty weapon slot" : type==1 ? "No Core equipped" : "No Board equipped";
        if (item && item->type==type && item->record>=0) {
            const char* table = type==1 ? "armor1" : type==2 ? "armor2" : "weapon";
            const std::string field = type==1 ? "MAMORI" : type==2 ? db->text(table,item->record,"SHUSEINOURYOKU") : "TSUYOSA";
            const auto amount = db->number(table,item->record,field);
            hint_=plain_item(db->text(table,item->record,"NAME"));
            if (amount) hint_+="   "+value(type==0 ? "ATK" : type==1 ? "DEF" : "Bonus",*amount+item->value);
        }
    } else if (tab_==Tab::practice) {
        if(place!=VrPlace::lobby) lines_.push_back("Practice in Home Server.");
        else {
            if (!practiced_) practice_.update(hands,head,now);
            if (press && !practiced_ && practice_.calibrate(cfg)) changed=practiced_=true;
            if (fresh && alt && !enter) { practice_.reset(); practiced_=false; }
            lines_={"Extend your arm, then swing.",
                value("Reach (cm)",practice_.reach_cm),value("Swing (cm)",practice_.swing_cm),
                value("Speed (cm/s)",practice_.speed_cm_s),value("Angle (deg)",practice_.angle_deg),
                value("Duration (ms)",practice_.duration_ms)};
            hint_=practiced_?"Applied. X to repeat.":practice_.ready()?"A to apply   /   X to repeat":"Waiting for a stroke";
        }
    } else if (!session || !lobby) lines_.push_back("Join DW4 Online to use this page.");
    else if (tab_==Tab::quests) {
        if ((enter || press) && lobby->can_refresh_quests()) lobby->refresh_quests();
        if(lobby->quests()) for(const auto& q:lobby->quests()->quests)
            lines_.push_back((q.weekly?"W  ":"D  ")+q.title+"   "+std::to_string(q.progress)+"/"+std::to_string(q.goal));
        hint_=lobby->quest_error().empty() ? "A   Refresh" : lobby->quest_error();
    } else if (tab_==Tab::friends) {
        if ((enter || press) && lobby->can_refresh_friends()) lobby->refresh_friends();
        if (lobby->friends()) for(const auto& f:lobby->friends()->players) lines_.push_back((f.online?"+  ":"-  ")+f.name);
        hint_=lobby->friends_error().empty() ? "A   Refresh" : lobby->friends_error();
    } else if (tab_==Tab::mail) {
        if (press) lobby->toggle_mail(true);
        lines_=lobby->mail_preview(true);
        hint_=lobby->test_account() ? "Mail is unavailable on test accounts" : "A   Show or hide private mail";
        if (lines_.empty() && !lobby->test_account()) lines_={"Private preview", "Also visible on a mirrored display."};
    } else if (tab_==Tab::party) {
        if (const auto* invite=session->party_invite(now)) {
            lines_.push_back(online::Session::party_invite_text(*invite));
            lines_.push_back("A   Accept     X   Decline");
            if(!enter && fresh && (confirm||alt)) session->party_answer(confirm,now);
        } else lines_.push_back(session->in_party()?"Party joined":"No open invitations");
    }
    page_=std::clamp(page_+vertical,0,std::max(0,int(lines_.size())-6));
    return true;
}

void VrDevice::draw(ImDrawList& list, ImFont* font,const engine::FrameCamera& eye,const engine::Mat4& eye_to_head,
                    int width,int height,const GlobalMap* map) const {
    if (!open() || !font) return;
    const auto& p=eye.projection;
    const float x=width*.5f*(1.f-p(2,0)-eye_to_head(3,0)*p(0,0)/1.20f);
    const float y=height*.5f*(1.f+p(2,1));
    const float w=std::min(width*.87f,width*p(0,0)*.72f), h=w*.73f;
    const ImU32 white=IM_COL32(241,249,255,255), aqua=IM_COL32(86,239,254,255), muted=IM_COL32(165,191,224,255);
    const ImU32 bg=IM_COL32(6,16,36,239), edge=IM_COL32(36,123,185,240);
    const auto text=[&](float cx,float cy,float size,ImU32 colour,const std::string& str,float max){
        if(str.empty()) return;
        const float ideal=font->CalcTextSizeA(size,1e6f,0,str.c_str()).x;
        size*=std::min(1.f,max/std::max(ideal,1.f));
        const float length=font->CalcTextSizeA(size,1e6f,0,str.c_str()).x;
        list.AddText(font,size,{cx-length*.5f,cy-size*.5f},colour,str.c_str());
    };
    const bool clear=map_open()||inspect()>=0;
    if(map_open() && map) map->draw_vr_table(list,eye,eye_to_head,float(width),float(height),zoom_);
    const float l=x-w*.5f,t=y-h*.5f;
    if(!clear) {
        list.AddRectFilled({l,t},{l+w,t+h},bg,w*.036f);
        list.AddRect({l,t},{l+w,t+h},edge,w*.036f,0,2.f);
    }
    list.AddRectFilled({l,t},{l+w,t+.165f*h},IM_COL32(9,43,76,254),w*.023f);
    text(x,t+h*.081f,w*.049f,aqua,std::string("<   ")+tabs[int(tab_)]+"   >",w*.8f);
    if(map_open() && !map) text(x,y,w*.035f,white,"Enable Global minimap to see the terrain",w*.86f);
    for(int i=0;i<6 && i+page_<int(lines_.size());++i)
        text(x,t+(i*.101f+.245f)*h,w*.038f,white,lines_[i+page_],w*.89f);
    if(lines_.empty()&&!clear) text(x,y,.04f*w,muted,"No entries",.65f*w);
    list.AddRectFilled({l,t+h*.83f},{l+w,t+h},bg,w*.018f);
    text(x,t+h*.875f,.033f*w,aqua,hint_.empty()?"Right stick to browse":hint_,w*.89f);
    text(x,t+h*.945f,.028f*w,muted,"Left / Right   Page      B   Close",w*.85f);
}
} // namespace dw4::game
