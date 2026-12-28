#pragma once

#include <SDK/BuildGame.h>

#include <cstddef>
#include <cstdint>

class KenBuildPlayerController;
class KenBuildSound;

enum class KenBuildWeapon : std::uint8_t
{
    Bomb,
    Missile,
    Grabber,
    Count
};

struct KenBuildWeaponDefinition
{
    KenBuildWeapon weapon = KenBuildWeapon::Bomb;
    const char *name = "";
    std::uint16_t projectileTile = 0;
    std::uint8_t projectileFlags = 0;
    std::uint8_t repeat = 0;
    std::uint8_t clipDistance = 0;
    std::uint8_t velocityNumerator = 1;
    std::uint8_t velocityShift = 0;
    std::uint8_t verticalVelocityShift = 0;
    std::int16_t verticalHorizon = 0;
    std::uint8_t damage = 0;
    bool gravity = false;
    bool explodesOnImpact = false;
    const char *sound = "";
};

class KenBuildCombatSystem final
{
public:
    bool Initialize(const BuildGameImports &imports,
                    KenBuildPlayerController &player,
                    KenBuildSound *sound = nullptr);
    void Shutdown() noexcept;
    void HandleInput(const BuildInputEvent &event) noexcept;
    void FixedUpdate(double deltaSeconds);

    KenBuildWeapon GetSelectedWeapon() const noexcept;
    const KenBuildWeaponDefinition &GetSelectedWeaponDefinition() const noexcept;
    std::size_t GetActiveProjectileCount() const noexcept;
    bool ApplyDamageToSprite(std::size_t spriteIndex, std::int32_t damage) noexcept;

    static const KenBuildWeaponDefinition *GetWeaponDefinitions(std::size_t &count) noexcept;

private:
    void RunKenBuildTick();
    void FireSelectedWeapon();
    void UpdateProjectiles();
    void UpdateExplosions();
    void ImpactProjectile(BuildSprite &sprite);
    bool ConsumeSelectedAmmo() noexcept;

    const BuildGameImports *imports_ = nullptr;
    KenBuildPlayerController *player_ = nullptr;
    KenBuildSound *sound_ = nullptr;
    KenBuildWeapon selectedWeapon_ = KenBuildWeapon::Bomb;
    double tickAccumulator_ = 0.0;
    bool fireQueued_ = false;
};
