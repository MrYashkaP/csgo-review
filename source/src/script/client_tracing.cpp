#include "client_detail.hpp"
#include "skeet/rage/targeting_commit.hpp"
#include <algorithm>
#include <cmath>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "skeet/script/trace_result.hpp"
#include <stdexcept>

namespace skeet::script {
namespace {
using namespace client_detail;
BallisticEntity entity_token(void* object) {
    return static_cast<BallisticEntity>(reinterpret_cast<std::uintptr_t>(object));
}
BallisticRay line(const BallisticVector& start, const BallisticVector& end) {
    const BallisticVector delta{end[0] - start[0], end[1] - start[1], end[2] - start[2]};
    return {start, delta,
            (delta[1] * delta[1] + delta[0] * delta[0]) + delta[2] * delta[2] != 0.0f};
}
#if defined(_M_IX86) || defined(__i386__)
#define TRACE_MEMBER __thiscall
#else
#define TRACE_MEMBER
#endif
// Same ShouldHitEntity/GetTraceType contract as gamesense/trace's numeric skip.
// Engine calls remain native; no FFI callback enters the Lua VM.
struct NumericSkipFilter {
    void* const* vtable;
    void* skip;
    static bool TRACE_MEMBER should_hit(void* self, void* entity, std::uint32_t) {
        return entity!=static_cast<NumericSkipFilter*>(self)->skip;
    }
    static int TRACE_MEMBER trace_type(void*) { return 0; }
    explicit NumericSkipFilter(void* skipped):vtable(methods()),skip(skipped) {}
    static void* const* methods() {
        static void* const value[]{reinterpret_cast<void*>(should_hit),reinterpret_cast<void*>(trace_type)};
        return value;
    }
};
#undef TRACE_MEMBER
std::int32_t entity_index(BallisticEntity entity) {
    return engine::invoke<std::int32_t>(reinterpret_cast<void*>(std::uintptr_t(entity) + 8), 10);
}
BallisticQuery weapon_query(ClientBindings& bindings, void* source) {
    if (source && engine::invoke<bool>(source, 158)) {
        const auto handle = field<std::int32_t>(source, bindings.offsets.active_weapon);
        if (handle != -1)
            if (auto* weapon = engine::invoke<void*>(bindings.entity_list, 4, handle))
                return rage::prepare_target_bullet(weapon, bindings.offsets.item_definition, true);
    }
    BallisticQuery query;
    query.allow_penetration = 1;
    query.weapon_id = 38;
    query.penetration = 2.5f;
    query.range = 8192;
    query.range_modifier = 0.98f;
    query.armor_ratio = 1.65f;
    query.base_damage = 80;
    query.reserved = 1;
    return query;
}
// Layout of the inherited engine trace filter. The first four methods remain
// actual engine entries; only433B4EB6's player/owner rejection is client code.
struct BulletFilter {
    void** virtuals;
    void* source = nullptr;
    void* last_hit = nullptr;
    std::uint32_t field_c = 0, field_10 = 0;
    void* preferred = nullptr;
    std::uint32_t mask, exit_mask;
    float minimum = 1;
    ClientBindings* bindings;
};
#if defined(_M_IX86) || defined(__i386__)
bool __fastcall exclude_players(BulletFilter* self, void*, void* handle_entity,
                                std::uint32_t mask) {
#else
bool exclude_players(BulletFilter* self, void* handle_entity, std::uint32_t mask) {
#endif
    auto& bindings = *self->bindings;
    if (handle_entity) {
        auto* entity = engine::invoke<void*>(handle_entity, 7);
        while (entity) {
            if (field<std::int32_t>(entity, bindings.offsets.collision_group) == 11 ||
                engine::invoke<bool>(entity, 158))
                return false;
            const auto owner = field<std::int32_t>(entity, bindings.offsets.owner_handle);
            if (owner == -1)
                break;
            entity = engine::invoke<void*>(bindings.entity_list, 4, owner);
        }
    }
    using Accept = engine::MemberFunction<bool, void*, std::uint32_t>;
    return reinterpret_cast<Accept>(bindings.bullet_filter_vtable[0])(self, handle_entity, mask);
}
}
void push_trace_result(const LuaApi& api,void* state,const BallisticTrace& trace,int index) {
    api.createtable(state,0,16);
    const auto number=[&](const char* key,double value){api.pushnumber(state,value);api.setfield(state,-2,key);};
    const auto boolean=[&](const char* key,bool value){api.pushboolean(state,value);api.setfield(state,-2,key);};
    const auto vector=[&](const char* key,const BallisticVector& value){
        api.createtable(state,0,3);
        for (unsigned i=0;i<3;++i){api.pushnumber(state,value[i]);api.setfield(state,-2,i==0?"x":i==1?"y":"z");}
        api.setfield(state,-2,key);
    };
    number("fraction",trace.fraction);number("contents",trace.contents);
    number("disp_flags",trace.displacement_flags);number("fraction_left_solid",trace.fraction_left_solid);
    number("hitgroup",trace.hitgroup);number("physics_bone",trace.physics_bone);number("hitbox",trace.hitbox);number("entindex",index);
    boolean("all_solid",trace.all_solid!=0);boolean("start_solid",trace.start_solid!=0);
    vector("start_pos",trace.start);vector("end_pos",trace.end);
    api.createtable(state,0,4);
    api.createtable(state,0,3);
    for(unsigned i=0;i<3;++i){api.pushnumber(state,trace.plane_normal[i]);api.setfield(state,-2,i==0?"x":i==1?"y":"z");}
    api.setfield(state,-2,"normal");
    api.pushnumber(state,trace.plane_distance);api.setfield(state,-2,"dist");
    api.pushinteger(state,trace.plane_type);api.setfield(state,-2,"type");
    api.pushinteger(state,trace.plane_signs);api.setfield(state,-2,"sign_bits");
    api.setfield(state,-2,"plane");
    api.createtable(state,0,2);
    api.pushinteger(state,trace.surface_property);api.setfield(state,-2,"props");
    api.pushinteger(state,trace.surface_flags);api.setfield(state,-2,"flags");
    if (trace.surface_name) {
        std::string name;
        auto address=std::uintptr_t(trace.surface_name);
        while(name.size()<512) {
            MEMORY_BASIC_INFORMATION region{};
            if(!VirtualQuery(reinterpret_cast<const void*>(address),&region,sizeof(region)) ||
               region.State!=MEM_COMMIT || (region.Protect&(PAGE_GUARD|PAGE_NOACCESS))) break;
            const DWORD readable=PAGE_READONLY|PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY;
            if(!(region.Protect&readable)) break;
            const auto end=reinterpret_cast<std::uintptr_t>(region.BaseAddress)+region.RegionSize;
            bool complete=false;
            while(address<end && name.size()<512) {
                const char ch=*reinterpret_cast<const char*>(address++);
                if(!ch){complete=true;break;}name+=ch;
            }
            if(complete){api.pushlstring(state,name.data(),name.size());api.setfield(state,-2,"name");break;}
        }
    }
    api.setfield(state,-2,"surface");
    number("world_surface_index",trace.physics_padding);
    if(index>=0){api.createtable(state,0,1);api.pushinteger(state,index);api.setfield(state,-2,"index");api.setfield(state,-2,"ent");}
}
int ClientModule::tracing(Export operation, void* state) {
    using namespace client_detail;
    const auto& api = *bridge().api;
    const auto count = api.gettop(state);
    if (operation == Export::scale_damage) { //4338654D
        if (count != 3)
            return argument_count_error(api, state);
        const auto index = std::int32_t(api.checkinteger(state, 1));
        auto* target = index ? engine::invoke<void*>(bindings.entity_list, 3, index) : nullptr;
        const auto query = weapon_query(bindings, target);
        const auto hitgroup = std::int32_t(api.checkinteger(state, 2));
        auto damage = std::int32_t(api.checkinteger(state, 3));
        if (target && std::uint32_t(hitgroup) - 1 < 8) {
            if (!bindings.ballistics)
                throw std::logic_error("Client damage requires BallisticEngine");
            const auto info = bindings.ballistics->entity_info(entity_token(target));
            damage = truncate(hitgroup_damage_scale(info.armor, info.helmet, hitgroup,
                                                    query.weapon_id, query.armor_ratio) *
                              float(damage));
        }
        api.pushinteger(state, damage);
        return 1;
    }
    const auto required = operation == Export::visible ? 3 : 7;
    if (count < required)
        return argument_count_error(api, state);
    if (operation == Export::visible) { //433E74B5
        auto* player = eye_player();
        bool visible = false;
        if (player) {
            if (!bindings.ballistics)
                throw std::logic_error("Client tracing requires BallisticEngine");
            const BallisticVector target{float(api.checknumber(state, 1)),
                                         float(api.checknumber(state, 2)),
                                         float(api.checknumber(state, 3))};
            const auto& origin = engine::invoke<const BallisticVector&>(player, 10);
            const auto& offset = field<BallisticVector>(player, bindings.offsets.view_offset);
            const BallisticVector start{origin[0] + offset[0], origin[1] + offset[1],
                                        origin[2] + offset[2]};
            BallisticTrace trace;
            bindings.ballistics->trace_ray({line(start, target), 0x0200400b,
                                            BallisticFilterKind::skip_source, nullptr,
                                            entity_token(player), 0},
                                           trace);
            visible = trace.fraction > 0.97f;
        }
        api.pushboolean(state, visible);
        return 1;
    }
    if (!bindings.ballistics)
        throw std::logic_error("Client tracing requires BallisticEngine");
    auto& engine = *bindings.ballistics;
    void* source = nullptr;
    if (operation == Export::trace_line || operation == Export::trace_line_result) { //433E4FC4
        const auto index = std::uint32_t(api.checkinteger(state, 1));
        if ((index & 0xffff0000u) == 0)
            source = engine::invoke<void*>(bindings.entity_list, 3, index);
    } else if (api.type(state, 1) != 0) {
        const auto index = std::int32_t(api.checkinteger(state, 1));
        if (index)
            source = engine::invoke<void*>(bindings.entity_list, 3, index);
    }
    auto query =
        operation == Export::trace_bullet ? weapon_query(bindings, source) : BallisticQuery{};
    const BallisticVector start{float(api.checknumber(state, 2)), float(api.checknumber(state, 3)),
                                float(api.checknumber(state, 4))};
    const BallisticVector target{float(api.checknumber(state, 5)), float(api.checknumber(state, 6)),
                                 float(api.checknumber(state, 7))};
    if (operation == Export::trace_line_result) {
        if (count!=8) return argument_count_error(api,state);
        const auto raw_mask=api.checknumber(state,8);
        if (!std::isfinite(raw_mask) || raw_mask<0 || raw_mask>4294967295.0 || std::floor(raw_mask)!=raw_mask)
            return api.lerror(state,"trace mask must be an unsigned 32-bit integer");
        for (unsigned i=0;i<3;++i)
            if (!std::isfinite(start[i]) || !std::isfinite(target[i]))
                return api.lerror(state,"trace endpoints must be finite");
        NumericSkipFilter numeric(source);
        BallisticFilter filter;filter.object=&numeric;
        BallisticTrace trace;
        engine.trace_ray({line(start,target),static_cast<std::uint32_t>(raw_mask),
                          BallisticFilterKind::supplied,&filter,0,0},trace);
        push_trace_result(api,state,trace,trace.entity?entity_index(trace.entity):-1);
        return 1;
    }
    if (operation == Export::trace_line) {
        BallisticTrace trace;
        engine.trace_ray({line(start, target), 0x4600400b, BallisticFilterKind::skip_source,
                          nullptr, entity_token(source), 0},
                         trace);
        api.pushnumber(state, double(trace.fraction));
        api.pushinteger(state, trace.entity ? entity_index(trace.entity) : -1);
        return 2;
    }
    const bool skip_players = count >= 8 && api.toboolean(state, 8) != 0;
    if (!bindings.bullet_filter_vtable)
        throw std::logic_error("Client bullet trace requires actual engine filter vtable");
    std::array<void*, 4> virtuals;
    std::copy_n(bindings.bullet_filter_vtable, 4, virtuals.begin());
    if (skip_players)
        virtuals[0] = reinterpret_cast<void*>(exclude_players);
    const auto mask = skip_players ? 0x0600400bu : 0x4600400bu;
    BulletFilter object{virtuals.data(), nullptr, nullptr, 0, 0, nullptr, mask, mask, 1, &bindings};
    BallisticFilter filter{&object, 0, mask, mask, 1, BallisticFilterKind::supplied};
    const auto result =
        trace_ballistic_bullet(engine, entity_token(source), start, target, filter, query);
    if (!skip_players && result && query.trace.entity)
        api.pushinteger(state, entity_index(query.trace.entity));
    else
        api.pushnil(state);
    api.pushinteger(state, truncate(query.damage));
    return 2;
}
} // namespace skeet::script
