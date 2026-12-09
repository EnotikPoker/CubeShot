#include "game/BotMatch.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace cubeshot;

namespace
{
constexpr float dt = 1.f / 120;

// Virtual match time advances much faster than worker wall time. Route building
// must finish at the request boundary, independently of the host's scheduler.
BotMatch acceleratedMatch(MapId map, BotDifficulty difficulty, std::string name, std::uint32_t seed,
                          MatchRules rules = {})
{
    return BotMatch(map, difficulty, std::move(name), seed, rules, {{~0u, ~0u, ~0u, ~0u}}, {{1, 2, 1, 2}},
                    NavigationMode::Immediate);
}

void expect(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void navigationExecution()
{
    Arena arena{{{0, 0}, {640, 480}}, {{{0, 400}, {640, 80}}}, {{20, 352}, {570, 352}}, MapId::Duel};
    arena.platforms.push_back({{240, 320}, {120, 16}});
    NavigationWorker worker;
    auto old = worker.request(arena, {});
    arena.platforms.push_back({{410, 250}, {120, 16}});
    auto generation = worker.request(arena, {});
    BotNavigation expected(arena);
    // Requests own their geometry, not a reference to the changing world.
    arena.platforms.clear();
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::shared_ptr<const BotNavigation> graph;
    while (!(graph = worker.take(generation)) && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    expect(generation != old && graph && graph->nodes().size() == expected.nodes().size() &&
               graph->edges().size() == expected.edges().size(),
           "Background worker completes the latest generation from an immutable geometry copy");
    for (std::size_t i = 0; i < graph->nodes().size(); ++i)
        expect(graph->nodes()[i].position.x == expected.nodes()[i].position.x &&
                   graph->nodes()[i].position.y == expected.nodes()[i].position.y,
               "Background routes use the requested geometry");
    worker.request(Arena::create(MapId::Duel), {});
    worker.cancel();
    expect(!worker.take(generation), "Cancellation clears worker results");
    NavigationWorker immediate(NavigationMode::Immediate);
    generation = immediate.request(Arena::create(MapId::Duel), {});
    expect(bool(immediate.take(generation)), "Accelerated simulation receives routes synchronously");
}

void frameCadence()
{
    auto reference = acceleratedMatch(MapId::Duel, BotDifficulty::Medium, "FPS", 42);
    for (int tick = 0; tick < 120 * 8; ++tick)
        reference.update(dt);
    const auto expected = reference.snapshot();
    for (int fps : {30, 60, 240})
    {
        auto game = acceleratedMatch(MapId::Duel, BotDifficulty::Medium, "FPS", 42);
        for (int frame = 0; frame < fps * 8; ++frame)
            game.update(1.f / fps);
        auto actual = game.snapshot();
        expect(actual.tick == expected.tick && actual.phase == expected.phase &&
                   actual.round == expected.round && actual.score == expected.score &&
                   actual.bullets.size() == expected.bullets.size(),
               "Bot decisions and match rules are independent of rendering cadence");
        for (std::size_t i = 0; i < actual.players.size(); ++i)
            expect(actual.players[i].health == expected.players[i].health &&
                       std::abs(actual.players[i].position.x - expected.players[i].position.x) < .01f &&
                       std::abs(actual.players[i].position.y - expected.players[i].position.y) < .01f,
                   "Bot position and damage are identical at 30/60/120/240 FPS");
    }
}

void matches()
{
    for (const auto& info : mapCatalog())
    {
        if (!validMap(info.id))
            continue;
        for (auto difficulty : {BotDifficulty::Easy, BotDifficulty::Medium, BotDifficulty::Hard})
        {
            auto game = acceleratedMatch(info.id, difficulty, "Проверка", 42);
            expect(game.snapshot().phase == MatchPhase::Countdown && game.snapshot().map == info.id &&
                       game.snapshot().names[0] == "Проверка" && game.snapshot().names[1] == "Бот",
                   "Autonomous match starts with correct map, names and countdown");
            bool shot = false, moved = false, hit = false;
            for (int tick = 0; tick < 120 * 45; ++tick)
            {
                game.update(dt);
                const auto s = game.snapshot();
                moved =
                    moved || std::abs(s.players[1].position.x - Arena::create(info.id).spawnPoints[1].x) > 30;
                hit = hit || s.players[0].health < 100;
                for (const auto& event : game.takeEvents())
                    shot = shot || event.kind == EventKind::Shot;
                if (s.score[1] > 0)
                    break;
            }
            if (!shot || !moved || !hit || game.snapshot().score[1] == 0)
            {
                auto s = game.snapshot();
                std::cerr << "map=" << static_cast<int>(info.id)
                          << " difficulty=" << static_cast<int>(difficulty) << " moved=" << moved
                          << " shot=" << shot << " hp=" << s.players[0].health
                          << " bot_hp=" << s.players[1].health << " phase=" << unsigned(s.phase)
                          << " score=" << s.score[0] << ":" << s.score[1]
                          << " bot=" << s.players[1].position.x << ',' << s.players[1].position.y << '\n';
                throw std::runtime_error(
                    "Bot must navigate, fire and defeat stationary opponent on every map");
            }
        }
    }
    auto game = acceleratedMatch(MapId::Duel, BotDifficulty::Medium, "Player", 25, MatchRules{5});
    bool sawSwap = false;
    std::uint32_t lastRound = 0;
    for (int tick = 0; tick < 120 * 240 && game.snapshot().phase != MatchPhase::Finished; ++tick)
    {
        if (game.snapshot().phase == MatchPhase::Armory)
            game.chooseWeapon(false);
        game.update(dt);
        auto s = game.snapshot();
        if (s.round != lastRound)
        {
            if (lastRound != 0)
                sawSwap = sawSwap || s.players[0].position.x > s.players[1].position.x;
            lastRound = s.round;
        }
        game.takeEvents();
    }
    auto finished = game.snapshot();
    expect(finished.phase == MatchPhase::Finished && finished.score[1] == 5 && finished.winner == 2 &&
               sawSwap,
           "Complete autonomous match reaches five wins with alternating spawns");
    game.rematch("Новый ник");
    auto restart = game.snapshot();
    expect(restart.phase == MatchPhase::Countdown && restart.score[1] == 0 && restart.map == MapId::Duel &&
               restart.players[0].health == 100 && restart.bullets.empty() && restart.names[0] == "Новый ник",
           "Rematch resets match on same map");
    game.update(3);
    expect(game.snapshot().phase == MatchPhase::Round, "Rematch countdown completes");
    game.action(false, true, {1, 0});
    game.clearInput();
    game.update(dt);
    bool humanShot = false;
    for (const auto& e : game.takeEvents())
        humanShot = humanShot || (e.kind == EventKind::Shot && e.actor == 1);
    expect(!humanShot, "Pausing cancels pending human actions");
    const auto before = game.snapshot();
    game.update(0);
    game.update(-1);
    expect(game.snapshot().tick == before.tick, "Invalid/nonadvancing timestep leaves match untouched");
    auto split = acceleratedMatch(MapId::Duel, BotDifficulty::Medium, "Split", 42);
    auto whole = acceleratedMatch(MapId::Duel, BotDifficulty::Medium, "Whole", 42);
    for (int i = 0; i < 120; ++i)
        whole.update(dt);
    for (int i = 0; i < 240; ++i)
        split.update(dt / 2);
    expect(whole.snapshot().tick == 120 && split.snapshot().tick == 120 &&
               std::abs(whole.snapshot().remaining - split.snapshot().remaining) < .001f,
           "Fixed simulation ticks do not depend on caller timestep or floating-point residue");
    bool rejected = false;
    try
    {
        BotMatch invalid(MapId::Test, BotDifficulty::Medium, "Player", 1);
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    expect(rejected, "Target-only test map is not a bot duel arena");
}
} // namespace

int main()
{
    try
    {
        navigationExecution();
        matches();
        frameCadence();
        std::cout << "Autonomous bot matches passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
