#pragma once
#include "skeet/menu/lua_workspace.hpp"
#include "skeet/client_menu.hpp"
namespace skeet::ui {
enum class PreviewTarget : unsigned { local, teammate, enemy };
struct VisualPreviewState {
 bool esp=false, box=false, health=false, name=false, skeleton=false, ammo=false, weapon=false, flags=false, distance=false, money=false, glow=false;
 bool chams=false, behind=false, fake=false;
 std::uint32_t model_color=0xff777777, behind_color=0xff777777, fake_color=0xff777777;
 std::uint32_t box_color=0xffffffff, health_color=0xff62d06c, name_color=0xffffffff, skeleton_color=0xffffffff, ammo_color=0xffffffff, weapon_color=0xffffffff, glow_color=0xffffffff;
 std::uint32_t material=0;
};
VisualPreviewState visual_preview_state(const BoundMenuControls&,const BoundMenuControls&,PreviewTarget);
class VisualPreview final : public MenuCompanion {
public:
 VisualPreview(const BoundMenuControls& esp,const BoundMenuControls& models,std::uint32_t tab):esp_(esp),models_(models),tab_(tab){}
 PreviewTarget target() const noexcept{return selected_;}
 void draw(MenuWindow& w,RenderQueue& q,std::uint32_t accent) override{render(w,q,accent,q.screen());}
 void render(MenuWindow&,RenderQueue&,std::uint32_t,Point);
 bool dispatch(MenuWindow&,WindowMessage&) override;
private:
 const BoundMenuControls& esp_;const BoundMenuControls& models_;std::uint32_t tab_;
 PreviewTarget selected_=PreviewTarget::enemy;Rectangle bounds_{};float scale_=1;bool dropdown_=false;bool rotating_=false;int drag_x_=0;float yaw_=-20.f;
};
// The root owns both panels; each panel gates drawing and input by its parent tab.
class CompanionPanels final : public MenuCompanion {
public:
 CompanionPanels(MenuCompanion& a,MenuCompanion& b):first_(a),second_(b){}
 void draw(MenuWindow& w,RenderQueue& q,std::uint32_t c) override{first_.draw(w,q,c);second_.draw(w,q,c);}
 bool dispatch(MenuWindow& w,WindowMessage& m) override{return first_.dispatch(w,m)||second_.dispatch(w,m);}
private:MenuCompanion& first_;MenuCompanion& second_;
};
}
