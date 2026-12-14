#include "skeet/animation/bones.hpp"
#include "skeet/animation/transaction.hpp"
#include "skeet/engine/opaque_native_word.hpp"
#include <algorithm>
#include <cmath>

namespace skeet::animation {
bool compose_captured_hitboxes(const CapturedBonePose& captured,HitboxMatrices& output) noexcept {
    if (!captured.count || captured.count>maximum_bones) return false;
    const BoneModel model{true,0,true,false,false,
        {captured.flags.data(),captured.count},{captured.parents.data(),captured.count},captured.hitbox_bones};
    std::array<Matrix3x4,maximum_bones> matrices{};
    if (!compose_bone_hierarchy_checked(model,captured.root,captured.positions,captured.rotations,
        captured.starting_bone,captured.mask,matrices)) return false;
    HitboxMatrices staged{};
    if (select_hitbox_bone_matrices(model,std::span<const Matrix3x4>(matrices).first(captured.count),staged)!=19) return false;
    output=staged;return true;
}
Matrix3x4 bone_local_matrix(const RageVector& position, const BoneQuaternion& q) noexcept {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const double dx = x, dy = y, dz = z, dw = w;
    return {{{float((1.0 - (dy + dy) * dy) - (dz + dz) * dz), (x + x) * y - (w + w) * z,
              (x + x) * z + (w + w) * y, position[0]},
             {float((dx + dx) * dy + (dw + dw) * dz), (1.0f - (x + x) * x) - (z + z) * z,
              (y + y) * z - (w + w) * x, position[1]},
             {float((dx + dx) * dz - (dw + dw) * dy), (w + w) * x + (y + y) * z,
              (1.0f - (x + x) * x) - (y + y) * y, position[2]}}};
}
namespace {
Matrix3x4 concatenate(const Matrix3x4& parent, const Matrix3x4& local) noexcept {
    Matrix3x4 result;
    for (unsigned row = 0; row < 3; ++row)
        for (unsigned column = 0; column < 4; ++column)
            // Native skips unmasked output bones. If a descendant references
            // such a parent, observe the actual prior output bytes opaquely.
            result.rows[row][column] =
                ((engine::read_opaque_native_float(&parent.rows[row][2]) * local.rows[2][column] +
                  engine::read_opaque_native_float(&parent.rows[row][1]) * local.rows[1][column]) +
                 engine::read_opaque_native_float(&parent.rows[row][0]) * local.rows[0][column]) +
                (column == 3 ? engine::read_opaque_native_float(&parent.rows[row][3]) : 0.0f);
    return result;
}
Matrix3x4 root_matrix(const RageVector& angles, const RageVector& origin,
                      const RageTrigonometry& trig) {
    constexpr float radians = 0.01745329238474369f;
    const float sy = trig.sine(angles[1] * radians), cy = trig.cosine(angles[1] * radians);
    const float sp = trig.sine(angles[0] * radians), cp = trig.cosine(angles[0] * radians);
    const float sr = trig.sine(angles[2] * radians), cr = trig.cosine(angles[2] * radians);
    const float crcy = cr * cy, crsy = cr * sy, srcy = sr * cy, srsy = sr * sy;
    return {{{cp * cy, srcy * sp - crsy, crcy * sp + srsy, origin[0]},
             {cp * sy, srsy * sp + crcy, crsy * sp - srcy, origin[1]},
             {-sp, sr * cp, cr * cp, origin[2]}}};
}
}
bool compose_bone_hierarchy_checked(const BoneModel& model, const Matrix3x4& root,
                                      std::span<const RageVector> positions,
                                      std::span<const BoneQuaternion> rotations,
                                      std::int32_t starting_bone, std::uint32_t mask,
                                      std::span<Matrix3x4> output) noexcept {
    const auto count = model.parents.size();
    if (!count || count > maximum_bones || model.flags.size() < count ||
        positions.size() < count || rotations.size() < count || output.size() < count ||
        starting_bone < -1 || starting_bone >= static_cast<std::int32_t>(count)) return false;
    for (const auto& row : root.rows)
        for (float value : row) if (!std::isfinite(value)) return false;
    for (auto parent : model.parents)
        if (parent < -1 || parent >= static_cast<std::int32_t>(count)) return false;
    std::array<Matrix3x4, maximum_bones> scratch{};
    std::array<std::uint8_t, maximum_bones> state{};
    std::array<bool, maximum_bones> selected{};
    auto visit = [&](auto&& self, std::size_t bone) -> bool {
        if (state[bone] == 2) return true;
        if (state[bone] == 1) return false;
        state[bone] = 1;
        const auto parent = model.parents[bone];
        if (parent != -1 && !self(self, std::size_t(parent))) return false;
        for (float value : positions[bone]) if (!std::isfinite(value)) return false;
        auto quaternion = rotations[bone];
        double norm = 0;
        for (float value : quaternion) {
            if (!std::isfinite(value)) return false;
            norm += double(value) * value;
        }
        if (!(norm > 1e-12) || !std::isfinite(norm)) return false;
        const double inverse = 1.0 / std::sqrt(norm);
        for (auto& value : quaternion) value = float(double(value) * inverse);
        const auto local = bone_local_matrix(positions[bone], quaternion);
        scratch[bone] = concatenate(parent == -1 ? root : scratch[std::size_t(parent)], local);
        for (const auto& row : scratch[bone].rows)
            for (float value : row) if (!std::isfinite(value)) return false;
        state[bone] = 2;
        return true;
    };
    if (starting_bone == -1) {
        for (std::size_t bone = 0; bone < count; ++bone)
            selected[bone] = (model.flags[bone] & mask) != 0;
    } else {
        auto bone = starting_bone;
        std::array<bool, maximum_bones> seen{};
        while (bone != -1) {
            if (seen[std::size_t(bone)]) return false;
            seen[std::size_t(bone)] = true;
            selected[std::size_t(bone)] = (model.flags[std::size_t(bone)] & mask) != 0;
            bone = model.parents[std::size_t(bone)];
        }
    }
    for (std::size_t bone = 0; bone < count; ++bone)
        if (selected[bone] && !visit(visit, bone)) return false;
    for (std::size_t bone = 0; bone < count; ++bone)
        if (selected[bone]) output[bone] = scratch[bone];
    return true;
}
void compose_bone_hierarchy(const BoneModel& model, const Matrix3x4& root,
                            std::span<const RageVector> positions,
                            std::span<const BoneQuaternion> rotations, std::int32_t starting_bone,
                            std::uint32_t mask, std::span<Matrix3x4> output) noexcept {
    (void)compose_bone_hierarchy_checked(model, root, positions, rotations, starting_bone, mask, output);
}

bool build_bone_matrices(BoneEntityState& state, const BoneModel& model, const BoneRequest& request,
                         std::span<Matrix3x4> output, const BoneEngine& engine,
                         const RageTrigonometry& trig) {
    if (!model.renderable_model || model.model_index == -1 || !model.studio_header ||
        (model.virtual_model_required && !model.virtual_model) || model.parents.empty() ||
        model.parents.size() > maximum_bones || model.flags.size() < model.parents.size() ||
        output.size() < model.parents.size() || !engine.accumulate_pose ||
        !trig.sine || !trig.cosine || !std::isfinite(request.time))
        return false;
    for (float value : request.origin) if (!std::isfinite(value)) return false;
    for (float value : request.angles) if (!std::isfinite(value)) return false;
    const auto saved = state;
    const auto owner_flags = saved.owner_setup_flags ? *saved.owner_setup_flags : 0;
    const auto ik_owner = saved.ik_owner_slot ? *saved.ik_owner_slot : 0;
    ScopeRestore restore([&] {
        if (saved.ik_owner_slot) *saved.ik_owner_slot = ik_owner;
        if (saved.owner_setup_flags) *saved.owner_setup_flags = owner_flags;
        state = saved;
    });
    state.interpolation_flags |= 2;
    state.animation_frame = 0;
    state.effects |= 8;
    state.setup_flags = request.options | 4;
    if (state.owner_setup_flags) *state.owner_setup_flags = state.setup_flags;
    if (state.ik_owner_slot) *state.ik_owner_slot = state.ik_owner;
    state.ik_mask = request.options & 2 ? 0x300u : 0xffffffffu;
    if (state.layer_count > 12)
        state.last_layer_weight = 0.0f;
    state.angles[0] = state.angles[1] = request.angles;
    state.origins[0] = state.origins[1] = request.origin;
    state.entity_flags = (state.entity_flags & 0xffff07ffu) | 8;
    std::array<RageVector, maximum_bones> positions{};
    std::array<BoneQuaternion, maximum_bones> rotations{};
    engine.accumulate_pose(engine.context, state, model, positions, rotations, request.time,
                           request.mask);
    state.entity_flags &= ~8u;
    const bool composed = compose_bone_hierarchy_checked(model, root_matrix(request.angles, request.origin, trig), positions,
                           rotations, request.starting_bone, request.mask, output);
    if (composed && request.attachments && engine.update_attachments && (request.mask & 0xfff00u)) {
        const auto readable = state.readable_bones, writable = state.writable_bones;
        state.readable_bones = state.writable_bones = 0xfff00;
        engine.update_attachments(engine.context, state, output, request.mask);
        state.writable_bones = writable;
        state.readable_bones = readable;
    }
    return composed;
}
std::int32_t select_hitbox_bone_matrices(const BoneModel& model, std::span<const Matrix3x4> bones,
                                         std::span<Matrix3x4> hitboxes) noexcept {
    if (!model.studio_header)
        return 0;
    const auto count = std::min(std::size_t(19), model.hitbox_bones.size());
    if (hitboxes.size() < count)
        return 0;
    for (std::size_t i = 0; i < count; ++i)
        if (static_cast<std::size_t>(model.hitbox_bones[i]) >= bones.size())
            return 0;
    for (std::size_t i = 0; i < count; ++i)
        hitboxes[i] = bones[model.hitbox_bones[i]];
    return std::int32_t(count);
}
std::int32_t build_resolver_hitbox_matrices(BoneEntityState& state, const BoneModel& model,
                                            const RageVector& origin, float yaw,
                                            std::span<Matrix3x4> hitboxes, const BoneEngine& engine,
                                            const RageTrigonometry& trig) {
    std::array<Matrix3x4, maximum_bones> bones;
    if (!build_bone_matrices(state, model, {{0.0f, yaw, 0.0f}, origin, 0.0f, 0x80300, -1, 0, false},
                             bones, engine, trig))
        return 0;
    return select_hitbox_bone_matrices(model, bones, hitboxes);
}
} // namespace skeet::animation
