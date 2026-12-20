#pragma once
#include "game/BotMobility.h"
#include "game/BotNavigation.h"
#include "game/NavigationWorker.h"
#include "game/World.h"
#include <deque>
#include <optional>
#include <random>
#include <unordered_set>

namespace cubeshot
{
enum class BotIntent
{
    Approach,
    Attack,
    Demolish,
    Retreat,
    Recover,
    Escape,
    Reposition
};

enum class BotDifficulty
{
    Easy,
    Medium,
    Hard
};
std::u32string_view botDifficultyName(BotDifficulty difficulty);

struct BotTuning
{
    float reaction, aimErrorDegrees, shotInterval, dodgeHorizon;
    float dodgeInterval, dodgeChance, trackingSpeed, leadConfidence;
};

BotTuning botTuning(BotDifficulty difficulty);

struct BotTarget
{
    Vec2 position, velocity, size;
    bool grounded;
    WeaponKind weapon = WeaponKind::Pistol;
    Vec2 aim{1, 0};
    int health = 100;
    bool charging = false, overheated = false;
    std::uint32_t shots = 0;
    bool reloading = false;
    float pushX = 0;
    Abilities abilities;
    unsigned shields = 0;
    float jetpackFuel = 2;
    bool jetpackActive = false;
    PlayerId id = 0;
    DamageShape surface;
    float motionPhase = 0, landing = 0, lean = 0, invulnerability = 0;
    unsigned airJumps = 0;
    bool secondChanceUsed = false;
    ActiveSlots actives{};
    float barrier = 0, bleeding = 0, dashTime = 0;
    Vec2 dashDirection{1, 0};
    float barrierTime = 0, slamTime = 0;
    bool slamming = false;
    SimulationModifiers modifiers;
    float parry = 0, slow = 0, overdrive = 0, cleanse = 0, tempering = 0, spawnProtection = 0;
    unsigned lifeRevision = 0;
};

struct BotObservation
{
    Player self;
    std::optional<BotTarget> target;
    std::vector<Bullet> bullets;
    std::vector<FirePatch> fires;
    const Arena* geometry = nullptr;
    std::optional<Vec2> objective;
    std::vector<WorldEntity> entities;
};

BotObservation observeBot(const World& world, PlayerId self, PlayerId opponent);

struct BotWeaponProfile
{
    float minimum, maximum;
};

BotWeaponProfile botWeaponProfile(WeaponKind weapon);

struct BotAim
{
    Vec2 direction;
    float flightTime;
    float expectedDamage = 0;
    bool demolition = false;
};

std::optional<BotAim> botAim(const Player& self, const BotTarget& target, const Arena& arena,
                             float errorRadians = 0, bool alternatives = true);

// Observes the whole arena, like the human. Never receives future human input.
class BotController
{
public:
    BotController(Arena arena, BotDifficulty difficulty, std::uint32_t seed,
                  NavigationMode navigationMode = NavigationMode::Background);
    void reset();

    BotIntent intent() const
    {
        return intent_;
    }

    Vec2 movementGoal() const
    {
        return goal_;
    }

    void prepare(const Abilities& abilities, const Arena* arena = nullptr);
    PlayerInput update(const BotObservation& observation, float dt);

private:
    BotIntent intent_ = BotIntent::Approach;
    std::optional<BotAim> attack_;
    float nextAttack_ = 0, progressTime_ = 0, progressDistance_ = 1e9f, repositionUntil_ = 0;
    float enemyProgressAt_ = 0;
    int progressHealth_ = -1;
    unsigned progressShields_ = 0;
    std::uint64_t progressTerrain_ = 0;
    Vec2 lastGoal_{};
    Vec2 chooseGoal(const Player& self, const std::optional<BotTarget>& target);
    PlayerInput navigate(const Player& self, Vec2 goal, float dt);
    void closeCombat(const Player& self, PlayerInput& input);
    void avoidBullets(const BotObservation& observation, PlayerInput& input);
    void cancelRoute(bool failed);
    void useActives(const BotObservation& observation, PlayerInput& input);
    float nextActive_ = 0, progressBarrier_ = 0;
    float hazardCost(Vec2 position) const;
    NavigationWorker navigationWorker_;
    std::uint64_t navigationGeneration_ = 0;
    BotMobility mobility_;
    std::optional<Abilities> movementAbilities_;
    bool mobile_ = false;
    bool hard_ = false, enemyCharging_ = false;
    WeaponKind lastWeapon_ = WeaponKind::Pistol, enemyWeapon_ = WeaponKind::Pistol;
    std::uint32_t enemyShots_ = 0;
    float enemyShotAt_ = -100, coverSince_ = -1, attackUntil_ = 0;
    std::vector<float> routeHazards_;
    Arena arena_;
    BotTuning tuning_;
    std::mt19937 random_;
    std::shared_ptr<const BotNavigation> navigation_;

    struct Perception
    {
        float time;
        std::optional<BotTarget> target;
        std::vector<Bullet> bullets;
        std::vector<FirePatch> fires;
        Player self;
        std::vector<WorldEntity> entities;
    };

    std::deque<Perception> history_;
    Perception perceived_{};
    float time_ = 0, nextShot_ = 0, nextAim_ = 0, error_ = 0;
    float replan_ = 0, stuck_ = 0, avoidedUntil_ = 0, nextGoal_ = 0;
    Vec2 progress_{}, goal_{}, aim_{-1, 0};
    std::vector<BotTraversal> path_;
    std::size_t pathIndex_ = 0;
    int traversalTick_ = -1, avoidFrom_ = -1, avoidTo_ = -1;
    bool leftGround_ = false;
    float barrelEscapeUntil_ = 0, barrelEscapeMove_ = 0, barrelBlockedAt_ = 0;
    std::uint64_t blockedBarrel_ = 0;
    float dodgeUntil_ = 0, dodgeMove_ = 0, nextDodgeJump_ = 0, nextDodgeDecision_ = 0;
    float desiredError_ = 0, reacquireUntil_ = 0;
    Vec2 lastTargetVelocity_{};
    PlayerId aimTarget_ = 0;
    std::unordered_set<BulletId> missedThreats_;
    std::unordered_set<BulletId> jumpedBullets_;
};
} // namespace cubeshot
