#include "skeet/rage/command_owner.hpp"
#include "skeet/rage/acquisition_frame.hpp"
#include "skeet/rage/final_target_context.hpp"
#include "skeet/rage/post_firing.hpp"
#include "skeet/legit/runtime.hpp"
#include "skeet/movement/extrapolation.hpp"
#include <algorithm>
#include "targeting_pipeline_detail.hpp"
#include <bit>
#include <cstring>
#include "skeet/rage/burst_continuation.hpp"
#include "skeet/rage/aim_fire_event.hpp"
#include "skeet/rage/pending_shot_publication.hpp"
#include "skeet/rage/shot_diagnostics.hpp"
#include <memory>
#include <cmath>
#include "skeet/rage/feedback_owner.hpp"
#include "skeet/misc/logs.hpp"

namespace skeet::rage {
namespace {
template <class T> T field(const void* object, std::ptrdiff_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
FiringState firing_state(const client::CommandFrame& frame, std::uint8_t& send_packet) noexcept {
    FiringState result;
    result.flags = frame.flags;
    result.weapon_id = frame.weapon_id_d8;
    result.marker = frame.command_number_ac;
    result.previous_tick = frame.tick_base_c8;
    result.current_tick = std::bit_cast<std::int32_t>(frame.field_1d8);
    result.field_fc = frame.choke_limit_fc;
    result.field_15c = frame.choked_15c;
    result.field_1d4 = std::bit_cast<std::int32_t>(frame.field_1d4);
    result.field_198 = field<float>(&frame, 0x198);
    result.reference_angles = {frame.previous_command.angles[0], frame.previous_command.angles[1],
                               frame.previous_command.angles[2]};
    result.recoil = frame.recoil_angles_9c;
    result.origin = frame.origin_dc;
    result.bone_origin = frame.origin_10c;
    result.field_84 = frame.view_height_84;
    result.field_a8 = frame.player_field_a8;
    result.field_164 = frame.height_164;
    result.special_threshold = frame.postpone_fire_1e4;
    result.angle_step = frame.maximum_angle_step_1e8;
    result.send_packet = &send_packet;
    return result;
}
void publish_firing_state(client::CommandFrame& frame, const FiringState& state) noexcept {
    // These are the frame members written by readiness/angles/commit. The
    // remaining projection fields are inputs and retain their native bytes.
    frame.flags = state.flags;
    frame.tick_base_c8 = state.previous_tick;
    frame.origin_dc = state.origin;
    frame.view_height_84 = state.field_84;
}
void update_extrapolation_preview(AcquisitionStorage& storage, const TargetCandidate* candidate,
                                  const AcquisitionRecordBindings& records,
                                  const TargetBindings& targets, const GlobalSettings& settings) {
    storage.extrapolation_preview.clear();
    if (!candidate || !settings.extrapolation_rework.value ||
        !settings.extrapolation_visualize.value)
        return;
    const auto& evaluation = acquisition_evaluation_for(storage, *candidate);
    if (evaluation.extrapolated) {
        storage.extrapolation_preview.publish(evaluation.record);
        return;
    }
    if (!candidate->entity_index || candidate->entity_index > 64)
        return;
    const auto* history = records.players.get(candidate->entity_index);
    if (!history || history->history.count < 3)
        return;
    const auto& newest = history->history.at(0).header;
    const auto gap =
        std::int64_t(newest.simulation_tick) - history->history.at(1).header.simulation_tick;
    if (gap < 1 || gap > 16)
        return;
    auto* player = engine::invoke<void*>(targets.entity_list, 3, candidate->entity_index);
    const auto forecast = forecast_extrapolation_hull(
        player, *history, std::int32_t(gap), records.extrapolation.movement, records.live_movement);
    if (forecast)
        storage.extrapolation_preview.publish(esp::ExtrapolationPreviewBox{
            {forecast->position.x, forecast->position.y, forecast->position.z},
            forecast->hull_maximum.z});
}
}
void process_rage_command_phase2(CommandOwner& owner, void* player, void* weapon,
                                 client::Command& command, std::array<float, 3>& incoming,
                                 std::uint8_t& send_packet) {
    process_rage_command_phase2(owner.state, player, weapon, command, incoming, send_packet,
                                owner.phase2);
}
void process_rage_phase6(CommandOwner& owner, const client::CommandFrame& frame,
                         const client::Command& command) {
    process_rage_phase6(frame, command, owner.phase6);
}
void capture_rage_command_frame(CommandOwner& owner, const client::CommandFrame& frame) noexcept {
    capture_rage_command_frame(owner.state, frame);
}
void process_rage_command(CommandOwner& owner, client::CommandFrame& original, void* player,
                          client::Command& command, std::uint8_t& send_packet) {
    burst_continuation.reset();
    auto& state = owner.state;
    auto& storage = owner.acquisition;
    auto preamble = prepare_rage_command(state, original, command, player, storage, owner.preamble);
    switch (preamble.continuation) {
    case PreambleContinuation::no_weapon:
        storage.extrapolation_preview.clear();
        finish_rage_command(state, preamble, original, player, owner.tail,
                            PreambleTailEntry::return_only);
        return;
    case PreambleContinuation::inactive:
        storage.extrapolation_preview.clear();
        finish_rage_command(state, preamble, original, player, owner.tail,
                            PreambleTailEntry::actions);
        return;
    case PreambleContinuation::ammunition:
        finish_rage_command(state, preamble, original, player, owner.tail,
                            PreambleTailEntry::after_firing);
        return;
    case PreambleContinuation::single_target:
    case PreambleContinuation::multiple_targets:
        break;
    }
    auto& frame = *preamble.frame;
    auto& selected_command = *preamble.command;
    auto current_lifetime = std::make_shared<AcquisitionFrameBindings>(state, preamble, owner.preamble.prediction_time,
                                     owner.preamble.yaw_target.handle,
                                     owner.preamble.scheduler_flags, owner.single_target,
                                     owner.multiple_targets, owner.settings_menu);
    auto& current = *current_lifetime;
    const bool single = preamble.continuation == PreambleContinuation::single_target;
    bool acquired = true;
    if (single)
        acquired = acquire_single_target(state, preamble, storage, current.single);
    else
        acquire_multiple_targets(state, preamble, storage, current.multiple);
    auto& scanner = single ? current.single.records.scanner : current.multiple.records.scanner;
    TargetBatch batch;
    // A missing single selection jumps directly to54908, bypassing the
    // completion traversal, job drain and per-player cleanup.
    if (acquired)
        batch = rank_completed_target_candidates(storage.candidates, state.completed, state.flags,
                                                 state.target_mask, scanner.targeting);
    const FinalTargetContextBindings final_target{scanner, owner.final_target.current_bone_counter,
                                                  owner.settings_menu, owner.final_target.jobs};
    auto choice = select_acquired_target_for_shot(batch, storage, frame, state, final_target);
    update_extrapolation_preview(storage,
                                 choice.candidate ? choice.candidate
                                                  : (batch.count ? batch.candidates[0] : nullptr),
                                 single ? current.single.records : current.multiple.records,
                                 scanner.targeting, owner.preamble.settings);
    RageShotCommitState commit{state.flags, owner.preamble.scheduler_flags,
                               owner.preamble.selected_marker, send_packet};
    TargetFiringResult firing{
        batch.count ? TargetFiringStatus::rejected_batch : TargetFiringStatus::empty_batch, choice};
    if (choice.candidate) {
        const auto& evaluation = acquisition_evaluation_for(storage, *choice.candidate);
        const TargetFiringTiming timing{evaluation.requested_tick,
                                        evaluation.record.header.simulation_tick};
        auto firing_frame = firing_state(frame, send_packet);
        RageShotState shot{
            frame.flags, frame.weapon_id_d8, frame.postpone_fire_1e4, {}, frame.command_number_ac};
        auto readiness = owner.readiness;
        readiness.tick_interval = owner.preamble.interval;
        readiness.correction_time = 0.5f;
        readiness.enabled = owner.preamble.settings.automatic_fire.value != 0;
        readiness.mode_enabled = owner.preamble.settings.silent_aim.value != 0;
        readiness.send_mode = owner.preamble.send_mode;
        readiness.committed_marker = owner.preamble.selected_marker;
        readiness.command_marker = owner.preamble.current_sequence;
        if (frame.weapon_id_d8 == 64)
            readiness.revolver_gate =
                field<float>(reinterpret_cast<const void*>(std::uintptr_t(frame.weapon_address)),
                             owner.phase2.offsets.fire_state.next_secondary);
        readiness.scheduler_flags = commit.context_flags;
        const FiringTargetData target{*choice.candidate, timing.field_b4, timing.field_13c};
        const auto ready =
            evaluate_firing_readiness(firing_frame, target, preamble.firing, owner.firing_shared,
                                      selected_command, readiness);
        if (ready == FiringReadiness::retained_target)
            firing = {TargetFiringStatus::retained_target, choice};
        else if (ready == FiringReadiness::stopped)
            firing = {TargetFiringStatus::readiness_stopped, choice};
        else {
            auto post = owner.post_angles;
            post.player = player;
            post.enabled = owner.preamble.settings.automatic_fire.value != 0;
            post.send_mode = owner.preamble.send_mode;
            post.recoil_option = owner.preamble.settings.remove_recoil.value != 0;
            post.compensate_recoil =
                legit::recoil_compensation_enabled(
                    owner.tail.legit_settings,
                    std::uint32_t(std::int32_t(std::int8_t(frame.weapon_kind_124))),
                    owner.preamble.input) ||
                !post.recoil_option;
            commit.command_flags = owner.preamble.scheduler_flags;
            firing = targeting_detail::aim_and_commit_target(
                choice, firing_frame, preamble.firing, selected_command, shot, commit, readiness,
                post,
                single ? current.single.records.bone_runtime
                       : current.multiple.records.bone_runtime);
        }
        publish_firing_state(frame, firing_frame);
        state.flags = commit.context_flags;
        if (firing.status == TargetFiringStatus::recorded) {
            std::memcpy(reinterpret_cast<std::byte*>(&frame) + 0xE8, shot.selected_aim_point.data(),
                        sizeof shot.selected_aim_point);
            owner.preamble.selected_marker = commit.last_committed_marker;
            owner.preamble.scheduler_flags = commit.command_flags;
            if ((frame.weapon_id_d8 == 11 || frame.weapon_id_d8 == 38) &&
                evaluation.target_handle != UINT32_MAX && evaluation.requested_tick >= 0) {
                auto snapshot = std::make_shared<AcquisitionEvaluation>();
                snapshot->native = evaluation.native;
                snapshot->settings = evaluation.settings;
                snapshot->requested_tick = evaluation.requested_tick;
                snapshot->extrapolated = evaluation.extrapolated;
                snapshot->extrapolation_ticks = evaluation.extrapolation_ticks;
                snapshot->target_handle = evaluation.target_handle;
                const auto selected = *choice.candidate;
                const auto final_context = final_target;
                const bool compensate = (frame.flags & 0x10u) != 0;
                burst_continuation.parent = command.number;
                burst_continuation.weapon = frame.weapon_address;
                burst_continuation.armed = true;
                burst_continuation.interval = owner.preamble.interval;
                burst_continuation.report = [&owner](const BurstContinuation& p, const char* outcome) {
                    const auto* runtime = feedback_owner_runtime(owner.post_firing.pending_shots.active);
                    if (!runtime) return;
                    const float gap_ms = p.selected_tick != -1 && p.first_tick != -1
                        ? float(std::int64_t(p.selected_tick) - p.first_tick) * p.interval * 1000.f : -1.f;
                    runtime->normal_log.console_format(
                        "[burst] command=%d first_tick=%d ready_tick=%d second_tick=%d second_command=%d gap_ms=%.3f generated_budget=%d tested=%u cooldown=%u rejected=%u outcome=%s reason=%s (client prediction)",
                        p.parent, p.first_tick, p.ready_tick, p.selected_tick, p.selected_command,
                        gap_ms, p.generated_budget, p.tested, p.cooldown_ticks, p.rejected,
                        outcome, p.reason);
                    runtime->normal_log.console_format(
                        "[burst-budget] command=%d local_budget=%d charge_limit=%d available=%d choked=%d packet_room=%d history_cap=%d generated=%d evaluations=%u deferred=%u evaluation_us=%.1f phase_us=%.1f",
                        p.parent, p.local_budget, p.charge_limit, p.available_charge, p.choked,
                        p.local_budget-p.choked-1, p.history_cap, p.generated_budget,
                        p.evaluation_calls, p.evaluation_deferred, p.evaluation_us, p.phase_us);
                    runtime->normal_log.console_format(
                        "[burst-profile] command=%d required=%d capacity=%d feasibility=%s capture_us=%.1f lua_us=%.1f movement_us=%.1f angles_us=%.1f publish_us=%.1f prediction_us=%.1f",
                        p.parent,p.feasibility.required,p.feasibility.capacity,p.feasibility.reason,
                        p.stage_us[0],p.stage_us[1],p.stage_us[2],p.stage_us[3],p.stage_us[4],p.stage_us[5]);
                    if (p.readiness_seen) {
                        const auto& first = p.first_readiness;
                        const auto& last = p.last_readiness;
                        runtime->normal_log.console_format(
                            "[burst-gate] command=%d same_clock=%d time=%.6f..%.6f next_primary=%.6f..%.6f next_player=%.6f..%.6f ammo=%d..%d block=%s..%s weapon_wait_ms=%.3f player_wait_ms=%.3f",
                            p.parent, int(p.same_clock), first.time, last.time,
                            first.next_primary, last.next_primary, first.next_player,
                            last.next_player, first.ammunition, last.ammunition,
                            first.reason, last.reason,
                            (last.next_primary-last.time)*1000.f,
                            (last.next_player-last.time)*1000.f);
                    }
                };
                burst_continuation.evaluate =
                    [&owner, snapshot, selected, final_context, compensate, player, current_lifetime]
                    (client::CommandFrame& next, client::Command& output) {
                        const auto& targets = final_context.scan.targeting;
                        auto* target = engine::invoke<void*>(targets.entity_list, 4,
                                                            snapshot->target_handle);
                        if (!target || target != engine::invoke<void*>(targets.entity_list, 3,
                                                                        selected.entity_index) ||
                            !target_is_eligible(targets, target)) {
                            burst_continuation.reason = "target_identity_or_eligibility"; return false;
                        }
                        for (unsigned axis = 0; axis != 3; ++axis)
                            if (!std::isfinite(next.origin_dc[axis]) ||
                                !std::isfinite(next.recoil_angles_9c[axis]) ||
                                !std::isfinite(selected.primary.position[axis])) {
                                burst_continuation.reason = "invalid_coordinates"; return false;
                            }
                        auto context_flags = owner.state.flags;
                        // Do not inherit the first shot's hitchance bypass.
                        next.flags &= ~0x4000u;
                        auto aim = target_aim_angles(selected.primary.position, next.origin_dc,
                            next.recoil_angles_9c, compensate, next.flags,
                            owner.post_angles.angle_math);
                        output.angles = {aim.pitch, aim.yaw, aim.roll};
                        output.tick = snapshot->requested_tick;
                        std::uint8_t next_send = 1;
                        auto current = firing_state(next, next_send);
                        FiringBranchState branch{};
                        auto post = owner.post_angles;
                        post.player = player;
                        post.compensate_recoil = compensate;
                        post.prediction_time = owner.preamble.prediction_time;
                        post.scheduler_flags = context_flags;
                        if (!evaluate_firing_post_angles(current, selected, branch, output, post)) {
                            burst_continuation.reason = "post_angle_gate"; return false;
                        }
                        publish_firing_state(next, current);
                        // Only the corrected origin/angles are eligible to fire.
                        // Generate samples and trace once, after cheap angle gates.
                        PreambleState evaluation_state{};
                        evaluation_state.flags = context_flags;
                        evaluation_state.previous_targets = owner.state.previous_targets;
                        evaluation_state.spread.generation = ~std::uint32_t(output.number);
                        const SpreadParameters spread{std::uint32_t(next.weapon_id_d8),
                            std::int32_t(next.field_b0), next.spread_d0, next.inaccuracy_c4,
                            std::bit_cast<float>(next.field_100), next.pellet_count_19c,
                            owner.preamble.shotgun_patterns, next.weapon_kind_124};
                        prepare_spread_cache(evaluation_state.spread, spread,
                            next.adjusted_spread_160, std::uint32_t(output.number), true,
                            owner.preamble.spread_tables, owner.preamble.random,
                            owner.preamble.pattern, owner.preamble.trigonometry);
                        float chance = 0;
                        if (!evaluate_final_target(next, evaluation_state, selected, *snapshot,
                                                   context_flags, final_context, chance)) {
                            burst_continuation.reason = "corrected_hitchance"; return false;
                        }
                        std::memcpy(next.fields_e8.data(), selected.primary.position.data(),
                                    sizeof(RageVector));
                        const bool valid = std::isfinite(chance) && chance > 0;
                        if (!valid) burst_continuation.reason = "invalid_chance";
                        return valid;
                    };
                burst_continuation.publish = [&owner, snapshot, selected, player]
                    (client::CommandFrame& next) mutable {
                        const auto& b = owner.post_firing;
                        auto* target = engine::invoke<void*>(b.movement.targeting.entity_list, 4,
                                                            snapshot->target_handle);
                        if (!target) return;
                        capture_shot_diagnostics(next, player, target, b.diagnostics);
                        const auto index = b.shot_index % 150;
                        b.shot_index = std::bit_cast<std::int32_t>(
                            std::uint32_t(b.shot_index) + 1u);
                        dispatch_aim_fire_event(b.scripts, b.players, next, selected, *snapshot, index);
                        publish_pending_shot(next, synchronize_evaluation_state(selected, *snapshot),
                            index, b.pending_shots,
                            snapshot->extrapolated ? snapshot->extrapolation_ticks : 0);
                        publish_accepted_shot_model(next, selected, snapshot->record, b.shot_models);
                    };
            }
        }
    }
    const auto& base = owner.post_firing;
    const auto& movement = base.movement;
    const PostFiringMovementBindings live_movement{owner.preamble.settings,
                                                   owner.preamble.input,
                                                   state.flags,
                                                   owner.preamble.scheduler_flags,
                                                   state.weapon_flags,
                                                   state.target_mask,
                                                   scanner.targeting,
                                                   movement.offsets,
                                                   scanner.ballistics,
                                                   scanner.source,
                                                   scanner.weapon_item_offset,
                                                   scanner.trace_filter_vtable,
                                                   scanner.trace_entities,
                                                   movement.prediction,
                                                   owner.preamble.prediction_time,
                                                   owner.preamble.yaw_target.handle};
    const auto& branch_prediction =
        single ? current.single.prediction : current.multiple.prediction;
    auto trace = branch_prediction.trace;
    trace.context_flags = state.flags;
    trace.weapon_flags = state.weapon_flags;
    trace.weapon = reinterpret_cast<void*>(std::uintptr_t(frame.weapon_address));
    const TargetPredictionBindings prediction{trace,
                                              branch_prediction.record_selection,
                                              branch_prediction.engine_trace,
                                              branch_prediction.local_maximum_speed,
                                              owner.preamble.scheduler_flags,
                                              &selected_command};
    const PostFiringBindings continuation{owner.preamble,
                                          live_movement,
                                          base.players,
                                          base.command_angles,
                                          final_target,
                                          base.scripts,
                                          base.diagnostics,
                                          base.pending_shots,
                                          base.shot_models,
                                          base.shot_index,
                                          base.entity_limit,
                                          base.tick_correction,
                                          nullptr,
                                          base.stop,
                                          base.simulation_capture,
                                          base.collision,
                                          prediction,
                                          scanner,
                                          single ? current.single.records.bone_runtime
                                                 : current.multiple.records.bone_runtime};
    const auto tail =
        continue_after_target_firing(state, preamble, storage, batch, firing, player, continuation);
    finish_rage_command(state, preamble, original, player, owner.tail, tail);
}
} // namespace skeet::rage
