#include "skeet/resolver_runtime/evidence_record.hpp"
#include "skeet/lagcomp/interpolation.hpp"
#include "skeet/lagcomp/matrix_interpolation.hpp"
#include "skeet/animation/bones.hpp"
#include "skeet/resolver_runtime/environment_score.hpp"
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace skeet;
using namespace skeet::resolver_runtime;
static void check(bool value, const char* description) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", description); std::exit(1); }
}
static void exploration() {
    EvidenceRanker model;
    for (unsigned command = 1; command <= 12; ++command) {
        const auto selected = model.select(0, 0, 10);
        check(!selected.informed, "sampling alone never implies a correct pose");
        check(selected.candidate == (command - 1) % 3, "cold-start candidates receive balanced trials");
        for (unsigned frame = 0; frame < 50; ++frame)
            check(model.select(0, 0, 10).candidate == selected.candidate, "frames do not rotate selection");
        check(model.record_trial(0, selected.candidate, command, 10), "new fire event counted");
        check(!model.record_trial(0, selected.candidate, command, 10), "deferred fire event not double counted");
    }
    check(!model.record_trial(16, 0, 20, 10), "invalid context rejected");
    check(!model.record_trial(0, 3, 20, 10), "invalid candidate rejected");
}
static void evidence() {
    EvidenceRanker ordered, reordered;
    for (int command : {10, 11, 12}) check(ordered.observe(0, 2, command, 10), "ordered confirmation accepted");
    for (int command : {12, 10, 11}) check(reordered.observe(0, 2, command, 10), "reordered unique confirmation accepted");
    const auto a = ordered.select(0, 0, 10), b = reordered.select(0, 0, 10);
    check(a.informed && b.informed && a.candidate == 1 && a.support == b.support, "confirmation order does not change support");
    check(!reordered.observe(0, 4, 11, 10), "duplicate confirmation rejected");
    check(!reordered.observe(0, 4, 13, 9), "backward feedback time rejected");
    check(!reordered.select(1, 0, 10).informed, "movement contexts do not share evidence");
    check(!reordered.select(0, 0, 19).informed, "old support expires");
    check(!reordered.observe(0, 0, 13, 10), "missing pose intersection is not support");
    check(!reordered.observe(0, 8, 13, 10), "out-of-range support mask rejected");
    check(!reordered.observe(0, 1, 13, std::numeric_limits<float>::quiet_NaN()), "nonfinite time rejected");
    reordered.reset();
    check(!reordered.select(0, 0, 10).informed, "lifecycle reset clears support");
    for (unsigned mask : {3u, 7u}) {
        EvidenceRanker ambiguous;
        for (int command = 0; command < 100; ++command)
            check(ambiguous.observe(0, mask, command, 10), "compatible pose set retained");
        check(!ambiguous.select(0, 2, 10).informed, "repeated ambiguous hits never become unique certainty");
        check(!ambiguous.observe(0, 1, 0, 10), "retired duplicate outside dedup window rejected");
    }
}
static void contexts_and_geometry() {
    lagcomp::LagRecord record{};
    record.header.flags = 0x80;
    unsigned seen = 0;
    for (unsigned base = 0; base < 4; ++base) {
        record.header.resolver_index = base < 2 ? base + 1 : 3;
        record.header.player_history_1ac = std::bit_cast<unsigned>(base == 2 ? 45.f : -45.f);
        for (unsigned motion = 0; motion < 4; ++motion) {
            record.header.player_flags = motion == 3 ? 0 : 1;
            record.header.duck_amount = motion == 2 ? .8f : 0;
            record.header.velocity = motion == 1 ? lagcomp::Vector{100, 0, 0} : lagcomp::Vector{};
            const auto context = evidence_context(record);
            check(context < 16 && !(seen & (1u << context)), "all movement/mode contexts distinct");
            seen |= 1u << context;
        }
    }
    check(seen == 0xffffu, "all sixteen contexts covered");
    for (unsigned candidate = 0; candidate < 3; ++candidate) {
        record.alternatives[candidate].state[0] = std::bit_cast<unsigned>(float(candidate * 20));
        for (auto& matrix : record.alternatives[candidate].matrices) {
            matrix.rows[0][0] = matrix.rows[1][1] = matrix.rows[2][2] = 1;
            matrix.rows[0][3] = float(100 + candidate);
        }
    }
    for (unsigned mode = 1; mode <= 3; ++mode) for (float trend : {-540.f, -180.f, 0.f, 180.f, 540.f}) {
        record.header.resolver_index = mode;
        record.header.player_history_1ac = std::bit_cast<unsigned>(trend);
        for (unsigned attempt = 0; attempt < 3; ++attempt) {
            EvidenceRanker model;
            record.header.resolver_mode = attempt;
            record.matrices[0].rows[0][3] = -999;
            const auto candidate = candidate_for_attempt(record, attempt);
            select_with_evidence(record, model, 10);
            check(record.matrices[0].rows[0][3] == float(100 + candidate), "cold-start ID matches actual scanning geometry");
            check(model.record_trial(evidence_context(record), candidate, 1, 10), "actual candidate trial recorded");
            const auto next = model.select(evidence_context(record), candidate, 10);
            check(next.exploring, "cold start can leave an unsupported default");
            select_with_evidence(record, model, 10);
            check(record.matrices[0].rows[0][3] == float(100 + next.candidate), "evaluation ID matches actual scanning geometry");
        }
    }
}
static void hit_retention_and_reexploration() {
    EvidenceRanker model;
    check(model.record_trial(0, 0, 1, 10), "first trial");
    check(model.observe(0, 1, 1, 10), "early unique hit");
    auto choice = model.select(0, 0, 10);
    check(choice.candidate == 0 && !choice.informed, "retain early hit without claiming certainty");
    for (int command = 2; command <= 3; ++command) {
        check(model.record_trial(0, 0, command, 10), "hit trial");
        check(model.observe(0, 1, command, 10), "unique hit support");
    }
    check(model.select(0, 0, 10).informed, "three unique hits establish support");
    for (int command = 4; command <= 6; ++command)
        check(model.record_trial(0, 0, command, 10.1f), "unconfirmed trial");
    check(model.select(0, 0, 10.1f).informed, "pending confirmation grace period");
    check(model.select(0,0,10.3f).informed,"each pending fire receives its own confirmation grace");
    choice = model.select(0, 0, 10.4f);
    check(choice.candidate != 0 && !choice.informed && choice.exploring,
          "unconfirmed streak releases old lock without negative pose evidence");
    check(model.observe(0, 1, 0, 10.4f), "older reordered support is accepted");
    check(!model.select(0, 0, 10.4f).informed,
          "old confirmation cannot erase later unconfirmed trials");
    check(model.observe(0, 1, 6, 10.4f), "delayed hit remains admissible");
    check(model.select(0, 0, 10.4f).candidate == 0, "delayed support can recover selection");
}
static void environment_projection_rotation() {
    lagcomp::LagRecord flat{}, rotated{};
    flat.header.flags = rotated.header.flags = 0x80;
    const std::array<EnvironmentCapsule,2> capsules{{{0,{},{},1},{0,{},{},1}}};
    for (unsigned i : {0u,2u}) {
        flat.alternatives[i].state[1] = std::bit_cast<unsigned>(i == 0 ? -58.f : 58.f);
        auto& matrix = flat.alternatives[i].matrices[0];
        matrix.rows[0][0]=matrix.rows[1][1]=matrix.rows[2][2]=1;
        matrix.rows[0][3]=20;
        matrix.rows[1][3]=i == 0 ? 5.f : 8.f;
        matrix.rows[2][3]=i == 0 ? 4.f : 12.f;
    }
    rotated=flat;
    for (unsigned i : {0u,2u}) {
        auto& m=rotated.alternatives[i].matrices[0];
        const float x=m.rows[0][3];
        m.rows[0][3]=-m.rows[2][3]; m.rows[2][3]=x;
    }
    const auto a=score_environment_hypotheses(flat,capsules,{1,0,0},{},true);
    const auto b=score_environment_hypotheses(rotated,capsules,{0,0,1},{},true);
    check(a.valid() && b.valid(), "elevation-aware projections remain identifiable after rotation");
    check(a.attempt == b.attempt && std::fabs(a.score-b.score)<1e-5f,
          "3D projection score is invariant to rotating the scene and probe together");
}
static void interpolated_geometry() {
    const lagcomp::RotationMath math{
        [](float value) { return std::sin(value); }, [](float value) { return std::cos(value); },
        [](float value) { return std::acos(value); }, [](double y, double x) { return std::atan2(y, x); }};
    lagcomp::LagRecord older{}, newer{};
    older.header.flags = newer.header.flags = 0x84;
    older.header.resolver_index = newer.header.resolver_index = 1;
    older.header.simulation_tick = 100;
    newer.header.simulation_tick = 200;
    newer.header.origin = {10, 0, 0};
    newer.header.animation_yaw = 90;
    for (unsigned candidate = 0; candidate < 3; ++candidate) {
        const float old_yaw = float(candidate * 20), new_yaw = old_yaw + 90;
        older.alternatives[candidate].state[0] = std::bit_cast<unsigned>(old_yaw);
        newer.alternatives[candidate].state[0] = std::bit_cast<unsigned>(new_yaw);
        older.alternatives[candidate].state[1] = std::bit_cast<unsigned>(-30.f);
        newer.alternatives[candidate].state[1] = std::bit_cast<unsigned>(30.f);
        const auto q = lagcomp::history_angle_quaternion({0, old_yaw, 0}, math);
        for (auto& matrix : older.alternatives[candidate].matrices)
            matrix = animation::bone_local_matrix({}, q);
    }
    auto destination = newer;
    lagcomp::HistoryMatrixScratch scratch{};
    unsigned flags = 0;
    lagcomp::interpolate_history_record(destination, newer, older, 1.5f, .01f, scratch, flags, math);
    check(destination.header.flags & 0x80, "interpolated candidate set remains available");
    EvidenceRanker model;
    select_with_evidence(destination, model, 1.5f);
    const float yaw = std::atan2(destination.matrices[0].rows[1][0], destination.matrices[0].rows[0][0]) * 180.f / 3.14159265358979323846f;
    check(std::fabs(yaw - destination.header.animation_yaw) < .01f, "interpolated yaw metadata agrees with matrix orientation");
    check(std::fabs(destination.header.animation_yaw - 65.f) < .01f, "selected candidate uses midpoint yaw");
    check(std::fabs(destination.matrices[0].rows[0][3] - 5.f) < .001f, "selected candidate uses midpoint origin");
    check(std::fabs(destination.animation.pose_parameters[11] - .5f) < .001f, "selected pose metadata is interpolated");
    older.header.flags &= ~4u;
    destination = newer;
    lagcomp::interpolate_history_record(destination, newer, older, 1.5f, .01f, scratch, flags, math);
    check(!(destination.header.flags & 0x80), "untransformed candidates cannot advertise the requested tick");
}
int main() {
    exploration(); evidence(); contexts_and_geometry(); interpolated_geometry();
    hit_retention_and_reexploration();
    environment_projection_rotation();
    std::puts("PASS: exploration, feedback ordering/deduplication, uncertainty, expiry, movement contexts and production candidate/matrix consistency");
}
