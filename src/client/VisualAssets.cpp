#include "client/VisualAssets.h"
#include "client/TextRenderer.h"
#include <atomic>
#include <array>
#include <algorithm>
#include <stdexcept>
#include <string>

namespace cubeshot::client
{
namespace
{
constexpr const char* property = "cubeshot.visual.assets";

SDL_Texture* load(SDL_Renderer* renderer, const std::filesystem::path& file)
{
    auto* surface = SDL_LoadPNG(file.u8string().c_str());
    if (!surface)
        throw std::runtime_error("Cannot load " + file.u8string() + ": " + SDL_GetError());
    auto* texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_DestroySurface(surface);
    if (!texture)
        throw std::runtime_error(SDL_GetError());
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    return texture;
}

bool fill(SDL_Renderer* r, Rect b, SDL_Color c)
{
    SDL_FRect box{b.position.x, b.position.y, b.size.x, b.size.y};
    return SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a) && SDL_RenderFillRect(r, &box);
}
} // namespace

std::filesystem::path VisualAssets::directory()
{
    const auto* base = SDL_GetBasePath();
    return (base ? std::filesystem::u8path(base) : std::filesystem::path{}) / "assets";
}

VisualAssets::VisualAssets(SDL_Renderer* r) : renderer_(r)
{
    static std::atomic<std::uint64_t> nextIdentity{1};
    identity = nextIdentity++;
    try
    {
        const auto root = directory();
        effects = load(r, root / "effects.png");
        materials = load(r, root / "materials.png");
        text = std::make_unique<TextRenderer>(r);
        SDL_SetPointerProperty(SDL_GetRendererProperties(r), property, this);
    }
    catch (...)
    {
        SDL_DestroyTexture(effects);
        SDL_DestroyTexture(materials);
        text.reset();
        throw;
    }
}

VisualAssets::~VisualAssets()
{
    SDL_ClearProperty(SDL_GetRendererProperties(renderer_), property);
    SDL_DestroyTexture(effects);
    SDL_DestroyTexture(materials);
    text.reset();
}

VisualAssets* VisualAssets::get(SDL_Renderer* r)
{
    return static_cast<VisualAssets*>(
        SDL_GetPointerProperty(SDL_GetRendererProperties(r), property, nullptr));
}

bool uiBackdrop(SDL_Renderer* r, bool dim)
{
    if (!SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND) ||
        !SDL_SetRenderDrawColor(r, 12, 18, 25, 255) || !SDL_RenderClear(r))
        return false;
    // Offset steel sheets, a warm left rail and quiet technical markings.
    for (int y = 0; y < 540; y += 4)
    {
        const Uint8 light = Uint8((540 - y) / 54);
        if (!fill(r, {{0, float(y)}, {960, 4}}, {Uint8(12 + light), Uint8(18 + light), Uint8(25 + light), 255}))
            return false;
    }
    if (!fill(r, {{0, 0}, {12, 540}}, {145, 110, 63, 255}) ||
        !fill(r, {{352, 0}, {2, 508}}, {43, 55, 65, 255}) ||
        !fill(r, {{370, 20}, {574, 1}}, {70, 81, 89, 255}))
        return false;
    SDL_SetRenderDrawColor(r, 37, 50, 62, 255);
    for (int x = 410; x < 1200; x += 96)
        if (!SDL_RenderLine(r, float(x), 0, float(x - 260), 508))
            return false;
    for (int y = 32; y < 500; y += 24)
        if (!fill(r, {{22, float(y)}, {y % 48 ? 4.f : 8.f, 1}}, {93, 103, 108, 255}))
            return false;
    return fill(r, {{32, 508}, {896, 1}}, {75, 85, 91, 255});
}

bool uiPanel(SDL_Renderer* r, Rect box, SDL_Color tint, bool selected, bool disabled)
{
    auto polygon = [&](Rect b, SDL_Color color, float cut)
    {
        const float x = b.position.x, y = b.position.y, w = b.size.x, h = b.size.y;
        cut = std::min(cut, std::min(w, h) * .25f);
        const SDL_FColor c{color.r / 255.f, color.g / 255.f, color.b / 255.f, 1};
        const std::array<SDL_Vertex, 6> v{{{{x + cut, y}, c, {}}, {{x + w, y}, c, {}},
            {{x + w, y + h - cut}, c, {}}, {{x + w - cut, y + h}, c, {}},
            {{x, y + h}, c, {}}, {{x, y + cut}, c, {}}}};
        constexpr int indices[]{0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5};
        return SDL_RenderGeometry(r, nullptr, v.data(), int(v.size()), indices, 12);
    };
    const SDL_Color border = selected ? SDL_Color{94, 177, 255, 255} : SDL_Color{74, 85, 94, 255};
    const SDL_Color face = disabled ? SDL_Color{23, 30, 37, 255}
        : tint.a ? tint : selected ? SDL_Color{39, 69, 84, 255} : SDL_Color{28, 39, 49, 255};
    return polygon(box, border, 8) &&
           polygon({{box.position.x + 1, box.position.y + 1}, {box.size.x - 2, box.size.y - 2}}, face, 7) &&
           fill(r, {{box.position.x + 12, box.position.y + 2}, {box.size.x - 24, 1}},
                selected ? SDL_Color{139, 194, 213, 255} : SDL_Color{62, 75, 85, 255});
}
} // namespace cubeshot::client
