#include "client/SceneRenderer.h"
#include "client/AbilityUI.h"
#include "client/Effects.h"
#include "client/UiText.h"
#include "client/VisualAssets.h"
#include "client/WorldView.h"
#include "client/Workshop.h"
#include "client/MenuLayout.h"
#include "game/AttackStats.h"
#include "game/Collision.h"
#include "game/Match.h"
#include "game/World.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

namespace cubeshot::client
{
namespace
{
struct DrawSpan
{
    SDL_Texture* texture = nullptr;
    std::size_t start = 0, count = 0;
};

struct Painter
{
    SDL_Renderer* renderer;
    WorldView view;
    VisualAssets& assets;
    std::vector<SDL_Vertex>& vertices;
    std::vector<DrawSpan>& spans;

    void triangle(SDL_Vertex a, SDL_Vertex b, SDL_Vertex c, SDL_Texture* texture = nullptr) const
    {
        if (spans.empty() || spans.back().texture != texture)
            spans.push_back({texture, vertices.size(), 0});
        vertices.insert(vertices.end(), {a, b, c});
        spans.back().count += 3;
    }

    bool flush() const
    {
        for (const auto& span : spans)
            if (!SDL_RenderGeometry(renderer, span.texture, vertices.data() + span.start,
                                    static_cast<int>(span.count), nullptr, 0))
                return false;
        vertices.clear();
        spans.clear();
        return true;
    }

    bool part(Vec2 origin, Vec2 direction, float x, float y, float w, float h, SDL_FColor color,
              bool mirror = false) const
    {
        auto vertex = [&](float along, float across)
        {
            if (mirror)
                across = -across;
            auto at = view.toScreen({origin.x + direction.x * along - direction.y * across,
                                     origin.y + direction.y * along + direction.x * across});
            return SDL_Vertex{{at.x, at.y}, color, {0, 0}};
        };
        const auto a = vertex(x, y), b = vertex(x + w, y), c = vertex(x + w, y + h), d = vertex(x, y + h);
        triangle(a, b, c);
        triangle(a, c, d);
        return true;
    }

    bool rect(Rect r, SDL_Color color) const
    {
        return part(r.position, {1, 0}, 0, 0, r.size.x, r.size.y,
                    {color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f});
    }

    void gradient(Rect box, SDL_Color top, SDL_Color bottom) const
    {
        const auto a = view.toScreen(box.position);
        const auto b = view.toScreen({box.position.x + box.size.x, box.position.y + box.size.y});
        const SDL_FColor first{top.r / 255.f, top.g / 255.f, top.b / 255.f, 1};
        const SDL_FColor last{bottom.r / 255.f, bottom.g / 255.f, bottom.b / 255.f, 1};
        const SDL_Vertex tl{{a.x, a.y}, first, {}}, tr{{b.x, a.y}, first, {}}, br{{b.x, b.y}, last, {}},
            bl{{a.x, b.y}, last, {}};
        triangle(tl, tr, br);
        triangle(tl, br, bl);
    }

    bool ellipse(Vec2 at, float rx, float ry, SDL_Color color, float angle = 0) const
    {
        static const auto circle = []
        {
            constexpr int count = 12;
            std::array<Vec2, count> points{};
            for (int n = 0; n < count; ++n)
            {
                float t = n * 6.2831853f / count;
                points[n] = {std::cos(t), std::sin(t)};
            }
            return points;
        }();
        float co = std::cos(angle), si = std::sin(angle);
        const SDL_FColor tint{color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f};
        auto vertex = [&](Vec2 v)
        {
            auto a =
                view.toScreen({at.x + v.x * rx * co - v.y * ry * si, at.y + v.x * rx * si + v.y * ry * co});
            return SDL_Vertex{{a.x, a.y}, tint, {0, 0}};
        };
        for (std::size_t i = 0; i < circle.size(); ++i)
            triangle(vertex({}), vertex(circle[i]), vertex(circle[(i + 1) % circle.size()]));
        return true;
    }

    bool line(Vec2 a, Vec2 b, float width, SDL_FColor color) const
    {
        float length = std::hypot(b.x - a.x, b.y - a.y);
        if (length < .001f)
            return true;
        return part(a, {(b.x - a.x) / length, (b.y - a.y) / length}, 0, -width / 2, length, width, color);
    }

    bool sprite(unsigned index, Vec2 centre, Vec2 size, float angle = 0,
                SDL_FColor color = {1, 1, 1, 1}) const
    {
        const float c = std::cos(angle), s = std::sin(angle), u = (index % 6 + .015f) / 6,
                    v = (index / 6 + .015f) / 4, du = .97f / 6, dv = .97f / 4;
        auto vertex = [&](float x, float y, float tu, float tv)
        {
            auto at = view.toScreen({centre.x + x * c - y * s, centre.y + x * s + y * c});
            return SDL_Vertex{{at.x, at.y}, color, {tu, tv}};
        };
        const auto a = vertex(-size.x / 2, -size.y / 2, u, v), b = vertex(size.x / 2, -size.y / 2, u + du, v),
                   d = vertex(-size.x / 2, size.y / 2, u, v + dv),
                   e = vertex(size.x / 2, size.y / 2, u + du, v + dv);
        triangle(a, b, e, assets.effects);
        triangle(a, e, d, assets.effects);
        return true;
    }

    void body(const Polygon& shape, Vec2 origin, SDL_FColor color, const Player* player = nullptr) const
    {
        auto vertex = [&](Vec2 local)
        {
            auto tint = color;
            if (player)
            {
                const auto point = player->bodyLocal(local);
                float scorch = 0;
                for (const auto& mark : player->surface.marks)
                    if (incendiaryWeapon(mark.weapon))
                        scorch = std::max(scorch, std::clamp(1 - std::hypot(point.x - mark.local.x,
                                                                            point.y - mark.local.y) /
                                                                     std::max(8.f, mark.width * 1.4f),
                                                             0.f, 1.f) *
                                                      player->surface.scorch);
                tint.r *= 1 - scorch * .75f;
                tint.g *= 1 - scorch * .78f;
                tint.b *= 1 - scorch * .7f;
            }
            const auto point = view.toScreen({origin.x + local.x, origin.y + local.y});
            return SDL_Vertex{{point.x, point.y}, tint, {}};
        };
        auto indices = triangulate(shape);
        for (std::size_t n = 0; n + 2 < indices.size(); n += 3)
            triangle(vertex(shape[indices[n]]), vertex(shape[indices[n + 1]]), vertex(shape[indices[n + 2]]));
    }

    bool material(unsigned index, const Polygon& shape, Vec2 origin, float angle, SDL_FColor color,
                  Vec2 uvOffset = {}, float materialScale = 1) const
    {
        const auto indices = triangulate(shape);
        float c = std::cos(angle), s = std::sin(angle);
        auto vertex = [&](Vec2 local)
        {
            auto at =
                view.toScreen({origin.x + local.x * c - local.y * s, origin.y + local.x * s + local.y * c});
            const float u = (index % 4 + .01f +
                             std::clamp((local.x + uvOffset.x) / (48 * materialScale), 0.f, 1.f) * .98f) /
                            4;
            const float v = (index / 4 + .01f +
                             std::clamp((local.y + uvOffset.y) / (48 * materialScale), 0.f, 1.f) * .98f) /
                            2;
            return SDL_Vertex{{at.x, at.y}, color, {u, v}};
        };
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
            triangle(vertex(shape[indices[i]]), vertex(shape[indices[i + 1]]), vertex(shape[indices[i + 2]]),
                     assets.materials);
        return true;
    }

    bool tile(unsigned index, Rect box, SDL_FColor color = {1, 1, 1, 1}) const
    {
        const float u = (index % 4 + .01f) / 4, v = (index / 4 + .01f) / 2, du = .98f / 4, dv = .98f / 2;
        auto vertex = [&](float x, float y, float tu, float tv)
        {
            auto at = view.toScreen({box.position.x + x, box.position.y + y});
            return SDL_Vertex{{at.x, at.y}, color, {tu, tv}};
        };
        auto a = vertex(0, 0, u, v), b = vertex(box.size.x, 0, u + du, v),
             c = vertex(box.size.x, box.size.y, u + du, v + dv), d = vertex(0, box.size.y, u, v + dv);
        triangle(a, b, c, assets.materials);
        triangle(a, c, d, assets.materials);
        return true;
    }

    bool outline(const Polygon& shape, Vec2 origin, float angle, float width, SDL_FColor color) const
    {
        const float c = std::cos(angle), s = std::sin(angle);
        auto world = [&](Vec2 v) { return Vec2{origin.x + v.x * c - v.y * s, origin.y + v.x * s + v.y * c}; };
        for (std::size_t i = 0; i < shape.size(); ++i)
            line(world(shape[i]), world(shape[(i + 1) % shape.size()]), width, color);
        return true;
    }
};

bool weapon(const Painter& p, const Player& player, const Pose& pose)
{
    Vec2 origin = player.weaponOrigin(), aim = player.aimDirection;
    if (player.weapon.reloading)
    {
        float phase = player.weapon.reloadRemaining * 5;
        float angle = std::atan2(aim.y, aim.x) + (aim.x < 0 ? -.35f : .35f) * (1 + .12f * std::sin(phase));
        aim = {std::cos(angle), std::sin(angle)};
        origin.y += 3;
    }
    const float recoil = pose.shot / .1f;
    origin.y += player.grounded ? std::sin(pose.cycle) *
                                      std::min(1.f, std::abs(player.velocity.x) / Player::moveSpeed) * .9f
                                : 0;
    origin.x -= aim.x * recoil * 6;
    origin.y -= aim.y * recoil * 6;
    const bool mirror = aim.x < 0;
    const auto kind = player.weapon.kind;
    const float length = weaponDefinition(player.weapon.kind).barrel;
    const float scale = player.bodyScale();
    auto part = [&](float x, float y, float w, float h, SDL_FColor c, bool mirror)
    { return p.part(origin, aim, x * scale, y * scale, w * scale, h * scale, c, mirror); };
    if (!meleeWeapon(kind) && kind != WeaponKind::FireBoomerang && kind != WeaponKind::Rpg &&
        !part(8, -7, length - 7, 14, {.04f, .07f, .11f, 1}, mirror))
        return false;
    if (meleeWeapon(kind))
    {
        const float swing = pose.shot > 0 ? std::sin(pose.shot / .1f * 3.14159f) *
                                                    attackStats(kind, player.abilities).halfAngle * 2 -
                                                attackStats(kind, player.abilities).halfAngle
                                          : -.5f;
        const float angle = std::atan2(aim.y, aim.x) + (mirror ? -swing : swing);
        aim = {std::cos(angle), std::sin(angle)};
        const float drawn = attackStats(kind, player.abilities).reach / player.bodyScale();
        if (!part(-1, -5, 18, 10, {.04f, .06f, .08f, 1}, mirror) ||
            !part(13, kind == WeaponKind::Bat ? -8.f : -4.f, drawn - 12, kind == WeaponKind::Bat ? 16.f : 8.f,
                  {.04f, .06f, .08f, 1}, mirror))
            return false;
        if (kind == WeaponKind::Hammer)
            return part(4, -3, drawn - 12, 6, {.6f, .4f, .2f, 1}, mirror) &&
                   part(drawn - 22, -18, 22, 36, {.46f, .55f, .65f, 1}, mirror);
        return part(0, -4, 16, 8, {.5f, .3f, .15f, 1}, mirror) &&
               part(14, kind == WeaponKind::Bat ? -7.f : -3.f, drawn - 14,
                    kind == WeaponKind::Bat ? 14.f : 6.f,
                    kind == WeaponKind::Bat ? SDL_FColor{.7f, .46f, .2f, 1} : SDL_FColor{.85f, .92f, 1, 1},
                    mirror);
    }
    if (kind == WeaponKind::FireBoomerang)
        return part(8, -4, 23, 7, {1, .36f, .05f, 1}, mirror) &&
               part(24, -19, 7, 22, {1, .7f, .15f, 1}, mirror);
    if (kind == WeaponKind::Crossbow)
        return part(0, -4, 40, 8, {.5f, .3f, .16f, 1}, mirror) &&
               part(25, -23, 5, 46, {.6f, .7f, .76f, 1}, mirror) &&
               part(39, -2, 12, 4, {.9f, .95f, 1, 1}, mirror);
    if (kind == WeaponKind::GrenadeLauncher)
        return part(4, -12, 36, 22, {.27f, .34f, .25f, 1}, mirror) &&
               part(15, -17, 14, 34, {.2f, .25f, .3f, 1}, mirror) &&
               part(10, 9, 8, 14, {.4f, .26f, .15f, 1}, mirror);
    if (kind == WeaponKind::Beam)
        return part(4, -10, 33, 20, {.12f, .23f, .29f, 1}, mirror) &&
               part(30, -5, 18, 10, {.35f, .95f, .86f, 1}, mirror) &&
               part(12, 10, 8, 14, {.2f, .25f, .3f, 1}, mirror);
    if (kind == WeaponKind::Disc)
        return part(2, -8, 32, 16, {.2f, .27f, .34f, 1}, mirror) &&
               part(26, -11, 8, 22, {.8f, .85f, .94f, 1}, mirror);
    if (kind == WeaponKind::StickyLauncher)
        return part(2, -9, 37, 18, {.35f, .18f, .4f, 1}, mirror) &&
               part(28, -5, 12, 10, {.8f, .6f, .86f, 1}, mirror);
    if (kind == WeaponKind::Electric)
        return part(0, -9, 26, 18, {.2f, .3f, .4f, 1}, mirror) &&
               part(21, -12, 6, 24, {.3f, .8f, 1, 1}, mirror) &&
               part(32, -12, 6, 24, {.3f, .8f, 1, 1}, mirror) &&
               part(24, -3, 20, 6, {.8f, .95f, 1, 1}, mirror);
    if (kind == WeaponKind::Rpg)
        return part(0, -10, length, 20, {.3f, .42f, .2f, 1}, mirror) &&
               part(16, 8, 10, 15, {.3f, .24f, .16f, 1}, mirror) &&
               part(length - 13, -13, 18, 26, {.54f, .6f, .28f, 1}, mirror);
    if (kind == WeaponKind::Minigun)
    {
        const float spin = player.weapon.shots * 2.f + player.weapon.spin * 12;
        for (int n = 0; n < 3; ++n)
            if (!part(13, -8 + n * 6.f + std::sin(spin + n * 2.1f) * 2, length - 13, 4,
                      player.weapon.overheated ? SDL_FColor{1, .3f, .1f, 1} : SDL_FColor{.5f, .56f, .64f, 1},
                      mirror))
                return false;
        return part(0, -12, 22, 24, {.25f, .3f, .37f, 1}, mirror);
    }
    if (kind == WeaponKind::Flamethrower)
        return part(3, -9, 27, 18, {.7f, .32f, .12f, 1}, mirror) &&
               part(25, -5, length - 20, 10, {.45f, .5f, .5f, 1}, mirror) &&
               p.ellipse(player.muzzlePosition(), 4, 4, {255, 150, 30, 255});
    const bool longGun = kind == WeaponKind::Shotgun || kind == WeaponKind::Automatic ||
                         kind == WeaponKind::Rifle || kind == WeaponKind::Sniper;
    const SDL_FColor steel = kind == WeaponKind::Smg        ? SDL_FColor{.3f, .34f, .4f, 1}
                             : kind == WeaponKind::Revolver ? SDL_FColor{.8f, .82f, .87f, 1}
                                                            : SDL_FColor{.65f, .7f, .76f, 1};
    if (!part(0, -3, 15, 8, {.94f, .73f, .49f, 1}, mirror) ||
        !part(12, 0, 8, 15, {.2f, .23f, .28f, 1}, mirror) || !part(10, -5, length - 10, 10, steel, mirror) ||
        !part(11, -5, length - 12, 3, {.9f, .93f, 1, 1}, mirror))
        return false;
    if (longGun && !part(-7, -3, 19, 12, {.37f, .25f, .17f, 1}, mirror))
        return false;
    if (kind == WeaponKind::Automatic || kind == WeaponKind::Smg)
        if (!part(22, 3, 9, 15, {.25f, .29f, .32f, 1}, mirror))
            return false;
    if (kind == WeaponKind::Revolver && !part(16, -7, 12, 13, {.4f, .43f, .5f, 1}, mirror))
        return false;
    if (kind == WeaponKind::Shotgun && !part(25, 0, 14, 7, {.47f, .29f, .16f, 1}, mirror))
        return false;
    if (kind == WeaponKind::Sniper && (!part(15, -14, 23, 6, {.17f, .2f, .24f, 1}, mirror) ||
                                       !part(21, -9, 5, 5, {.3f, .33f, .37f, 1}, mirror)))
        return false;
    return pose.shot < .055f || p.sprite(18, player.muzzlePosition(), {30, 22},
                                         std::atan2(aim.y, aim.x) + 3.14159265f, {1, 1, 1, 1});
}

bool background(const Painter& p, const Arena& arena)
{
    const auto theme = mapInfo(arena.map).theme;
    const auto bounds = arena.bounds;
    const SDL_Color top = theme == MapTheme::Laboratory ? SDL_Color{37, 60, 72, 255}
                          : theme == MapTheme::Docks    ? SDL_Color{38, 57, 76, 255}
                          : theme == MapTheme::Foundry  ? SDL_Color{65, 50, 48, 255}
                          : theme == MapTheme::Nature   ? SDL_Color{45, 79, 92, 255}
                          : theme == MapTheme::Ruins    ? SDL_Color{66, 65, 83, 255}
                                                        : SDL_Color{38, 56, 79, 255};
    p.gradient(bounds, top,
               {static_cast<Uint8>(top.r + 18), static_cast<Uint8>(top.g + 16),
                static_cast<Uint8>(top.b + 12), 255});
    const SDL_Color quiet{static_cast<Uint8>(top.r + 5), static_cast<Uint8>(top.g + 6),
                          static_cast<Uint8>(top.b + 6), 255};
    for (float ratio : {.13f, .78f})
    {
        const float x = bounds.size.x * ratio;
        if (theme == MapTheme::Nature)
        {
            p.rect({{x, bounds.size.y * .42f}, {22, bounds.size.y * .58f}}, quiet);
            p.ellipse({x + 11, bounds.size.y * .4f}, 95, 75, quiet);
        }
        else if (theme == MapTheme::Ruins)
        {
            p.rect({{x, bounds.size.y * .4f}, {75, bounds.size.y * .6f}}, quiet);
            p.rect({{x - 6, bounds.size.y * .4f}, {88, 12}}, quiet);
        }
        else if (theme == MapTheme::Laboratory)
        {
            p.rect({{x, bounds.size.y * .35f}, {95, 4}}, quiet);
            p.rect({{x + 90, bounds.size.y * .35f}, {4, bounds.size.y * .65f}}, quiet);
        }
        else if (theme == MapTheme::Docks)
        {
            p.rect({{x, bounds.size.y * .6f}, {100, bounds.size.y * .4f}}, quiet);
        }
        else
        {
            p.rect({{x, bounds.size.y * .28f}, {18, bounds.size.y * .72f}}, quiet);
            p.rect({{x, bounds.size.y * .28f}, {105, 9}}, quiet);
        }
    }
    return true;
}

void staticScene(const Painter& p, const Arena& arena)
{
    const auto theme = mapInfo(arena.map).theme;
    background(p, arena);
    for (std::size_t index = 0; index < arena.platforms.size(); ++index)
    {
        const auto& box = arena.platforms[index];
        const auto material = index < arena.materials.size() ? arena.materials[index] : Material::Fixed;
        p.rect({{box.position.x + 3, box.position.y + 5}, box.size}, {12, 22, 33, 130});
        const SDL_Color color = material == Material::Wood    ? SDL_Color{126, 89, 53, 255}
                                : material == Material::Glass ? SDL_Color{90, 157, 179, 180}
                                : material == Material::Stone ? SDL_Color{107, 102, 106, 255}
                                : material == Material::Metal ? SDL_Color{69, 111, 137, 255}
                                                              : SDL_Color{45, 61, 75, 255};
        p.rect(box, color);
        const unsigned tile = material == Material::Stone ? 1
                              : theme == MapTheme::Nature ? 3
                              : theme == MapTheme::Ruins  ? 1
                                                          : 0;
        p.tile(tile,
               {{box.position.x + 2, box.position.y + 2},
                {std::max(0.f, box.size.x - 4), std::max(0.f, box.size.y - 4)}},
               {1, 1, 1, material == Material::Fixed ? .23f : .1f});
        if (material == Material::Wood)
        {
            for (float y = box.position.y + 8; y < box.position.y + box.size.y; y += 12)
                p.rect({{box.position.x + 2, y}, {std::max(0.f, box.size.x - 4), 1}}, {75, 48, 30, 160});
            if (box.size.x <= 64 && box.size.y <= 64)
            {
                p.line({box.position.x + 4, box.position.y + 4},
                       {box.position.x + box.size.x - 4, box.position.y + box.size.y - 4}, 2,
                       {.3f, .2f, .1f, .7f});
                p.line({box.position.x + box.size.x - 4, box.position.y + 4},
                       {box.position.x + 4, box.position.y + box.size.y - 4}, 2, {.3f, .2f, .1f, .7f});
            }
        }
        else if (material == Material::Glass)
        {
            p.line({box.position.x + 3, box.position.y + 3},
                   {box.position.x + box.size.x - 3, box.position.y + box.size.y - 3}, 1,
                   {.7f, .9f, 1, .65f});
        }
        else if (material == Material::Metal)
        {
            p.rect({{box.position.x + 2, box.position.y + 2}, {std::max(0.f, box.size.x - 4), 2}},
                   {125, 200, 230, 255});
            if (box.size.x > 12 && box.size.y > 12)
                for (float x : {box.position.x + 4, box.position.x + box.size.x - 6})
                    p.rect({{x, box.position.y + box.size.y - 6}, {2, 2}}, {177, 207, 216, 255});
        }
        else if (theme == MapTheme::Nature && material == Material::Fixed)
            p.tile(2, {box.position, {box.size.x, 7}});
        else
            p.rect({{box.position.x + 2, box.position.y + 2}, {std::max(0.f, box.size.x - 4), 2}},
                   theme == MapTheme::Ruins ? SDL_Color{166, 161, 157, 255} : SDL_Color{143, 168, 186, 255});
    }
}

SDL_FColor ownerColor(PlayerId id, PlayerId own)
{
    if (id == own)
        return {.23f, .67f, .98f, 1};
    if (!id)
        return {.6f, .65f, .7f, 1};
    static constexpr SDL_FColor colors[]{{.96f, .21f, .29f, 1}, {.95f, .75f, .2f, 1}, {.69f, .38f, .94f, 1}};
    const unsigned rank = id - 1 - (own && own < id ? 1u : 0u);
    return colors[rank % std::size(colors)];
}

void remains(const Painter& p, const PhysicsPiece& piece, PlayerId own, bool blood, bool fragment)
{
    if (piece.outline.empty())
        return;
    if (piece.kind == PieceKind::Eye)
    {
        p.ellipse(piece.position, 4, 4, {16, 22, 29, 255});
        p.ellipse(piece.position, 3.2f, 3.2f, {240, 242, 233, 255});
        p.ellipse({piece.position.x + std::cos(piece.angle) * 1.2f,
                   piece.position.y + std::sin(piece.angle) * 1.2f},
                  1.4f, 1.8f, {32, 49, 57, 255});
        return;
    }
    float fade = piece.life >= 0 ? std::clamp(piece.life / .6f, 0.f, 1.f) : 1.f;
    auto color = ownerColor(piece.owner, own);
    color.a = fade;
    p.ellipse({piece.position.x, piece.position.y + piece.size.y * .4f}, piece.size.x * .6f, 3,
              {7, 15, 25, 85});
    SDL_FColor tint = piece.charred       ? SDL_FColor{.22f, .19f, .2f, 1}
                      : fragment && blood ? SDL_FColor{.92f, .7f, .7f, 1}
                                          : color;
    tint.a = fade;
    p.material(fragment && blood ? 5 : 4, piece.outline, piece.position, piece.angle, tint, piece.skinOffset,
               piece.visualScale);
    p.outline(piece.outline, piece.position, piece.angle, 2.2f, {.025f, .045f, .065f, fade});
    if (fragment)
    {
        for (std::size_t i = 0; i < piece.outline.size(); ++i)
        {
            auto a = piece.outline[i], b = piece.outline[(i + 1) % piece.outline.size()];
            const bool shell =
                (std::abs(a.x + piece.skinOffset.x) < .2f && std::abs(b.x + piece.skinOffset.x) < .2f) ||
                (std::abs(a.x + piece.skinOffset.x - 48 * piece.visualScale) < .2f &&
                 std::abs(b.x + piece.skinOffset.x - 48 * piece.visualScale) < .2f) ||
                (std::abs(a.y + piece.skinOffset.y) < .2f && std::abs(b.y + piece.skinOffset.y) < .2f) ||
                (std::abs(a.y + piece.skinOffset.y - 48 * piece.visualScale) < .2f &&
                 std::abs(b.y + piece.skinOffset.y - 48 * piece.visualScale) < .2f);
            if (shell)
                p.line(piecePoint(piece, a), piecePoint(piece, b), 4, color);
        }
    }
    const auto eye = piece.eye;
    if (piece.hasEye && containsPoint(piece.outline, eye))
    {
        const Vec2 direction{std::cos(piece.angle), std::sin(piece.angle)};
        p.part(piece.position, direction, eye.x - 3 * piece.visualScale, eye.y - 3 * piece.visualScale,
               7 * piece.visualScale, 7 * piece.visualScale, {.95f, .95f, .9f, 1});
        p.part(piece.position, direction, eye.x, eye.y - piece.visualScale, 3 * piece.visualScale,
               4 * piece.visualScale, {.05f, .06f, .08f, 1});
    }
}
} // namespace

static bool renderWorld(SDL_Renderer* renderer, const Arena& arena, const std::vector<Player>& players,
                        const std::vector<Bullet>& bullets, PlayerId own, bool present,
                        const Effects* effects, const std::vector<Corpse>& corpses,
                        const std::vector<PhysicsPiece>& pieces, const std::vector<FirePatch>& fires,
                        const std::vector<WorldEntity>& entities)
{
    auto* assets = VisualAssets::get(renderer);
    if (!assets)
        return false;
    if (!SDL_SetRenderDrawColor(renderer, 32, 48, 68, 255) || !SDL_RenderClear(renderer) ||
        !SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND))
        return false;
    thread_local std::vector<SDL_Vertex> geometry;
    thread_local std::vector<DrawSpan> spans;
    geometry.clear();
    spans.clear();
    if (geometry.capacity() < 65536)
        geometry.reserve(65536);
    SDL_Rect sceneClip{0, 0, 960, 476};
    SDL_SetRenderClipRect(renderer, &sceneClip);
    Painter p{renderer, WorldView(arena.bounds), *assets, geometry, spans};
    if (effects)
    {
        auto shake = effects->shakeOffset();
        p.view.offset.x += shake.x;
        p.view.offset.y += shake.y;
    }
    const float time = effects ? effects->time() : 0;
    const bool blood = !effects || effects->bloodVisible();

    struct StaticCache
    {
        std::uint64_t key = 0;
        std::vector<SDL_Vertex> vertices;
        std::vector<DrawSpan> spans;
    };

    thread_local StaticCache cached;
    std::uint64_t key = assets->identity;
    auto mix = [&](float value)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        key = (key ^ bits) * 1099511628211ull;
    };
    mix(static_cast<float>(arena.map));
    mix(static_cast<float>(arena.geometryRevision));
    mix(arena.bounds.position.x);
    mix(arena.bounds.position.y);
    mix(arena.bounds.size.x);
    mix(arena.bounds.size.y);
    for (const auto& box : arena.platforms)
    {
        mix(box.position.x);
        mix(box.position.y);
        mix(box.size.x);
        mix(box.size.y);
    }
    if (cached.key != key)
    {
        cached.key = key;
        cached.vertices.clear();
        cached.spans.clear();
        Painter backdrop{renderer, WorldView(arena.bounds), *assets, cached.vertices, cached.spans};
        staticScene(backdrop, arena);
    }
    geometry = cached.vertices;
    spans = cached.spans;
    if (effects)
    {
        const auto shake = effects->shakeOffset();
        if (shake.x != 0 || shake.y != 0)
            for (auto& v : geometry)
            {
                v.position.x += shake.x;
                v.position.y += shake.y;
            }
    }

    if (effects)
    {
        for (const auto& s : effects->stains())
        {
            float dark = std::min(1.f, s.age / 8);
            p.sprite(6 + s.variant, s.position, {s.width, s.height}, s.angle,
                     {1 - dark * .35f, .6f - dark * .25f, .65f - dark * .25f, .9f});
        }
        for (const auto& d : effects->drips())
        {
            p.line(d.position, {d.position.x + 1, d.position.y + d.length}, 2.5f, {.55f, .015f, .035f, .9f});
            p.ellipse({d.position.x + 1, d.position.y + d.length}, 2, 3, {170, 15, 33, 235});
        }
        for (const auto& smoke : effects->particles())
            if (smoke.smoke)
                p.sprite(12 + static_cast<unsigned>(std::clamp((1.2f - smoke.life) * 5, 0.f, 5.f)),
                         smoke.position, {smoke.size, smoke.size}, 0,
                         {1, 1, 1, std::clamp(smoke.life / 2.4f, 0.f, .4f)});
    }
    for (const auto& fire : fires)
        p.sprite(14 + static_cast<unsigned>(fire.id % 3), {fire.position.x, fire.position.y - 42},
                 {fire.radius * 1.5f, 62}, 0, {1, 1, 1, .2f});
    for (const auto& cell : arena.terrain)
        if (cell.health && cell.health < cell.maximum)
        {
            Vec2 at{cell.bounds.position.x + cell.bounds.size.x * .5f,
                    cell.bounds.position.y + cell.bounds.size.y * .5f};
            p.line({at.x - 2, at.y - 2}, {at.x + 2, at.y + 2}, 1, {.05f, .08f, .1f, .7f});
        }
    for (const auto& corpse : corpses)
        remains(p, corpse.body, own, blood, false);
    for (const auto& piece : pieces)
        remains(p, piece, own, blood, true);
    for (const auto& h : arena.hazards)
    {
        auto r = h.bounds;
        r.position.y -= 6;
        r.size.y += 6;
        p.rect(r, h.heat ? SDL_Color{226, 105, 52, 255} : SDL_Color{113, 208, 103, 255});
        for (float x = r.position.x; x < r.position.x + r.size.x; x += 12)
            p.line({x, r.position.y}, {x + 6, r.position.y + 6}, 2, {.12f, .17f, .2f, 1});
    }
    for (const auto& e : entities)
    {
        if (e.kind == EntityKind::Screen)
        {
            p.rect(e.bounds(), {80, 182, 220, 160});
            p.line(e.position, {e.position.x, e.position.y + e.size.y}, 2, {.6f, .9f, 1, 1});
        }
        else if (e.kind == EntityKind::Barrel)
        {
            p.rect(e.bounds(), {151, 67, 45, 255});
            p.rect({{e.position.x, e.position.y + 9}, {e.size.x, 7}}, {235, 165, 60, 255});
            p.line({e.position.x + 8, e.position.y + 6}, {e.position.x + 16, e.position.y + 21}, 2,
                   {.12f, .14f, .16f, 1});
        }
        else
        {
            auto c =
                e.kind == EntityKind::Mine ? SDL_Color{186, 171, 75, 255} : SDL_Color{180, 110, 200, 255};
            p.rect(e.bounds(), c);
            const Vec2 center{e.position.x + e.size.x / 2, e.position.y + e.size.y / 2};
            // A persistent shape plus a fuse bar works without colour or audio.
            const float pulse = e.kind == EntityKind::Sticky ? 1 - e.fuse / 1.25f : (e.arm <= 0 ? 1.f : 0.f);
            p.line({center.x - 10, center.y - 11}, {center.x, center.y - 19}, 1.5f, {1, .7f, .3f, 1});
            p.line({center.x, center.y - 19}, {center.x + 10, center.y - 11}, 1.5f, {1, .7f, .3f, 1});
            if (e.kind == EntityKind::Sticky)
            {
                p.rect({{center.x - 10, center.y - 25}, {20, 3}}, {40, 35, 45, 255});
                p.rect({{center.x - 10, center.y - 25}, {20 * std::clamp(pulse, 0.f, 1.f), 3}},
                       {255, 170, 80, 255});
            }
            p.rect({{e.position.x + 4, e.position.y + 2}, {5, 3}},
                   e.arm > 0 ? SDL_Color{70, 90, 85, 255} : SDL_Color{255, 94, 76, 255});
        }
    }
    for (const auto& player : players)
    {
        if (!player.alive())
            continue;
        static const Pose empty;
        const auto& pose = effects ? effects->pose(player.id) : empty;
        auto color = ownerColor(player.id, own);
        if (player.invulnerability > 0)
            color = {1, .88f, .4f, 1};
        const float hit = pose.hit / .12f * .3f;
        color.r += (1 - color.r) * hit;
        color.g += (1 - color.g) * hit;
        color.b += (1 - color.b) * hit;
        if (player.barrier > 0)
        {
            auto at = player.position;
            float w = player.size.x, h = player.size.y;
            p.line({at.x - 3, at.y - 3}, {at.x + w + 3, at.y - 3}, 2, {103, 211, 245, 210});
            p.line({at.x - 3, at.y + h + 3}, {at.x + w + 3, at.y + h + 3}, 2, {103, 211, 245, 210});
            p.line({at.x - 3, at.y - 3}, {at.x - 3, at.y + h + 3}, 2, {103, 211, 245, 210});
            p.line({at.x + w + 3, at.y - 3}, {at.x + w + 3, at.y + h + 3}, 2, {103, 211, 245, 210});
        }
        const auto shape = player.bodyContour();
        p.ellipse({player.position.x + player.size.x / 2, player.position.y + player.size.y + 1},
                  player.size.x / 2, 3, {7, 17, 26, 90});
        if (player.abilities.level(AbilityKind::Jetpack))
        {
            float x = player.position.x +
                      (player.aimDirection.x < 0 ? player.size.x : -6 * player.bodyScale()),
                  y = player.position.y + player.size.y * .3f;
            p.rect({{x, y}, {6 * player.bodyScale(), player.size.y * .55f}}, {91, 125, 146, 255});
            if (player.jetpackActive)
            {
                p.line({x + 3 * player.bodyScale(), y + player.size.y * .55f},
                       {x + 3 * player.bodyScale(), y + player.size.y * 1.1f}, 4 * player.bodyScale(),
                       {.5f, .85f, 1, 1});
            }
        }
        if (player.spawnProtection > 0 || player.cleanse > 0 || player.parry > 0)
        {
            Polygon ring{{-4, -4},
                         {player.size.x + 4, -4},
                         {player.size.x + 4, player.size.y + 4},
                         {-4, player.size.y + 4}};
            p.outline(ring, player.position, 0, 2,
                      player.parry > 0 ? SDL_FColor{1, .85f, .4f, 1} : SDL_FColor{.5f, .9f, 1, .8f});
        }
        if (player.shields || pose.shield > 0)
        {
            const float margin = 3;
            const auto c = pose.shield > 0 ? SDL_FColor{.9f, 1, 1, 1} : SDL_FColor{.3f, .72f, .95f, .7f};
            Polygon border{{-margin, -margin},
                           {player.size.x + margin, -margin},
                           {player.size.x + margin, player.size.y + margin},
                           {-margin, player.size.y + margin}};
            p.outline(border, player.position, 0, pose.shield > 0 ? 3.f : 1.5f, c);
        }
        p.body(shape, player.position, color, &player);
        p.outline(shape, player.position, 0, 1.f, {.025f, .045f, .07f, 1});
        // Irregular exposed flesh belongs to the cut edges, never to an independent floating decal.
        if (blood)
            for (std::size_t i = 0; i < shape.size(); ++i)
            {
                auto a = shape[i], b = shape[(i + 1) % shape.size()];
                const auto la = player.bodyLocal(a), lb = player.bodyLocal(b);
                const bool shell = (std::abs(la.x) < .02f && std::abs(lb.x) < .02f) ||
                                   (std::abs(la.x - 48) < .02f && std::abs(lb.x - 48) < .02f) ||
                                   (std::abs(la.y) < .02f && std::abs(lb.y) < .02f) ||
                                   (std::abs(la.y - 48) < .02f && std::abs(lb.y - 48) < .02f);
                if (!shell)
                    p.line({player.position.x + a.x, player.position.y + a.y},
                           {player.position.x + b.x, player.position.y + b.y}, 2.f,
                           {.63f + static_cast<float>(player.surface.revision % 3) * .04f, .035f, .075f, 1});
            }
        const auto anchor = player.bodyPoint({player.aimDirection.x < 0 ? 11.f : 37.f, 15});
        if (containsPoint(shape, anchor))
        {
            const float scale = player.bodyScale();
            const float eyeX = player.position.x + anchor.x - 4 * scale,
                        eyeY = player.position.y + anchor.y - 4 * scale;
            p.rect({{eyeX - scale, eyeY - scale}, {10 * scale, 11 * scale}}, {20, 29, 38, 255});
            p.rect({{eyeX, eyeY}, {8 * scale, 9 * scale}}, {245, 247, 236, 255});
            p.rect({{eyeX + (player.aimDirection.x < 0 ? 0.f : 5.f * scale), eyeY + 2 * scale},
                    {3 * scale, 6 * scale}},
                   {18, 29, 41, 255});
        }
        weapon(p, player, pose);
        if (pose.shot > .055f &&
            (player.weapon.kind == WeaponKind::Minigun || player.weapon.kind == WeaponKind::Rpg))
            p.sprite(18, player.muzzlePosition(), {36, 26},
                     std::atan2(player.aimDirection.y, player.aimDirection.x) + 3.14159265f);
        if (meleeWeapon(player.weapon.kind) && pose.shot > 0)
        {
            const auto aim = player.aimDirection;
            const float reach = player.weapon.kind == WeaponKind::Knife ? 30.f : 48.f;
            p.sprite(19, {player.weaponOrigin().x + aim.x * reach, player.weaponOrigin().y + aim.y * reach},
                     {reach * 1.5f, reach * 1.2f}, std::atan2(aim.y, aim.x),
                     {1, 1, 1, std::clamp(pose.shot / .08f, 0.f, .85f)});
        }
        if (player.burning > 0)
            p.sprite(static_cast<unsigned>(time * 12 + player.id) % 6,
                     {player.position.x + player.size.x / 2, player.position.y + player.size.y * .6f},
                     {45 * player.bodyScale(), 48 * player.bodyScale()}, 0, {1, 1, 1, .9f});
    }
    for (const auto& b : bullets)
    {
        const float scale = b.collisionRadius / Bullet::radius;
        const float speed = std::hypot(b.velocity.x, b.velocity.y);
        const Vec2 dir = speed > .001f ? Vec2{b.velocity.x / speed, b.velocity.y / speed} : Vec2{1, 0};
        if (b.active == ActiveKind::Harpoon)
        {
            p.line({b.position.x - dir.x * 24, b.position.y - dir.y * 24}, b.position, 2,
                   {.5f, .85f, .95f, 1});
            p.part(b.position, dir, -2, -5, 8, 10, {.8f, .95f, 1, 1});
            continue;
        }
        if (b.weapon == WeaponKind::GrenadeLauncher)
        {
            p.ellipse(b.position, 6 * scale, 6 * scale,
                      b.active == ActiveKind::IceGrenade ? SDL_Color{101, 200, 240, 255}
                                                         : SDL_Color{99, 128, 68, 255});
            const float total = b.active == ActiveKind::Bomb         ? 1.1f
                                : b.active == ActiveKind::IceGrenade ? .8f
                                                                     : 1.5f;
            p.rect({{b.position.x - 8, b.position.y - 13}, {16, 2}}, {40, 35, 45, 255});
            p.rect(
                {{b.position.x - 8, b.position.y - 13}, {16 * std::clamp(b.lifetime / total, 0.f, 1.f), 2}},
                {255, 204, 79, 255});
            p.ellipse({b.position.x - 2, b.position.y - 2}, 2, 2, {255, 204, 79, 255});
            continue;
        }
        if (b.weapon == WeaponKind::Crossbow)
        {
            p.line({b.position.x - dir.x * 20, b.position.y - dir.y * 20}, b.position, 2,
                   {.75f, .55f, .3f, 1});
            p.part(b.position, dir, -3, -3, 7, 6, {.8f, .9f, 1, 1});
            continue;
        }
        if (b.weapon == WeaponKind::Flamethrower)
        {
            p.sprite(static_cast<unsigned>(time * 15 + b.id) % 6, b.position,
                     {(20 + b.age * 25) * scale, (28 + b.age * 25) * scale},
                     std::atan2(dir.y, dir.x) + 1.5707963f,
                     {1, 1, 1, .9f * std::clamp(b.lifetime / .12f, 0.f, 1.f)});
            continue;
        }
        if (b.weapon == WeaponKind::Disc)
        {
            p.ellipse(b.position, 8, 5, {190, 215, 237, 255}, b.age * 14);
            continue;
        }
        if (b.weapon == WeaponKind::StickyLauncher)
        {
            p.ellipse(b.position, 5, 5, {190, 120, 220, 255});
            continue;
        }
        if (b.active == ActiveKind::IceGrenade)
        {
            p.ellipse(b.position, 6, 6, {125, 205, 245, 255});
            continue;
        }
        if (b.weapon == WeaponKind::FireBoomerang)
        {
            p.sprite(static_cast<unsigned>(time * 15 + b.id) % 6, b.position, {32 * scale, 32 * scale},
                     b.age * 15);
            p.part(b.position, {std::cos(b.age * 22), std::sin(b.age * 22)}, -13 * scale, -3 * scale,
                   26 * scale, 6 * scale, {1, .85f, .4f, 1});
            continue;
        }
        if (b.weapon == WeaponKind::Rpg)
        {
            p.part(b.position, dir, -17 * scale, -6 * scale, 27 * scale, 12 * scale, {.04f, .08f, .1f, 1});
            p.part(b.position, dir, -14 * scale, -4 * scale, 22 * scale, 8 * scale, {.5f, .65f, .24f, 1});
            p.sprite(18, {b.position.x - dir.x * 22, b.position.y - dir.y * 22}, {23, 16},
                     std::atan2(dir.y, dir.x), {1, 1, 1, .85f});
            continue;
        }
        p.part(b.position, dir, -13 * scale, -1.5f * scale, 13 * scale, 3 * scale, {1, .58f, .15f, .8f});
        p.ellipse(b.position, b.collisionRadius, b.collisionRadius, {255, 244, 167, 255});
    }
    for (const auto& fire : fires)
        p.sprite(static_cast<unsigned>(time * 12 + fire.id) % 6, {fire.position.x, fire.position.y - 20},
                 {fire.radius * 2.1f, 48}, 0, {1, 1, 1, std::min(1.f, fire.life * 3)});
    if (effects)
    {
        for (const auto& arc : effects->arcs())
        {
            Vec2 previous = arc.from;
            for (int i = 1; i <= 8; ++i)
            {
                float t = i / 8.f;
                Vec2 at{arc.from.x + (arc.to.x - arc.from.x) * t,
                        arc.from.y + (arc.to.y - arc.from.y) * t +
                            (i == 8 ? 0 : std::sin(i * 7.1f + time * 60) * 6)};
                p.line(previous, at, 4, {.25f, .65f, 1, arc.life / .12f});
                p.line(previous, at, 1.5f, {.85f, .98f, 1, 1});
                previous = at;
            }
        }
        for (const auto& b : effects->blasts())
        {
            float age = 1 - b.life / .45f;
            auto wave = [&](float a)
            {
                Vec2 end{b.position.x + std::cos(a) * b.radius * age,
                         b.position.y + std::sin(a) * b.radius * age};
                float fraction = 1;
                for (const auto& wall : arena.platforms)
                    if (auto t = collision::segmentHit(b.position, end, wall, 0))
                        fraction = std::min(fraction, *t);
                return Vec2{b.position.x + (end.x - b.position.x) * fraction,
                            b.position.y + (end.y - b.position.y) * fraction};
            };
            for (int n = 0; n < 64; ++n)
                p.line(wave(n * 6.2831853f / 64), wave((n + 1) * 6.2831853f / 64), 2.f,
                       {1, .73f, .3f, (1 - age) * .8f});
            for (int n = 0; n < 6; ++n)
            {
                float a = n * 6.2831853f / 6, spread = age * b.radius * .65f;
                p.sprite(static_cast<unsigned>(time * 18 + n) % 6,
                         {b.position.x + std::cos(a) * spread, b.position.y + std::sin(a) * spread},
                         {65 * (1 - age) + 20, 85 * (1 - age) + 20}, a, {1, 1, 1, 1 - age});
            }
        }
        for (const auto& splash : effects->splashes())
            p.sprite(6 + splash.variant, splash.position, {splash.size, splash.size * .65f}, splash.angle,
                     {1, 1, 1, std::min(1.f, splash.life * 8)});
        for (const auto& particle : effects->particles())
            if (particle.blood && !particle.chip && !particle.smoke)
            {
                float stretch =
                    std::clamp(std::hypot(particle.velocity.x, particle.velocity.y) / 150, 1.f, 2.2f);
                p.ellipse(particle.position, particle.size * stretch, particle.size * .7f, {195, 14, 35, 245},
                          std::atan2(particle.velocity.y, particle.velocity.x));
            }
        for (const auto& particle : effects->particles())
        {
            if (particle.smoke || (!particle.chip && particle.blood))
                continue;
            if (particle.chip)
            {
                auto tint = particle.blood ? SDL_FColor{1, 1, 1, 1} : ownerColor(particle.owner, own);
                if (particle.material != Material::Fixed)
                    tint = particle.material == Material::Wood    ? SDL_FColor{.6f, .4f, .23f, 1}
                           : particle.material == Material::Glass ? SDL_FColor{.45f, .85f, .95f, .8f}
                           : particle.material == Material::Metal ? SDL_FColor{.4f, .6f, .7f, 1}
                                                                  : SDL_FColor{.65f, .6f, .6f, 1};
                if (particle.blood)
                    p.sprite(particle.sprite, particle.position, {particle.size, particle.size},
                             particle.angle, tint);
                else
                    p.part(particle.position, {std::cos(particle.angle), std::sin(particle.angle)},
                           -particle.size / 2, -particle.size / 3, particle.size, particle.size * .7f, tint);
            }
            else
                p.sprite(20, particle.position, {particle.size * 5, particle.size * 5}, particle.angle,
                         {1, 1, 1, std::min(1.f, particle.life * 3)});
        }
    }
    // All gameplay indicators are above smoke, blood and flames.
    for (const auto& player : players)
        if (player.alive())
        {
            const bool below = player.abilities.level(AbilityKind::Jetpack) &&
                               player.position.y < arena.bounds.position.y + 60;
            const auto hp = Vec2{player.position.x,
                                 below ? player.position.y + player.size.y + 40
                                       : std::max(player.position.y - 12, arena.bounds.position.y + 1)};
            const float fraction =
                std::clamp(player.health, 0, player.healthLimit()) / static_cast<float>(player.healthLimit());
            p.rect({{hp.x - 1, hp.y - 1}, {player.size.x + 2, 8}}, {10, 20, 30, 255});
            p.rect({hp, {player.size.x, 6}}, {80, 35, 45, 255});
            p.rect({hp, {player.size.x * fraction, 6}}, {85, 210, 125, 255});
            if (player.barrier > 0)
                p.rect({{hp.x, hp.y - 5}, {player.size.x * player.barrier / 60, 3}}, {103, 211, 245, 255});
            if (player.abilities.level(AbilityKind::Jetpack))
            {
                p.rect({{hp.x, hp.y - 25}, {player.size.x, 3}}, {26, 48, 62, 255});
                p.rect({{hp.x, hp.y - 25}, {player.size.x * std::clamp(player.jetpackFuel / 2, 0.f, 1.f), 3}},
                       {101, 205, 245, 255});
            }
            if (player.weapon.reloading)
            {
                float duration = player.weapon.reloadDuration() + player.weapon.reloadSetup();
                p.rect({{hp.x, hp.y - 20}, {player.size.x, 3}}, {25, 42, 58, 255});
                p.rect({{hp.x, hp.y - 20},
                        {player.size.x * (1 - std::clamp(player.weapon.reloadRemaining / duration, 0.f, 1.f)),
                         3}},
                       {94, 177, 255, 255});
            }
            if (player.weapon.charging)
            {
                p.rect({{hp.x, hp.y - 9}, {player.size.x, 4}}, {45, 37, 22, 255});
                p.rect({{hp.x, hp.y - 9},
                        {player.size.x * std::clamp(1 - player.weapon.preparation / .3f, 0.f, 1.f), 4}},
                       {255, 205, 80, 255});
            }
            if (player.weapon.kind == WeaponKind::Minigun)
            {
                p.rect({{hp.x, hp.y - 9}, {player.size.x, 4}}, {45, 37, 22, 255});
                p.rect({{hp.x, hp.y - 9}, {player.size.x * player.weapon.heat, 4}},
                       player.weapon.overheated ? SDL_Color{255, 60, 25, 255} : SDL_Color{255, 195, 65, 255});
                p.rect({{hp.x, hp.y - 14}, {player.size.x * player.weapon.spin, 3}}, {135, 196, 240, 255});
            }
        }
    const bool rendered = p.flush();
    bool labels = true;
    for (const auto& player : players)
        if (player.alive() && (player.healthLimit() > 100 || player.shields))
        {
            auto n = std::to_string(player.health) + "/" + std::to_string(player.healthLimit());
            if (player.shields)
                n += " [" + std::to_string(player.shields) + "]";
            const bool below = player.abilities.level(AbilityKind::Jetpack) &&
                               player.position.y < arena.bounds.position.y + 60;
            auto at = p.view.toScreen(
                {player.position.x, below ? player.position.y + player.size.y + 40 : player.position.y - 12});
            at.y += below ? 10.f : player.abilities.level(AbilityKind::Jetpack) ? -45.f : -30.f;
            const std::u32string label(n.begin(), n.end());
            at.x = std::clamp(at.x, 2.f, std::max(2.f, 958 - textWidth(renderer, label, 1)));
            at.y = std::clamp(at.y, 2.f, 455.f);
            labels = labels && drawText(renderer, label, at, 1, {207, 233, 249, 255});
        }
    for (const auto& player : players)
        if (player.alive() && player.id != own)
        {
            auto at = p.view.toScreen(
                {player.position.x,
                 player.position.y - (player.abilities.level(AbilityKind::Jetpack) ? 80.f : 60.f)});
            at.y = std::max(1.f, at.y);
            at.x = std::clamp(at.x, 1.f, 928.f);
            for (unsigned i = 0; i < 2; ++i)
                if (player.actives[i].kind != ActiveKind::None)
                {
                    Rect box{{at.x + i * 17, at.y}, {13, 13}};
                    labels = labels && drawActiveIcon(renderer, player.actives[i].kind, box);
                    SDL_SetRenderDrawColor(renderer, player.actives[i].cooldown > 0 ? 90 : 100,
                                           player.actives[i].cooldown > 0 ? 100 : 210,
                                           player.actives[i].cooldown > 0 ? 110 : 240, 255);
                    float ready = 1 - player.actives[i].cooldown /
                                          std::max(.01f, activeDefinition(player.actives[i].kind).cooldown);
                    SDL_FRect bar{box.position.x, box.position.y + 14, 13 * ready, 2};
                    SDL_RenderFillRect(renderer, &bar);
                }
        }
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderClipRect(renderer, nullptr);
    return labels && rendered && (!present || SDL_RenderPresent(renderer));
}

bool drawCombatFeedback(SDL_Renderer* r, const Effects& fx, Vec2 cursor)
{
    const SDL_Rect clip{0, 0, 960, 476};
    SDL_SetRenderClipRect(r, &clip);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    bool ok = true;
    if (fx.hitConfirmation() > 0 && cursor.y < 476)
    {
        const auto c = fx.confirmedKill()     ? SDL_Color{255, 204, 100, 255}
                       : fx.confirmedShield() ? SDL_Color{104, 212, 248, 255}
                                              : SDL_Color{240, 246, 252, 255};
        SDL_SetRenderDrawColor(r, c.r, c.g, c.b, Uint8(255 * std::min(1.f, fx.hitConfirmation() * 12)));
        for (float x : {-1.f, 1.f})
            for (float y : {-1.f, 1.f})
                ok = SDL_RenderLine(r, cursor.x + x * 6, cursor.y + y * 6, cursor.x + x * 11,
                                    cursor.y + y * 11) &&
                     ok;
        if (fx.confirmedShield())
        {
            SDL_FRect shield{cursor.x - 13, cursor.y - 13, 26, 26};
            ok = SDL_RenderRect(r, &shield) && ok;
        }
    }
    if (fx.hurtPulse() > 0)
    {
        auto direction = fx.hurtDirection();
        float n = std::max(.001f, std::hypot(direction.x, direction.y));
        Vec2 at{480 + direction.x / n * 410, 238 + direction.y / n * 200};
        SDL_SetRenderDrawColor(r, 246, 105, 113, Uint8(180 * std::min(1.f, fx.hurtPulse() * 8)));
        ok = SDL_RenderLine(r, at.x - 8, at.y, at.x, at.y - 6) && ok;
        ok = SDL_RenderLine(r, at.x, at.y - 6, at.x + 8, at.y) && ok;
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderClipRect(r, nullptr);
    return ok;
}

bool renderWorkshop(SDL_Renderer* renderer, const Workshop& workshop)
{
    auto* assets = VisualAssets::get(renderer);
    if (!assets)
        return false;
    std::vector<SDL_Vertex> vertices;
    std::vector<DrawSpan> spans;
    vertices.reserve(2048);
    WorldView view(workshop.world().arena().bounds);
    const auto box = layout::workshopView;
    const auto world = layout::workshopWorld;
    view.origin = world.position;
    view.scale = std::min(box.size.x / world.size.x, box.size.y / world.size.y);
    view.offset = {box.position.x + (box.size.x - world.size.x * view.scale) / 2,
                   box.position.y + (box.size.y - world.size.y * view.scale) / 2};
    const SDL_Rect clip{int(box.position.x), int(box.position.y), int(box.size.x), int(box.size.y)};
    SDL_SetRenderClipRect(renderer, &clip);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    Painter p{renderer, view, *assets, vertices, spans};
    p.gradient({{0, 0}, {400, 240}}, {30, 34, 39, 255}, {18, 24, 30, 255});
    // Quiet workshop silhouette, keeping attention on the character and weapon.
    p.rect({{22, 102}, {356, 4}}, {68, 72, 74, 255});
    for (int n = 0; n < 8; ++n)
        p.rect({{42.f + n * 44, 108}, {2, 8}}, {81, 83, 80, 255});
    p.rect({{155, 84}, {92, 5}}, {199, 161, 98, 255});
    p.rect({{126, 94}, {148, 2}}, {77, 68, 51, 255});
    p.rect({{12, 200}, {376, 9}}, {132, 103, 70, 255});
    p.rect({{12, 209}, {376, 5}}, {66, 54, 43, 255});
    p.rect({{30, 214}, {10, 26}}, {46, 54, 60, 255});
    p.rect({{360, 214}, {10, 26}}, {46, 54, 60, 255});
    for (const auto& corpse : workshop.world().debris().corpses())
        remains(p, corpse.body, 1, false, false);
    for (const auto& piece : workshop.world().debris().pieces())
        remains(p, piece, 1, false, true);
    for (const auto& player : workshop.world().players())
    {
        if (!player.alive())
            continue;
        const auto shape = player.bodyContour();
        auto color = player.id == 1 ? SDL_FColor{.34f, .66f, .87f, 1} : SDL_FColor{.66f, .48f, .29f, 1};
        const auto& pose = workshop.effects().pose(player.id);
        if (pose.hit > 0)
            color = {.94f, .8f, .56f, 1};
        p.ellipse({player.position.x + 24, 199}, 25, 3, {0, 0, 0, 110});
        p.body(shape, player.position, color, &player);
        p.outline(shape, player.position, 0, 1.2f, {.045f, .06f, .075f, 1});
        if (player.id == 1)
        {
            const auto eye = player.bodyPoint({player.aimDirection.x < 0 ? 11.f : 37.f, 15});
            p.rect({{player.position.x + eye.x - 5, player.position.y + eye.y - 5}, {10, 11}}, {18, 26, 34, 255});
            p.rect({{player.position.x + eye.x - 4, player.position.y + eye.y - 4}, {8, 9}}, {239, 239, 220, 255});
            p.rect({{player.position.x + eye.x + (player.aimDirection.x < 0 ? -3.f : 1.f),
                      player.position.y + eye.y - 2}, {3, 5}}, {18, 26, 34, 255});
            weapon(p, player, pose);
            if (pose.shot > .05f && !meleeWeapon(player.weapon.kind))
                p.sprite(18, player.muzzlePosition(), {26, 20}, std::atan2(player.aimDirection.y, player.aimDirection.x));
            if (pose.shot > 0 && meleeWeapon(player.weapon.kind))
                p.sprite(19, {player.weaponOrigin().x + 42, player.weaponOrigin().y}, {72, 72}, 0);
        }
        else
        {
            p.ellipse({player.position.x + 24, player.position.y + 23}, 13, 13, {79, 45, 31, 255});
            p.ellipse({player.position.x + 24, player.position.y + 23}, 8, 8, {210, 170, 104, 255});
            p.ellipse({player.position.x + 24, player.position.y + 23}, 3, 3, {92, 52, 33, 255});
        }
    }
    for (const auto& bullet : workshop.world().bullets())
        p.ellipse(bullet.position, 4, 2, {249, 218, 147, 255});
    const bool ok = p.flush();
    SDL_SetRenderClipRect(renderer, nullptr);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    return ok;
}

bool renderScene(SDL_Renderer* r, const World& world, bool present, const Effects* effects)
{
    return renderWorld(r, world.arena(), world.players(), world.bullets(), World::localPlayerId, present,
                       effects, world.debris().corpses(), world.debris().pieces(), world.fires(),
                       world.entities());
}

bool renderSnapshot(SDL_Renderer* r, const WorldSnapshot& s, PlayerId own, const Effects* effects)
{
    thread_local Arena cached = Arena::create(s.map);
    if (cached.map != s.map)
        cached = Arena::create(s.map);
    cached.applyTerrain(s.terrain);
    bool ok = renderWorld(r, cached, s.players, s.bullets, own, false, effects, s.corpses, s.pieces, s.fires,
                          s.entities);
    {
        WorldView view(cached.bounds);
        for (const auto& player : s.players)
            if (player.alive())
            {
                auto at = view.toScreen(player.position);
                auto label = U"P" + std::u32string(1, char32_t(U'0' + player.id));
                SDL_Color color{215, 230, 245, 255};
                if (s.rules.format == MatchFormat::Teams)
                {
                    label += U" · К" + std::u32string(1, char32_t(U'0' + s.teams[player.id - 1]));
                    color = s.teams[player.id - 1] == 1 ? SDL_Color{90, 190, 255, 255}
                                                        : SDL_Color{255, 174, 80, 255};
                }
                ok = ok && drawText(r, label, {at.x, at.y - 25}, 1, color);
            }
    }
    if (s.rules.mode == GameMode::Control)
    {
        WorldView view(cached.bounds);
        auto places = cached.controlAnchors();
        auto ring = [&](unsigned index, SDL_Color color)
        {
            auto center = view.toScreen(places[index]);
            SDL_SetRenderDrawColor(r, color.r, color.g, color.b, color.a);
            for (int n = 0; n < 64; ++n)
            {
                float a = n * 6.2831853f / 64, b = (n + 1) * 6.2831853f / 64;
                SDL_RenderLine(
                    r, center.x + std::cos(a) * 72 * view.scale, center.y + std::sin(a) * 72 * view.scale,
                    center.x + std::cos(b) * 72 * view.scale, center.y + std::sin(b) * 72 * view.scale);
            }
        };
        ring(s.mode.zone, {101, 206, 235, 255});
        if (s.mode.zoneRemaining <= 3)
            ring((s.mode.zone + 1) % 3, {229, 197, 100, 255});
    }
    return ok;
}
} // namespace cubeshot::client
