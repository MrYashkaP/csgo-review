#include "skeet/client/global_config_initializers.hpp"
#include "skeet/client/native_startup.hpp"
#include "skeet/engine/native_data_image.hpp"
#include "skeet/esp/other_config.hpp"
#include "skeet/esp/effects_config.hpp"
#include "skeet/esp/model_color_config.hpp"
#include "skeet/menu/settings_menu_storage.hpp"
#include "skeet/misc/config.hpp"
#include "skeet/rage/settings.hpp"
#include "../src/menu/config_binding.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool value, const char* description) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", description); std::exit(1); }
}
int main() {
    using namespace skeet;
    auto data = engine::NativeDataImage::create_source();
    StandaloneConfigRegistries registry;
    rage::GlobalSettings rage;
    esp::OtherEspSettings other;
    esp::EffectsSettings effects;
    esp::ColoredModelsSettings models;
    misc::AntiUntrustedConfig anti_untrusted;
    misc::HideFromObsConfig hide_from_obs;
    misc::CustomEventsConfig events;
    misc::FreeLookConfig free_look;
    ui::SettingsMenuStorage settings;
    client::GlobalConfigInitializerBindings bindings{
        registry, rage, other, effects, models, anti_untrusted, hide_from_obs,
        events, free_look, settings};
    client::NativeStartupSources startup(*data, {0x43484F06u, &bindings, [](void*) {}});
    client::bind_global_config_initializers(startup, bindings);
    // Exercise the actual live rage_enabled callback, not initialize_settings.
    startup.initialize(0x278, 0x434937B3u);
    auto* registered = find_config(registry.descriptors, 0xA731C091u);
    check(registered != nullptr, "live startup registers consensus descriptor before menu creation");
    check(registered == &rage.require_pose_consensus, "menu and runtime share the same descriptor");
    check(rage.require_pose_consensus.value == 1, "registered default remains enabled");
    constexpr ui::menu_detail::Requirement requirements[]{{0xA731C091u, ConfigType::boolean}};
    ui::menu_detail::require_settings(registry, requirements);
    auto* value = ui::menu_detail::value<BooleanConfig>(registry, 0xA731C091u);
    *value = 0;
    check(rage.require_pose_consensus.value == 0, "menu value changes the runtime option");
    std::puts("PASS: live startup callback, menu descriptor lookup, defaults and shared runtime value");
}
