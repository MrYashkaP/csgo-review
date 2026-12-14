#include "skeet/menu/theme.hpp"
#include "skeet/menu/preview_mesh.hpp"
#include "skeet/menu/visual_preview.hpp"
#include <algorithm>
#include <array>
namespace skeet::ui {
namespace {
bool enabled(const BoundMenuControls& menu,std::uint32_t hash){auto* w=menu.find(hash);return w && w->kind==3 && static_cast<Checkbox*>(w)->value && *static_cast<Checkbox*>(w)->value!=0;}
std::uint32_t color(const BoundMenuControls& menu,std::uint32_t hash,std::uint32_t fallback){auto* w=menu.find(hash);return w && w->kind==12 && static_cast<ColorPicker*>(w)->value?*static_cast<ColorPicker*>(w)->value:fallback;}
std::uint32_t material(const BoundMenuControls& menu,std::uint32_t hash){auto* w=menu.find(hash);return w && w->kind==4 && static_cast<ComboBox*>(w)->value?*static_cast<ComboBox*>(w)->value:0;}
constexpr std::array<std::u16string_view,3> names{u"Local player",u"Teammates",u"Enemies"};
bool inside(Rectangle r,Point p){return p.x>=r.x && p.y>=r.y && p.x<r.x+r.width && p.y<r.y+r.height;}
}
VisualPreviewState visual_preview_state(const BoundMenuControls& esp,const BoundMenuControls& models,PreviewTarget target){
 VisualPreviewState s;const bool local=target==PreviewTarget::local,team=target==PreviewTarget::teammate;
 s.esp=!local && (!team || enabled(esp,0x45D9D2AC));
 s.box=s.esp && enabled(esp,0xCFF9EBAD);s.health=s.esp && enabled(esp,0x49733D3C);s.name=s.esp && enabled(esp,0xA1C152A1);
 s.skeleton=s.esp && enabled(esp,0x523E4B35);s.ammo=s.esp && enabled(esp,0x43F02F68);s.weapon=s.esp && (enabled(esp,0xBB3FDF6A)||enabled(esp,0x6A874B2C));
 s.flags=s.esp && enabled(esp,0x084A8B33);s.distance=s.esp && enabled(esp,0x0F6D81D5);s.money=s.esp && enabled(esp,0x53970838);s.glow=s.esp && enabled(esp,0xB1D008B7);
 s.box_color=color(esp,0x4D243E0D,s.box_color);s.health_color=color(esp,0xD2E84B64,s.health_color);s.name_color=color(esp,0x25FEB6C1,s.name_color);
 s.skeleton_color=color(esp,0x0E995F95,s.skeleton_color);s.ammo_color=color(esp,0x8BEC37F4,s.ammo_color);s.weapon_color=color(esp,0x00F64778,s.weapon_color);s.glow_color=color(esp,0xECE872CB,s.glow_color);
 s.chams=enabled(models,local?0x6670DB4D:team?0x1570AF7C:0xC51E0D3D);
 s.model_color=color(models,local?0x9201E7ED:team?0x2CEFC91C:0xFE06341D,s.model_color);
 s.material=material(models,local?0x3B28B0E5:team?0xE85380FA:0x044F7095);
 s.behind=!local && enabled(models,team?0x57BF65EC:0xF6B67DE5);s.behind_color=color(models,team?0x04AD8938:0xD4699245,s.behind_color);
 s.fake=local && enabled(models,0x96DB2E1C);s.fake_color=color(models,0xA98CEAE8,s.fake_color);return s;
}
void VisualPreview::render(MenuWindow& main,RenderQueue& q,std::uint32_t accent,Point viewport){
 if(main.navigation.active_tab!=tab_){bounds_={};dropdown_=rotating_=false;return;}
 scale_=std::clamp(main.input.scale,0.5f,3.f);const auto px=[&](int n){return int(float(n)*scale_);};
 bounds_=workspace_dock_bounds({main.position.x,main.position.y,main.geometry.size.x,main.geometry.size.y},viewport,px(380),scale_);
 if(!bounds_.width){dropdown_=false;q.text(main.position.x,main.position.y-20,theme::text,0,main.geometry.size.x,u"Visual preview: move the menu to leave room beside it.");return;}
 auto saved=q.get_bounds();bool reset=q.is_bounds_reset();q.reset_bounds(true);q.set_bounds({bounds_.x,bounds_.y,bounds_.width,bounds_.height});
 const auto rect=[&](int x,int y,int w,int h,std::uint32_t c){q.rectangle({bounds_.x+px(x),bounds_.y+px(y),px(w),px(h),c});};
 const auto text=[&](int x,int y,std::u16string_view v,std::uint32_t c=theme::text){q.text(bounds_.x+px(x),bounds_.y+px(y),c,0,px(360-x),v);};
 const auto line=[&](int x,int y,int a,int b,std::uint32_t c){q.line({bounds_.x+px(x),bounds_.y+px(y),bounds_.x+px(a),bounds_.y+px(b),c});};
 const auto outline=[&](int x,int y,int w,int h,std::uint32_t c){q.rectangle_outline({bounds_.x+px(x),bounds_.y+px(y),px(w),px(h),c},std::max(1,px(1)));};
 rect(0,0,380,int(bounds_.height/scale_),theme::canvas);outline(0,0,380,int(bounds_.height/scale_),theme::border);rect(1,1,378,2,accent);
 text(12,12,u"VISUAL PREVIEW",accent);text(12,37,u"Preview target");rect(12,57,356,27,theme::panel);outline(12,57,356,27,dropdown_?accent:theme::border);text(21,64,names[unsigned(selected_)]);text(346,64,dropdown_?u"-":u"v");
 text(12,96,u"3D character / drag to rotate",theme::muted);
 const auto s=visual_preview_state(esp_,models_,selected_);
 const auto* mesh=character_preview_mesh(selected_==PreviewTarget::enemy);
 if(s.glow)outline(115,136,150,255,s.glow_color);
 if(mesh){
  const Point feet{bounds_.x+px(190),bounds_.y+px(385)};
  if(s.fake)draw_preview_mesh(q,*mesh,{feet.x+px(24),feet.y},float(px(244)),yaw_+40.f,s.fake_color,s.material,true);
  draw_preview_mesh(q,*mesh,feet,float(px(244)),yaw_,s.model_color,s.material,s.chams);
 }else text(90,255,u"Character model assets missing",0xff999999);
 if(s.skeleton){const auto c=s.skeleton_color;line(190,162,190,274,c);line(190,198,149,200,c);line(149,200,149,277,c);line(190,198,231,200,c);line(231,200,231,277,c);line(190,274,175,305,c);line(175,305,175,380,c);line(190,274,205,305,c);line(205,305,205,380,c);}
 if(s.box){outline(130,133,120,258,0xff000000);outline(131,134,118,256,s.box_color);}
 if(s.name)text(147,115,names[unsigned(selected_)],s.name_color);
 if(s.health){rect(122,134,5,256,0xff000000);rect(123,135,3,254,s.health_color);text(96,140,u"100",s.health_color);}
 if(s.flags)text(259,153,u"ARMOR");if(s.money)text(259,173,u"$8000");
 if(s.ammo){rect(131,397,118,5,0xff000000);rect(132,398,88,3,s.ammo_color);}
 if(s.weapon)text(165,410,u"SSG 08",s.weapon_color);if(s.distance)text(171,430,u"25 m");
 const int footer=std::max(450,int(bounds_.height/scale_)-102);
 text(12,footer,s.chams?u"Visible chams: enabled":u"Visible chams: off",s.chams?accent:0xff999999);
 if(s.chams){constexpr std::array<std::u16string_view,7> mats{u"Default",u"Solid",u"Shaded",u"Metallic",u"Glow",u"Bubble",u"Original"};text(12,footer+19,s.material<mats.size()?mats[s.material]:u"Custom material");}
 if(s.behind){rect(205,footer,12,12,s.behind_color);text(224,footer,u"Behind wall");}
 if(s.fake)text(205,footer+19,u"Fake chams",s.fake_color);
 text(12,footer+43,selected_==PreviewTarget::local?u"Local: SAS preview model":s.esp?u"ESP labels use sample data":u"Teammate ESP is disabled",0xff999999);
 text(12,footer+62,u"Preview shading; game shaders may differ.",theme::muted);
 if(dropdown_)for(unsigned i=0;i<names.size();++i){rect(12,86+int(i)*27,356,27,i==unsigned(selected_)?theme::raised:theme::panel);text(21,93+int(i)*27,names[i],i==unsigned(selected_)?accent:theme::text);}
 q.set_bounds(saved);q.reset_bounds(reset);
}
bool VisualPreview::dispatch(MenuWindow& main,WindowMessage& message){
 if(main.navigation.active_tab!=tab_ || !bounds_.width)return false;
 auto& m=message.input;
 if(dropdown_ && m.message==0x100){if(m.parameter==27){dropdown_=false;return true;}if(m.parameter==38 || m.parameter==40){selected_=PreviewTarget((unsigned(selected_)+(m.parameter==40?1:2))%3);return true;}if(m.parameter==13){dropdown_=false;return true;}}
 if(m.message<0x200 || m.message>0x209)return false;
 Point p{int(std::int16_t(m.key_data & 0xffff)),int(std::int16_t((m.key_data>>16)&0xffff))};
 if(rotating_){if(m.message==0x202){rotating_=false;return true;}if(m.message==0x200){yaw_+=float(p.x-drag_x_)/scale_;if(yaw_>180)yaw_-=360;if(yaw_<-180)yaw_+=360;drag_x_=p.x;return true;}}
 // Coordinates are client-local just like the main menu's mouse messages.
 if(!inside(bounds_,p)){if(m.message==0x201)dropdown_=false;return false;}
 const int x=int((p.x-bounds_.x)/scale_),y=int((p.y-bounds_.y)/scale_);
 if(m.message==0x201){if(x>=12 && x<368 && y>=57 && y<84)dropdown_=!dropdown_;else if(dropdown_ && x>=12 && x<368 && y>=86 && y<167){selected_=PreviewTarget((y-86)/27);dropdown_=false;}else {dropdown_=false;if(y>=115 && y<405){rotating_=true;drag_x_=p.x;}}}
 return true;
}
}
