#pragma once

#include "../Duke3DPlayerState.h"
#include <SDK/BuildGame.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

class Duke3DPlayerController;
class Duke3DWorldSimulation;
class Duke3DActorSystem;

struct Duke3DBreakableSaveState
{
    std::uint32_t spriteIndex = 0;
    std::int32_t health = 0;
    bool destroyed = false;
};

struct Duke3DExplosiveSaveState
{
    std::uint32_t spriteIndex = 0;
    std::int32_t health = 0;
    bool exploded = false;
};

class Duke3DWorldObjectSystem final
{
public:
    struct SaveState
    {
        std::vector<Duke3DBreakableSaveState> breakables;
        std::vector<Duke3DExplosiveSaveState> explosives;
        std::vector<bool> usedSwitches;
    };

    bool Initialize(const BuildGameImports &imports,
                    Duke3DPlayerController &player,
                    Duke3DWorldSimulation &worldSimulation,
                    Duke3DActorSystem &actors);
    void Shutdown() noexcept;

    bool RegisterLockedDoor(std::int16_t lotag, std::int16_t hitag,
                            Duke3DKeycard key, std::int16_t targetLotag,
                            std::int16_t targetHitag);
    bool RegisterSwitch(std::int16_t lotag, std::int16_t hitag,
                        std::int16_t targetLotag, std::int16_t targetHitag,
                        bool oneShot);
    bool RegisterBreakableTile(std::int32_t tile, std::int32_t health,
                               std::int32_t brokenTile = -1);
    void SetGenericImpactDamage(std::int32_t damage) noexcept;
    bool RegisterExplosiveTile(std::int32_t tile, std::int32_t health,
                               std::int32_t damage, double radius);

    bool ActivateByTag(std::int16_t lotag, std::int16_t hitag,
                       std::string *message = nullptr);
    bool CanDamage(std::size_t spriteIndex) const noexcept;
    bool ApplyDamage(std::size_t spriteIndex, std::int32_t damage) noexcept;
    bool ApplyWallImpact(std::int32_t wallIndex, const BuildVector3 &position,
                         std::int32_t sector, std::int32_t sourceAngle = 0,
                         double sourceZ = 0.0, std::int32_t ownerSpriteIndex = -1);
    bool ApplyCeilingImpact(std::int32_t sector,
                            std::int32_t ownerSpriteIndex = -1);
    std::size_t ApplyRadiusGlassDamage(const BuildVector3 &position,
                                       std::int32_t sector, double radius,
                                       std::int32_t ownerSpriteIndex = -1);
    void DetonateExplosive(std::size_t explosiveIndex) noexcept;

    SaveState CaptureSaveState() const;
    bool ValidateSaveState(const SaveState &state) const noexcept;
    bool RestoreSaveState(const SaveState &state) noexcept;
    std::size_t GetBreakableCount() const noexcept;

private:
    struct LockedDoor
    {
        std::int16_t lotag = 0;
        std::int16_t hitag = 0;
        std::int16_t targetLotag = 0;
        std::int16_t targetHitag = -1;
        Duke3DKeycard key = Duke3DKeycard::Red;
    };

    struct Switch
    {
        std::int16_t lotag = 0;
        std::int16_t hitag = 0;
        std::int16_t targetLotag = 0;
        std::int16_t targetHitag = -1;
        bool oneShot = false;
        bool used = false;
    };

    struct Breakable
    {
        std::size_t spriteIndex = 0;
        std::int32_t health = 0;
        std::int32_t brokenTile = -1;
        bool destroyed = false;
        bool usesGenericImpactDamage = false;
    };

    struct Explosive
    {
        std::size_t spriteIndex = 0;
        std::int32_t health = 0;
        std::int32_t damage = 0;
        double radius = 0.0;
        bool exploded = false;
    };

    bool SpawnWallGlassFragments(std::int32_t wallIndex, std::int32_t sector,
                                 std::int32_t count, std::uint8_t palette,
                                 bool colorizedPalette, std::int32_t sourceAngle,
                                 double sourceZ, std::int32_t ownerSpriteIndex);
    const BuildGameImports *imports_ = nullptr;
    Duke3DPlayerController *player_ = nullptr;
    Duke3DWorldSimulation *worldSimulation_ = nullptr;
    Duke3DActorSystem *actors_ = nullptr;
    std::vector<LockedDoor> lockedDoors_;
    std::vector<Switch> switches_;
    std::vector<Breakable> breakables_;
    std::vector<Explosive> explosives_;
    std::int32_t genericImpactDamage_ = 10;
};
