#include "vr_scene.hpp"
#include "vr_avatar.hpp"

#include "ghost_figures.hpp"
#include "gl_renderer.hpp"
#include "overhead_labels.hpp"
#include "presence_data.hpp"
#include "turning_figure.hpp"
#include "dw4/engine/actor.hpp"
#include "dw4/engine/engine.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/timed_run.hpp"
#include "dw4/igb_document.hpp"

#include <imgui.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <string>

namespace dw4::game {
namespace {
using namespace engine;
constexpr float pi = std::numbers::pi_v<float>;
Vec3f position(const Mat4& m) { return {m(3,0),m(3,1),m(3,2)}; }
Mat4 shift(Vec3f v) { return translation(v.x,v.y,v.z); }
Mat4 yaw(float r) { return quaternion_matrix(0, std::sin(r*.5f), 0, std::cos(r*.5f)); }

// Keep the package, its geometry and texture keys together for the session.
// Only equipped names from the weapon table can create an entry. A broken
// optional package leaves the game and its regular weapon display alone.
struct Examination {
    std::shared_ptr<const IgbDocument> source;
    SceneCache cache;
    std::vector<Node*> parts;

    void load(const Engine& game, const std::string& model) {
        if (!model.starts_with("w_") || model.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != std::string::npos) return;
        source = std::make_shared<const IgbDocument>(read_igb_document(game.resources().read("_common/" + model + ".igb")));
        const auto info = find_info(*source, "beWeaponInfo", model);
        if (!info) return;
        const auto geometry = info.list(7), joints = info.list(8);
        // Paired weapons usually share the same mesh. Show one complete hand
        // with all of its moving parts, including its own material animations.
        for (auto hand : {"RArm04", "LArm04"}) {
            for (std::size_t i = 0; i < std::min(geometry.size(), joints.size()); ++i) {
                if (!geometry[i] || !joints[i] || joints[i].str(2) != hand) continue;
                if (auto* part = cache.node(geometry[i])) {
                    check_nodes(part);
                    parts.push_back(part);
                }
            }
            if (!parts.empty()) break;
        }
    }

    void show(std::vector<DrawItem>& out, float units, double age, const Mat4& pose) {
        TraversalContext ctx;
        ctx.cache = &cache;
        ctx.time = std::int64_t(age * 1.e9);
        ctx.output = &out;
        for (auto* part : parts) traverse(part, ctx, Mat4{}, RenderState{}, ctx.time);
        Vec3f lo{1.e6f,1.e6f,1.e6f}, hi{-1.e6f,-1.e6f,-1.e6f};
        for (const auto& item : out) {
            if (!item.geometry) continue;
            check_texture(item);
            const auto a = item.geometry->bounds_min, b = item.geometry->bounds_max;
            for (float x : {a.x,b.x}) for (float y : {a.y,b.y}) for (float z : {a.z,b.z}) {
                const auto p = transform_point({x,y,z}, item.model);
                lo = {std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
                hi = {std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
            }
        }
        const float span = length(hi-lo);
        if (!(span > 1.e-5f && span < 1.e4f)) { out.clear(); return; }
        const float s = .53f * units / span;
        const auto transform = shift((lo+hi)*-.5f) * scaling(s,s,s) *
            quaternion_matrix(-.5f,0,0,.8660254f) * yaw(float(age)*.6f) * pose;
        for (auto& item : out) {
            item.model = item.model * transform;
            item.state.lighting = false;
            item.state.fog = false;
            item.owner = nullptr;
        }
    }
};

const GeometryData& pane() {
    static const auto rect = [] {
        GeometryData geo;
        geo.positions = {{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}};
        geo.indices = {0,1,2,2,3,0};
        geo.bounds_min = {-1,-1,0}; geo.bounds_max = {1,1,0};
        geo.valid = true;
        return geo;
    }();
    return rect;
}

// armor1 and armor2 have no model column in the game data. Represent the
// actual equipped item with a small two-sided electronic badge. The number
// of sockets comes from the core, the colour of the contacts from the board.
void equipment_badge(std::vector<DrawItem>& out, const ItemDevice& item, float units, const Mat4& pose) {
    static const auto bevel = [] {
        GeometryData geo;
        const Vec3f corners[]={{-.82f,-1,0},{.82f,-1,0},{1,-.82f,0},{1,.82f,0},
                               {.82f,1,0},{-.82f,1,0},{-1,.82f,0},{-1,-.82f,0}};
        for(float depth : {-1.f,1.f})
            for(const auto p:corners) geo.positions.push_back({p.x,p.y,depth});
        for(unsigned i=0;i<8;++i) {
            const auto j=(i+1)%8;
            geo.indices.insert(geo.indices.end(),{i,j,i+8,j,j+8,i+8});
            if (i>=1 && i<7) geo.indices.insert(geo.indices.end(),{0u,i+1,i,8u,i+8,i+9});
        }
        geo.bounds_min={-1,-1,-1};
        geo.bounds_max={1,1,1};
        geo.valid=true;
        return geo;
    }();
    const auto part=[&](float x,float y,float z,float w,float h,float d,Vec4f tint,float angle=0.f) {
        auto& draw=out.emplace_back();
        draw.geometry=&bevel;
        draw.model=scaling(w*units,h*units,d*units)*quaternion_matrix(0,0,std::sin(angle*.5f),std::cos(angle*.5f))*
                   translation(x*units,y*units,z*units)*pose;
        draw.state.texture_enabled=draw.state.lighting=draw.state.cull_enabled=false;
        draw.state.color=tint;
    };
    constexpr Vec4f ink{.04f,.09f,.18f,1}, steel{.37f,.54f,.73f,1}, white{.91f,.98f,1,1};
    constexpr Vec4f colours[]={{.22f,.79f,.95f,1},{.2f,.45f,1,1},{.24f,.94f,.57f,1},
                              {.98f,.84f,.25f,1},{1,.52f,.18f,1},{1,.34f,.78f,1}};
    const bool core=item.type==1;
    const auto tint=colours[core ? std::clamp(item.rank,0,5) : unsigned(item.record)%6u];
    part(0,0,0,.137f,.103f,.009f,steel);
    part(0,0,0,.131f,.097f,.011f,ink);
    part(0,.077f,0,.107f,.003f,.012f,tint);
    if (core) {
        part(0,.01f,0,.043f,.043f,.014f,tint,pi*.25f);
        part(0,.01f,0,.033f,.033f,.015f,ink,pi*.25f);
        part(0,.01f,0,.021f,.021f,.016f,white,pi*.25f);
        for(int i=0;i<5;++i) {
            const float x=float(i-2)*.036f;
            part(x,-.071f,0,.013f,.009f,.012f,i<item.rank?tint:steel);
            if (i>=item.rank) part(x,-.071f,0,.01f,.006f,.013f,ink);
        }
    } else {
        part(0,.009f,0,.041f,.041f,.014f,tint);
        part(0,.009f,0,.035f,.035f,.015f,ink);
        part(0,.009f,0,.014f,.014f,.016f,white);
        for(int i=-2;i<=2;++i) {
            for(float side : {-1.f,1.f}) part(.071f*side,.009f+.014f*i,0,.03f,.002f,.012f,tint);
            part(.037f*i,-.083f,0,.012f,.018f,.012f,{.97f,.74f,.26f,1});
        }
    }
}

void mirror_items(const std::vector<DrawItem>& raw, AddressMark owner, const Mat4& plane,
                  float height, std::vector<DrawItem>& out) {
    const auto reflect = vr_mirror_reflection(plane);
    if (!owner || !reflect) return;
    // Fit the reflection inside a shallow display case. A full-size
    // virtual image several metres behind the glass intersects the floor
    // and walls in narrow parts of the lobby, hiding feet or the weapon.
    Mat4 inv;
    if (!invert(plane, inv)) return;
    const auto fit = *reflect * inv * translation(0,-.84f*height,.94f*height) *
                     scaling(.31f,.31f,.31f) * translation(0,.84f*height,-.065f*height) * plane;
    const auto start = out.size();
    for (const auto& item : raw) {
        if (item.owner != owner || !item.geometry || item.state.projection || item.state.viewport) continue;
        auto& copy = out.emplace_back(item);
        copy.owner = nullptr;
        copy.model = item.model * fit;
        if (copy.state.cull_enabled && (copy.state.cull_mode==0 || copy.state.cull_mode==1))
            copy.state.cull_mode = 1 - copy.state.cull_mode;
    }
    if (out.size()==start) return;
    const auto panel = [&](float x,float y,float z,float w,float h,Vec4f tint) {
        auto& it=out.emplace_back();
        it.geometry=&pane();
        it.model=scaling(w*height,h*height,1)*translation(x*height,y*height,z*height)*plane;
        it.state.texture_enabled=it.state.lighting=it.state.cull_enabled=false;
        it.state.color=tint;
    };
    // The glass plane is at z=0 and the backing sits behind the figure.
    constexpr Vec4f edge{.17f,.78f,.98f,1};
    constexpr Vec4f rim{.05f,.19f,.32f,1};
    panel(0,.835f,-.35f,.614f,.61f,{.025f,.058f,.12f,1});
    for (float side:{-1.f,1.f}) {
        panel(.45f*side,.84f,0,.016f,.455f,rim);
        panel(.435f*side,.84f,.002f,.003f,.455f,edge);
        panel(0,.84f+side*.44f,0,.449f,.014f,rim);
        panel(0,.84f+side*.426f,.002f,.434f,.003f,edge);
    }
}
} // namespace

struct VrScene::State {
    VrCut clip{};
    bool first{}, body{}, mirror{};
    float units{}, height{}, dim{};
    Mat4 head{}, plane{};
    Vec3f previous{};
    std::uint64_t load{};
    int player{-1}, species{-1}, selection{-1}, shown{-1};
    std::string stage, banner, inspect_title;
    double time{}, last_move{}, start{}, evolution{-100}, boss{-100};
    std::map<std::string,std::unique_ptr<Examination>,std::less<>> packages;
    std::vector<DrawItem> rendered, extra;
};

VrScene::VrScene() : state_(std::make_unique<State>()) {}
VrScene::~VrScene() = default;
void VrScene::release_picture(bool drop_storage) {
    if (drop_storage) {
        release_list(state_->rendered);
        release_list(state_->extra);
    } else {
        state_->rendered.clear();
        state_->extra.clear();
    }
    state_->clip.owner = {};
    state_->clip.skin.meshes.clear();
}
void VrScene::inspect(bool active,int slot) { state_->selection = active && slot>=0 && slot<5 ? slot : -1; }
bool VrScene::tracked_body() const { return state_->body; }
const VrCut* VrScene::cut() const { return state_->first && state_->clip.owner ? &state_->clip : nullptr; }

void VrScene::prepare(engine::Engine& game,int slot,engine::PictureOverrides& picture,
                      const std::array<VrHand,2>& hands,float units,bool first,const VrComfort& cfg,double now,
                      bool preview_mirror) {
    auto& v=*state_;
    release_picture();
    v.first=first;
    v.body=false;
    v.inspect_title.clear();
    if (!picture.camera || slot<0 || slot>=4 || !invert(picture.camera->view,v.head)) return;
    const auto* sys=game.get<GameSystem>();
    const auto* models=game.get<ModelCtrlManager>();
    const auto* actor=models ? models->player(slot) : nullptr;
    if (!sys || !actor || !actor->node || !sys->players[slot].joined) return;
    const auto& player=sys->players[slot];
    const int species=player.stats.species;
    const auto origin=position(actor->node->matrix);
    v.units=std::clamp(units,4.f,16.f);
    v.height=std::clamp(form_label_height(species),8.f,16.f);
    const double dt=now-v.time;
    const bool fresh=v.load!=game.load_end_frame() || v.stage!=game.stage_name() || v.player!=slot;
    const bool moved=!fresh && length(origin-v.previous)>.005f;
    if (fresh || moved || game.own_window_open(slot) || game.own_scene_running(slot)) v.last_move=now;
    const bool resting=now-v.last_move>.45 && !fresh;
    const bool mirror=cfg.mirror && (preview_mirror || (resting && game.main_lobby())) && v.selection<0;
    if (mirror && !v.mirror) {
        auto forward=normalize(Vec3f{-v.head(2,0),0,-v.head(2,2)});
        if (dot(forward,forward)<.9f) forward={0,0,-1};
        const auto center=origin+forward*(.94f*v.height);
        if (!invert(look_at(center,center+forward,{0,1,0}),v.plane)) v.plane=shift(center);
    }
    v.mirror=mirror;
    // Neither a weapon held in front of the face nor its detached proxy
    // should cover the reflection or the enlarged item being inspected.
    const bool examining=mirror || v.selection>=0;
    v.body=first && (cfg.body || examining);
    v.clip.owner=actor->node;
    v.clip.eye=position(v.head);
    v.clip.radius=vr_head_clearance(v.height,v.units);
    v.clip.hide=!v.body || examining;
    if (!v.clip.hide) {
        if (auto* actions=game.get<ActionManager>()) {
            const auto* action=actions->find(player.digimon,slot);
            if (action && action->database)
                for (auto* node:action->actors)
                    if (node) v.clip.skin.add(action->database->skeleton(),*node);
        }
    }
    if (first && (v.body || mirror || cfg.spectator)) {
        // Restore only the local camera's exclusions. Equipment hidden by
        // the current animation/gesture remains hidden in every pass.
        std::erase(picture.eye_hidden,actor->node);
        std::vector<const Node*> parts;
        if (const auto* weapons=game.get<WeaponManager>()) weapons->picture_parts(slot,parts);
        for (auto* part:parts) std::erase(picture.eye_hidden,part);
    }
    if (fresh) {
        v.boss=v.evolution=-100;
        v.shown=-1;
        v.dim=0;
        v.stage=game.stage_name();
        v.load=game.load_end_frame();
        v.player=slot;
        v.banner.clear();
    } else if (cfg.evolution_effects && v.species>=0 && v.species!=species) {
        v.evolution=now;
        const auto* info=form_by_species(species);
        v.banner=info ? info->name : "Digivolution";
    }
    if (!cfg.evolution_effects) v.evolution=-100;
    if (!cfg.boss_intro) v.boss=-100;
    if (cfg.boss_intro && v.boss<0 && now-v.evolution>2.) {
        for (const auto& arena:timed::story) {
            if (arena.stage!=v.stage) continue;
            const auto found=std::find_if(models->rams().begin(),models->rams().end(),[&](const auto& ram) {
                return ram->generated && ram->node && ram->info_name==arena.model && ram->hp>0;
            });
            if (found!=models->rams().end()) {
                v.boss=now;
                v.banner=arena.name;
            }
            break;
        }
    }
    const float speed=dt>0 && dt<.25 && !fresh ? length(origin-v.previous)/float(dt)/v.units : 0;
    const float turn=cfg.turn==VrTurn::smooth && hands[1].tracked ? std::abs(hands[1].stick_x) : 0.f;
    const float target=std::clamp(std::max(speed*.45f,turn)-.08f,0.f,.85f);
    const float smoothing=float(std::clamp(dt,0.,.1))*(target>v.dim?10.f:4.f);
    v.dim=cfg.vignette ? std::lerp(v.dim,target,smoothing) : 0.f;
    v.previous=origin;
    v.time=now;
    v.species=species;
    if (v.selection!=v.shown) { v.shown=v.selection; v.start=now; }
    if (v.shown<0) return;
    const auto& right=hands[cfg.left_handed?0:1];
    // The hand turns the item, but its centre remains at reading
    // distance even if the player reaches towards the headset.
    Mat4 orient=v.head;
    if (right.tracked && first) orient=right.pose;
    const auto focus=transform_point({0,.035f*v.units,-.74f*v.units},v.head);
    orient(3,0)=focus.x; orient(3,1)=focus.y; orient(3,2)=focus.z;
    if (v.shown>=3) {
        const auto& sockets=v.shown==3 ? player.main_slot : player.sub_slot;
        const auto* item=sockets.empty() ? nullptr : player.device(sockets.front());
        if (!item || item->type!=v.shown-2) return;
        equipment_badge(v.extra,*item,v.units,orient);
        return;
    }
    if (std::size_t(v.shown)>=player.power_socket.size()) return;
    const auto* weapon=player.device(player.power_socket[v.shown]);
    const auto* db=game.get<DatabaseManager>();
    if (!db || !weapon || weapon->type!=0) return;
    const std::string model(db->text("weapon",weapon->record,"MODEL"));
    const auto [it,new_model]=v.packages.try_emplace(model);
    try {
        if (new_model) {
            it->second=std::make_unique<Examination>();
            it->second->load(game,model);
        }
        if (it->second) {
            it->second->show(v.extra,v.units,std::max(0.,now-v.start),orient);
        }
    } catch (const std::exception&) {
        v.extra.clear();
        if (it->second) it->second->parts.clear();
    }
    if (v.extra.empty()) v.inspect_title="Preview unavailable";
}

const std::vector<engine::DrawItem>& VrScene::compose(const std::vector<engine::DrawItem>& raw) {
    auto& v=*state_;
    if (v.mirror) mirror_items(raw,v.clip.owner,v.plane,v.height,v.extra);
    if (v.extra.empty()) return raw;
    const auto at=ghost_insert_points(raw);
    v.rendered.clear();
    v.rendered.reserve(raw.size()+v.extra.size());
    for (std::size_t i=0;i<=raw.size();++i) {
        if (i==at.opaque) for (const auto& d:v.extra) if (!d.state.blend_enabled) v.rendered.push_back(d);
        if (i==at.blended) for (const auto& d:v.extra) if (d.state.blend_enabled) v.rendered.push_back(d);
        if (i<raw.size()) v.rendered.push_back(raw[i]);
    }
    return v.rendered;
}
void VrScene::overlay(const engine::FrameCamera& eye, int width, int height, const engine::Mat4& eye_to_head, ImFont* font) const {
    const auto& v=*state_;
    const float flash=float(v.time-v.evolution);
    const float entry=float(v.time-v.boss);
    const bool evolution=flash>=0.f && flash<1.8f;
    const bool boss=entry>=0.f && entry<2.5f;
    const bool item=!v.inspect_title.empty();
    if ((!item && !evolution && !boss && v.dim<.005f) || width<1 || height<1 ||
        !ImGui::GetCurrentContext() || !ImGui::GetFrameCount()) return;
    if (!font) font=ImGui::GetFont();
    if (!font) return;
    const float x=.5f*width*(1.f-eye.projection(2,0));
    const float y=.5f*height*(1.f+eye.projection(2,1));
    const float scale=.5f*height*eye.projection(1,1);
    if (!(scale>0.f)) return;
    ImDrawList list(ImGui::GetDrawListSharedData());
    auto* atlas=font->OwnerAtlas;
    for (int attempt=0;attempt<2;++attempt) {
        auto* texture=atlas->TexData;
        list._ResetForNewFrame();
        list.PushTexture(atlas->TexRef);
        list.PushClipRect({0,0},{float(width),float(height)});
        if (v.dim>=.005f) {
            // A single annulus with interpolated opacity. Keep it centred
            // on each lens's optical axis, with no parallax for the mask.
            constexpr int n=64;
            const auto idx=ImDrawIdx(list._VtxCurrentIdx);
            const auto uv=ImGui::GetFontTexUvWhitePixel();
            const float size=std::min(width,height)*.5f;
            const float r=size*(.81f-.32f*v.dim);
            list.PrimReserve(n*12,n*3);
            for(int i=0;i<n;++i) {
                const float a=2*pi*float(i)/n;
                for(int j=0;j<3;++j) {
                    const float radius=j==0 ? r : j==1 ? r+size*.45f : 2.4f*size;
                    const auto alpha=j==0 ? 0 : int((j==1 ? 194 : 252)*v.dim);
                    list.PrimWriteVtx({x+radius*std::cos(a),y+radius*std::sin(a)},uv,IM_COL32(0,0,0,alpha));
                }
                for(int j=0;j<2;++j) {
                    const auto a0=idx+i*3+j, b0=idx+((i+1)%n)*3+j;
                    for(int t : {a0,b0,a0+1,a0+1,b0,b0+1}) list.PrimWriteIdx(ImDrawIdx(t));
                }
            }
        }
        if (item || evolution || boss) {
            const auto& text=item ? v.inspect_title : v.banner;
            const float t=item ? .5f : evolution ? flash/1.8f : entry/2.5f;
            const float fade=std::clamp(std::min(t*10.f,(1.f-t)*5.f),0.f,1.f);
            const float cx=x-.5f*width*eye.projection(0,0)*eye_to_head(3,0)/(item?.74f:2.f);
            const float cy=item ? y : y-scale*.30f;
            const float sz=std::max(14.f,scale*(item?.044f:.063f));
            const auto measure=font->CalcTextSizeA(sz,10000,0,text.c_str());
            const float half=measure.x*.5f+.67f*sz;
            const auto tint=boss && !evolution && !item ? IM_COL32(255,179,73,int(255*fade)) : IM_COL32(83,233,251,int(255*fade));
            if (evolution && !item) {
                for(int i=0;i<32;++i) {
                    const float angle=2*pi*i/32.f+t*.38f;
                    const float r=scale*(.29f+.64f*t+.03f*(i%4));
                    const ImVec2 p{cx+r*std::cos(angle),y+r*std::sin(angle)};
                    const float side=sz*(.085f+.04f*(i%3));
                    list.AddQuadFilled({p.x,p.y-side},{p.x+side,p.y},{p.x,p.y+side},{p.x-side,p.y},tint);
                }
            }
            list.AddRectFilled({cx-half,cy-.84f*sz},{cx+half,cy+.84f*sz},IM_COL32(6,19,40,int(211*fade)),sz*.28f);
            list.AddLine({cx-half+sz*.4f,cy+.84f*sz},{cx+half-sz*.4f,cy+.84f*sz},tint,std::max(1.f,sz*.054f));
            list.AddText(font,sz,{cx-.5f*measure.x,cy-.5f*measure.y},IM_COL32(245,253,255,int(255*fade)),text.c_str());
        }
        list.PopClipRect();
        list.PopTexture();
        if (list.IdxBuffer.empty()) return;
        if (texture!=atlas->TexData) continue;
        if (texture->Status==ImTextureStatus_WantCreate || texture->Status==ImTextureStatus_WantUpdates)
            ImGui_ImplOpenGL3_UpdateTexture(texture);
        if (texture->Status!=ImTextureStatus_OK) return;
        ImDrawData data;
        data.Valid=true;
        data.DisplaySize={float(width),float(height)};
        data.FramebufferScale={1.f,1.f};
        data.AddDrawList(&list);
        ImGui_ImplOpenGL3_RenderDrawData(&data);
        return;
    }
}
} // namespace dw4::game
