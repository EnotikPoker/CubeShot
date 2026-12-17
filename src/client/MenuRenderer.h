#pragma once
#include "game/Match.h"

struct SDL_Renderer;

namespace cubeshot::client {
class Menu;
class Workshop;
bool renderMatchHud(SDL_Renderer* renderer, const WorldSnapshot& snapshot, PlayerId own);

bool renderMenu(SDL_Renderer* renderer, const Menu& menu, const Workshop* workshop = nullptr);
} // namespace cubeshot::client
