#pragma once
#include "game/Types.h"

namespace cubeshot::client::layout
{
// Logical coordinates shared by drawing, hit testing and the workshop scene.
inline constexpr Rect mapPanel{{32, 108}, {376, 188}};
inline constexpr Rect mapPreview{{48, 150}, {344, 110}};
inline constexpr Rect rosterPanel{{32, 308}, {376, 130}};
inline constexpr Rect rulesPanel{{424, 108}, {504, 330}};
inline constexpr Rect previousMap{{48, 264}, {164, 26}};
inline constexpr Rect nextMap{{228, 264}, {164, 26}};
inline constexpr Rect rosterEdit{{254, 316}, {138, 26}};
inline constexpr Rect back{{32, 458}, {176, 44}};
inline constexpr Rect primary{{688, 458}, {240, 44}};
inline constexpr Rect workshop{{396, 146}, {532, 320}};
inline constexpr Rect workshopWorld{{20, 80}, {360, 160}};
inline constexpr Rect workshopView{{412, 174}, {500, 254}};
inline constexpr Rect workshopChoices{{412, 432}, {500, 28}};
inline Rect rule(unsigned row) { return {{444, 148.f + row * 48}, {464, 38}}; }
inline bool contains(Rect r, Vec2 p)
{
    return p.x >= r.position.x && p.y >= r.position.y &&
           p.x < r.position.x + r.size.x && p.y < r.position.y + r.size.y;
}
} // namespace cubeshot::client::layout
