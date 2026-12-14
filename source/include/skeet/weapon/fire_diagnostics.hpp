#pragma once
#include "fire_state.hpp"
namespace skeet::weapon {
struct FireReadinessDiagnostic {
    const char* reason = "not_evaluated";
    float time = 0, next_primary = 0, next_player = 0;
    int ammunition = 0;
};
// Same evaluator and engine queries; additionally identifies its primary-fire gate.
FireState evaluate_fire_state_diagnostic(const FireStateBindings&, void* player, void* weapon,
    const client::Command&, FireReadinessDiagnostic&);
}
