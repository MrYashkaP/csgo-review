#pragma once
#include "skeet/menu_window.hpp"
#include "skeet/menu/scripts_menu.hpp"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
namespace skeet::script { class ScriptManager; class UiBindings; }
namespace skeet::ui {
struct LuaSourceDocument {
    std::u16string path, message, text, last_backup;
    std::string original_bytes;
    bool editable=false, utf8_bom=false, crlf=false;
    std::vector<std::u16string> lines, features;
    bool truncated = false;
};
bool workspace_script_name_valid(std::u16string_view) noexcept;
LuaSourceDocument read_workspace_source(const std::filesystem::path& directory,
                                       std::u16string_view name, std::size_t limit = 512*1024);
bool save_workspace_source(LuaSourceDocument&, std::u16string_view text, std::u16string& error);
Rectangle workspace_dock_bounds(Rectangle main, Point screen, int requested_width, float scale);
class LuaWorkspace final : public MenuCompanion {
public:
    LuaWorkspace(ScriptsMenu&, script::ScriptManager&, ScriptsMenuValues, std::uint32_t parent_tab, script::UiBindings&);
    ~LuaWorkspace() override;
    void open();
    void toggle();
    void draw(MenuWindow&, RenderQueue&, std::uint32_t) override;
    bool dispatch(MenuWindow&, WindowMessage&) override;
    // Same command writer with an explicit viewport for offline rendering/tests.
    void render(MenuWindow&, RenderQueue&, std::uint32_t, Point viewport);
private:
    struct Data;
    std::unique_ptr<Data> data_;
};
}
