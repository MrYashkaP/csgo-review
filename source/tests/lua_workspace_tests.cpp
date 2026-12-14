#include "skeet/menu/lua_syntax.hpp"
#include "../third_party/luajit/src/lj_skeet_alloc.h"
#include "skeet/menu/window_render.hpp"
#include "skeet/menu/preview_mesh.hpp"
#include "skeet/menu/visual_preview.hpp"
#include "skeet/menu/lua_workspace.hpp"
#include "skeet/script/manager.hpp"
#include "skeet/script/trace_result.hpp"
#include "skeet/script/ui.hpp"
#include "skeet/combobox.hpp"
#include "skeet/hotkey_widget.hpp"
#include "skeet/menu/lua_editor.hpp"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../src/script/detail.hpp"
extern "C" {
struct lua_State;
lua_State* luaL_newstate(void);
void luaL_openlibs(lua_State*);
int luaL_loadstring(lua_State*,const char*);
int lua_pcall(lua_State*,int,int,int);
const char* lua_tolstring(lua_State*,int,std::size_t*);
void lua_close(lua_State*);
int lua_gettop(lua_State*);
void lua_getfield(lua_State*,int,const char*);
int lua_type(lua_State*,int);
void lua_remove(lua_State*,int);
void lua_insert(lua_State*,int);
void lua_settop(lua_State*,int);
void lua_createtable(lua_State*,int,int);
void lua_setfield(lua_State*,int,const char*);
void lua_pushnumber(lua_State*,double);
void lua_pushinteger(lua_State*,int);
void lua_pushboolean(lua_State*,int);
}
using namespace skeet;
using namespace skeet::ui;
static void check(bool b,const char* reason){if(!b){std::fprintf(stderr,"FAIL: %s\n",reason);std::exit(1);}}
struct Files final:script::ScriptFileSystem {
 std::optional<std::u16string> current_directory() override{return u"fixture";}
 std::vector<script::ScriptDirectoryEntry> enumerate_lua(std::u16string_view dir) override{return dir==u"fixture\\lua"?std::vector<script::ScriptDirectoryEntry>{{u"sample.lua",0},{u"second.lua",0}}:std::vector<script::ScriptDirectoryEntry>{};}
};
struct PersistenceBackend final:SettingsPersistenceBackend {
 int writes=0;ConfigBytes bytes;
 void enumerate_loaded_modules(ModuleVisitor,void*) override{}
 void write_registry_value(std::uint32_t,std::u16string_view,std::u16string_view,std::uint32_t,std::span<const std::byte> value) override{++writes;bytes.assign(value.begin(),value.end());}
};
static bool text_present(const RenderQueue& q,std::u16string_view expected) {
 std::size_t pos=0;
 while(pos<q.commands.size()) {
  std::uint32_t header;std::memcpy(&header,q.commands.data()+pos,4);
  const auto end=header&0x07ffffffu;
  check(end>pos && end<=q.commands.size(),"valid command framing");
  if(header>>27==10) {
   std::uint16_t length;std::memcpy(&length,q.commands.data()+pos+24,2);
   std::u16string text(length,u' ');std::memcpy(text.data(),q.commands.data()+pos+26,length*2);
   if(text.find(expected)!=std::u16string::npos)return true;
  }
  pos=end;
 }
 return false;
}
static void capture(const RenderQueue& q,const char* filename){std::ofstream f(filename,std::ios::binary);f.write(reinterpret_cast<const char*>(q.commands.data()),std::streamsize(q.commands.size()));}
int main(){
 {
 auto* state=luaL_newstate();check(state!=nullptr,"trace result test VM starts");luaL_openlibs(state);
 script::LuaApi api{};
 api.createtable=[](void* s,int a,int b){lua_createtable(static_cast<lua_State*>(s),a,b);};
 api.setfield=[](void* s,int i,const char* k){lua_setfield(static_cast<lua_State*>(s),i,k);};
 api.pushnumber=[](void* s,double v){lua_pushnumber(static_cast<lua_State*>(s),v);};
 api.pushinteger=[](void* s,std::ptrdiff_t v){lua_pushinteger(static_cast<lua_State*>(s),static_cast<int>(v));};
 api.pushboolean=[](void* s,int v){lua_pushboolean(static_cast<lua_State*>(s),v);};
 BallisticTrace trace;trace.fraction=.25f;trace.contents=570441739;trace.start={1,2,3};trace.end={4,5,6};
 trace.plane_normal={0,0,1};trace.plane_distance=8;trace.start_solid=1;trace.surface_property=7;
 script::push_trace_result(api,state,trace,4);lua_setfield(state,-10002,"tr");
 check(luaL_loadstring(state,"assert(tr.fraction==.25 and tr.contents==570441739 and tr.start_solid==true and tr.all_solid==false);assert(tr.start_pos.x==1 and tr.end_pos.z==6 and tr.plane.normal.z==1 and tr.plane.dist==8);assert(tr.entindex==4 and tr.ent.index==4 and tr.surface.props==7)")==0 && lua_pcall(state,0,0,0)==0,"structured trace preserves mask-sized contents, vectors, plane, real booleans and entity identity");
 script::push_trace_result(api,state,trace,-1);lua_setfield(state,-10002,"tr");
 check(luaL_loadstring(state,"assert(tr.ent==nil and tr.entindex==-1)")==0 && lua_pcall(state,0,0,0)==0,"no-hit result does not fabricate an entity");
 lua_close(state);
 }

 {
 struct DuplicateFiles final:script::ScriptFileSystem {
  std::optional<std::u16string> current_directory() override{return u"fixture";}
  std::vector<script::ScriptDirectoryEntry> enumerate_lua(std::u16string_view dir) override {
   if(dir==u"fixture")return {{u"shared.lua",0},{u"root_only.lua",0}};
   return {{u"shared.lua",1},{u"SHARED.lua",2},{u"lua_only.lua",0}};
  }
 } files;
 SettingsPersistenceState settings{};
 const auto records=script::discover_scripts({},files,&settings);
 check(records.size()==3,"duplicate module names across root and lua are listed once");
 check(records[0].name==u"shared" && records[1].name==u"root_only" && records[2].name==u"lua_only","discovery preserves root precedence and distinct modules");
 }

 {
 auto* state=luaL_newstate();check(state!=nullptr,"traceback test VM starts");luaL_openlibs(state);
 events::StandaloneEventNameStorage names;script::Bridge bridge(names.storage());script::LuaApi api{};
 api.gettop=[](void* s){return lua_gettop(static_cast<lua_State*>(s));};
 api.getfield=[](void* s,int i,const char* k){lua_getfield(static_cast<lua_State*>(s),i,k);};
 api.type=[](void* s,int i){return lua_type(static_cast<lua_State*>(s),i);};
 api.remove=[](void* s,int i){lua_remove(static_cast<lua_State*>(s),i);};
 api.insert=[](void* s,int i){lua_insert(static_cast<lua_State*>(s),i);};
 api.settop=[](void* s,int i){lua_settop(static_cast<lua_State*>(s),i);};
 api.pcall=[](void* s,int a,int r,int e){return lua_pcall(static_cast<lua_State*>(s),a,r,e);};
 bridge.api=&api;bridge.state=state;
 check(luaL_loadstring(state,"return function() local missing=nil;return missing.field end")==0 && lua_pcall(state,0,1,0)==0,"failing callback fixture loads");
 check(script::detail::traced_lua_call(bridge,state,0,0)!=0 && lua_gettop(state)==1,"traceback handler leaves one error object");
 const char* message=lua_tolstring(state,-1,nullptr);
 check(message && std::strstr(message,"stack traceback") && std::strstr(message,"nil value"),"callback error retains Lua stack");
 script::detail::save_lua_error(message);
 wchar_t executable[32768]{};check(GetModuleFileNameW(nullptr,executable,32768)!=0,"diagnostic exe path available");
 std::ifstream report(std::filesystem::path(executable).parent_path()/"asura-lua-error.txt");
 std::string stored((std::istreambuf_iterator<char>(report)),{});
 check(stored.find("stack traceback")!=std::string::npos,"diagnostic file written beside executable");
 lua_settop(state,0);
 check(luaL_loadstring(state,"return function() return 7,9 end")==0 && lua_pcall(state,0,1,0)==0,"successful callback fixture loads");
 check(script::detail::traced_lua_call(bridge,state,0,2)==0 && lua_gettop(state)==2,"traceback handler preserves successful return stack");
 lua_close(state);
 }

 {
 const auto syntax=highlight_lua(u"local text = \"--not a comment\" -- comment\n--[=[block\ncontinued]=] return 0x2A\nlocal s = [[string\nend]]");
 check(syntax.size()==5,"Lua highlighter preserves source line count");
 check(syntax[0].tokens.front().kind==LuaTokenKind::keyword && syntax[0].tokens.back().kind==LuaTokenKind::comment,"Lua keyword and trailing comment classification");
 check(syntax[1].tokens.front().kind==LuaTokenKind::comment && syntax[2].tokens.front().kind==LuaTokenKind::comment,"long comments retain lexical state across lines");
 check(syntax[2].tokens.back().kind==LuaTokenKind::number && syntax[4].tokens.front().kind==LuaTokenKind::string,"long closing delimiters resume code and preserve strings");
 for(const auto& line:syntax)for(const auto& token:line.tokens)check(token.begin+token.length<=line.text.size(),"highlight spans stay inside source without modifying it");
 }

 check(!lj_skeet_legacy_overlap(0x4330fff0u,16),"allocator accepts span just before legacy image");
 check(lj_skeet_legacy_overlap(0x4330fff0u,17),"allocator rejects span crossing legacy image start");
 check(lj_skeet_legacy_overlap(0x435a9f99u,4),"reported legitimate FFI buffer address requires arena relocation");
 check(lj_skeet_legacy_overlap(0x4360bfffu,1) && !lj_skeet_legacy_overlap(0x4360c000u,1),"legacy exclusion end is exclusive");
 check(lj_skeet_legacy_overlap(UINTPTR_MAX-2,8) && !lj_skeet_legacy_overlap(0,0),"allocator range overflow and empty span handling");

 {
 auto* lua=luaL_newstate();check(lua!=nullptr,"isolated LuaJIT allocator starts");luaL_openlibs(lua);
 const char* program=R"lua(local ffi=require('ffi');local held={}
 for i=1,12000 do
   local v=ffi.new('uint8_t[128]');held[i]=v
   local p=tonumber(ffi.cast('uintptr_t',v))
   assert(p+127<0x43310000 or p>=0x4360c000,'GC buffer overlaps legacy exclusion')
   v[0]=i%251;v[127]=253;assert(v[0]==i%251 and v[127]==253,'legitimate FFI write rejected')
 end
 collectgarbage('collect');assert(held[12000][127]==253))lua";
 const auto loaded=luaL_loadstring(lua,program);const auto result=loaded?loaded:lua_pcall(lua,0,0,0);
 if(result)std::fprintf(stderr,"Lua allocator fixture: %s\n",lua_tolstring(lua,-1,nullptr));
 check(result==0,"real LuaJIT buffers remain writable and outside legacy image exclusion");lua_close(lua);
 }
 auto dock=workspace_dock_bounds({100,80,700,570},{1600,900},380,1);
 check(dock.x==812 && dock.width==380 && dock.y==80,"workspace docks beside main menu");
 auto left=workspace_dock_bounds({900,80,600,570},{1600,900},380,1);
 check(left.x+left.width<900 && left.x>=0,"uses left side when right is too narrow");
 check(workspace_dock_bounds({100,0,1100,570},{1280,720},380,1).width==0,"no overlapping fallback on cramped display");
 auto scaled=workspace_dock_bounds({40,40,700,700},{1920,1080},760,2);
 check(scaled.width==760 && scaled.x+scaled.width<=1920,"DPI scaled panel fits viewport");
 auto offscreen=workspace_dock_bounds({1800,80,600,570},{1600,900},380,1);
 check(offscreen.x>=0 && offscreen.x+offscreen.width<=1600,"panel stays on screen even if parent is partly outside viewport");
 check(workspace_script_name_valid(u"script.with.dots") && !workspace_script_name_valid(u"../secret") && !workspace_script_name_valid(u"C:\\secret") && !workspace_script_name_valid(u"*builtin"),"source resolution accepts literal filenames, rejects paths/modules");
 LuaTextEditor editor;editor.begin(u"alpha\nbeta");editor.insert(u"X");check(editor.dirty() && editor.text==u"Xalpha\nbeta","editor insertion marks dirty");
 editor.undo();check(!editor.dirty() && editor.text==u"alpha\nbeta","undo restores previous buffer");
 editor.select_all();editor.insert(u"one\r\ntwo\rthree");check(editor.text==u"one\ntwo\nthree","editor normalizes pasted line endings");
 editor.position(0);editor.vertical(1,false);check(editor.line_column().first==1,"vertical cursor navigation");
 editor.begin(u"a\U0001F680b");editor.position(3);editor.erase(true);check(editor.text==u"ab","backspace preserves UTF-16 surrogate integrity");editor.undo();editor.position(1);editor.erase(false);check(editor.text==u"ab","delete preserves UTF-16 surrogate integrity");
 editor.select_all();check(!editor.insert(std::u16string(LuaTextEditor::limit+1,u'x')) && editor.text==u"ab","oversized insertion cannot destroy selected text");
 const auto original=std::filesystem::current_path();
 const auto directory=std::filesystem::temp_directory_path()/("skeet-workspace-test-"+std::to_string(GetCurrentProcessId()));
 std::filesystem::create_directories(directory/u"lua");
 {std::ofstream f(directory/u"lua/sample.lua",std::ios::binary);f<<"-- @feature Sample feature\r\nlocal value = 7\r\n\tprint(value)\n";}
 auto doc=read_workspace_source(directory,u"sample");
 check(doc.lines.size()==3 && doc.features.size()==1 && doc.features[0]==u"Sample feature","source decoding, CRLF, tab expansion, feature declarations");
 check(doc.lines[2]==u"    print(value)","tabs rendered without modifying file");
 auto tiny=read_workspace_source(directory,u"sample",9);check(tiny.truncated,"large sources are bounded");
 check(!read_workspace_source(directory,u"missing").message.empty(),"missing source explains availability");
 {std::ofstream f(directory/u"lua/binary.lua",std::ios::binary);f.write("a\0b",3);}
 check(read_workspace_source(directory,u"binary").lines.empty(),"binary input is never interpreted as source");
 // Exercise real atomic saves on isolated temporary source, never the installed game Lua.
 const auto read_bytes=[](const std::filesystem::path& path){std::ifstream f(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(f),{});};
 const std::string initial="\xef\xbb\xbf-- source\r\nreturn 1\r\n";
 {std::ofstream f(directory/u"lua/savecase.lua",std::ios::binary);f<<initial;}
 auto saving=read_workspace_source(directory,u"savecase");std::u16string save_error;
 check(saving.editable && saving.crlf && saving.utf8_bom,"UTF-8 BOM and CRLF detected for preservation");
 check(save_workspace_source(saving,u"-- changed\nreturn 2\n",save_error),"atomic source save succeeds");
 check(read_bytes(directory/u"lua/savecase.lua")=="\xef\xbb\xbf-- changed\r\nreturn 2\r\n","save preserves BOM and original newline style");
 check(!saving.last_backup.empty() && read_bytes(std::filesystem::path(saving.last_backup))==initial,"backup contains original source bytes");
 {std::ofstream f(directory/u"lua/savecase.lua",std::ios::binary);f<<"external editor change";}
 check(!save_workspace_source(saving,u"would overwrite",save_error) && read_bytes(directory/u"lua/savecase.lua")=="external editor change","external edits block replacement");
 check(!save_workspace_source(tiny,u"truncated overwrite",save_error),"truncated previews cannot be saved");
 {std::ofstream f(directory/u"lua/invalid.lua",std::ios::binary);f.write("\xff",1);}
 auto invalid=read_workspace_source(directory,u"invalid");check(!invalid.editable && !save_workspace_source(invalid,u"replace invalid",save_error),"invalid UTF-8 remains read-only");
 std::filesystem::current_path(directory);
 events::StandaloneEventNameStorage names;script::Bridge bridge(names.storage());script::UiBindings ui;bool available=false;
 script::ScriptRuntime runtime(bridge,{},available);script::ShutdownState shutdown{bridge,{}};Files files;
 std::array<script::BuiltinModule,0> modules{};SettingsPersistenceState persistence_state;PersistenceBackend backend;
 const std::array<std::uint16_t,10> sizes{4,8,4,4,4,4,512,4,84,1};
 for(std::size_t i=0;i<sizes.size();++i)persistence_state.record_keys.set(i,{sizes[i],std::uint8_t(i==1?7:1),std::uint32_t(100+i)});
 script::ScriptManager* manager_pointer=nullptr;
 SettingsPersistence persistence(backend,persistence_state,u"offline-test",[&]{SettingsPersistenceInputs result;if(manager_pointer)for(const auto& record:manager_pointer->records())result.scripts.push_back({record.name,record.startup!=0});return result;});
 script::ScriptManager manager(bridge,shutdown,ui,runtime,modules,files,persistence_state,&persistence);manager_pointer=&manager;
 manager.refresh();manager.loaded_files().insert(u"sample");
 MenuWindow main;main.position={100,80};main.geometry.size={700,570};main.input.scale=1;
 WidgetIdentities identities;Point next{6,20};Tab tab(main.navigation,main.input,main.geometry,u"CONFIG",next,identities);
 std::uint8_t enabled=0,effective=0,unsafe=0,effective_unsafe=0,reload=0;
 ScriptsMenuValues values{enabled,effective,unsafe,effective_unsafe,reload};ScriptsMenu scripts(tab,identities,values,manager);
 Category original_controls(&tab,u"Original",{0,24,0,24},0,false,identities);tab.categories.push_back(&original_controls);
 StandaloneConfigRegistries feature_config;
 std::uint8_t feature_enabled=0;int feature_callbacks=0,slider_value=0,combo_value=0;
 scripts.bind_workspace({nullptr,[](void*,Widget&){}});
 check(!scripts.list().visible && !scripts.startup().visible && !scripts.updated_label().visible,"duplicate embedded script list/startup controls hidden");
 LuaWorkspace workspace(scripts,manager,values,7,ui);RenderQueue queue;
 FontBackend font_backend{};GlyphCache glyphs{nullptr,[](void*,char16_t){return true;},[](void*){return 14;},[](void*,char16_t,GlyphMetrics& m){m.advance_first=6;return true;}};
 for(auto& font:font_backend.default_fonts)font.cache=&glyphs;queue.fonts=&font_backend;
 const auto render=[&]{queue.commands.clear();workspace.render(main,queue,0xff9fca2b,{1600,900});};
 const auto input=[&](std::uint32_t message,std::uint32_t parameter,int x,int y){WindowMessage m{0,{message,parameter,std::uint32_t(std::uint16_t(x))|(std::uint32_t(std::uint16_t(y))<<16)}};return workspace.dispatch(main,m);};
 render();check(queue.commands.empty(),"submenu stays hidden until opened from the main menu");
 main.navigation.active_tab=7;workspace.open();
 render();check(text_present(queue,u"LUA WORKSPACE") && text_present(queue,u"sample"),"real workspace renders independently of game/VM");
 check(queue.bounds_reset==false,"clip state restored after companion render");
 check(input(0x201,0,dock.x+30,dock.y+142),"script selection consumes panel click");
 render();check(text_present(queue,u"Selected: sample"),"selection connected to script manager name");
 capture(queue,"scripts.queue");
 input(0x201,0,dock.x+dock.width-60,dock.y+80);render();
 check(manager.records()[0].startup==1 && backend.writes==1 && text_present(queue,u"Auto-load: On"),"new auto-load toggle persists through existing backend");
 manager.refresh();check(manager.records()[0].startup==1,"auto-load preference survives script discovery refresh");
 persistence_state.record_keys.set(0,{0,1,100});
 input(0x201,0,dock.x+dock.width-60,dock.y+80);render();
 check(manager.records()[0].startup==1 && backend.writes==1,"failed auto-load persistence keeps previous setting");
 persistence_state.record_keys.set(0,{4,1,100});
 input(0x201,0,dock.x+dock.width-60,dock.y+80);render();
 check(manager.records()[0].startup==0 && backend.writes==2,"auto-load can be disabled and persisted");

 input(0x201,0,dock.x+170,dock.y+110);render();
 check(text_present(queue,u"Enable scripts in CONFIG"),"workspace preserves existing script-enable gate");
 check(manager.loaded(u"sample"),"disabled action does not unload a script");
 // A cold Lua state must reach the manager so the manager can initialize it.
 // The offline runtime deliberately cannot start a VM: failure must be reported
 // as an attempted load, not incorrectly as a disabled master switch.
 manager.loaded_files().clear();enabled=1;render();
 input(0x201,0,dock.x+170,dock.y+110);render();
 capture(queue,"cold-load.queue");
 check(text_present(queue,u"Action failed; check the game console.") && !text_present(queue,u"Enable scripts in CONFIG"),"cold-state load reaches manager instead of circular readiness gate");
 check(!bridge.state && manager.loaded_files().empty(),"failed cold load leaves state and loaded list unchanged");
 enabled=0;manager.loaded_files().insert(u"sample");

 input(0x201,0,dock.x+30,dock.y+78);input(0x102,'s',0,0);input(0x102,'a',0,0);
 render();check(!text_present(queue,u"second") && text_present(queue,u"sample"),"search filters rows without changing runtime records");
 check(manager.records().size()==2,"filter preserves script manager records");
 input(0x201,0,dock.x+170,dock.y+45);render();
 check((text_present(queue,u"local") && text_present(queue,u"value = ") && text_present(queue,u"7")) && text_present(queue,u"Read-only"),"Code tab previews selected source without executing it");
 capture(queue,"code.queue");
 input(0x201,0,dock.x+35,dock.y+110);render();check(text_present(queue,u"Save") && text_present(queue,u"Editing"),"Edit button enters editor");
 input(0x100,17,0,0);input(0x100,'A',0,0);input(0x101,17,0,0);
 for(char16_t c:std::u16string(u"-- @feature Sample feature\nlocal value = 8\n"))input(0x102,c,0,0);
 render();check(text_present(queue,u"Editing *"),"typing marks source dirty");capture(queue,"editor.queue");
 input(0x201,0,dock.x+35,dock.y+110);render();check(text_present(queue,u"Saved with backup"),"Save button writes source without executing script");
 check(read_workspace_source(directory,u"sample").text==u"-- @feature Sample feature\nlocal value = 8\n","editor updates selected Lua file");
 input(0x201,0,dock.x+105,dock.y+110);render();check(text_present(queue,u"Read-only"),"Cancel exits editor without running Lua");

 input(0x201,0,dock.x+290,dock.y+45);render();
 check(text_present(queue,u"Sample feature"),"Features tab shows declared descriptions");capture(queue,"features.queue");
 auto checkbox=std::make_unique<Checkbox>(&original_controls,u"Mytools test feature",&feature_enabled,identities);
 auto* control=checkbox.get();control->callbacks.push_back({&feature_callbacks,[](void* n,Widget&){++*static_cast<int*>(n);}});
 original_controls.elements.push_back(control);
 const auto feature_handle=ui.adopt(std::move(checkbox));ui.records[feature_handle].workspace_owner=u"sample";
 ui.workspace_changed(ui.workspace_context);render();
 check(original_controls.elements.empty() && owning_category(control)!=&original_controls,"owned controls moved out of original layout");
 check(text_present(queue,u"Mytools test feature") && text_present(queue,u"Live controls"),"Features renders actual native widgets");
 const auto cb=control->geometry.bounds;
 const int feature_x=dock.x+10+cb.x+3,feature_y=dock.y+132+cb.y+3;
 input(0x201,0,feature_x,feature_y);input(0x202,0,feature_x,feature_y);
 check(feature_enabled==1 && feature_callbacks==1,"live checkbox updates original value and callback");
 control->set_visible(false);render();check(!text_present(queue,u"Mytools test feature"),"Lua visibility logic still applies after transfer");
 control->set_visible(true);render();capture(queue,"features-controls.queue");
 auto slider=std::make_unique<Slider>(&original_controls,u"Feature amount",0,100,&slider_value,true,0,1.f,identities);
 auto* slider_control=slider.get();original_controls.elements.push_back(slider_control);const auto slider_handle=ui.adopt(std::move(slider));ui.records[slider_handle].workspace_owner=u"sample";
 auto combo=std::make_unique<ComboBox>(&original_controls,u"Feature mode",&combo_value,false,identities);
 auto* combo_control=combo.get();combo_control->set_options({{u"Off",0},{u"On",1}});original_controls.elements.push_back(combo_control);const auto combo_handle=ui.adopt(std::move(combo));ui.records[combo_handle].workspace_owner=u"sample";
 ui.workspace_changed(ui.workspace_context);render();
 const auto slider_bounds=slider_control->geometry.bounds;
 input(0x201,0,dock.x+10+slider_bounds.x+slider_bounds.width/2,dock.y+132+slider_bounds.y+2);
 input(0x202,0,dock.x+10+slider_bounds.x+slider_bounds.width/2,dock.y+132+slider_bounds.y+2);
 check(slider_value>=49 && slider_value<=51,"native feature slider edits original setting");
 combo_control->set_value(1);check(combo_value==1,"native feature dropdown retains backing value");
 auto hotkey_config=std::make_unique<HotkeyConfig>();initialize_hotkey_config(feature_config,*hotkey_config,0xAB123456u,0,HotkeyMode::hold);
 auto hotkey=std::make_unique<HotkeyWidget>(&original_controls,&hotkey_config->value,true,identities);auto* hotkey_control=hotkey.get();
 original_controls.elements.push_back(hotkey_control);const auto hotkey_handle=ui.adopt(std::move(hotkey),std::move(hotkey_config));ui.records[hotkey_handle].workspace_owner=u"sample";
 ui.workspace_changed(ui.workspace_context);render();
 hotkey_control->capturing=true;owning_tab(hotkey_control)->focus_widget(hotkey_control);
 input(0x100,'K',0,0);
 check(hotkey_control->value->binding.packed>>2=='K' && !hotkey_control->capturing,"native feature hotkey captures keyboard binding");

 render();capture(queue,"features-controls.queue");
 ui.workspace_reset(ui.workspace_context);
 check(owning_category(control)==&original_controls && original_controls.elements.size()==4,"reload returns controls before canonical destruction");
 check(ui.records[feature_handle].widget==control && feature_enabled==1,"migration preserves handles and setting storage");
 ui.workspace_changed(ui.workspace_context);render();check(text_present(queue,u"Mytools test feature"),"ownership can be rebound after a runtime reset");
 ui.workspace_reset(ui.workspace_context);

 main.navigation.active_tab=0;queue.commands.clear();workspace.render(main,queue,0xff9fca2b,{1600,900});
 check(queue.commands.empty(),"submenu hides when original script tab is left");
 check(!input(0x201,0,dock.x+30,dock.y+80),"hidden submenu does not consume input in another tab");
 main.navigation.active_tab=7;workspace.open();render();
 check(text_present(queue,u"LUA WORKSPACE"),"returning to original scripts tab can reopen submenu");
 check(!input(0x201,0,50,50),"click outside panel passes to main menu");
 check(!input(0x102,'x',0,0),"typing outside panel focus passes through");
 input(0x201,0,dock.x+dock.width-15,dock.y+15);queue.commands.clear();workspace.render(main,queue,0xff9fca2b,{1600,900});
 check(queue.commands.empty(),"panel can close independently");workspace.toggle();render();check(text_present(queue,u"LUA WORKSPACE"),"panel can reopen");
 // Main-window drag/button capture is handled by Window dispatch before the companion.
 // Existing scissor state is restored, not replaced with panel clipping.
 queue.reset_bounds(true);queue.set_bounds({1,2,3,4});render();
 check(queue.bounds_reset && queue.bounds==std::array<std::int32_t,4>{1,2,3,4},"pre-existing clip restored");
 std::uint32_t native_mode=1;std::int32_t native_offsets[]{0,17,99};
 ComboBox native_combo(&original_controls,u"Native mode",&native_mode,false,identities);
 native_combo.set_options({{u"Off",0},{u"One",1},{u"Two",2}});
 Slider native_slider(&original_controls,u"Native offset",0,100,&native_offsets[1],true,0,1.f,identities);
 struct ModeLink{std::uint32_t* mode;std::int32_t* offsets;Slider* slider;} link{&native_mode,native_offsets,&native_slider};
 native_combo.callbacks.push_back({&link,[](void* context,Widget&){auto& l=*static_cast<ModeLink*>(context);l.slider->value=&l.offsets[*l.mode];}});
 const std::size_t handles[]{ui.reference(native_combo),ui.reference(native_slider)};
 check(ui.begin_native_overrides() && ui.commit_native_controls(handles),"captures borrowed native settings");
 check(!ui.begin_native_overrides(),"nested dispatch preserves outer pending settings");
 native_combo.set_value(2);native_slider.set_value(88);ui.finish_native_overrides();
 check(native_mode==1 && native_offsets[1]==17 && native_offsets[2]==88,"final commit restores mode before its dependent offset");
 native_combo.set_visible(true);native_slider.set_visible(true);ui.enforce_native_visibility();
 check(!native_combo.visible && !native_slider.visible,"late visibility pass enforces hidden native fields");
 check(ui.begin_native_overrides(),"next command opens");native_slider.set_value(31);ui.finish_native_overrides();
 check(native_offsets[1]==31,"commands without commits do not reuse stale values");
 const std::size_t owned[]{feature_handle};check(!ui.commit_native_controls(owned),"owned workspace widgets cannot be claimed");
 check(ui.begin_native_overrides() && ui.commit_native_controls(handles),"new pending snapshot");ui.cancel_native_overrides();native_slider.set_value(45);ui.finish_native_overrides();
 check(native_offsets[1]==45,"cancel discards pending snapshot");
 check(ui.commit_native_controls({}),"empty claim releases native visibility");native_combo.set_visible(true);ui.enforce_native_visibility();check(native_combo.visible,"released claim stays visible");
 {
 struct PreviewControls:BoundMenuControls{void bind(std::uint32_t hash,Widget& widget){bindings_.push_back({hash,&widget});}} esp,models;
 std::uint8_t team_esp=0,boxes=1,enemy_models=1,team_models=0,local_models=1,fake_models=1;
 std::uint32_t enemy_color=0xff1a2b3c,local_color=0xff112233;
 Checkbox team_toggle(&original_controls,u"Teams",&team_esp,identities),box_toggle(&original_controls,u"Boxes",&boxes,identities);
 Checkbox enemy_toggle(&original_controls,u"Enemy",&enemy_models,identities),team_model_toggle(&original_controls,u"Team",&team_models,identities),local_toggle(&original_controls,u"Local",&local_models,identities),fake_toggle(&original_controls,u"Fake",&fake_models,identities);
 ColorPicker enemy_picker(&original_controls,&enemy_color,identities),local_picker(&original_controls,&local_color,identities);
 esp.bind(0x45D9D2AC,team_toggle);esp.bind(0xCFF9EBAD,box_toggle);
 models.bind(0xC51E0D3D,enemy_toggle);models.bind(0x1570AF7C,team_model_toggle);models.bind(0x6670DB4D,local_toggle);models.bind(0x96DB2E1C,fake_toggle);models.bind(0xFE06341D,enemy_picker);models.bind(0x9201E7ED,local_picker);
 auto state=visual_preview_state(esp,models,PreviewTarget::enemy);check(state.esp && state.box && state.chams && state.model_color==enemy_color && !state.fake,"enemy preview reads live controls and colors");
 state=visual_preview_state(esp,models,PreviewTarget::teammate);check(!state.esp && !state.box && !state.chams,"teammate preview respects team filters");team_esp=1;check(visual_preview_state(esp,models,PreviewTarget::teammate).box,"team filter updates without stale cache");
 state=visual_preview_state(esp,models,PreviewTarget::local);check(!state.esp && state.chams && state.fake && state.model_color==local_color,"local preview separates fake chams from enemy ESP");
 PreviewMesh mesh;std::u16string mesh_error;
 const auto model_path=original/u"preview-models/ctm_sas.mesh";
 check(load_preview_mesh(model_path,mesh,mesh_error) && mesh.vertices.size()>9000 && mesh.faces.size()>13000,"actual SAS character mesh loads with bounded validation");
 check(!load_preview_mesh(directory/u"lua/sample.lua",mesh,mesh_error) && mesh.faces.empty(),"invalid model is rejected without stale geometry");
 check(load_preview_mesh(model_path,mesh,mesh_error),"valid mesh reloads after error");
 RenderQueue model_queue;draw_preview_mesh(model_queue,mesh,{200,400},240,-20,0xffeeccaa,2,true);check(model_queue.commands.size()>300000,"real mesh produces triangle geometry");
 const auto first_projection=model_queue.commands;model_queue.commands.clear();draw_preview_mesh(model_queue,mesh,{200,400},240,60,0xffeeccaa,2,true);check(model_queue.commands!=first_projection,"yaw rotates 3D vertices before projection");
 VisualPreview preview(esp,models,3);main.navigation.active_tab=7;queue.commands.clear();preview.render(main,queue,0xff9fca2b,{1600,900});check(queue.commands.empty(),"visual preview hidden outside Visuals");
 main.navigation.active_tab=3;queue.commands.clear();preview.render(main,queue,0xff9fca2b,{1600,900});check(text_present(queue,u"VISUAL PREVIEW") && text_present(queue,u"Enemies"),"visual preview opens on Visuals with enemy selection");capture(queue,"visual-preview-enemy.queue");
 const auto preview_bounds=workspace_dock_bounds({main.position.x,main.position.y,main.geometry.size.x,main.geometry.size.y},{1600,900},380,1);
 auto click_preview=[&](int x,int y){WindowMessage message{0,{0x201,0,std::uint32_t(std::uint16_t(preview_bounds.x+x))|(std::uint32_t(std::uint16_t(preview_bounds.y+y))<<16)}};return preview.dispatch(main,message);};
 check(click_preview(30,65) && click_preview(30,95) && preview.target()==PreviewTarget::local,"dropdown selects local without changing config");queue.commands.clear();preview.render(main,queue,0xff9fca2b,{1600,900});capture(queue,"visual-preview-local.queue");
 check(click_preview(30,65) && click_preview(30,122) && preview.target()==PreviewTarget::teammate,"dropdown selects teammate");queue.commands.clear();preview.render(main,queue,0xff9fca2b,{1600,900});capture(queue,"visual-preview-team.queue");
 check(enemy_models==1 && team_models==0 && local_models==1 && boxes==1,"preview selection never mutates feature settings");
 check(queue.bounds_reset && queue.bounds==std::array<std::int32_t,4>{1,2,3,4},"preview restores render clipping");
 main.navigation.active_tab=7;WindowMessage message{0,{0x201,0,0}};check(!preview.dispatch(main,message),"inactive preview cannot intercept script workspace input");
 }
 // Render the native menu and its real controls as an offline styling fixture.
 const auto original_identity=tab.identity;tab.identity=main.navigation.active_tab;
 tab.layout_categories();tab.reflow_categories();
 queue.commands.clear();queue.reset_bounds(false);
 draw_window_decorations(queue,{{main.position.x,main.position.y,main.geometry.size.x,main.geometry.size.y},UINT32_MAX,0xffb9ad74},tab.geometry.bounds);
 tab.draw(queue,main.position,0xffb9ad74);capture(queue,"main-menu.queue");
 check(text_present(queue,u"CONFIG"),"native navigation label remains visible after refresh");tab.identity=original_identity;
 ui.window=&main;main.tabs.push_back(&tab);
 ui.destroy_bindings();
 check(original_controls.elements.empty() && ui.records.empty(),"canonical unload detaches migrated controls without stale pointers");
 check(!bridge.state && !available,"source viewing never starts a VM");
 std::filesystem::current_path(original);
 // No recursive cleanup: preserve the bounded test fixtures/queue captures for QA.
 std::printf("PASS: workspace controls, auto-load persistence/rollback, editor typing/undo, atomic saves/backups/conflicts, filtering and no script execution\nFixtures: %s\n",directory.string().c_str());
}
