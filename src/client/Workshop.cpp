#include "client/Workshop.h"
#include "client/MenuLayout.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace cubeshot::client
{
namespace
{
constexpr std::array<WeaponKind, 3> weapons{WeaponKind::Pistol, WeaponKind::Shotgun, WeaponKind::Katana};
Arena scene(bool melee)
{
    return {{{0, 0}, {400, 240}}, {{{0, 200}, {400, 40}}},
             {{melee ? 205.f : 70.f, 152}, {290, 152}}, MapId::Duel};
}
}
Workshop::Workshop() : world_(scene(false), 2) { reset(); }
void Workshop::reset()
{
    ++generation_;
    world_ = World(scene(selection_ == 2), 2);
    world_.setVisualSeed(25);
    world_.equip(1, weapons[selection_]);
    effects_.clear();
    accumulator_ = resetAfter_ = 0;
}
int Workshop::hit(Vec2 point) const
{
    if (layout::contains(layout::workshopChoices, point))
        return std::min(2, int((point.x - layout::workshopChoices.position.x) * 3 / layout::workshopChoices.size.x));
    return layout::contains(layout::workshopView, point) ? 3 : -1;
}
void Workshop::hover(Vec2 point)
{
    const auto& box = layout::workshopView;
    const auto world = layout::workshopWorld;
    const float scale = std::min(box.size.x / world.size.x, box.size.y / world.size.y);
    const Vec2 offset{box.position.x + (box.size.x - world.size.x * scale) / 2,
                       box.position.y + (box.size.y - world.size.y * scale) / 2};
    const Vec2 target{world.position.x + (point.x - offset.x) / scale,
                       world.position.y + (point.y - offset.y) / scale};
    const auto origin = world_.players().front().weaponOrigin();
    const float angle = std::atan2(target.y - origin.y, target.x - origin.x);
    // The local preview follows the mouse without forwarding any input to the match.
    aim_ = {std::cos(angle), std::sin(angle)};
}
bool Workshop::press(Vec2 point)
{
    pressed_ = hit(point);
    return pressed_ >= 0;
}
bool Workshop::release(Vec2 point)
{
    const auto pressed = pressed_;
    pressed_ = -1;
    if (pressed < 0)
        return false;
    if (pressed != hit(point))
        return true;
    if (pressed < 3)
    {
        selection_ = unsigned(pressed);
        reset();
    }
    else
    {
        hover(point); // Fire along the very same aim shown by the preview.
        world_.requestAction(1, false, true, aim_);
        resetAfter_ = 1.8f;
    }
    return true;
}
std::vector<GameEvent> Workshop::update(float dt)
{
    std::vector<GameEvent> events;
    accumulator_ += std::clamp(dt, 0.f, .1f);
    while (accumulator_ >= 1.f / 120)
    {
        constexpr float step = 1.f / 120;
        accumulator_ -= step;
        if (resetAfter_ > 0)
        {
            resetAfter_ -= step;
            if (resetAfter_ <= 0)
            {
                reset();
                break;
            }
        }
        world_.setPlayerInput(1, {0, false, false, aim_});
        world_.update(step);
        auto next = world_.takeEvents();
        for (auto& event : next)
            event.round = generation_;
        effects_.update(step, world_.players(), world_.arena(), next, 1, false, false);
        events.insert(events.end(), next.begin(), next.end());
    }
    return events;
}
} // namespace cubeshot::client
