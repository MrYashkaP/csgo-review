#include "skeet/script/manager.hpp"
#include "skeet/script/ui.hpp"
#include <algorithm>
#include <stdexcept>

namespace skeet::script {
ScriptManager::ScriptManager(Bridge& bridge, ShutdownState& shutdown, UiBindings& ui,
                             ScriptRuntime& runtime, std::span<BuiltinModule> builtins,
                             ScriptFileSystem& files, SettingsStateBinding settings,
                             SettingsPersistence* persistence) noexcept
    : bridge_(bridge), shutdown_(shutdown), ui_(ui), runtime_(runtime), builtins_(builtins),
      files_(files), settings_(settings), persistence_(persistence) {
    runtime_.builtins = builtins_;
    runtime_.ui_bindings = &ui_;
    bridge_.ui_bindings = &ui_;
    shutdown_.ui = &ui_;
}
bool ScriptManager::ready() const noexcept {
    return bridge_.state != nullptr;
}
bool ScriptManager::loaded(std::u16string_view name) const {
    return script_is_loaded(name, builtins_, loaded_files_);
}
void ScriptManager::refresh() {
    records_ = discover_scripts(builtins_, files_, settings_.get());
}
void ScriptManager::startup_changed() {
    auto* settings = settings_.get();
    if (!settings)
        return;
    settings->script_hashes = startup_script_hashes(records_);
    (void)persist_settings();
}
bool ScriptManager::set_startup(std::size_t index,bool enabled) {
    auto* state=settings_.get();
    if(index>=records_.size() || !state || !persistence_) return false;
    const auto previous=records_[index].startup;
    const auto hashes=state->script_hashes;
    records_[index].startup=std::uint8_t(enabled);
    state->script_hashes=startup_script_hashes(records_);
    const auto rollback=[&]{records_[index].startup=previous;state->script_hashes=hashes;};
    const auto& name=records_[index].name;
    const bool builtin=!name.empty() && name.front()==u'*';
    const auto hash=script_name_hash(name)^0x92CA5DF1u;
    if(enabled!=builtin && std::find(state->script_hashes.begin(),state->script_hashes.end(),hash)==state->script_hashes.end()) {rollback();return false;}
    try {if(!persist_settings()){rollback();return false;}}
    catch(...){rollback();throw;}
    return true;
}
bool ScriptManager::persist_settings() {
    if (!persistence_)
        throw std::logic_error("Script settings persistence is not bound");
    return persistence_->persist(0, 0);
}
ConfigBytes ScriptManager::save_ui_values() const {
    return save_script_ui_values(ui_);
}
void ScriptManager::restore_ui_values(std::span<const std::byte> bytes) {
    restore_script_ui_values(ui_, bytes, preserve_hotkey_toggle);
}
void ScriptManager::shutdown() {
    notify_shutdown(bridge_);
    destroy_runtime(shutdown_);
}
void ScriptManager::initialize() { //4335BBBF
    notify_shutdown(bridge_);
    const auto saved = save_ui_values();
    destroy_runtime(shutdown_);
    initialize_modules(loaded_files_);
    if (ready())
        restore_ui_values(saved);
}
bool ScriptManager::load(std::size_t index) {
    return index < records_.size() && load_name(records_[index].name);
}
bool ScriptManager::unload(std::size_t index) {
    return index < records_.size() && unload_name(records_[index].name);
}
} // namespace skeet::script
