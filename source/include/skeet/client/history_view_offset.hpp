#pragma once
#include "skeet/engine/decoded_offset.hpp"
#include "skeet/engine/netvar_initialization.hpp"
#include <stdexcept>
namespace skeet::client {
inline std::ptrdiff_t decode_history_view_offset(const engine::NativeOffsetGlobals& globals) {
    // Look up the field by its recipe salt, never by an adjacent key identity.
    for (const auto& row:engine::build_receive_offset_recipes()) {
        if (row.initial_xor_key != 0xC246315Eu) continue;
        const auto result=std::ptrdiff_t(engine::DecodedOffset(globals,row.pointer_identity,
            row.xor_key_identity,row.initial_xor_key,0));
        if (result <= 0) throw std::logic_error("History view offset decoded to an invalid field");
        return result;
    }
    throw std::logic_error("History m_vecViewOffset recipe is unavailable");
}
}
