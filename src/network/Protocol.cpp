#include "network/Protocol.h"
#include "network/ExpansionProtocol.h"
#include "network/Identity.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace cubeshot::network
{
namespace
{
void encodeAbilities(wire::Abilities* out, const Abilities& abilities)
{
    for (auto n : abilities.levels)
        out->add_levels(n);
}

std::optional<Abilities> decodeAbilities(const wire::Abilities& in)
{
    if (in.levels_size() != abilityCount)
        return {};
    Abilities a;
    for (unsigned i = 0; i < abilityCount; ++i)
        a.levels[i] = in.levels(i);
    if (!a.valid())
        return {};
    return a;
}
} // namespace

namespace
{
void vec(wire::Vec* out, Vec2 value)
{
    out->set_x(value.x);
    out->set_y(value.y);
}

Vec2 vec(const wire::Vec& value)
{
    return {value.x(), value.y()};
}

bool finite(const wire::Vec& v)
{
    return std::isfinite(v.x()) && std::isfinite(v.y()) && std::abs(v.x()) < 100000 &&
           std::abs(v.y()) < 100000;
}

void encodePiece(wire::Piece* out, const PhysicsPiece& p)
{
    out->set_id(p.id);
    out->set_owner(p.owner);
    vec(out->mutable_position(), p.position);
    vec(out->mutable_velocity(), p.velocity);
    vec(out->mutable_size(), p.size);
    out->set_angle(p.angle);
    out->set_spin(p.spin);
    for (auto v : p.outline)
        vec(out->add_outline(), v);
    vec(out->mutable_skin_offset(), p.skinOffset);
    out->set_integrity(std::max(0, p.integrity));
    out->set_revision(p.revision);
    out->set_charred(p.charred);
    out->set_kind(static_cast<unsigned>(p.kind));
    out->set_eye_attached(p.hasEye);
    vec(out->mutable_eye(), p.eye);
    out->set_life(p.life);
    out->set_visual_scale(p.visualScale);
}

std::optional<PhysicsPiece> decodePiece(const wire::Piece& p, bool allowEmpty = false)
{
    if (!p.id() || p.owner() < 1 || p.owner() > maxPlayers || !finite(p.position()) ||
        !finite(p.velocity()) || !finite(p.size()) || p.size().x() <= 0 || p.size().y() <= 0 ||
        p.size().x() > 128 || p.size().y() > 128 || !std::isfinite(p.angle()) ||
        std::abs(p.angle()) > 3.15f || !std::isfinite(p.spin()) || std::abs(p.spin()) > 40)
        return {};
    PhysicsPiece out{p.id(),        p.owner(), vec(p.position()), vec(p.velocity()),
                     vec(p.size()), p.angle(), p.spin()};
    if (p.outline_size() > 64 || !finite(p.skin_offset()) || std::abs(p.skin_offset().x()) > 96 ||
        std::abs(p.skin_offset().y()) > 96 || p.integrity() > 100)
        return {};
    for (const auto& v : p.outline())
    {
        if (!finite(v))
            return {};
        out.outline.push_back(vec(v));
    }
    if (!(allowEmpty && out.outline.empty()) && !validPolygon(out.outline))
        return {};
    if (p.kind() > 2 || !finite(p.eye()) || std::abs(p.eye().x()) > 64 || std::abs(p.eye().y()) > 64 ||
        !std::isfinite(p.life()) || p.life() < -1 || p.life() > 20)
        return {};
    out.kind = static_cast<PieceKind>(p.kind());
    out.hasEye = p.eye_attached();
    out.eye = vec(p.eye());
    out.life = p.life();
    if (!std::isfinite(p.visual_scale()) || (p.visual_scale() != 1 && p.visual_scale() != .5f))
        return {};
    out.visualScale = p.visual_scale();
    if (out.kind == PieceKind::Eye && (out.hasEye || polygonArea(out.outline) > 80))
        return {};
    if (out.hasEye && !out.outline.empty() && !containsPoint(out.outline, out.eye))
        return {};
    out.skinOffset = vec(p.skin_offset());
    out.integrity = p.integrity();
    out.revision = p.revision();
    out.charred = p.charred();
    refreshPiece(out);
    return out;
}
} // namespace

wire::Envelope envelope()
{
    wire::Envelope e;
    e.set_protocol(protocolVersion);
    return e;
}

bool decode(const void* data, int size, wire::Envelope& result)
{
    return size > 0 && size <= maxPacketBytes && result.ParseFromArray(data, size) &&
           result.protocol() == protocolVersion && result.body_case() != wire::Envelope::BODY_NOT_SET;
}

bool validAim(const wire::Vec& aim)
{
    return finite(aim) && std::hypot(aim.x(), aim.y()) > 0.0001f;
}

wire::Snapshot encodeSnapshot(const WorldSnapshot& s)
{
    wire::Snapshot out;
    out.set_map(static_cast<unsigned>(s.map));
    out.set_voting(s.voting);
    for (auto vote : s.votes)
        out.add_votes(vote);
    out.set_selection_revision(s.selectionRevision);
    out.set_state_sequence(s.stateSequence);
    out.set_tick(s.tick);
    out.set_round(s.round);
    out.set_phase(static_cast<unsigned>(s.phase));
    out.set_remaining(s.remaining);
    out.set_winner(s.winner);
    out.set_aborted(static_cast<unsigned>(s.aborted));
    for (const auto& name : s.names)
        out.add_names(name);
    for (auto n : s.inputAck)
        out.add_input_ack(n);
    for (auto n : s.actionAck)
        out.add_action_ack(n);
    for (auto n : s.score)
        out.add_score(n);
    for (auto n : s.connected)
        out.add_connected(n);
    for (auto n : s.ready)
        out.add_ready(n);
    for (unsigned i = 0; i < maxPlayers; ++i)
    {
        out.add_loadout(static_cast<unsigned>(s.loadout[i]));
        out.add_rolled(static_cast<unsigned>(s.rolled[i]));
        out.add_weapon_choice(static_cast<unsigned>(s.weaponChoice[i]));
        out.add_spin_remaining(s.spinRemaining[i]);
        encodeAbilities(out.add_abilities(), s.abilities[i]);
        out.add_upgrade(static_cast<unsigned>(s.upgrade[i]));
        out.add_rolled_ability(static_cast<unsigned>(s.rolledAbility[i]));
        for (auto kind : s.activeLoadout[i])
            out.add_active_loadout(unsigned(kind));
        out.add_rolled_active(unsigned(s.rolledActive[i]));
    }
    for (const auto& fire : s.fires)
    {
        auto* v = out.add_fires();
        v->set_id(fire.id);
        v->set_owner(fire.owner);
        vec(v->mutable_position(), fire.position);
        v->set_life(fire.life);
        v->set_radius(fire.radius);
    }
    for (const auto& corpse : s.corpses)
    {
        auto* v = out.add_corpses();
        encodePiece(v->mutable_body(), corpse.body);
        v->set_integrity(corpse.integrity);
        v->set_cause(static_cast<unsigned>(corpse.cause));
    }
    for (const auto& piece : s.pieces)
        if (!piece.outline.empty())
            encodePiece(out.add_pieces(), piece);
    out.set_wins(s.rules.wins);
    encodeExpansion(out, s);
    auto terrain = s.terrain;
    if (terrain.health.empty())
        terrain = Arena::create(s.map).terrainState();
    out.set_terrain_revision(terrain.revision);
    out.set_terrain_health(std::string(terrain.health.begin(), terrain.health.end()));
    for (const auto& p : s.players)
    {
        auto* v = out.add_players();
        v->set_id(p.id);
        vec(v->mutable_position(), p.position);
        vec(v->mutable_velocity(), p.velocity);
        vec(v->mutable_aim(), p.aimDirection);
        encodePlayerExpansion(*v, p);
        v->set_health(p.health);
        v->set_grounded(p.grounded);
        v->set_push_x(p.pushX);
        encodeAbilities(v->mutable_abilities(), p.abilities);
        v->set_jetpack_fuel(p.jetpackFuel);
        v->set_jetpack_active(p.jetpackActive);
        v->set_shields(p.shields);
        v->set_air_jumps(p.airJumps);
        v->set_second_chance_used(p.secondChanceUsed);
        v->set_invulnerability(p.invulnerability);
        v->set_damage_quiet(std::min(p.damageQuiet, 60.f));
        v->set_healing_remainder(p.healingRemainder);
        for (auto slot : p.actives)
        {
            auto a = v->add_active_slots();
            a->set_kind(unsigned(slot.kind));
            a->set_cooldown(slot.cooldown);
        }
        v->set_barrier(p.barrier);
        v->set_barrier_time(p.barrierTime);
        v->set_bleeding(p.bleeding);
        v->set_bleed_tick(p.bleedTick);
        v->set_bleed_power(p.bleedPower);
        v->set_bleed_owner(p.bleedOwner);
        v->set_dash_time(p.dashTime);
        vec(v->mutable_dash_direction(), p.dashDirection);
        v->set_slamming(p.slamming);
        v->set_slam_time(p.slamTime);
        v->set_lunge_cooldown(p.lungeCooldown);
        v->set_combo_hits(p.comboHits);
        v->set_combo_target(p.comboTarget);
        v->set_combo_time(p.comboTime);
        v->set_teleport_revision(p.teleportRevision);
        v->set_active_serial(p.activeSerial);
        v->set_slam_volley(p.slamVolley);
        v->set_slam_sequence(p.slamSequence);

        v->set_ammo(p.weapon.ammo);
        v->set_reloading(p.weapon.reloading);
        v->set_reload_remaining(p.weapon.reloadRemaining);
        v->set_cooldown(p.weapon.cooldown);
        v->set_weapon(static_cast<unsigned>(p.weapon.kind));
        v->set_preparation(p.weapon.preparation);
        v->set_charging(p.weapon.charging);
        v->set_shots(p.weapon.shots);
        v->set_spin(p.weapon.spin);
        v->set_heat(p.weapon.heat);
        v->set_overheated(p.weapon.overheated);
        v->set_driven(p.weapon.driven);
        v->set_burning(p.burning);
        v->set_burn_owner(p.burnOwner);
        auto* surface = v->mutable_surface();
        surface->set_revision(p.surface.revision);
        surface->set_charred(p.surface.charred);
        surface->set_scorch(p.surface.scorch);
        for (auto point : damageOutline(p.surface))
            vec(surface->add_outline(), point);
        for (const auto& mark : p.surface.marks)
        {
            auto* m = surface->add_marks();
            vec(m->mutable_local(), mark.local);
            m->set_width(mark.width);
            m->set_depth(mark.depth);
            m->set_weapon(static_cast<unsigned>(mark.weapon));
            m->set_shooter(mark.shooter);
            m->set_volley(mark.volley);
        }
        v->set_motion_phase(p.motionPhase);
        v->set_landing(p.landing);
        v->set_lean(p.lean);
    }
    for (const auto& b : s.bullets)
    {
        auto* v = out.add_bullets();
        encodeBulletExpansion(*v, b);
        v->set_id(b.id);
        vec(v->mutable_position(), b.position);
        vec(v->mutable_velocity(), b.velocity);
        v->set_shooter(b.shooterId);
        v->set_lifetime(b.lifetime);
        v->set_shot_sequence(b.shotSequence);
        v->set_weapon(static_cast<unsigned>(b.weapon));
        v->set_damage(b.damage);
        v->set_gravity(b.acceleration);
        v->set_volley(b.volley);
        v->set_age(b.age);
        v->set_travelled(b.travelled);
        v->set_radius(b.collisionRadius);
        v->set_ignites(b.ignites);
        v->set_ricochets(b.ricochets);
        v->set_penetrations(b.penetrations);
        v->set_power(b.power);
        v->set_terrain_power(b.terrainPower);
        v->set_blast_scale(b.blastScale);
        v->set_range_scale(b.rangeScale);
        v->set_spread_scale(b.spreadScale);
        v->set_twinned(b.twinned);
        v->set_returning(b.returning);
        v->set_hit_mask(b.hitMask);
        v->set_active(unsigned(b.active));
        if (b.weapon == WeaponKind::FireBoomerang)
        {
            v->set_boom_out(b.boomOutSpeed);
            v->set_boom_return(b.boomReturnSpeed);
            v->set_boom_range(b.boomRange);
            v->set_return_power(b.returnPower);
            v->set_leg_travel(b.legTravel);
            vec(v->mutable_launch_direction(), b.launchDirection);
            v->set_circuits(b.circuits);
        }
    }
    return out;
}

std::optional<WorldSnapshot> decodeSnapshot(const wire::Snapshot& in)
{
    if (in.phase() > static_cast<unsigned>(MatchPhase::Armory) || in.aborted() > 2 ||
        in.winner() > maxPlayers || in.score_size() != int(maxPlayers) ||
        in.connected_size() != int(maxPlayers) || in.ready_size() != int(maxPlayers) ||
        (in.players_size() < 2 || in.players_size() > int(maxPlayers)) ||
        in.names_size() != int(maxPlayers) || in.input_ack_size() != int(maxPlayers) ||
        in.action_ack_size() != int(maxPlayers) || in.bullets_size() > 256 ||
        !std::isfinite(in.remaining()) || in.remaining() < 0 || in.remaining() > 4.01f)
        return {};
    if (!validMap(static_cast<MapId>(in.map())) || in.votes_size() != int(maxPlayers))
        return {};
    for (auto vote : in.votes())
        if (vote < -1 || (vote >= 0 && !validMap(static_cast<MapId>(vote))))
            return {};
    if (in.active_loadout_size() != int(maxPlayers * 2) || in.rolled_active_size() != int(maxPlayers) ||
        in.abilities_size() != int(maxPlayers) || in.upgrade_size() != int(maxPlayers) ||
        in.rolled_ability_size() != int(maxPlayers))
        return {};
    if (in.loadout_size() != int(maxPlayers) || in.rolled_size() != int(maxPlayers) ||
        in.weapon_choice_size() != int(maxPlayers) || in.spin_remaining_size() != int(maxPlayers) ||
        in.corpses_size() > 6 || in.pieces_size() > Debris::maxPieces)
        return {};
    if (in.fires_size() > static_cast<int>(maxFires))
        return {};
    WorldSnapshot s;
    s.rules.wins = in.wins();
    if (!decodeExpansion(in, s))
        return {};
    if (!s.rules.valid())
        return {};
    if (in.players_size() != int(s.rules.participants))
        return {};
    // Validate against immutable layout metadata; do not rebuild a collision mesh for every packet.
    static thread_local std::map<MapId, Arena> layouts;
    const auto map = static_cast<MapId>(in.map());
    auto found = layouts.find(map);
    if (found == layouts.end())
        found = layouts.emplace(map, Arena::create(map)).first;
    const auto& terrainArena = found->second;
    s.terrain.revision = in.terrain_revision();
    s.terrain.health.assign(in.terrain_health().begin(), in.terrain_health().end());
    if (s.terrain.health.size() != terrainArena.terrain.size())
        return {};
    for (std::size_t i = 0; i < s.terrain.health.size(); ++i)
        if (s.terrain.health[i] > terrainArena.terrain[i].maximum)
            return {};
    std::set<std::uint64_t> fires;
    for (const auto& f : in.fires())
    {
        if (!f.id() || !fires.insert(f.id()).second || f.owner() < 1 || f.owner() > maxPlayers ||
            !finite(f.position()) || !std::isfinite(f.life()) || f.life() <= 0 || f.life() > 3.01f ||
            !std::isfinite(f.radius()) || f.radius() < 12 || f.radius() > 34.01f)
            return {};
        s.fires.push_back({f.id(), f.owner(), vec(f.position()), f.life(), f.radius()});
    }
    s.map = static_cast<MapId>(in.map());
    s.voting = in.voting();
    for (unsigned i = 0; i < maxPlayers; ++i)
        s.votes[i] = in.votes(i);
    s.selectionRevision = in.selection_revision();
    s.stateSequence = in.state_sequence();
    s.tick = in.tick();
    s.round = in.round();
    s.phase = static_cast<MatchPhase>(in.phase());
    s.remaining = in.remaining();
    s.winner = in.winner();
    s.aborted = static_cast<AbortReason>(in.aborted());
    for (unsigned i = 0; i < maxPlayers; ++i)
    {
        if (!validNickname(in.names(i)))
            return {};
        s.names[i] = in.names(i);
        if (in.score(i) > (s.rules.mode == GameMode::Control    ? s.rules.controlGoal
                           : s.rules.mode == GameMode::ArmsRace ? s.rules.stages
                                                                : s.rules.wins))
            return {};
        if (in.loadout(i) >= weaponCount || in.rolled(i) >= weaponCount || in.weapon_choice(i) > 3 ||
            !std::isfinite(in.spin_remaining(i)) || in.spin_remaining(i) < 0 ||
            in.spin_remaining(i) > Match::abilityReviewSeconds + .01f)
            return {};
        s.loadout[i] = static_cast<WeaponKind>(in.loadout(i));
        auto abilities = decodeAbilities(in.abilities(i));
        if (!abilities || in.upgrade(i) > 4 || in.rolled_ability(i) > abilityCount)
            return {};
        s.abilities[i] = *abilities;
        s.upgrade[i] = static_cast<UpgradeKind>(in.upgrade(i));
        s.rolledAbility[i] = static_cast<AbilityKind>(in.rolled_ability(i));
        if (s.upgrade[i] == UpgradeKind::Ability && !validAbility(s.rolledAbility[i]))
            return {};
        s.rolled[i] = static_cast<WeaponKind>(in.rolled(i));
        s.weaponChoice[i] = static_cast<WeaponChoice>(in.weapon_choice(i));
        s.spinRemaining[i] = in.spin_remaining(i);
        if ((s.weaponChoice[i] == WeaponChoice::Spinning &&
             s.spinRemaining[i] > Match::wheelSeconds + .01f) ||
            (s.weaponChoice[i] == WeaponChoice::Revealing &&
             (s.upgrade[i] == UpgradeKind::Continue ||
              s.spinRemaining[i] > ((s.upgrade[i] != UpgradeKind::Weapon || s.rules.mode == GameMode::Control)
                                        ? Match::abilityReviewSeconds
                                        : Match::spinSeconds - Match::wheelSeconds) +
                                       .01f)))
            return {};
        for (unsigned j = 0; j < 2; ++j)
            s.activeLoadout[i][j] = ActiveKind(in.active_loadout(i * 2 + j));
        s.rolledActive[i] = ActiveKind(in.rolled_active(i));
        if (!validActiveLoadout(s.activeLoadout[i]) || !validActive(s.rolledActive[i]))
            return {};
        if ((s.upgrade[i] == UpgradeKind::ActiveQ || s.upgrade[i] == UpgradeKind::ActiveE) &&
            (!validActive(s.rolledActive[i], false) ||
             s.rolledActive[i] == s.activeLoadout[i][s.upgrade[i] == UpgradeKind::ActiveQ ? 1 : 0]))
            return {};
        s.inputAck[i] = in.input_ack(i);
        s.actionAck[i] = in.action_ack(i);
        s.score[i] = in.score(i);
        s.connected[i] = in.connected(i);
        s.ready[i] = in.ready(i);
    }
    std::set<PlayerId> players;
    for (const auto& v : in.players())
    {
        if (v.id() < 1 || v.id() > s.rules.participants || !players.insert(v.id()).second ||
            v.health() > 100 + 50 * maximumAbilityStacks || !finite(v.position()) || !finite(v.velocity()) ||
            !validAim(v.aim()) || !std::isfinite(v.cooldown()) || v.cooldown() < 0 || v.cooldown() > 2.21f ||
            v.weapon() >= weaponCount || !std::isfinite(v.preparation()) || v.preparation() < 0 ||
            v.preparation() > .301f)
            return {};
        if (!std::isfinite(v.spin()) || v.spin() < 0 || v.spin() > 1 || !std::isfinite(v.heat()) ||
            v.heat() < 0 || v.heat() > 1 || !std::isfinite(v.burning()) || v.burning() < 0 ||
            v.burning() > 2.51f || v.burn_owner() > maxPlayers || v.surface().marks_size() > 12 ||
            v.surface().outline_size() > 64)
            return {};
        Player p;
        auto abilities = decodeAbilities(v.abilities());
        if (!abilities)
            return {};
        p.setAbilities(*abilities, false);
        if (!decodePlayerExpansion(v, p))
            return {};
        p.modifiers = chaosModifiers(s.mode.chaos);
        p.weapon.reloadFactor = p.modifiers.reload / (p.overdrive > 0 ? 1.25f : 1.f);
        if (v.health() > static_cast<unsigned>(p.healthLimit()) || v.shields() > p.abilities.shields() ||
            !std::isfinite(v.jetpack_fuel()) || v.jetpack_fuel() < 0 || v.jetpack_fuel() > 2.001f ||
            (v.jetpack_active() && !p.abilities.level(AbilityKind::Jetpack)))
            return {};
        if (v.air_jumps() > 1 || !std::isfinite(v.invulnerability()) || v.invulnerability() < 0 ||
            v.invulnerability() > .501f || !std::isfinite(v.damage_quiet()) || v.damage_quiet() < 0 ||
            v.damage_quiet() > 60 || !std::isfinite(v.healing_remainder()) || v.healing_remainder() < 0 ||
            v.healing_remainder() >= 1.001f)
            return {};
        if (v.active_slots_size() != 2)
            return {};
        ActiveLoadout active{};
        for (unsigned i = 0; i < 2; ++i)
        {
            auto a = v.active_slots(i);
            active[i] = ActiveKind(a.kind());
            if (!validActive(active[i]) || !std::isfinite(a.cooldown()) || a.cooldown() < 0 ||
                a.cooldown() > activeDefinition(active[i]).cooldown + .001f)
                return {};
            p.actives[i] = {active[i], a.cooldown()};
        }
        if (!validActiveLoadout(active))
            return {};
        auto bounded = [](float f, float hi) { return std::isfinite(f) && f >= 0 && f <= hi + .001f; };
        if (!bounded(v.barrier(), 60) || !bounded(v.barrier_time(), 2) || !bounded(v.bleeding(), 3) ||
            !bounded(v.bleed_tick(), 1) || !bounded(v.bleed_power(), 2.168f) || v.bleed_power() < 1 ||
            v.bleed_owner() > maxPlayers || !bounded(v.dash_time(), .16f) || !validAim(v.dash_direction()) ||
            !bounded(v.slam_time(), 2) || !bounded(v.lunge_cooldown(), .5f) || v.combo_hits() > 3 ||
            v.combo_target() > maxPlayers || !bounded(v.combo_time(), 2))
            return {};
        p.barrier = v.barrier();
        p.barrierTime = v.barrier_time();
        p.bleeding = v.bleeding();
        p.bleedTick = v.bleed_tick();
        p.bleedPower = v.bleed_power();
        p.bleedOwner = v.bleed_owner();
        p.dashTime = v.dash_time();
        p.dashDirection = vec(v.dash_direction());
        p.slamming = v.slamming();
        p.slamTime = v.slam_time();
        p.lungeCooldown = v.lunge_cooldown();
        p.comboHits = v.combo_hits();
        p.comboTarget = v.combo_target();
        p.comboTime = v.combo_time();
        p.teleportRevision = v.teleport_revision();
        p.activeSerial = v.active_serial();
        p.slamVolley = v.slam_volley();
        p.slamSequence = v.slam_sequence();
        p.airJumps = v.air_jumps();
        p.secondChanceUsed = v.second_chance_used();
        p.invulnerability = v.invulnerability();
        p.damageQuiet = v.damage_quiet();
        p.healingRemainder = v.healing_remainder();
        p.shields = v.shields();
        p.jetpackFuel = v.jetpack_fuel();
        p.jetpackActive = v.jetpack_active();
        p.id = v.id();
        p.position = vec(v.position());
        p.velocity = vec(v.velocity());
        p.aimDirection = vec(v.aim());
        p.health = v.health();
        p.grounded = v.grounded();
        p.weapon.equip(static_cast<WeaponKind>(v.weapon()));
        const auto& definition = weaponDefinition(p.weapon.kind);
        if (v.ammo() > static_cast<unsigned>(p.weapon.capacity()) || !std::isfinite(v.reload_remaining()) ||
            v.reload_remaining() < 0 ||
            v.reload_remaining() > p.weapon.reloadDuration() + p.weapon.reloadSetup() + .001f ||
            (!v.reloading() && v.reload_remaining() != 0) ||
            (v.reloading() &&
             (!definition.capacity || v.ammo() >= static_cast<unsigned>(p.weapon.capacity()) ||
              v.reload_remaining() <= 0 || v.charging())) ||
            !std::isfinite(v.push_x()) || std::abs(v.push_x()) > 900.01f)
            return {};
        p.pushX = v.push_x();
        p.weapon.ammo = v.ammo();
        p.weapon.reloading = v.reloading();
        p.weapon.reloadRemaining = v.reload_remaining();
        p.weapon.cooldown = v.cooldown();
        p.weapon.preparation = v.preparation();
        p.weapon.charging = v.charging();
        p.weapon.shots = v.shots();
        p.weapon.spin = v.spin();
        p.weapon.heat = v.heat();
        p.weapon.overheated = v.overheated();
        p.weapon.driven = v.driven();
        p.burning = v.burning();
        p.burnOwner = v.burn_owner();
        p.surface.revision = v.surface().revision();
        p.surface.charred = v.surface().charred();
        p.surface.scorch = v.surface().scorch();
        if (!std::isfinite(p.surface.scorch) || p.surface.scorch < 0 || p.surface.scorch > 1)
            return {};
        for (const auto& point : v.surface().outline())
        {
            if (!finite(point) || point.x() < -.01f || point.x() > 48.01f || point.y() < -.01f ||
                point.y() > 48.01f)
                return {};
            p.surface.outline.push_back(vec(point));
        }
        if (!validPolygon(p.surface.outline) || polygonArea(p.surface.outline) < 48 * 48 * .7f)
            return {};
        for (auto core : {Vec2{12, 12}, Vec2{36, 12}, Vec2{36, 36}, Vec2{12, 36}, Vec2{24, 24}})
            if (!containsPoint(p.surface.outline, core))
                return {};
        for (const auto& m : v.surface().marks())
        {
            if (!finite(m.local()) || m.local().x() < -6 || m.local().x() > 54 || m.local().y() < -6 ||
                m.local().y() > 54 || !std::isfinite(m.width()) || m.width() < 0 || m.width() > 48 ||
                !std::isfinite(m.depth()) || m.depth() < 0 || m.depth() > 16 || m.weapon() >= weaponCount ||
                m.shooter() > maxPlayers)
                return {};
            p.surface.marks.push_back({vec(m.local()), m.width(), m.depth(),
                                       static_cast<WeaponKind>(m.weapon()), m.shooter(), m.volley()});
        }
        if (!std::isfinite(v.motion_phase()) || std::abs(v.motion_phase()) > 3.15f ||
            !std::isfinite(v.landing()) || v.landing() < 0 || v.landing() > 1 || !std::isfinite(v.lean()) ||
            std::abs(v.lean()) > 1.01f)
            return {};
        p.motionPhase = v.motion_phase();
        p.landing = v.landing();
        p.lean = v.lean();
        s.players.push_back(p);
    }
    std::set<BulletId> bullets;
    for (const auto& v : in.bullets())
    {
        if (!v.id() || !bullets.insert(v.id()).second || !finite(v.position()) || !finite(v.velocity()) ||
            v.shooter() < 1 || v.shooter() > maxPlayers || !std::isfinite(v.lifetime()) ||
            v.lifetime() <= 0 || v.lifetime() > 10.01f || v.weapon() >= weaponCount || !v.damage() ||
            v.damage() > 100 || !std::isfinite(v.gravity()) || v.gravity() < -35 || v.gravity() > 900)
            return {};
        if (!std::isfinite(v.age()) || v.age() < 0 || v.age() > 10.01f ||
            (v.hit_mask() & ~((1u << (maxPlayers + 1)) - 2u)))
            return {};
        Bullet b;
        b.id = v.id();
        b.position = vec(v.position());
        b.velocity = vec(v.velocity());
        b.shooterId = v.shooter();
        b.lifetime = v.lifetime();
        b.shotSequence = v.shot_sequence();
        b.weapon = static_cast<WeaponKind>(v.weapon());
        b.damage = v.damage();
        b.acceleration = v.gravity();
        b.volley = v.volley();
        if (!std::isfinite(v.travelled()) || v.travelled() < 0 || v.travelled() > 100000)
            return {};
        if (!std::isfinite(v.radius()) ||
            (std::abs(v.radius() - 3.f) > .001f && std::abs(v.radius() - 4.5f) > .001f &&
             !((v.active() == unsigned(ActiveKind::Bomb) || v.active() == unsigned(ActiveKind::IceGrenade)) &&
               std::abs(v.radius() - 5.f) < .001f)))
            return {};
        b.collisionRadius = v.radius();
        b.ignites = v.ignites();
        auto validFactor = [](float f, float lo, float hi)
        { return std::isfinite(f) && f >= lo - .001f && f <= hi + .001f; };
        if (v.ricochets() > (v.weapon() == unsigned(WeaponKind::Disc) ? 3u : 1u) || v.penetrations() > 2 ||
            !validFactor(v.power(), 1, 2.72f) || !validFactor(v.terrain_power(), 1, 3.75f) ||
            !validFactor(v.blast_scale(), 1, 1.4f) || !validFactor(v.range_scale(), 1, 1.75f) ||
            !validFactor(v.spread_scale(), .421875f, 1))
            return {};
        b.ricochets = v.ricochets();
        b.penetrations = v.penetrations();
        b.power = v.power();
        b.terrainPower = v.terrain_power();
        b.blastScale = v.blast_scale();
        b.rangeScale = v.range_scale();
        b.spreadScale = v.spread_scale();
        b.twinned = v.twinned();
        b.travelled = v.travelled();
        b.age = v.age();
        b.returning = v.returning();
        b.hitMask = v.hit_mask();
        b.active = ActiveKind(v.active());
        if (b.active != ActiveKind::None && b.active != ActiveKind::Bomb && b.active != ActiveKind::Harpoon &&
            b.active != ActiveKind::IceGrenade)
            return {};
        if (b.weapon == WeaponKind::FireBoomerang)
        {
            if (!validFactor(v.boom_out(), 560, 1225) || !validFactor(v.boom_return(), 700, 1531.25f) ||
                !validFactor(v.boom_range(), 308, 539) || !validFactor(v.return_power(), 1, 1.5f) ||
                !validFactor(v.leg_travel(), 0, 100000) || !validAim(v.launch_direction()) ||
                v.circuits() > 1)
                return {};
            b.boomOutSpeed = v.boom_out();
            b.boomReturnSpeed = v.boom_return();
            b.boomRange = v.boom_range();
            b.returnPower = v.return_power();
            b.legTravel = v.leg_travel();
            b.launchDirection = vec(v.launch_direction());
            b.circuits = v.circuits();
        }

        if (!decodeBulletExpansion(v, b))
            return {};
        s.bullets.push_back(b);
    }
    std::set<std::uint64_t> pieces;
    std::set<PlayerId> corpseOwners;
    for (const auto& v : in.corpses())
    {
        auto body = decodePiece(v.body(), v.integrity() == 0);
        if (!body || !pieces.insert(body->id).second ||
            (s.rules.mode != GameMode::Control && !corpseOwners.insert(body->owner).second) ||
            v.integrity() > 100 || v.cause() >= weaponCount ||
            (v.integrity() == 0 && !body->outline.empty()) || (v.integrity() > 0 && body->outline.empty()))
            return {};
        s.corpses.push_back({*body, static_cast<int>(v.integrity()), static_cast<WeaponKind>(v.cause())});
    }
    for (const auto& v : in.pieces())
    {
        auto piece = decodePiece(v);
        if (!piece || !pieces.insert(piece->id).second)
            return {};
        s.pieces.push_back(*piece);
    }
    return s;
}

wire::Events encodeEvents(const std::vector<GameEvent>& events)
{
    wire::Events out;
    for (const auto& e : events)
    {
        auto* v = out.add_events();
        v->set_id(e.id);
        v->set_tick(e.tick);
        v->set_shot_sequence(e.shotSequence);
        v->set_round(e.round);
        v->set_life(e.ownerLife);
        v->set_target_life(e.targetLife);
        v->set_kind(static_cast<unsigned>(e.kind));
        v->set_active(unsigned(e.active));
        v->set_actor(e.actor);
        v->set_target(e.target);
        v->set_damage(e.damage);
        v->set_weapon(static_cast<unsigned>(e.weapon));
        v->set_volley(e.volley);
        vec(v->mutable_local(), e.local);
        v->set_surface_revision(e.surfaceRevision);
        v->set_volley_damage(e.volleyDamage);
        v->set_radius(e.radius);
        vec(v->mutable_position(), e.position);
        vec(v->mutable_direction(), e.direction);
    }
    return out;
}

std::optional<std::vector<GameEvent>> decodeEvents(const wire::Events& in)
{
    if (in.events_size() > 256)
        return {};
    std::vector<GameEvent> result;
    for (const auto& e : in.events())
    {
        if (!e.id() || !e.round() || e.kind() > static_cast<unsigned>(EventKind::ActiveCast) ||
            !validActive(ActiveKind(e.active())) ||
            ((e.actor() == 0) &&
             (e.kind() == unsigned(EventKind::Shot) || e.kind() == unsigned(EventKind::ActiveCast))) ||
            e.actor() > maxPlayers || e.target() > maxPlayers || !finite(e.position()) ||
            !validAim(e.direction()) || e.damage() > 1000 || e.weapon() >= weaponCount ||
            !finite(e.local()) || !std::isfinite(e.radius()) || e.radius() < 0 || e.radius() > 400 ||
            e.volley_damage() > 1000)
            return {};
        result.push_back({e.id(), e.tick(), e.shot_sequence(), e.round(), static_cast<EventKind>(e.kind()),
                          e.actor(), e.target(), vec(e.position()), vec(e.direction()),
                          static_cast<int>(e.damage()), static_cast<WeaponKind>(e.weapon()), e.volley(),
                          vec(e.local()), e.surface_revision(), static_cast<int>(e.volley_damage()),
                          e.radius(), ActiveKind(e.active()), e.life(), e.target_life()});
    }
    return result;
}
} // namespace cubeshot::network
