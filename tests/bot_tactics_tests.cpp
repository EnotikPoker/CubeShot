#include "game/BotController.h"
#include "game/BotMatch.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace cubeshot;

namespace
{
constexpr float dt = 1.f / 120;

void expect(bool b, const char* reason)
{
    if (!b)
        throw std::runtime_error(reason);
}

Arena flat(float x = 100, float y = 900)
{
    return {{{0, 0}, {1200, 540}}, {{{0, 440}, {1200, 100}}}, {{x, 392}, {y, 392}}, MapId::Duel};
}

void tick(World& w, BotController& bot, bool& held)
{
    const auto input = bot.update(observeBot(w, 2, 1), dt);
    expect(std::isfinite(input.aimDirection.x) && std::isfinite(input.aimDirection.y) &&
               std::abs(input.moveDirection) <= 1,
           "Every weapon matchup generates finite legal controls");
    w.setPlayerInput(2, {input.moveDirection, false, false, input.aimDirection, input.triggerHeld, false,
                         input.jetpackHeld});
    if (input.jump || (input.shoot && !held) || input.reload)
        w.requestAction(2, input.jump, input.shoot && !held, input.aimDirection, 0, input.reload);
    held = input.shoot;
    w.update(dt);
}

void knowledgeAndMatrix()
{
    auto a = flat();
    for (unsigned own = 0; own < weaponCount; ++own)
        for (unsigned other = 0; other < weaponCount; ++other)
        {
            World w(a, 2);
            w.equip(1, static_cast<WeaponKind>(other));
            w.equip(2, static_cast<WeaponKind>(own));
            BotController bot(a, BotDifficulty::Hard, own * 31 + other + 1);
            bool held = false;
            expect(observeBot(w, 2, 1).target->weapon == static_cast<WeaponKind>(other),
                   "Enemy weapon is part of visible observation");
            for (int n = 0; n < 40; ++n)
                tick(w, bot, held);
            const auto profile = botWeaponProfile(static_cast<WeaponKind>(own));
            expect(profile.maximum > profile.minimum && profile.minimum >= 0,
                   "All fourteen weapons have valid tactical reach");
        }
    expect(botWeaponProfile(WeaponKind::Sniper).maximum > botWeaponProfile(WeaponKind::Shotgun).maximum * 3,
           "Sniper and shotgun cannot share a pistol engagement distance");
}

void fireEscape()
{
    auto a = flat(100, 600);
    World world(a, 2);
    BotController bot(a, BotDifficulty::Hard, 7);
    Player p = world.players()[1];
    const FirePatch fire{1, 1, {624, 439}, 3, 34};
    bool jumped = false;
    for (int n = 0; n < 120; ++n)
    {
        auto observation = observeBot(world, 2, 1);
        observation.self = p;
        observation.fires = {fire};
        auto input = bot.update(observation, dt);
        jumped = jumped || input.jump;
        p.applyInput({input.moveDirection, false, false, input.aimDirection});
        p.requestAction(input.jump, false, input.aimDirection);
        p.update(dt, a);
    }
    expect(std::abs(p.position.x - 600) > 40 || p.position.y < 340,
           "Bot escapes observed fire rather than standing in it");
    expect(std::isfinite(p.position.y), "Fire avoidance uses normal grounded/jump physics");
}

void staticHazardWithoutGunfire()
{
    auto arena = flat(100, 600);
    arena.hazards.push_back({{{584, 437}, {96, 3}}, true});
    World world(arena, 2);
    BotController bot(arena, BotDifficulty::Medium, 42);
    auto input = bot.update(observeBot(world, 2, 1), dt);
    expect(input.jump,
           "Static heat is an immediate danger even without bullets, fire particles or a perceived opponent");
    world.requestAction(2, input.jump, false, input.aimDirection);
    world.setPlayerInput(2, input);
    world.update(dt);
    bool held = false;
    for (unsigned n = 0; n < 120; ++n)
        tick(world, bot, held);
    expect(world.players()[1].health >= 95 && world.players()[1].alive(),
           "Bot escapes a damaging floor using actual jump physics rather than taking continuous damage");
    World tiny(arena, 2);
    Abilities small;
    small.add(AbilityKind::SmallBody);
    tiny.setAbilities(2, small);
    BotController smallBot(arena, BotDifficulty::Medium, 42);
    expect(smallBot.update(observeBot(tiny, 2, 1), dt).jump,
           "A half-size bot detects floor danger at its real feet, not 24 pixels below them");
    World quiet(flat(100, 600), 2);
    BotController idle(quiet.arena(), BotDifficulty::Medium, 42);
    expect(!idle.update(observeBot(quiet, 2, 1), dt).jump,
           "Environmental escape does not introduce jumps on safe ground");
}

void nearbyBarrelSafety()
{
    auto arena = flat(100, 600);
    World world(arena, 2);
    WorldEntity barrel;
    barrel.id = 999;
    barrel.position = {550, 412};
    barrel.size = {24, 28};
    barrel.life = -1;
    const_cast<std::vector<WorldEntity>&>(world.entities()).push_back(barrel);
    world.setHealth(2, 50);
    BotController bot(arena, BotDifficulty::Medium, 42);
    bool held = false;
    for (unsigned n = 0; n < 120; ++n)
        tick(world, bot, held);
    expect(world.players()[1].health == 50,
           "Bot checks the first barrel in its firing line and repositions instead of killing itself");
    World stationary(arena, 2);
    const_cast<std::vector<WorldEntity>&>(stationary.entities()).push_back(barrel);
    stationary.setHealth(2, 50);
    BotController escape(arena, BotDifficulty::Hard, 42);
    auto frozen = observeBot(stationary, 2, 1);
    bool movedAway = false;
    for (unsigned n = 0; n < 120; ++n)
    {
        auto input = escape.update(frozen, dt);
        movedAway = movedAway || (input.moveDirection > 0 && input.jump);
    }
    expect(movedAway,
           "Cancelling an unsafe barrel shot also commands an escape, rather than pinning the bot");
    World healthy(arena, 2);
    const_cast<std::vector<WorldEntity>&>(healthy.entities()).push_back(barrel);
    BotController determined(arena, BotDifficulty::Hard, 42);
    const auto blocked = observeBot(healthy, 2, 1);
    bool brokeThrough = false;
    for (unsigned n = 0; n < 120 * 4; ++n)
        brokeThrough = determined.update(blocked, dt).shoot || brokeThrough;
    expect(brokeThrough,
           "A healthy bot eventually clears a persistent barrel without accepting lethal self damage");
    auto frontArena = flat(530, 600);
    World front(frontArena, 2);
    barrel.position = {480, 412};
    const_cast<std::vector<WorldEntity>&>(front.entities()).push_back(barrel);
    front.setHealth(2, 20);
    BotController shooter(frontArena, BotDifficulty::Medium, 42);
    bool fired = false;
    auto observation = observeBot(front, 2, 1);
    for (unsigned n = 0; n < 120; ++n)
        fired = shooter.update(observation, dt).shoot || fired;
    expect(fired, "A target before the barrel absorbs the bullet and must not prevent firing");
    World falling(arena, 2);
    barrel.position = {590, 412};
    const_cast<std::vector<WorldEntity>&>(falling.entities()).push_back(barrel);
    auto& body = const_cast<Player&>(falling.players()[1]);
    body.position = {600, 380};
    body.velocity = {0, 600};
    body.grounded = false;
    body.health = 50;
    BotController fallingBot(arena, BotDifficulty::Medium, 42);
    observation = observeBot(falling, 2, 1);
    bool unsafe = false;
    for (unsigned n = 0; n < 120; ++n)
        unsafe = fallingBot.update(observation, dt).shoot || unsafe;
    expect(!unsafe, "Barrel safety projects the falling body before spawning the shot");
}

void enemyMeleeSpacing()
{
    auto simulate = [](WeaponKind kind)
    {
        auto a = flat(180, 350);
        World world(a, 2);
        world.equip(1, kind);
        world.equip(2, WeaponKind::Smg);
        BotController bot(a, BotDifficulty::Hard, 77);
        for (int n = 0; n < 70; ++n)
        {
            auto input = bot.update(observeBot(world, 2, 1), dt);
            world.setPlayerInput(2, {input.moveDirection, false, false, input.aimDirection, false});
            if (input.jump)
                world.requestAction(2, true, false, input.aimDirection);
            world.update(dt);
        }
        return world.players()[1].position.x;
    };
    const float katana = simulate(WeaponKind::Katana), pistol = simulate(WeaponKind::Pistol);
    expect(katana > pistol + 5, "Ranged bot creates extra separation from enemy melee weapon");
}

void enemyFirearmSpacing()
{
    auto simulate =
        [](WeaponKind kind, bool overheated, WeaponKind own = WeaponKind::Automatic, float x = 370)
    {
        auto arena = flat(180, x);
        World world(arena, 2);
        world.equip(1, kind);
        world.equip(2, own);
        BotController bot(arena, BotDifficulty::Hard, 77);
        for (int n = 0; n < 70; ++n)
        {
            auto observation = observeBot(world, 2, 1);
            observation.target->overheated = overheated;
            auto input = bot.update(observation, dt);
            world.setPlayerInput(2, {input.moveDirection, false, false, input.aimDirection, false});
            if (input.jump)
                world.requestAction(2, true, false, input.aimDirection);
            world.update(dt);
        }
        return world.players()[1].position.x;
    };
    expect(simulate(WeaponKind::Smg, false) > simulate(WeaponKind::Revolver, false) + 20,
           "Automatic exploits its range advantage against SMG rather than using the long-range firearm "
           "matchup");
    expect(simulate(WeaponKind::Minigun, false, WeaponKind::Revolver, 580) >
               simulate(WeaponKind::Minigun, true, WeaponKind::Revolver, 580) + 20,
           "A visible enemy overheat opens an approach window instead of preserving unnecessary distance");
}

void movingMelee()
{
    for (auto kind : {WeaponKind::Bat, WeaponKind::Katana, WeaponKind::Knife})
    {
        auto a = flat(180, 700);
        World world(a, 2);
        world.equip(2, kind);
        BotController bot(a, BotDifficulty::Hard, 4);
        bool held = false;
        bool hurt = false;
        for (int n = 0; n < 120 * 12 && world.players()[1].alive(); ++n)
        {
            world.setPlayerInput(1, {(n / 90) % 2 ? .35f : -.35f, false, false, {1, 0}});
            tick(world, bot, held);
            if (world.players()[0].health < 100)
            {
                hurt = true;
                break;
            }
        }
        expect(hurt, "Melee bot closes and damages a moving opponent instead of stopping at pistol distance");
    }
}

void meleePlatformDuel()
{
    for (auto kind : {WeaponKind::Bat, WeaponKind::Katana, WeaponKind::Knife})
        for (bool stacked : {false, true})
        {
            auto arena = Arena::create(MapId::NatureSmall);
            if (stacked)
                arena.spawnPoints = {{261, 252}, {257, 322}};
            World world(arena, 2);
            world.equip(1, kind);
            world.equip(2, kind);
            BotController bots[]{BotController(arena, BotDifficulty::Hard, 42),
                                 BotController(arena, BotDifficulty::Hard, 27)};
            bool held[]{false, false};
            for (int n = 0;
                 n < 120 * 20 && world.players()[0].health == 100 && world.players()[1].health == 100; ++n)
            {
                for (int side = 0; side < 2; ++side)
                {
                    const PlayerId id = side + 1;
                    auto input = bots[side].update(observeBot(world, id, 2 - side), dt);
                    world.setPlayerInput(id, {input.moveDirection, false, false, input.aimDirection,
                                              input.triggerHeld, false, input.jetpackHeld});
                    if (input.jump || (input.shoot && !held[side]))
                        world.requestAction(id, input.jump, input.shoot && !held[side], input.aimDirection);
                    held[side] = input.shoot;
                }
                world.update(dt);
                world.takeEvents();
            }
            expect(world.players()[0].health < 100 || world.players()[1].health < 100,
                   "Melee opponents close and fight even when initially separated by adjacent platforms");
        }
}

void sniperAndSplash()
{
    auto arena = flat(100, 1000);
    World world(arena, 2);
    world.equip(1, WeaponKind::Sniper);
    BotController bot(arena, BotDifficulty::Hard, 42);
    bool held = false;
    world.requestAction(1, false, true, {1, 0});
    for (int n = 0; n < 120; ++n)
    {
        const auto origin = world.players()[0].weaponOrigin(), target = world.players()[1].weaponOrigin();
        float length = std::hypot(target.x - origin.x, target.y - origin.y);
        world.setPlayerInput(
            1, {0, false, false, {(target.x - origin.x) / length, (target.y - origin.y) / length}, true});
        tick(world, bot, held);
    }
    expect(world.players()[1].position.x < 980,
           "Hard bot advances against prepared sniper instead of waiting at spawn; a hit may now succeed");
    BotController danger(arena, BotDifficulty::Hard, 7);
    Player self;
    self.id = 2;
    self.position = {600, 392};
    self.grounded = true;
    Bullet rocket;
    rocket.id = 1;
    rocket.weapon = WeaponKind::Rpg;
    rocket.shooterId = 1;
    // The visible flight lasts longer than the 180 ms perception delay.
    // Starting at floor height would explode before a human reaction is possible.
    rocket.position = {450, 390};
    rocket.velocity = {300, 90};
    rocket.damage = 100;
    rocket.acceleration = 25;
    rocket.lifetime = 4;
    bool reacted = false;
    for (int n = 0; n < 72; ++n)
    {
        auto input = danger.update({self, {}, {rocket}, {}}, dt);
        reacted = reacted || input.jump || std::abs(input.moveDirection) > .1f;
        self.applyInput({input.moveDirection, false, false, input.aimDirection});
        self.requestAction(input.jump, false, input.aimDirection);
        self.update(dt, arena);
        rocket.update(dt);
    }
    expect(
        reacted,
        "Bot reacts to rocket splash near the floor even when the rocket never directly intersects its body");
}

void liveRoundChange()
{
    BotMatch game(MapId::Duel, BotDifficulty::Easy, "Test", 42);
    const auto arena = Arena::createDuel();
    bool rolled = false, secondShot = false, secondHit = false, thirdShot = false;
    for (int tick = 0; tick < 120 * 150 && !thirdShot; ++tick)
    {
        const auto state = game.snapshot();
        if (state.phase == MatchPhase::Armory)
            game.chooseWeapon(false);
        game.control({});
        if (state.phase == MatchPhase::Round && state.round == 1)
        {
            const auto& target = state.players[1];
            BotTarget observed{target.position, target.velocity, target.size, target.grounded,
                               target.weapon.kind};
            if (auto aim = botAim(state.players[0], observed, arena);
                aim && state.players[0].weapon.cooldown <= 0)
                game.action(false, true, aim->direction);
        }
        if (state.phase == MatchPhase::Round && state.round >= 2)
        {
            rolled = rolled || state.players[1].weapon.kind != WeaponKind::Pistol ||
                     state.activeLoadout[1][0] != ActiveKind::None ||
                     state.activeLoadout[1][1] != ActiveKind::None ||
                     std::any_of(state.abilities[1].levels.begin(), state.abilities[1].levels.end(),
                                 [](auto n) { return n > 0; });
            secondHit = secondHit || state.players[0].health < 100;
        }
        game.update(dt);
        for (const auto& event : game.takeEvents())
            if (event.kind == EventKind::Shot && event.actor == 2)
            {
                secondShot = secondShot || event.round >= 2;
                thirdShot = thirdShot || event.round >= 3;
            }
    }
    expect(rolled && secondShot && secondHit && thirdShot,
           "A real bot match loses the pistol round, improves its build, attacks in round two and correctly "
           "reuses it after the next reset");
}

void resetAndSafety()
{
    auto a = flat(500, 600);
    World world(a, 2);
    world.equip(2, WeaponKind::Rpg);
    BotController bot(a, BotDifficulty::Hard, 2);
    for (int n = 0; n < 60; ++n)
    {
        auto input = bot.update(observeBot(world, 2, 1), dt);
        expect(!input.shoot, "RPG is not fired directly into a nearby self-damaging target");
    }
    bot.reset();
    world.equip(2, WeaponKind::Knife);
    bool held = false;
    for (int n = 0; n < 120; ++n)
        tick(world, bot, held);
    expect(
        world.players()[0].health < 100,
        "Changing from RPG to knife after a round reset restores the appropriate attack and trigger state");
}
} // namespace

int main()
{
    try
    {
        knowledgeAndMatrix();
        fireEscape();
        staticHazardWithoutGunfire();
        nearbyBarrelSafety();
        enemyMeleeSpacing();
        enemyFirearmSpacing();
        movingMelee();
        meleePlatformDuel();
        sniperAndSplash();
        resetAndSafety();
        liveRoundChange();
        std::cout
            << "196 weapon matchups, fire, moving melee, splash and live round-two/three roulette passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
