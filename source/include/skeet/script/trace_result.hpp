#pragma once
#include "skeet/script/bridge.hpp"
#include "skeet/rage/ballistics.hpp"
namespace skeet::script {
void push_trace_result(const LuaApi&,void* state,const BallisticTrace&,int entity_index);
}
