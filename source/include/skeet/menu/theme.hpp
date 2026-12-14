#pragma once
#include <cstdint>
namespace skeet::ui::theme {
// Native render colors use ABGR. All theme changes are presentation-only.
inline constexpr std::uint32_t canvas=0xff171310,sidebar=0xff1c1713,panel=0xff231e19,raised=0xff2d2721,border=0xff3d342c,text=0xfff1eae4,muted=0xffb7aca2;
constexpr std::uint32_t tint(std::uint32_t color,unsigned alpha){return (color&0x00ffffffu)|(alpha<<24);}
}
