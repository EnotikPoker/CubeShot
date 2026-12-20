#include "game/Debris.h"
#include "game/Arena.h"
#include "game/Collision.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace cubeshot
{
namespace
{
float dot(Vec2 a, Vec2 b)
{
    return a.x * b.x + a.y * b.y;
}

Vec2 rotate(Vec2 p, float a)
{
    float c = std::cos(a), s = std::sin(a);
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}

Rect pieceBounds(const PhysicsPiece& p)
{
    float left = 1e6f, top = 1e6f, right = -1e6f, bottom = -1e6f;
    for (auto v : p.hull)
    {
        v = piecePoint(p, v);
        left = std::min(left, v.x);
        top = std::min(top, v.y);
        right = std::max(right, v.x);
        bottom = std::max(bottom, v.y);
    }
    return {{left, top}, {right - left, bottom - top}};
}

float inverseMass(const PhysicsPiece& p)
{
    // A whole cube is noticeably heavier than an eye or a small chip.
    return 1.f / std::clamp(polygonArea(p.outline) / 2304.f, .08f, 4.f);
}

float inverseInertia(const PhysicsPiece& p)
{
    float radiusSquared = 0;
    for (auto v : p.hull)
        radiusSquared = std::max(radiusSquared, dot(v, v));
    return inverseMass(p) / std::max(8.f, radiusSquared * .45f);
}

void impulseAt(PhysicsPiece& p, Vec2 impulse, Vec2 at)
{
    const float inv = inverseMass(p);
    p.velocity.x += impulse.x * inv;
    p.velocity.y += impulse.y * inv;
    p.spin += ((at.x - p.position.x) * impulse.y - (at.y - p.position.y) * impulse.x) * inverseInertia(p);
    p.spin = std::clamp(p.spin, -10.f, 10.f);
    p.sleep = 0;
}

bool supported(const PhysicsPiece& p, const Arena& arena)
{
    const auto b = pieceBounds(p);
    const float bottom = b.position.y + b.size.y;
    if (std::abs(bottom - arena.bounds.position.y - arena.bounds.size.y) < 1.5f)
        return true;
    for (const auto& box : arena.platforms)
        if (std::abs(bottom - box.position.y) < 1.5f &&
            b.position.x + b.size.x > box.position.x && b.position.x < box.position.x + box.size.x)
            return true;
    return false;
}

void collide(PhysicsPiece& p, Rect box)
{
    if (!collision::overlaps(pieceBounds(p), box))
        return;
    const Vec2 centre{box.position.x + box.size.x / 2, box.position.y + box.size.y / 2};
    float depth = 1e6f;
    Vec2 normal{};
    auto test = [&](Vec2 axis)
    {
        float length = std::hypot(axis.x, axis.y);
        if (length < .001f)
            return true;
        axis = {axis.x / length, axis.y / length};
        float lo = 1e6f, hi = -1e6f;
        for (auto v : p.hull)
        {
            float projection = dot(piecePoint(p, v), axis);
            lo = std::min(lo, projection);
            hi = std::max(hi, projection);
        }
        float at = dot(centre, axis),
              extent = std::abs(axis.x) * box.size.x / 2 + std::abs(axis.y) * box.size.y / 2;
        float overlap = std::min(hi - (at - extent), at + extent - lo);
        if (overlap <= 0)
            return false;
        if (overlap < depth)
        {
            depth = overlap;
            float sign = dot({p.position.x - centre.x, p.position.y - centre.y}, axis) >= 0 ? 1.f : -1.f;
            normal = {axis.x * sign, axis.y * sign};
        }
        return true;
    };
    if (!test({1, 0}) || !test({0, 1}))
        return;
    for (std::size_t i = 0; i < p.hull.size(); ++i)
    {
        auto a = p.hull[i], b = p.hull[(i + 1) % p.hull.size()];
        if (!test(rotate({a.y - b.y, b.x - a.x}, p.angle)))
            return;
    }
    p.position.x += normal.x * depth;
    p.position.y += normal.y * depth;
    // The deepest support feature is a corner while tipping, an edge once flat.
    float lowest = 1e6f;
    for (auto v : p.hull)
        lowest = std::min(lowest, dot(rotate(v, p.angle), normal));
    Vec2 arm{};
    unsigned contacts = 0;
    for (auto v : p.hull)
    {
        v = rotate(v, p.angle);
        if (dot(v, normal) < lowest + .35f)
        {
            arm.x += v.x;
            arm.y += v.y;
            ++contacts;
        }
    }
    arm.x /= std::max(1u, contacts);
    arm.y /= std::max(1u, contacts);
    const float inv = inverseMass(p), inertia = inverseInertia(p);
    auto contactVelocity = [&] { return Vec2{p.velocity.x - p.spin * arm.y, p.velocity.y + p.spin * arm.x}; };
    const float speed = dot(contactVelocity(), normal);
    if (speed >= 0)
        return;
    const float cross = arm.x * normal.y - arm.y * normal.x;
    const float restitution = speed < -70 ? .06f : 0.f;
    const float strength = -(1 + restitution) * speed / (inv + cross * cross * inertia);
    auto apply = [&](Vec2 j)
    {
        p.velocity.x += j.x * inv;
        p.velocity.y += j.y * inv;
        p.spin += (arm.x * j.y - arm.y * j.x) * inertia;
    };
    apply({normal.x * strength, normal.y * strength});
    const Vec2 tangent{-normal.y, normal.x};
    const float sideArm = arm.x * tangent.y - arm.y * tangent.x;
    const float friction = p.kind == PieceKind::Eye ? .08f : .65f;
    const float lateral = std::clamp(-dot(contactVelocity(), tangent) / (inv + sideArm * sideArm * inertia),
                                     -strength * friction, strength * friction);
    apply({tangent.x * lateral, tangent.y * lateral});
}

void stepPiece(PhysicsPiece& p, float dt, const Arena& arena, const std::vector<Player>& players)
{
    if (p.outline.empty() || !(dt > 0) || !std::isfinite(dt))
        return;
    auto bounds = pieceBounds(p);
    for (const auto& player : players)
        if (player.alive() && std::abs(player.velocity.x) > 1 && collision::overlaps(bounds, player.bounds()))
        {
            const float impulse = std::clamp((player.velocity.x * .65f - p.velocity.x) * dt * 10, -70.f, 70.f);
            const Vec2 foot{std::clamp(player.position.x + player.size.x / 2, bounds.position.x,
                                       bounds.position.x + bounds.size.x),
                            std::clamp(player.position.y + player.size.y, bounds.position.y,
                                       bounds.position.y + bounds.size.y)};
            impulseAt(p, {impulse, 0}, foot);
        }
    if (p.sleep >= .5f)
    {
        if (supported(p, arena))
            return;
        p.sleep = 0;
    }
    float remaining = std::min(dt, .1f);
    while (remaining > .000001f)
    {
        const float speed = std::hypot(p.velocity.x, p.velocity.y) + std::abs(p.spin) * std::hypot(p.size.x, p.size.y);
        const float travel = std::max(.75f, std::min(p.size.x, p.size.y) * .2f);
        const float step = std::min(remaining, std::min(1.f / 120, travel / std::max(1.f, speed)));
        remaining -= step;
        p.velocity.y += Player::gravity * step;
        p.velocity.x = std::clamp(p.velocity.x, -650.f, 650.f);
        p.velocity.y = std::clamp(p.velocity.y, -650.f, 900.f);
        p.spin = std::clamp(p.spin, -10.f, 10.f);
        p.position.x += p.velocity.x * step;
        p.position.y += p.velocity.y * step;
        p.angle = std::remainder(p.angle + p.spin * step, 6.283185307f);
        for (int pass = 0; pass < 3; ++pass)
            for (auto box : arena.solidsNear(pieceBounds(p)))
                collide(p, box);
        bounds = pieceBounds(p);
        const auto& a = arena.bounds;
        if (bounds.position.x < a.position.x)
        {
            p.position.x += a.position.x - bounds.position.x;
            p.velocity.x = std::max(0.f, p.velocity.x);
        }
        if (bounds.position.x + bounds.size.x > a.position.x + a.size.x)
        {
            p.position.x -= bounds.position.x + bounds.size.x - a.position.x - a.size.x;
            p.velocity.x = std::min(0.f, p.velocity.x);
        }
        if (bounds.position.y < a.position.y)
        {
            p.position.y += a.position.y - bounds.position.y;
            p.velocity.y = std::max(0.f, p.velocity.y);
        }
        if (bounds.position.y + bounds.size.y > a.position.y + a.size.y)
        {
            p.position.y -= bounds.position.y + bounds.size.y - a.position.y - a.size.y;
            p.velocity.y = 0;
        }
        const bool onSupport = supported(p, arena);
        if (onSupport && std::hypot(p.velocity.x, p.velocity.y) < 80 && std::abs(p.spin) < 2.5f)
        {
            // Static-contact stabilization: settle a nearly horizontal supporting
            // face, preserving floor height. Airborne bodies keep their rotation.
            const auto before = pieceBounds(p);
            for (std::size_t edge = 0; edge < p.hull.size(); ++edge)
            {
                const auto a = piecePoint(p, p.hull[edge]);
                const auto b = piecePoint(p, p.hull[(edge + 1) % p.hull.size()]);
                const float tilt = std::remainder(std::atan2(b.y - a.y, b.x - a.x), 3.141592654f);
                if (std::abs(tilt) < .08f &&
                    std::min(a.y, b.y) > before.position.y + before.size.y - 4 &&
                    p.position.x >= std::min(a.x, b.x) && p.position.x <= std::max(a.x, b.x))
                {
                    p.angle = std::remainder(p.angle - tilt, 6.283185307f);
                    const auto after = pieceBounds(p);
                    p.position.y += before.position.y + before.size.y - after.position.y - after.size.y;
                    p.spin = 0;
                    p.velocity.y = 0;
                    p.velocity.x *= std::exp(-18.f * step);
                    break;
                }
            }
        }
        const bool resting = onSupport && std::hypot(p.velocity.x, p.velocity.y) < 12 && std::abs(p.spin) < .5f;
        p.spin *= std::exp(-(resting ? 12.f : .35f) * step);
        if (resting)
            p.velocity.x *= std::exp(-12.f * step);
        if (onSupport && std::hypot(p.velocity.x, p.velocity.y) < 8 && std::abs(p.spin) < .35f)
        {
            p.sleep += step;
            if (p.sleep >= .5f)
            {
                p.velocity = {};
                p.spin = 0;
                break;
            }
        }
        else
            p.sleep = 0;
    }
}
} // namespace

Vec2 piecePoint(const PhysicsPiece& piece, Vec2 local)
{
    local = rotate(local, piece.angle);
    return {piece.position.x + local.x, piece.position.y + local.y};
}

void refreshPiece(PhysicsPiece& p)
{
    p.hull = convexHull(p.outline);
    if (p.hull.empty())
        return;
    float x = 0, y = 0;
    for (auto v : p.hull)
    {
        x = std::max(x, std::abs(v.x));
        y = std::max(y, std::abs(v.y));
    }
    p.size = {x * 2, y * 2};
}

std::optional<float> hitPiece(Vec2 from, Vec2 to, const PhysicsPiece& p, float radius)
{
    from = rotate({from.x - p.position.x, from.y - p.position.y}, -p.angle);
    to = rotate({to.x - p.position.x, to.y - p.position.y}, -p.angle);
    return hitPolygon(from, to, p.outline, radius);
}

void Debris::clear()
{
    corpses_.clear();
    pieces_.clear();
}

void Debris::blast(Vec2 at, float radius)
{
    for (auto& p : pieces_)
    {
        float dx = p.position.x - at.x, dy = p.position.y - at.y, d = std::hypot(dx, dy);
        if (d >= radius)
            continue;
        float force = (1 - d / radius) * 500;
        p.velocity.x += (d > .01f ? dx / d : 0) * force;
        p.velocity.y += (d > .01f ? dy / d : -1) * force - 100;
        p.spin = std::clamp(p.spin + dx * .03f, -10.f, 10.f);
        p.sleep = 0;
    }
}

void Debris::eraseOwner(PlayerId id)
{
    corpses_.erase(
        std::remove_if(corpses_.begin(), corpses_.end(), [=](const auto& c) { return c.body.owner == id; }),
        corpses_.end());
    pieces_.erase(
        std::remove_if(pieces_.begin(), pieces_.end(), [=](const auto& p) { return p.owner == id; }),
        pieces_.end());
}

void Debris::chip(const Player& player, const Polygon& material, Vec2 impulse, unsigned seed, bool fatal)
{
    if (pieces_.size() >= maxPieces)
    {
        auto old = std::find_if(pieces_.begin(), pieces_.end(),
                                [](const auto& p) { return p.kind == PieceKind::Chip; });
        if (old == pieces_.end())
            return;
        pieces_.erase(old);
    }
    PhysicsPiece p;
    p.id = nextId_++;
    p.owner = player.id;
    p.kind = PieceKind::Chip;
    p.visualScale = player.bodyScale();
    p.life = 6;
    p.fractureSeed = seed;
    p.outline = material;
    for (auto& point : p.outline)
        point = player.bodyPoint(point);
    auto centre = polygonCentre(p.outline);
    p.position = {player.position.x + centre.x, player.position.y + centre.y};
    p.skinOffset = centre;
    for (auto& point : p.outline)
    {
        point.x -= centre.x;
        point.y -= centre.y;
    }
    // Body scaling and pose can reduce a valid canonical chip below the minimum
    // physical polygon area. Keep the wound, but do not spawn a degenerate body.
    if (!validPolygon(p.outline))
        return;
    p.velocity = {player.velocity.x * .3f + impulse.x * 170, player.velocity.y * .2f + impulse.y * 90 - 100};
    p.spin = static_cast<int>(seed % 13) - 6.f;
    const Vec2 anchor{player.aimDirection.x < 0 ? 11.f : 37.f, 15};
    if (containsPoint(material, anchor))
    {
        const auto point = player.bodyPoint(anchor);
        p.hasEye = true;
        p.eye = {point.x - centre.x, point.y - centre.y};
        p.kind = fatal ? PieceKind::Corpse : PieceKind::Chip;
        p.life = fatal ? -1.f : 6.f;
        if (player.lastImpact.weapon == WeaponKind::Rpg || player.lastImpact.weapon == WeaponKind::Sniper ||
            player.lastImpact.weapon == WeaponKind::Shotgun)
            detachEye(p, {impulse.x * 120, impulse.y * 90});
    }
    refreshPiece(p);
    if (pieces_.size() < maxPieces)
        pieces_.push_back(std::move(p));
}

void Debris::detachEye(PhysicsPiece& source, Vec2 impulse)
{
    if (!source.hasEye || pieces_.size() >= maxPieces)
        return;
    PhysicsPiece eye;
    eye.id = nextId_++;
    eye.owner = source.owner;
    eye.kind = PieceKind::Eye;
    eye.visualScale = source.visualScale;
    eye.position = piecePoint(source, source.eye);
    eye.velocity = {source.velocity.x + impulse.x * 1.4f, source.velocity.y + impulse.y - 110};
    eye.spin = impulse.x * .02f;
    for (int n = 0; n < 10; ++n)
    {
        const float angle = n * 6.2831853f / 10;
        eye.outline.push_back(
            {std::cos(angle) * 3.5f * source.visualScale, std::sin(angle) * 3.5f * source.visualScale});
    }
    refreshPiece(eye);
    source.hasEye = false;
    pieces_.push_back(std::move(eye));
}

void Debris::spawn(const Player& player, Vec2 velocity, Vec2 impact, WeaponKind cause, int volleyDamage)
{
    Corpse corpse;
    auto& p = corpse.body;
    p.id = nextId_++;
    p.owner = player.id;
    p.visualScale = player.bodyScale();
    p.position = {player.position.x + player.size.x / 2, player.position.y + player.size.y / 2};
    auto pose = player;
    pose.velocity = velocity;
    p.outline = pose.bodyContour();
    for (auto& v : p.outline)
    {
        v.x -= player.size.x / 2;
        v.y -= player.size.y / 2;
    }
    p.velocity = {velocity.x * .8f + impact.x * 38, velocity.y * .8f + impact.y * 28 - 10};
    p.spin = 0;
    p.fractureSeed = player.lastImpact.seed;
    p.cleanCut = cause == WeaponKind::Katana;
    p.hasEye = true;
    const auto anchor = pose.bodyPoint({player.aimDirection.x < 0 ? 11.f : 37.f, 15});
    p.eye = {anchor.x - player.size.x / 2, anchor.y - player.size.y / 2};
    p.hasEye = containsPoint(p.outline, p.eye);
    auto impactPoint = pose.bodyPoint(player.lastImpact.local);
    p.fractureOrigin = {impactPoint.x - player.size.x / 2, impactPoint.y - player.size.y / 2};
    p.skinOffset = {player.size.x / 2, player.size.y / 2};
    p.integrity = 100;
    p.charred = incendiaryWeapon(cause) || player.surface.charred;
    corpse.cause = cause;
    refreshPiece(p);
    const auto hitAt = piecePoint(p, p.fractureOrigin);
    impulseAt(p, {impact.x * 16, impact.y * 16}, hitAt);
    if (cause == WeaponKind::Rpg ||
        ((cause == WeaponKind::Sniper || cause == WeaponKind::Shotgun) && volleyDamage >= 80))
        detachEye(p, {impact.x * 110, impact.y * 75});
    unsigned count = cause == WeaponKind::Rpg                                              ? 6
                     : cause == WeaponKind::Sniper                                         ? 3
                     : (cause == WeaponKind::Katana || cause == WeaponKind::FireBoomerang) ? 2
                     : cause == WeaponKind::Shotgun && volleyDamage >= 60                  ? 3
                                                                                           : 1;
    if (count > 1)
    {
        split(p, count, {impact.x * 160, -100});
        p.outline.clear();
        p.hull.clear();
        corpse.integrity = 0;
    }
    else if (cause == WeaponKind::Rifle)
    {
        Bullet b;
        b.damage = 25;
        b.velocity = {impact.x * 100, impact.y * 100};
        corpses_.push_back(corpse);
        hit({0, false, corpses_.size() - 1}, b, {p.position.x + impact.x * 22, p.position.y + impact.y * 22});
        return;
    }
    corpses_.push_back(corpse);
}

void Debris::split(PhysicsPiece source, unsigned count, Vec2 impulse)
{
    std::vector<Polygon> parts{source.outline};
    while (parts.size() < count)
    {
        auto largest = std::max_element(
            parts.begin(), parts.end(),
            [&](const auto& a, const auto& b)
            {
                auto weight = [&](const auto& poly)
                {
                    auto c = polygonCentre(poly);
                    return polygonArea(poly) /
                           (1 +
                            std::hypot(c.x - source.fractureOrigin.x, c.y - source.fractureOrigin.y) * .025f);
                };
                return weight(a) < weight(b);
            });
        if (largest == parts.end() || polygonArea(*largest) < 70)
            break;
        auto centre = polygonCentre(*largest);
        Polygon a, b;
        // A half-plane can disconnect a concave chipped edge. Try a different
        // cut rather than joining disconnected material with a phantom bridge.
        for (unsigned attempt = 0; attempt < 16; ++attempt)
        {
            float angle = std::atan2(impulse.y, impulse.x) +
                          static_cast<float>((source.fractureSeed + source.id * 47 + parts.size() * 71 +
                                              source.revision * 19 + attempt * 29) %
                                             180) *
                              .01745329252f;
            Vec2 normal{std::cos(angle), std::sin(angle)};
            const float offset =
                dot(centre, normal) +
                static_cast<float>(static_cast<int>((source.fractureSeed + parts.size() * 11) % 9) - 4);
            auto partition = fracturePolygon(*largest, normal, offset,
                                             source.fractureSeed + static_cast<unsigned>(parts.size() * 337),
                                             source.cleanCut);
            a = std::move(partition.first);
            b = std::move(partition.second);
            if (validPolygon(a) && validPolygon(b))
                break;
            a.clear();
            b.clear();
        }
        if (a.empty() || b.empty())
            break;
        *largest = std::move(a);
        parts.push_back(std::move(b));
    }
    for (auto part : parts)
    {
        if (pieces_.size() >= maxPieces)
            break;
        auto centre = polygonCentre(part);
        PhysicsPiece p = source;
        p.id = nextId_++;
        for (auto& v : part)
        {
            v.x -= centre.x;
            v.y -= centre.y;
        }
        p.visualScale = source.visualScale;
        p.eye = {source.eye.x - centre.x, source.eye.y - centre.y};
        p.hasEye = source.hasEye && containsPoint(part, p.eye);
        p.fractureOrigin = {source.fractureOrigin.x - centre.x, source.fractureOrigin.y - centre.y};
        p.outline = std::move(part);
        p.position = piecePoint(source, centre);
        p.skinOffset = {source.skinOffset.x + centre.x, source.skinOffset.y + centre.y};
        const auto direction = rotate(centre, source.angle);
        p.velocity = {source.velocity.x - source.spin * direction.y + impulse.x * .45f + direction.x * 2,
                      source.velocity.y + source.spin * direction.x + impulse.y * .45f + direction.y * 2};
        p.spin = std::clamp(source.spin + (p.id % 2 ? .7f : -.7f), -10.f, 10.f);
        p.integrity = std::max(8, static_cast<int>(polygonArea(p.outline) / 24));
        p.revision++;
        p.sleep = 0;
        refreshPiece(p);
        pieces_.push_back(std::move(p));
    }
}

void Debris::update(float dt, const Arena& arena, const std::vector<Player>& players)
{
    for (auto& piece : pieces_)
        if (piece.life > 0)
        {
            piece.life = std::max(0.f, piece.life - dt);
            if (piece.life == 0)
                piece.outline.clear();
        }
    pieces_.erase(
        std::remove_if(pieces_.begin(), pieces_.end(), [](const auto& p) { return p.outline.empty(); }),
        pieces_.end());
    for (auto& corpse : corpses_)
        stepPiece(corpse.body, dt, arena, players);
    for (auto& piece : pieces_)
        stepPiece(piece, dt, arena, players);
}

std::optional<DebrisHit> Debris::trace(Vec2 from, Vec2 to, float radius) const
{
    std::optional<DebrisHit> out;
    float nearest = 2;
    for (std::size_t i = 0; i < corpses_.size(); ++i)
        if (auto t = hitPiece(from, to, corpses_[i].body, radius); t && *t < nearest)
        {
            nearest = *t;
            out = DebrisHit{*t, false, i};
        }
    for (std::size_t i = 0; i < pieces_.size(); ++i)
        if (auto t = pieces_[i].kind == PieceKind::Corpse ? hitPiece(from, to, pieces_[i], radius)
                                                          : std::optional<float>{};
            t && *t < nearest)
        {
            nearest = *t;
            out = DebrisHit{*t, true, i};
        }
    return out;
}

std::vector<DebrisHit> Debris::contacts(Vec2 from, Vec2 to, float radius) const
{
    std::vector<DebrisHit> hits;
    for (std::size_t i = 0; i < corpses_.size(); ++i)
        if (auto t = hitPiece(from, to, corpses_[i].body, radius))
            hits.push_back({*t, false, i});
    for (std::size_t i = 0; i < pieces_.size(); ++i)
        if (pieces_[i].kind == PieceKind::Corpse)
            if (auto t = hitPiece(from, to, pieces_[i], radius))
                hits.push_back({*t, true, i});
    std::stable_sort(hits.begin(), hits.end(), [](const auto& a, const auto& b)
                     { return a.fraction < b.fraction; });
    return hits;
}

bool Debris::hit(const DebrisHit& target, const Bullet& bullet, Vec2 position)
{
    if (target.fragment && pieces_.capacity() < maxPieces)
        pieces_.reserve(maxPieces);
    auto& p = target.fragment ? pieces_[target.index] : corpses_[target.index].body;
    if (p.outline.empty())
        return false;
    const float speed = std::hypot(bullet.velocity.x, bullet.velocity.y),
                force = std::clamp(bullet.damage * 1.8f, 12.f, 220.f);
    Vec2 impulse{speed > .001f ? bullet.velocity.x / speed * force : 0,
                 (speed > .001f ? bullet.velocity.y / speed * force : 0) - force * .15f};
    impulseAt(p, impulse, position);
    if (p.hasEye)
    {
        const auto eye = piecePoint(p, p.eye);
        if (std::hypot(eye.x - position.x, eye.y - position.y) < 12 || bullet.damage >= 70)
            detachEye(p, impulse);
    }
    if (target.fragment)
    {
        p.integrity -= bullet.damage;
        if (p.integrity <= 0)
        {
            auto source = p;
            p.outline.clear();
            p.hull.clear();
            if (polygonArea(source.outline) > 100 && pieces_.size() + 2 <= maxPieces)
                split(source, 2, {impulse.x * .2f, impulse.y * .2f});
            // At the physical-piece limit the last material becomes cosmetic dust;
            // the cap must never make a zero-integrity fragment bulletproof.
            return true;
        }
        return false;
    }
    auto& corpse = corpses_[target.index];
    corpse.integrity = std::max(0, corpse.integrity - bullet.damage);
    p.integrity = corpse.integrity;
    if (corpse.integrity == 0)
    {
        auto source = p;
        p.hasEye = false;
        p.outline.clear();
        p.hull.clear();
        split(source, 4, {impulse.x * .3f, impulse.y * .3f});
        return true;
    }
    // Slice a small irregular chip off the struck edge instead of releasing a grid tile.
    auto local = rotate({position.x - p.position.x, position.y - p.position.y}, -p.angle);
    const float length = std::hypot(local.x, local.y);
    if (length > 1 && pieces_.size() < maxPieces)
    {
        Vec2 normal{local.x / length, local.y / length};
        float far = -1e6f;
        for (auto v : p.outline)
            far = std::max(far, dot(v, normal));
        float cut = far - std::clamp(bullet.damage * .18f, 2.f, 6.f);
        auto partition =
            fracturePolygon(p.outline, normal, cut, p.fractureSeed + p.revision * 193, p.cleanCut);
        auto kept = std::move(partition.first), chip = std::move(partition.second);
        if (validPolygon(kept) && validPolygon(chip) && polygonArea(kept) > 300)
        {
            auto source = p;
            source.outline = std::move(chip);
            source.hasEye = p.hasEye && containsPoint(source.outline, p.eye);
            if (source.hasEye)
                p.hasEye = false;
            p.outline = std::move(kept);
            ++p.revision;
            refreshPiece(p);
            split(source, 1, {impulse.x * .35f, impulse.y * .35f});
        }
    }
    return false;
}

const std::vector<Corpse>& Debris::corpses() const
{
    return corpses_;
}

const std::vector<PhysicsPiece>& Debris::pieces() const
{
    return pieces_;
}
} // namespace cubeshot

namespace cubeshot
{
void Debris::limitContinuous(float dt)
{
    for (auto& c : corpses_)
    {
        if (c.body.life < 0)
            c.body.life = 20;
        c.body.life = std::max(0.f, c.body.life - dt);
    }
    corpses_.erase(std::remove_if(corpses_.begin(), corpses_.end(), [](auto& c) { return c.body.life <= 0; }),
                   corpses_.end());
    if (corpses_.size() > 6)
        corpses_.erase(corpses_.begin(), corpses_.end() - 6);
    for (auto& p : pieces_)
        if (p.life < 0)
            p.life = 20;
}
} // namespace cubeshot
