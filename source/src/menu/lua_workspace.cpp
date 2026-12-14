#include "skeet/menu/lua_syntax.hpp"
#include "skeet/menu/theme.hpp"
#include "skeet/menu/lua_workspace.hpp"
#include "skeet/script/manager.hpp"
#include "skeet/script/ui.hpp"
#include "skeet/menu/lua_editor.hpp"
#include "skeet/text_metrics.hpp"
#include <cstring>
#include <optional>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <map>
#include <mutex>
#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <exception>
namespace skeet::ui {
namespace {
std::u16string number(std::size_t n) {auto s=std::to_string(n);return {s.begin(),s.end()};}
bool match(std::u16string_view name,std::u16string_view query) {
    return std::search(name.begin(),name.end(),query.begin(),query.end(),[](char16_t a,char16_t b){return std::towlower(a)==std::towlower(b);})!=name.end() || query.empty();
}
std::u16string expand_code(std::u16string_view text){std::u16string out;for(auto c:text){if(c==u'\t')out.append(4,u' ');else out+=c<32?u' ':c;}return out;}
std::optional<std::u16string> paste_text(){
    if(!OpenClipboard(nullptr))return std::nullopt;
    std::optional<std::u16string> value;
    if(auto handle=GetClipboardData(CF_UNICODETEXT)){
        if(auto* text=static_cast<const char16_t*>(GlobalLock(handle))){
            const auto capacity=std::min<std::size_t>(GlobalSize(handle)/sizeof(char16_t),LuaTextEditor::limit+1);
            std::size_t n=0;while(n<capacity && text[n])++n;
            if(n<capacity)value=std::u16string(text,n);GlobalUnlock(handle);
        }
    }
    CloseClipboard();return value;
}
bool copy_text(std::uintptr_t owner,std::u16string_view value){
    if(!owner || !OpenClipboard(reinterpret_cast<HWND>(owner)))return false;
    const auto bytes=(value.size()+1)*sizeof(char16_t);auto handle=GlobalAlloc(GMEM_MOVEABLE,bytes);
    if(!handle){CloseClipboard();return false;}
    auto* text=static_cast<char16_t*>(GlobalLock(handle));
    if(!text){GlobalFree(handle);CloseClipboard();return false;}
    std::memcpy(text,value.data(),value.size()*sizeof(char16_t));text[value.size()]=0;GlobalUnlock(handle);
    const bool ok=EmptyClipboard()!=0 && SetClipboardData(CF_UNICODETEXT,handle)!=nullptr;
    if(!ok)GlobalFree(handle);CloseClipboard();return ok;
}
Point mouse_point(const InputMessage& m) {return {std::int16_t(m.key_data&65535),std::int16_t(m.key_data>>16)};}
}
struct LuaWorkspace::Data {
    ScriptsMenu& scripts;
    script::ScriptManager& manager;
    struct FeatureGroup {
        Menu menu{};MenuInput input;MenuGeometry geometry;WidgetIdentities identities;
        Point next{0,0};Tab tab;Category category;
        int width=0,height=0;float scale=0;
        FeatureGroup():tab(menu,input,geometry,u"Features",next,identities),
            category(&tab,u"",{0,24,0,24},0,false,identities) {
            tab.identity=0;tab.geometry.bounds={-32768,-32768,0,0};
            category.show_title=false;category.movable=false;tab.categories.push_back(&category);
        }
        void layout(Rectangle area,const MenuInput& main) {
            input.scale=main.scale;input.slider_metrics=main.slider_metrics;input.mouse_flags=1;
            if(width==area.width && height==area.height && scale==main.scale) return;
            width=area.width;height=area.height;scale=main.scale;geometry.size={width,height};
            category.geometry.bounds={0,0,width,height};category.padding=int(20*scale);
            for(auto* widget:category.elements) {widget->dpi_changed(scale,input.slider_metrics);widget->resize(input.slider_metrics);}
            category.reflow();
        }
    };
    struct MovedControl {Widget* widget;Category* original;std::size_t position;};
    script::UiBindings& ui;
    std::map<std::u16string,std::unique_ptr<FeatureGroup>> groups;
    std::vector<MovedControl> moved;
    ScriptsMenuValues settings;
    std::uint32_t parent_tab;
    bool visible=false, focused=false, search_focus=false, resizing=false, initialized=false;
    int page=0,width=380,horizontal=0;
    std::array<int,3> scroll{};
    Rectangle bounds{};
    float scale=1;
    std::u16string selected,query,status=u"Select a script to inspect it.";
    LuaSourceDocument source;
    LuaTextEditor editor;FontBackend* fonts=nullptr;std::uintptr_t clipboard_window=0;
    std::u16string syntax_input;std::vector<LuaSyntaxLine> syntax_lines;
    void prepare_syntax(){
        const auto& value=editor.active?editor.text:source.text;
        if(syntax_lines.empty()||syntax_input!=value){syntax_input=value;syntax_lines=highlight_lua(value);}
    }
    void draw_syntax(RenderQueue& q,int x,int y,int width,std::size_t row,std::size_t offset){
        if(row>=syntax_lines.size())return;const auto& line=syntax_lines[row];
        const auto end=std::min(line.text.size(),offset+512);
        const auto run=[&](std::size_t first,std::size_t last,std::uint32_t color){
            if(first>=last)return;const auto prefix=expand_code(std::u16string_view(line.text).substr(offset,first-offset));
            const int advance=q.fonts?measure_text(q,prefix,0).x:int(prefix.size())*px(7);
            if(advance<width)q.text(x+advance,y,color,0,width-advance,expand_code(std::u16string_view(line.text).substr(first,last-first)));
        };
        auto cursor=offset;
        for(const auto& token:line.tokens){const auto first=std::max(offset,token.begin),last=std::min(end,token.begin+token.length);if(first>=last)continue;
            run(cursor,first,theme::text);run(first,last,lua_token_color(token.kind));cursor=last;
        }
        run(cursor,end,theme::text);
    }
    bool ctrl=false,shift=false,selecting=false;
    Data(ScriptsMenu& s,script::ScriptManager& m,ScriptsMenuValues v,std::uint32_t tab,script::UiBindings& bindings):scripts(s),manager(m),ui(bindings),settings(v),parent_tab(tab){}
    static std::u16string key(std::u16string_view text) {std::u16string value(text);for(auto& c:value)c=char16_t(std::towlower(c));return value;}
    FeatureGroup* features() {
        auto found=groups.find(key(selected));return found==groups.end()?nullptr:found->second.get();
    }
    void synchronize() {
        for(auto& item:ui.records) {
            if(item.borrowed || !item.widget || item.workspace_owner.empty()) continue;
            auto* widget=item.widget;
            if(std::any_of(moved.begin(),moved.end(),[&](const auto& entry){return entry.widget==widget;})) continue;
            auto* original=owning_category(widget);if(!original) continue;
            auto& group=groups[key(item.workspace_owner)];if(!group) group=std::make_unique<FeatureGroup>();
            std::unique_lock lock(original->elements_mutex);
            auto position=std::find(original->elements.begin(),original->elements.end(),widget);
            if(position==original->elements.end()) continue;
            if(auto* tab=owning_tab(widget)) tab->focus_widget(nullptr);
            moved.push_back({widget,original,std::size_t(position-original->elements.begin())});
            original->elements.erase(position);widget->reset_input();widget->parent=&group->category;
            group->category.elements.push_back(widget);original->reflow();group->category.reflow();
        }
    }
    void reset_features() {
        for(auto& [name,group]:groups) {group->tab.focus_widget(nullptr);group->tab.reset_input();}
        for(auto it=moved.rbegin();it!=moved.rend();++it) {
            auto* current=owning_category(it->widget);
            if(current) std::erase(current->elements,it->widget);
            it->widget->parent=it->original;it->widget->reset_input();
            const auto offset=std::min(it->position,it->original->elements.size());
            it->original->elements.insert(it->original->elements.begin()+offset,it->widget);
            it->original->reflow();
        }
        moved.clear();groups.clear();
    }
    void blur_features() {
        for(auto& entry:groups){entry.second->input.button_flags=0;entry.second->tab.reset_input();entry.second->tab.focus_widget(nullptr);}
    }
    bool feature_input(const InputMessage& message,Point point) {
        auto* group=features();if(!group || page!=2) return false;
        if(message.message==0x201) group->input.button_flags|=1u;
        if(message.message==0x202) group->input.button_flags&=~1u;
        if(message.message==0x204) group->input.button_flags|=2u;
        if(message.message==0x205) group->input.button_flags&=~2u;
        if(message.message==0x100 || message.message==0x101) {
            const std::uint32_t mask=message.parameter==16?4u:message.parameter==17?8u:0u;
            if(message.message==0x100) group->input.button_flags|=mask;else group->input.button_flags&=~mask;
        }
        if(message.message>=0x100 && message.message<=0x102) {
            if(auto* widget=group->tab.focused_widget();widget && widget->keyboard(message)) return true;
            return group->tab.keyboard(message);
        }
        const auto area=content();return group->tab.mouse(message,{point.x-area.x,point.y-area.y});
    }
    int px(int n) const {return std::max(1,int(std::lround(n*scale)));}
    Rectangle box(int x,int y,int w,int h) const {return {bounds.x+px(x),bounds.y+px(y),std::max(1,w<0?bounds.width-px(x)-px(-w):px(w)),px(h)};}
    Rectangle content() const {return {bounds.x+px(10),bounds.y+px(132),bounds.width-px(20),std::max(0,bounds.height-px(174))};}
    std::vector<std::size_t> filtered() const {
        std::vector<std::size_t> result;auto records=manager.records();
        for(std::size_t i=0;i<records.size();++i) if(match(records[i].name,query)) result.push_back(i);
        return result;
    }
    std::size_t index() const {
        auto records=manager.records();
        for(std::size_t i=0;i<records.size();++i) if(records[i].name==selected) return i;
        return records.size();
    }
    void refresh() {
        if(editor.dirty()){status=u"Save or Cancel edits before refreshing scripts.";return;}
        if(!settings.enabled) {status=u"Enable scripts in CONFIG > Lua first.";return;}
        scripts.activate();initialized=true;
        if(index()==manager.records().size()) {selected.clear();source={};}
        status=u"Script list refreshed.";
    }
    void read_source() {
        if(editor.dirty()){status=u"Save or Cancel edits before refreshing source.";return;}
        source={};scroll[1]=scroll[2]=horizontal=0;
        if(selected.empty()) {status=u"Select a script first.";return;}
        auto directory=script::system_script_files().current_directory();
        if(!directory) {status=u"Script directory unavailable.";return;}
        source=read_workspace_source(std::filesystem::path(*directory),selected);
        status=source.message;
    }
    void edit_source(){
        if(editor.active)return;read_source();
        if(!source.editable){status=source.message.empty()?u"Source is not editable.":source.message;return;}
        editor.begin(source.text);focused=true;search_focus=false;status=u"Editing. Save updates the file, not the running script.";
    }
    void save_editor(){
        if(!editor.active)return;
        if(!editor.dirty()){status=u"No changes to save.";return;}
        std::u16string error;
        if(save_workspace_source(source,editor.text,error)){editor.saved();status=u"Saved with backup. Reload separately to run changes.";}
        else status=error;
    }
    void follow_caret(){
        const auto [line,column]=editor.line_column();const int visible_rows=std::max(1,content().height/px(16));
        if(int(line)<scroll[1])scroll[1]=int(line);
        if(int(line)>=scroll[1]+visible_rows)scroll[1]=int(line)-visible_rows+1;
        const int columns=std::max(8,(content().width-px(44))/px(7));
        if(int(column)<horizontal)horizontal=int(column);
        if(int(column)>=horizontal+columns)horizontal=int(column)-columns+1;
    }
    std::size_t code_position(Point point){
        const auto starts=editor.line_starts();const auto area=content();
        const auto row=std::size_t(std::clamp(scroll[1]+(point.y-area.y)/px(16),0,int(starts.size()-1)));
        const auto line=editor.line(row,starts);const auto begin=std::min<std::size_t>(horizontal,line.size());
        const int x=point.x-area.x-px(44);std::size_t column=begin;
        RenderQueue metrics;metrics.fonts=fonts;
        for(;column<line.size() && column<begin+512;++column){
            const int width=fonts?measure_text(metrics,expand_code(line.substr(begin,column-begin+1)),0).x:int(column-begin+1)*px(7);
            if(width>=x)break;
        }
        return starts[row]+column;
    }
    void edit_keyboard(const InputMessage& m){
        if(m.message==0x102){
            if(!ctrl && (m.parameter>=32 || m.parameter==9 || m.parameter==10 || m.parameter==13)){
                const char16_t c=m.parameter==13?u'\n':char16_t(m.parameter);
                if(!editor.insert(std::u16string_view(&c,1)))status=u"Editor limit reached.";
            }
            follow_caret();return;
        }
        if(m.message!=0x100)return;
        if(ctrl){
            auto [a,b]=editor.selection();
            if(m.parameter=='S')save_editor();
            else if(m.parameter=='A')editor.select_all();
            else if(m.parameter=='Z')editor.undo();
            else if((m.parameter=='C'||m.parameter=='X') && a!=b){if(copy_text(clipboard_window,std::u16string_view(editor.text).substr(a,b-a))){if(m.parameter=='X')editor.insert(u"");}else status=u"Clipboard is unavailable.";}
            else if(m.parameter=='V'){if(auto pasted=paste_text();pasted && !editor.insert(*pasted))status=u"Pasted text exceeds the editor limit.";}
            else if(m.parameter==36 || m.parameter==35)editor.edge(m.parameter==35,shift,true);
        }else{
            if(m.parameter==8)editor.erase(true);
            else if(m.parameter==46)editor.erase(false);
            else if(m.parameter==37 || m.parameter==39)editor.step(m.parameter==37?-1:1,shift);
            else if(m.parameter==38 || m.parameter==40)editor.vertical(m.parameter==38?-1:1,shift);
            else if(m.parameter==33 || m.parameter==34)editor.vertical((m.parameter==33?-1:1)*std::max(1,content().height/px(16)),shift);
            else if(m.parameter==36 || m.parameter==35)editor.edge(m.parameter==35,shift);
            else if(m.parameter==27){focused=false;status=u"Edits kept. Use Save or Cancel when ready.";}
        }
        follow_caret();
    }
    void toggle_startup() {
        const auto i=index();
        if(i==manager.records().size()){status=u"Select a script first.";return;}
        const bool next=manager.records()[i].startup==0;
        status=manager.set_startup(i,next)?(next?u"Auto-load enabled for this script.":u"Auto-load disabled for this script."):u"Could not save auto-load. Previous setting kept.";
    }
    void action() {
        if(!settings.enabled) {status=u"Enable scripts in CONFIG > Lua first.";return;}
        const auto i=index();if(i==manager.records().size()) {status=u"Select a script first.";return;}
        const bool loaded=manager.loaded(selected);
        const bool ok=loaded?manager.unload(i):manager.load(i);
        scripts.activate();
        status=ok?(loaded?u"Script unloaded.":u"Script loaded."):u"Action failed; check the game console.";
    }
    int rows() const {return page==0?int(filtered().size()):page==1?int(editor.active?editor.line_starts().size():source.lines.size()):int(source.features.size());}
    void clamp_scroll() {const int row=px(page==1?16:24);scroll[page]=std::clamp(scroll[page],0,std::max(0,rows()-std::max(1,content().height/row)));}
};
LuaWorkspace::LuaWorkspace(ScriptsMenu& scripts,script::ScriptManager& manager,ScriptsMenuValues settings,std::uint32_t parent_tab,script::UiBindings& ui)
 :data_(std::make_unique<Data>(scripts,manager,settings,parent_tab,ui)){
    ui.workspace_context=data_.get();
    ui.workspace_changed=[](void* context){static_cast<Data*>(context)->synchronize();};
    ui.workspace_reset=[](void* context){static_cast<Data*>(context)->reset_features();};
}
LuaWorkspace::~LuaWorkspace(){auto& d=*data_;d.reset_features();if(d.ui.workspace_context==data_.get()){d.ui.workspace_context=nullptr;d.ui.workspace_changed=d.ui.workspace_reset=nullptr;}}
void LuaWorkspace::open(){auto& d=*data_;d.visible=true;d.selecting=d.ctrl=d.shift=false;d.focused=d.search_focus=d.resizing=false;d.blur_features();}
void LuaWorkspace::toggle(){auto& d=*data_;d.visible=!d.visible;d.selecting=d.ctrl=d.shift=false;d.focused=d.search_focus=d.resizing=false;d.blur_features();}
void LuaWorkspace::draw(MenuWindow& main,RenderQueue& q,std::uint32_t accent) {
    render(main,q,accent,q.screen());
}
void LuaWorkspace::render(MenuWindow& main,RenderQueue& q,std::uint32_t accent,Point viewport) {
    auto& d=*data_;
    if(!d.visible || main.navigation.active_tab!=d.parent_tab){d.focused=d.search_focus=d.resizing=d.selecting=d.ctrl=d.shift=false;d.bounds={};d.blur_features();return;}
    d.fonts=q.fonts;d.clipboard_window=main.native_window;
    d.scale=std::clamp(main.input.scale,0.5f,3.f);
    d.bounds=workspace_dock_bounds({main.position.x,main.position.y,main.geometry.size.x,main.geometry.size.y},viewport,d.px(d.width),d.scale);
    if(d.bounds.width==0) {
        q.text(main.position.x,main.position.y-20,theme::text,0,main.geometry.size.x,u"Lua workspace: move the main menu to leave room beside it.");return;
    }
    if(!d.initialized && d.settings.enabled) {
        try{d.refresh();}catch(const std::exception&){d.initialized=true;d.status=u"Could not refresh scripts. Use Refresh to retry.";}
    }
    const auto saved=q.get_bounds();const bool reset=q.is_bounds_reset();
    q.reset_bounds(true);q.set_bounds({d.bounds.x,d.bounds.y,d.bounds.width,d.bounds.height});
    q.rectangle({d.bounds.x,d.bounds.y,d.bounds.width,d.bounds.height,theme::canvas});
    q.rectangle_outline({d.bounds.x,d.bounds.y,d.bounds.width,d.bounds.height,theme::border},1);
    q.rectangle({d.bounds.x+1,d.bounds.y+1,d.bounds.width-2,d.px(2),accent});
    const auto text=[&](int x,int y,std::u16string_view value,std::uint32_t color=theme::text,int max=-1){q.text(d.bounds.x+d.px(x),d.bounds.y+d.px(y),color,0,max<0?d.bounds.width-d.px(x+10):max,value);};
    const auto button=[&](Rectangle r,std::u16string_view label,bool active=false){q.rectangle({r.x,r.y,r.width,r.height,active?theme::raised:theme::panel});q.rectangle_outline({r.x,r.y,r.width,r.height,active?accent:theme::border},1);q.text(r.x+d.px(7),r.y+d.px(6),theme::text,0,r.width-d.px(12),label);};
    text(12,11,u"LUA WORKSPACE",accent);q.text(d.bounds.x+d.bounds.width-d.px(24),d.bounds.y+d.px(11),theme::muted,0,d.px(20),u"X");
    if(d.bounds.width>d.px(335)){
        std::size_t loaded=0;for(const auto& script:d.manager.records())if(d.manager.loaded(script.name))++loaded;
        text(173,11,number(loaded)+u" loaded / "+number(d.manager.records().size()),theme::muted,d.px(155));
    }
    const int tab_width=(d.bounds.width-d.px(20))/3;
    const std::array<std::u16string_view,3> tabs{u"Scripts",u"Code",u"Features"};
    for(int i=0;i<3;++i) button({d.bounds.x+d.px(10)+i*tab_width,d.bounds.y+d.px(34),tab_width-d.px(2),d.px(26)},tabs[i],d.page==i);
    if(d.page==0) {
        const auto r=d.box(10,68,-122,24);q.rectangle({r.x,r.y,r.width,r.height,d.search_focus?theme::raised:theme::panel});
        text(16,74,d.query.empty()?(d.search_focus?u"Type to filter...":u"Search scripts..."):d.query,theme::text,r.width-d.px(12));
        const auto selected_index=d.index();const bool autoload=selected_index<d.manager.records().size() && d.manager.records()[selected_index].startup!=0;
        button({d.bounds.x+d.bounds.width-d.px(112),d.bounds.y+d.px(68),d.px(102),d.px(24)},autoload?u"Auto-load: On":u"Auto-load: Off",autoload);
        const int bw=(d.bounds.width-d.px(24))/3;
        button({d.bounds.x+d.px(10),d.bounds.y+d.px(98),bw,d.px(24)},u"Refresh");
        button({d.bounds.x+d.px(12)+bw,d.bounds.y+d.px(98),bw,d.px(24)},!d.selected.empty()&&d.manager.loaded(d.selected)?u"Unload":u"Load");
        button({d.bounds.x+d.px(14)+2*bw,d.bounds.y+d.px(98),bw,d.px(24)},u"View code");
    } else {
        text(12,74,d.selected.empty()?u"No script selected":d.selected,accent);
        if(d.page==1){
            button(d.box(10,98,70,24),d.editor.active?u"Save":u"Edit",d.editor.dirty());
            button(d.box(86,98,d.editor.active?70:110,24),d.editor.active?(d.editor.dirty()?u"Cancel":u"Done"):u"Refresh source");
            text(d.editor.active?166:206,104,d.editor.active?(d.editor.dirty()?u"Editing *":u"Editing"):u"Read-only",0xff999999);
        }else{
            button(d.box(10,98,120,24),d.features()?u"Scroll to top":u"Refresh source");
            text(140,104,d.features()?u"Live controls":u"Descriptions",0xff999999);
        }
    }
    d.clamp_scroll();const auto area=d.content();
    if(auto* group=d.features();group && d.page==2) group->layout(area,main.input);q.set_bounds({area.x,area.y,area.width,area.height});
    const int row=d.px(d.page==1?16:24), count=std::max(0,area.height/row);
    if(d.page==0) {
        const auto filtered=d.filtered();auto records=d.manager.records();
        for(int n=0;n<count && d.scroll[0]+n<int(filtered.size());++n) {
            const auto& record=records[filtered[d.scroll[0]+n]];const int y=area.y+n*row;
            if(record.name==d.selected){q.rectangle({area.x,y,area.width,row,theme::raised});q.rectangle({area.x,y,2,row,accent});}
            q.rectangle({area.x+area.width-d.px(70),y+d.px(3),d.px(67),row-d.px(6),d.manager.loaded(record.name)?theme::tint(accent,0x20):theme::panel});
            q.text(area.x+d.px(7),y+d.px(5),d.manager.loaded(record.name)?accent:0xffcccccc,0,area.width-d.px(80),record.name);
            q.text(area.x+area.width-d.px(66),y+d.px(5),0xff999999,0,d.px(66),d.manager.loaded(record.name)?u"Loaded":u"Unloaded");
        }
        if(filtered.empty()) q.text(area.x+4,area.y+6,0xff999999,0,area.width,u"No matching scripts.");
    } else if(d.page==1) {
        d.prepare_syntax();
        q.rectangle({area.x,area.y,d.px(39),area.height,theme::panel});
        if(d.editor.active){
            const auto starts=d.editor.line_starts();const auto [caret_row,caret_column]=d.editor.line_column();const auto [sel_a,sel_b]=d.editor.selection();
            for(int n=0;n<count && d.scroll[1]+n<int(starts.size());++n){
                const auto i=std::size_t(d.scroll[1]+n);const auto line=d.editor.line(i,starts);
                const auto offset=std::min<std::size_t>(d.horizontal,line.size());
                const auto width_to=[&](std::size_t col){const auto value=expand_code(line.substr(offset,col-offset));return q.fonts?measure_text(q,value,0).x:int(value.size())*d.px(7);};
                const auto left=std::max(sel_a,starts[i]+offset),right=std::min(sel_b,starts[i]+line.size());
                if(i==caret_row)q.rectangle({area.x+d.px(40),area.y+n*row,area.width-d.px(40),row,0x552d2721});
                if(left<right){const int x=width_to(left-starts[i]),w=width_to(right-starts[i])-x;q.rectangle({area.x+d.px(44)+x,area.y+n*row,w,row,0x80584a37});}
                q.text(area.x,area.y+n*row,theme::muted,0,d.px(42),number(i+1));
                d.draw_syntax(q,area.x+d.px(44),area.y+n*row,area.width-d.px(44),i,offset);
                if(d.focused && i==caret_row && caret_column>=offset){const int x=area.x+d.px(44)+width_to(caret_column);q.rectangle({x,area.y+n*row,1,row,accent});}
            }
        }else{
            for(int n=0;n<count && d.scroll[1]+n<int(d.source.lines.size());++n) {
                const auto i=std::size_t(d.scroll[1]+n);const auto& line=d.syntax_lines[i].text;
                q.text(area.x,area.y+n*row,theme::muted,0,d.px(42),number(i+1));
                const auto offset=std::min<std::size_t>(std::size_t(d.horizontal),line.size());
                d.draw_syntax(q,area.x+d.px(44),area.y+n*row,area.width-d.px(44),i,offset);
            }
            if(d.source.lines.empty()) q.text(area.x+4,area.y+6,0xff999999,0,area.width,d.source.message.empty()?u"Select a script in Scripts.":d.source.message);
        }
    } else if(auto* group=d.features()) {
        group->category.draw(q,{area.x,area.y},accent);
    } else {
        for(int n=0;n<count && d.scroll[2]+n<int(d.source.features.size());++n)
            q.text(area.x+4,area.y+n*row+d.px(4),theme::text,0,area.width-d.px(8),d.source.features[d.scroll[2]+n]);
        if(d.source.features.empty()) {
            q.text(area.x+4,area.y+d.px(8),0xffbbbbbb,0,area.width,u"Feature descriptions are not supplied yet.");
            q.text(area.x+4,area.y+d.px(35),0xff999999,0,area.width,u"Script controls stay in their current tabs.");
        }
    }
    q.set_bounds({d.bounds.x,d.bounds.y,d.bounds.width,d.bounds.height});
    text(12,int((d.bounds.height-d.px(33))/d.scale),d.page==2 && d.features()?u"Live controls: "+d.selected:d.status,theme::muted);
    text(12,int((d.bounds.height-d.px(17))/d.scale),d.page==1?(d.editor.active?u"Ctrl+S: save | Ctrl+Z: undo | Save does not reload":u"Wheel: lines | Shift+wheel: columns"):d.page==2 && d.features()?u"Wheel to scroll | Changes apply immediately":u"Wheel to scroll | Drag right edge to resize",0xff777777);
    q.set_bounds(saved);q.reset_bounds(reset);
}
bool LuaWorkspace::dispatch(MenuWindow& main,WindowMessage& message) {
    auto& d=*data_;if(!d.visible || main.navigation.active_tab!=d.parent_tab || !d.bounds.width) return false;
    const auto& m=message.input;
    if(m.message==0x100 || m.message==0x101){if(m.parameter==17)d.ctrl=m.message==0x100;if(m.parameter==16)d.shift=m.message==0x100;}
    if(m.message>=0x100 && m.message<=0x102) {
        if(!d.focused) return false;
        if(d.page==1 && d.editor.active){d.edit_keyboard(m);return true;}
        if(d.page==2 && d.features() && d.feature_input(m,{})) return true;
        if(m.message==0x102) {
            if(d.search_focus && m.parameter>=32 && m.parameter<65536 && d.query.size()<80){d.query.push_back(char16_t(m.parameter));d.scroll[0]=0;}
            return true;
        }
        if(m.message==0x101) return true;
        if(m.parameter==27){d.focused=d.search_focus=false;return true;}
        if(m.parameter==8 && d.search_focus && !d.query.empty()){d.query.pop_back();d.scroll[0]=0;}
        if(m.parameter==38) --d.scroll[d.page];
        if(m.parameter==40) ++d.scroll[d.page];
        if(m.parameter==33) d.scroll[d.page]-=12;
        if(m.parameter==34) d.scroll[d.page]+=12;
        if(m.parameter==36) d.scroll[d.page]=0;
        if(m.parameter==35) d.scroll[d.page]=d.rows();
        if(d.page==1 && m.parameter==37) d.horizontal=std::max(0,d.horizontal-8);
        if(d.page==1 && m.parameter==39) d.horizontal=std::min(4096,d.horizontal+8);
        d.clamp_scroll();return true;
    }
    if(m.message<0x200 || m.message>0x20e) return false;
    auto point=mouse_point(m);
    if(m.message==0x20a && !main.event_services.screen_to_client(main.event_services.context,main.native_window,point)) return false;
    if(d.page==1 && d.editor.active && (d.selecting || contains(d.content(),point))){
        if(m.message==0x201){d.focused=true;d.search_focus=false;d.editor.position(d.code_position(point),d.shift);d.selecting=true;return true;}
        if(m.message==0x200 && d.selecting){d.editor.position(d.code_position(point),true);return true;}
        if(m.message==0x202 && d.selecting){d.selecting=false;return true;}
    }
    if(d.resizing) {
        if(m.message==0x202){d.resizing=false;d.blur_features();return true;}
        if(m.message==0x200){d.width=std::clamp(int((point.x-d.bounds.x)/d.scale),220,700);return true;}
    }
    if(d.page==2 && d.features()) {
        auto* group=d.features();
        if(contains(d.content(),point) || group->input.button_flags&3u ||
           (group->tab.focused_widget() && group->tab.focused_widget()->input_priority()>0)) {
            d.focused=true;d.search_focus=false;
            if(d.feature_input(m,point)) return true;
        }
    }
    if(!contains(d.bounds,point)) {if(m.message==0x201) d.focused=d.search_focus=false;return false;}
    if(m.message==0x20a){const int ticks=std::int16_t(m.parameter>>16)/120;if(d.page==1 && (m.parameter&4)) d.horizontal=std::clamp(d.horizontal-ticks*8,0,4096);else d.scroll[d.page]-=ticks*3;d.clamp_scroll();return true;}
    if(m.message!=0x201) return true;
    d.focused=true;d.search_focus=false;
    try {
        if(point.y<d.bounds.y+d.px(30) && point.x>d.bounds.x+d.bounds.width-d.px(35)){toggle();return true;}
        if(point.x>d.bounds.x+d.bounds.width-d.px(5)){d.resizing=true;return true;}
        const int tw=(d.bounds.width-d.px(20))/3;
        for(int i=0;i<3;++i) if(contains({d.bounds.x+d.px(10)+i*tw,d.bounds.y+d.px(34),tw,d.px(26)},point)){if(d.page==2 && d.features()) d.features()->tab.reset_input();d.page=i;if(i && d.source.path.empty() && d.source.message.empty()) d.read_source();return true;}
        if(d.page==0 && contains({d.bounds.x+d.bounds.width-d.px(112),d.bounds.y+d.px(68),d.px(102),d.px(24)},point)){d.toggle_startup();return true;}
        if(d.page==0 && contains(d.box(10,68,-122,24),point)){d.search_focus=true;return true;}
        if(point.y>=d.bounds.y+d.px(98) && point.y<d.bounds.y+d.px(122)) {
            if(d.page==1){
                if(contains(d.box(10,98,70,24),point)){if(d.editor.active)d.save_editor();else d.edit_source();}
                else if(d.editor.active && contains(d.box(86,98,70,24),point)){const bool changed=d.editor.dirty();d.editor.cancel();d.read_source();d.status=changed?u"Unsaved edits discarded.":u"Editing closed.";}
                else if(!d.editor.active && contains(d.box(86,98,110,24),point))d.read_source();
                return true;
            }
            if(d.page){if(d.page==2 && d.features()) d.features()->category.scroll.position=0;else d.read_source();return true;}
            const int bw=(d.bounds.width-d.px(24))/3;
            if(point.x<d.bounds.x+d.px(10)+bw) d.refresh();
            else if(point.x<d.bounds.x+d.px(12)+2*bw) d.action();
            else {d.page=1;d.read_source();}
            return true;
        }
        if(d.page==0 && contains(d.content(),point)) {
            const auto list=d.filtered();const auto row=d.scroll[0]+(point.y-d.content().y)/d.px(24);
            if(row>=0 && row<int(list.size())){
                const auto name=d.manager.records()[list[row]].name;
                if(name!=d.selected && d.editor.dirty()){d.status=u"Save or Cancel edits before selecting another script.";return true;}
                if(name!=d.selected){d.editor.cancel();d.selected=name;d.source={};}
                d.status=u"Selected: "+d.selected;
            }
        }
    } catch(const std::exception&) {d.status=u"Workspace action failed. Check the game console.";}
    return true;
}
}
