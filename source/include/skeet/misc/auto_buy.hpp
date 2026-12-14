#pragma once
#include <string>

namespace skeet::misc {
inline std::string auto_buy_commands(int primary, int secondary, int armor, unsigned grenades,
                                     bool taser, bool healthshot) {
    std::string commands;
    switch (primary) {
    case 1: commands += "buy ssg08;"; break;
    case 2: commands += "buy awp;"; break;
    case 3: commands += "buy ak47;buy m4a1;"; break;
    case 4: commands += "buy scar20;buy g3sg1;"; break;
    default: break;
    }
    switch (secondary) {
    case 1: commands += "buy deagle;"; break;
    case 2: commands += "buy p250;"; break;
    default: break;
    }
    if (armor == 1) commands += "buy vesthelm;buy vest;";
    else if (armor == 2) commands += "buy vest;";
    if (grenades & 1U) commands += "buy hegrenade;";
    if (grenades & 2U) commands += "buy smokegrenade;";
    if (grenades & 4U) commands += "buy flashbang;";
    if (grenades & 8U) commands += "buy flashbang;";
    if (grenades & 16U) commands += "buy molotov;buy incgrenade;";
    if (grenades & 32U) commands += "buy decoy;";
    if (taser) commands += "buy taser;";
    if (healthshot) commands += "buy healthshot;";
    return commands;
}
} // namespace skeet::misc
