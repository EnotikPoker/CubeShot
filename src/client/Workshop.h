#pragma once
#include "client/Effects.h"
#include "game/World.h"

struct SDL_Renderer;

namespace cubeshot::client
{
// A local demo only. It never uses the match, network connection or player profile.
class Workshop
{
public:
    Workshop();
    void hover(Vec2 point);
    bool press(Vec2 point);
    bool release(Vec2 point);
    void cancel() { pressed_ = -1; }
    std::vector<GameEvent> update(float dt);
    const World& world() const { return world_; }
    const Effects& effects() const { return effects_; }
    unsigned selection() const { return selection_; }
private:
    void reset();
    int hit(Vec2 point) const;
    World world_;
    Effects effects_;
    Vec2 aim_{1, 0};
    float accumulator_ = 0, resetAfter_ = 0;
    unsigned selection_ = 0, generation_ = 0;
    int pressed_ = -1;
};

bool renderWorkshop(SDL_Renderer* renderer, const Workshop& workshop);
} // namespace cubeshot::client
