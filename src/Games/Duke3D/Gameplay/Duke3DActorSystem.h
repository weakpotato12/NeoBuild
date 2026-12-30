#pragma once

#include "../Duke3DPlayerState.h"
#include "Duke3DSoundBank.h"
#include <SDK/BuildGame.h>

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

class Duke3DPlayerController;
class Duke3DConRuntime;
class Duke3DPickupSystem;
class Duke3DWorldObjectSystem;

enum class Duke3DActorState : std::uint8_t
{
    Dormant,
    Alert,
    Chase,
    Attack,
    Pain,
    Dead
};

enum class Duke3DActorRole : std::uint8_t
{
    Chaser,
    Guard,
    Patrol,
    Boss
};

enum class Duke3DActorAttackType : std::uint8_t
{
    Melee,
    Ranged,
    Passive
};

enum class Duke3DActorEffect : std::uint8_t
{
    None,
    Frozen,
    Shrunk,
    Expanded
};

enum class Duke3DGlassFragmentStyle : std::uint8_t
{
    Sprite,
    Wall,
    StainedWall,
    Ceiling
};

struct Duke3DActorSaveState
{
    std::size_t spriteIndex = 0;
    std::int32_t baseTile = -1;
    std::int32_t stayPutSector = -2;
    std::int32_t health = 0;
    double horizontalVelocity = 0.0;
    double verticalVelocity = 0.0;
    double attackCooldown = 0.0;
    double stateTimer = 0.0;
    double effectRemaining = 0.0;
    std::int32_t sleepTimerTicks = 0;
    bool sleepTimerArmed = false;
    bool sleeping = false;
    Duke3DActorState state = Duke3DActorState::Dormant;
    Duke3DActorEffect effect = Duke3DActorEffect::None;
    bool alive = false;
    std::uint8_t previousPalette = 0;
};

struct Duke3DActorDefinition
{
    std::int32_t tile = -1;
    std::int32_t health = 1;
    double moveSpeed = 0.0;
    std::int32_t contactDamage = 0;
    double attackRange = 96.0;
    double collisionRadius = 128.0;
    double detectionRange = 4096.0;
    double attackInterval = 1.0;
    double painDuration = 0.2;
    double projectileSpeed = 0.0;
    std::int32_t projectileDamage = 8;
    std::int32_t projectileTile = -1;
    std::int32_t impactTile = -1;
    Duke3DActorAttackType attackType = Duke3DActorAttackType::Melee;
    Duke3DActorRole role = Duke3DActorRole::Chaser;
    double patrolRadius = 512.0;
    bool stayPut = false;
};

class Duke3DActorSystem final
{
public:
    bool Initialize(const BuildGameImports &imports, Duke3DSoundBank *sounds = nullptr);
    void Shutdown() noexcept;

    bool RegisterDefinition(const Duke3DActorDefinition &definition);
    bool SetActorStrength(std::int32_t tile, std::int32_t strength) noexcept;
    void SetDifficulty(std::uint8_t difficulty) noexcept;
    // Skill used to decide which map actors exist. Set before Initialize.
    void SetSpawnSkill(std::uint8_t skill) noexcept { spawnSkill_ = skill; }
    std::size_t BuildActorsFromMap();
    bool ApplyDamage(std::size_t spriteIndex, std::int32_t amount,
                     bool byPlayerWeapon = false,
                     std::int32_t damageSourceTile = -1) noexcept;
    bool SetActorHealth(std::size_t spriteIndex, std::int32_t health) noexcept;
    bool AddActorHealth(std::size_t spriteIndex, std::int32_t amount) noexcept;
    bool KillActor(std::size_t spriteIndex) noexcept;
    bool StompActor(std::size_t spriteIndex,
                    const Duke3DPlayerController &player) noexcept;
    bool ConsumeWasHitByWeapon(std::size_t spriteIndex) noexcept;
    bool WasActorBlockedByWall(std::size_t spriteIndex) const noexcept;
    bool CanRespawnTaggedActors(std::size_t spriteIndex) const noexcept;
    bool RespawnTaggedActors(std::size_t spriteIndex);
    bool CanTossCurrentWeapon(std::size_t playerSpriteIndex) const noexcept;
    bool TossCurrentWeapon(std::size_t playerSpriteIndex, Duke3DWeapon weapon,
                           const Duke3DPickupSystem &pickups);
    bool CanSpawnConSprite(std::size_t parentSpriteIndex,
                           std::int32_t tile) const noexcept;
    std::int32_t SpawnConSprite(std::size_t parentSpriteIndex,
                                std::int32_t tile);
    bool CanSpawnConEffect(std::size_t parentSpriteIndex, std::int32_t tile,
                           std::int32_t count, bool guts) const noexcept;
    bool SpawnConEffect(std::size_t parentSpriteIndex, std::int32_t tile,
                        std::int32_t count, bool guts,
                        std::int32_t playerSpriteIndex);
    bool CanSpawnConScatter(std::size_t parentSpriteIndex, std::int32_t tile,
                            std::int32_t count) const noexcept;
    bool SpawnConScatter(std::size_t parentSpriteIndex, std::int32_t tile,
                         std::int32_t count);
    bool CanSpawnConGlass(std::size_t parentSpriteIndex,
                          std::int32_t count) const noexcept;
    bool SpawnConGlass(std::size_t parentSpriteIndex, std::int32_t count);
    bool SpawnGlassFragmentsAt(const BuildVector3 &position, std::int32_t sector,
                               std::int32_t count, std::uint8_t palette,
                               Duke3DGlassFragmentStyle style =
                                   Duke3DGlassFragmentStyle::Sprite,
                               std::int32_t sourceAngle = 0,
                               double sourceZ = 0.0,
                               std::int32_t tileVariant = -1,
                               std::int32_t ownerSpriteIndex = -1);
    bool SpawnWallGlassFragments(std::int32_t wallIndex, std::int32_t sector,
                                 std::int32_t count, std::uint8_t palette,
                                 bool stainedGlass, std::int32_t sourceAngle,
                                 double sourceZ, std::int32_t ownerSpriteIndex);
    bool SpawnCeilingGlass(std::int32_t sector, std::int32_t count,
                           std::int32_t ownerSpriteIndex = -1);
    bool CanShootFromCon(std::size_t spriteIndex,
                         std::int32_t projectileTile) const noexcept;
    bool ShootFromCon(std::size_t spriteIndex,
                      std::int32_t projectileTile);
    bool CanPlayConSound(std::size_t spriteIndex,
                         std::int32_t soundNumber) const noexcept;
    bool CanPlayGlobalConSound(std::int32_t soundNumber) const noexcept;
    bool PlayConSound(std::size_t spriteIndex, std::int32_t soundNumber,
                      bool onlyIfNotPlaying);
    bool CanPlayConSoundFromYVelocity(std::size_t spriteIndex) const noexcept;
    bool PlayConSoundFromYVelocity(std::size_t spriteIndex);
    bool PlayGlobalConSound(std::int32_t soundNumber,
                            std::int32_t playerSpriteIndex);
    bool StopConSound(std::int32_t soundNumber);
    bool CanMutateActorSprite(std::size_t spriteIndex) const noexcept;
    bool CanSetActorSleepTime(std::size_t spriteIndex, std::int32_t ticks) const noexcept;
    bool SetActorSleepTime(std::size_t spriteIndex, std::int32_t ticks) noexcept;
    bool IsActorSleeping(std::size_t spriteIndex) const noexcept;
    std::int32_t GetActorSleepTimerTicks(std::size_t spriteIndex) const noexcept;
    bool CanFallFromCon(std::size_t spriteIndex) const noexcept;
    bool ApplyConFall(std::size_t spriteIndex, std::int32_t gravity) noexcept;
    bool SetActorSizeTo(std::size_t spriteIndex,
                        std::int32_t xRepeat, std::int32_t yRepeat) noexcept;
    bool SetActorSizeAt(std::size_t spriteIndex,
                        std::int32_t xRepeat, std::int32_t yRepeat) noexcept;
    bool SetActorCstat(std::size_t spriteIndex, std::int32_t flags) noexcept;
    bool AddActorCstat(std::size_t spriteIndex, std::int32_t flags) noexcept;
    bool SetActorPalette(std::size_t spriteIndex, std::int32_t palette) noexcept;
    bool RestoreActorPalette(std::size_t spriteIndex) noexcept;
    bool SetActorClipDistance(std::size_t spriteIndex, std::int32_t distance) noexcept;
    bool ApplyEffect(std::size_t spriteIndex, Duke3DActorEffect effect,
                     double durationSeconds) noexcept;
    bool HasLivingActorWithinRadius(const BuildVector3 &position, std::int32_t sector,
                                    double radius) const noexcept;
    void ApplyRadiusDamage(const BuildVector3 &position, std::int32_t sector,
                           double radius, std::int32_t damage,
                           bool byPlayerWeapon = false,
                           std::int32_t damageSourceTile = -1) noexcept;
    bool CanApplyConHitRadius(std::size_t sourceSpriteIndex, std::int32_t radius,
                              std::int32_t weakest, std::int32_t weak,
                              std::int32_t medium, std::int32_t tough) const noexcept;
    bool ApplyConHitRadius(std::size_t sourceSpriteIndex, std::int32_t radius,
                           std::int32_t weakest, std::int32_t weak,
                           std::int32_t medium, std::int32_t tough,
                           Duke3DPlayerController &player);
    void FixedUpdate(double deltaSeconds, Duke3DPlayerController &player);
    void SetConRuntime(Duke3DConRuntime *runtime) noexcept { conRuntime_ = runtime; }
    void SetWorldObjectSystem(Duke3DWorldObjectSystem *objects) noexcept
    {
        worldObjects_ = objects;
    }

    bool IsActor(std::size_t spriteIndex) const noexcept;
    bool IsBadGuy(std::size_t spriteIndex) const noexcept;
    bool IsActorNotStayPut(std::size_t spriteIndex) const noexcept;
    bool CanClearActorStayPutMarker(std::size_t spriteIndex) const noexcept;
    bool ClearActorStayPutMarker(std::size_t spriteIndex) noexcept;
    bool EnsureConActorDefinition(std::int32_t tile, std::int32_t health);
    bool RegisterConActorSprites() noexcept;
    bool CanSetActorTile(std::size_t spriteIndex, std::int32_t tile) const noexcept;
    bool SetActorTile(std::size_t spriteIndex, std::int32_t tile) noexcept;
    bool IsActorSoundPlaying(std::size_t spriteIndex) noexcept;
    bool IsPlayerProjectileNear(std::size_t spriteIndex) const noexcept;
    bool DodgeActorFromProjectile(std::size_t spriteIndex,
                                  std::int32_t turnAmount) noexcept;
    std::int32_t GetHealth(std::size_t spriteIndex) const noexcept;
    Duke3DActorState GetState(std::size_t spriteIndex) const noexcept;
    Duke3DActorEffect GetEffect(std::size_t spriteIndex) const noexcept;
    std::size_t GetLivingActorCount() const noexcept;
    std::size_t GetKillCount() const noexcept;
    std::size_t GetActiveProjectileCount() const noexcept;
    void ResetTransientState() noexcept;
    std::vector<Duke3DActorSaveState> CaptureSaveState() const;
    bool RestoreSaveState(const std::vector<Duke3DActorSaveState> &state) noexcept;

private:
    struct Actor
    {
        std::size_t spriteIndex = 0;
        std::int32_t baseTile = -1;
        std::int32_t health = 0;
        std::int32_t maximumHealth = 0;
        double horizontalVelocity = 0.0;
        double verticalVelocity = 0.0;
        double attackCooldown = 0.0;
        double stateTimer = 0.0;
        double effectRemaining = 0.0;
        std::int32_t sleepTimerTicks = 0;
        double sleepTicAccumulator = 0.0;
        bool sleepTimerArmed = false;
        bool sleeping = false;
        Duke3DActorState state = Duke3DActorState::Dormant;
        Duke3DActorEffect effect = Duke3DActorEffect::None;
        bool alive = true;
        std::uint8_t previousPalette = 0;
        bool wasHitByWeapon = false;
        std::int32_t lastDamageSourceTile = -1;
        bool lastMoveHitWall = false;
        bool conFallActiveThisTick = false;
        BuildVector3 homePosition{};
        std::int32_t stayPutSector = -1;
        bool patrolOutbound = true;
    };

    struct Projectile
    {
        BuildVector3 position{};
        BuildVector3 velocity{};
        std::int32_t sector = -1;
        std::size_t ownerSprite = 0;
        std::int32_t spriteIndex = -1;
        std::int32_t projectileTile = -1;
        std::int32_t impactTile = -1;
        double age = 0.0;
        std::int32_t damage = 0;
        bool active = true;
    };

    struct ImpactEffect
    {
        std::int32_t spriteIndex = -1;
        double remaining = 0.0;
    };

    struct ConEffectParticle
    {
        std::int32_t spriteIndex = -1;
        BuildVector3 velocity{};
        double remaining = 4.0;
    };

    const Duke3DActorDefinition *FindDefinition(std::int32_t tile) const noexcept;
    Actor *FindActor(std::size_t spriteIndex) noexcept;
    const Actor *FindActor(std::size_t spriteIndex) const noexcept;
    void UpdateActor(Actor &actor, double deltaSeconds,
                    Duke3DPlayerController &player);
    void UpdateConMovement(Actor &actor, BuildSprite &sprite,
                           double deltaSeconds,
                           const Duke3DPlayerController &player);
    void IntegrateConFall(Actor &actor, BuildSprite &sprite,
                          double deltaSeconds);
    void LaunchProjectile(const Actor &actor, const BuildSprite &sprite,
                          const Duke3DActorDefinition &definition,
                          const BuildVector3 &targetPosition);
    void UpdateProjectiles(double deltaSeconds, Duke3DPlayerController &player);
    void UpdateConEffects(double deltaSeconds);
    void UpdateRespawnMarkers();
    bool SpawnRespawnedSprite(std::size_t markerIndex);
    void UpdateHoloduke(const Duke3DPlayerController &player, double deltaSeconds);
    const BuildSprite *GetHolodukeSprite() const noexcept;
    void HideHolodukeSprite() noexcept;
    void HideProjectileSprite(std::int32_t spriteIndex) noexcept;
    std::int32_t AcquireProjectileSprite(std::int32_t tile,
                                         const BuildVector3 &position,
                                         std::int32_t sector);
    void RemoveActorFromWorld(Actor &actor) noexcept;
    bool CanAdjustActorHeight(const BuildSprite &sprite) const noexcept;

    const BuildGameImports *imports_ = nullptr;
    Duke3DSoundBank *sounds_ = nullptr;
    Duke3DConRuntime *conRuntime_ = nullptr;
    Duke3DWorldObjectSystem *worldObjects_ = nullptr;
    std::unordered_map<std::int32_t, Duke3DActorDefinition> definitions_;
    std::vector<Actor> actors_;
    std::vector<Actor> pendingActors_;
    bool updatingActors_ = false;
    std::vector<Projectile> projectiles_;
    std::vector<ImpactEffect> impacts_;
    std::vector<ConEffectParticle> conEffectParticles_;
    std::uint32_t conEffectRandomSeed_ = 0x9e3779b9u;
    std::uint32_t conHitRadiusRandomSeed_ = 0x85ebca6bu;
    std::uint32_t conWeaponDropRandomSeed_ = 0x243f6a88u;
    std::vector<std::int32_t> conSpawnedSprites_;
    std::int32_t holodukeSpriteIndex_ = -1;
    double holodukeAnimationTicAccumulator_ = 0.0;
    std::size_t killCount_ = 0;
    std::uint8_t difficulty_ = 1;
    std::uint8_t spawnSkill_ = 1;
    bool mapActorsBuilt_ = false;
};
