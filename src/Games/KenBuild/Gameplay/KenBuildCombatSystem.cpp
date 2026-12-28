#include "KenBuildCombatSystem.h"

#include "KenBuildPlayerController.h"
#include "KenBuildSound.h"
#include "../KenBuildTiles.h"
#include <Core/BuildWorld.h>
#include <Geometry/BuildGeometry.h>
#include <Geometry/BuildSpriteSystem.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

static constexpr double KenBuildTimerRate = 280.0;
static constexpr double KenBuildTicksPerFrame = 3.0;
static constexpr double KenBuildTickSeconds = KenBuildTicksPerFrame / KenBuildTimerRate;
static constexpr std::int16_t KenBuildActiveMonsterStatus = 1;
static constexpr std::int16_t KenBuildWaitingMonsterStatus = 2;
static constexpr std::int16_t KenBuildProjectileLifetime = 120;
static constexpr std::int16_t KenBuildExplosionLifetime = 31;
static constexpr std::uint16_t KenBuildSpriteCollisionFlags = 0x0101u;
static constexpr std::uint32_t KenBuildProjectileClipMask = 0x00010001u;
static constexpr double KenBuildProjectileClearance = 4.0 * 256.0;

static constexpr std::array<KenBuildWeaponDefinition,
    static_cast<std::size_t>(KenBuildWeapon::Count)> KenBuildWeapons = {{
    { KenBuildWeapon::Bomb, "Bomb", KenBuildTiles::Bomb, 128, 16, 12, 5, 8, 6, 80, 1, true, true, "shoot3.wav" },
    { KenBuildWeapon::Missile, "Missile", KenBuildTiles::Missile, 129, 32, 16, 1, 4, 7, 100, 4, false, true, "shoot3.wav" },
    { KenBuildWeapon::Grabber, "Grabber", KenBuildTiles::Grabber, 129, 64, 16, 1, 5, 6, 100, 16, false, false, "shoot4.wav" }
}};

static const KenBuildWeaponDefinition *FindWeapon(KenBuildWeapon weapon) noexcept
{
    const std::size_t index = static_cast<std::size_t>(weapon);
    return index < KenBuildWeapons.size() ? &KenBuildWeapons[index] : nullptr;
}

bool KenBuildCombatSystem::Initialize(const BuildGameImports &imports,
                                      KenBuildPlayerController &player,
                                      KenBuildSound *sound)
{
    if (!imports.world || !imports.geometry || !imports.sprites ||
        player.GetPlayerSprite() < 0)
        return false;

    imports_ = &imports;
    player_ = &player;
    sound_ = sound;
    selectedWeapon_ = KenBuildWeapon::Bomb;
    tickAccumulator_ = 0.0;
    fireQueued_ = false;

    for (BuildSprite &sprite : imports.world->sprites)
    {
        if (sprite.status < 0 || sprite.texture != KenBuildTiles::BrownMonster)
            continue;

        if (sprite.status != KenBuildActiveMonsterStatus)
            sprite.status = KenBuildWaitingMonsterStatus;
        sprite.lotag = static_cast<std::int16_t>(std::max(
            (static_cast<std::int32_t>(sprite.xRepeat) * sprite.yRepeat) >> 5, 1));
        sprite.flags = static_cast<std::uint16_t>(sprite.flags | KenBuildSpriteCollisionFlags);
    }
    return true;
}

void KenBuildCombatSystem::Shutdown() noexcept
{
    imports_ = nullptr;
    player_ = nullptr;
    sound_ = nullptr;
    selectedWeapon_ = KenBuildWeapon::Bomb;
    tickAccumulator_ = 0.0;
    fireQueued_ = false;
}

void KenBuildCombatSystem::HandleInput(const BuildInputEvent &event) noexcept
{
    if (!imports_ || !player_ || event.type != BuildInputEventType::KeyDown || event.repeat)
        return;

    switch (event.key)
    {
        case BuildKey::Digit1:
            selectedWeapon_ = KenBuildWeapon::Bomb;
            break;
        case BuildKey::Digit2:
            selectedWeapon_ = KenBuildWeapon::Missile;
            break;
        case BuildKey::Digit3:
            selectedWeapon_ = KenBuildWeapon::Grabber;
            break;
        case BuildKey::F:
            fireQueued_ = true;
            break;
        default:
            break;
    }
}

void KenBuildCombatSystem::FixedUpdate(double deltaSeconds)
{
    if (!imports_ || !imports_->world || !player_ ||
        !std::isfinite(deltaSeconds) || deltaSeconds <= 0.0)
        return;

    tickAccumulator_ = std::min(tickAccumulator_ + deltaSeconds, 0.25);
    while (tickAccumulator_ >= KenBuildTickSeconds)
    {
        RunKenBuildTick();
        tickAccumulator_ -= KenBuildTickSeconds;
    }
}

KenBuildWeapon KenBuildCombatSystem::GetSelectedWeapon() const noexcept
{
    return selectedWeapon_;
}

const KenBuildWeaponDefinition &KenBuildCombatSystem::GetSelectedWeaponDefinition() const noexcept
{
    return KenBuildWeapons[static_cast<std::size_t>(selectedWeapon_)];
}

std::size_t KenBuildCombatSystem::GetActiveProjectileCount() const noexcept
{
    if (!imports_ || !imports_->world) return 0;
    return static_cast<std::size_t>(std::count_if(
        imports_->world->sprites.begin(), imports_->world->sprites.end(),
        [](const BuildSprite &sprite)
        {
            return sprite.status == KenBuildPlayerStatus::Projectile;
        }));
}

const KenBuildWeaponDefinition *KenBuildCombatSystem::GetWeaponDefinitions(
    std::size_t &count) noexcept
{
    count = KenBuildWeapons.size();
    return KenBuildWeapons.data();
}

bool KenBuildCombatSystem::ApplyDamageToSprite(std::size_t spriteIndex,
                                               std::int32_t damage) noexcept
{
    if (!imports_ || !imports_->world || damage <= 0 ||
        spriteIndex >= imports_->world->sprites.size())
        return false;

    BuildSprite &sprite = imports_->world->sprites[spriteIndex];
    if (sprite.texture != KenBuildTiles::BrownMonster ||
        (sprite.status != KenBuildActiveMonsterStatus &&
         sprite.status != KenBuildWaitingMonsterStatus))
        return false;

    const std::int32_t health = std::max(0, static_cast<std::int32_t>(sprite.lotag) - damage);
    sprite.lotag = static_cast<std::int16_t>(health);
    if (health == 0)
    {
        sprite.texture = static_cast<std::int16_t>(KenBuildTiles::GiftBox);
        sprite.status = 12;
        sprite.flags = static_cast<std::uint16_t>(sprite.flags & ~0x0083u);
    } else if (health <= 25)
    {
        sprite.flags = static_cast<std::uint16_t>(sprite.flags | 0x0002u);
    }
    return true;
}

void KenBuildCombatSystem::RunKenBuildTick()
{
    if (fireQueued_)
    {
        FireSelectedWeapon();
        fireQueued_ = false;
    }
    UpdateProjectiles();
    UpdateExplosions();
}

bool KenBuildCombatSystem::ConsumeSelectedAmmo() noexcept
{
    if (!player_) return false;
    switch (selectedWeapon_)
    {
        case KenBuildWeapon::Bomb:
            return player_->ConsumeBomb();
        case KenBuildWeapon::Missile:
            return player_->ConsumeMissile();
        case KenBuildWeapon::Grabber:
            return player_->ConsumeGrabber();
        default:
            return false;
    }
}

void KenBuildCombatSystem::FireSelectedWeapon()
{
    if (!imports_ || !imports_->world || !imports_->sprites || !player_)
        return;

    const KenBuildWeaponDefinition *definition = FindWeapon(selectedWeapon_);
    if (!definition) return;

    BuildWorld &world = *imports_->world;
    const BuildCamera &camera = world.camera;
    if (camera.sector < 0 ||
        static_cast<std::size_t>(camera.sector) >= world.sectors.size())
        return;
    if (!ConsumeSelectedAmmo()) return;

    const std::size_t angle = static_cast<std::size_t>(camera.angle & 2047);
    const std::int32_t sineX = world.sineTable[(angle + 512u) & 2047u];
    const std::int32_t sineY = world.sineTable[angle];
    const std::int32_t vertical = definition->verticalHorizon - camera.horizon;

    BuildSprite projectile;
    projectile.position = camera.position;
    projectile.sector = static_cast<std::int16_t>(camera.sector);
    projectile.status = KenBuildPlayerStatus::Projectile;
    projectile.texture = static_cast<std::int16_t>(definition->projectileTile);
    projectile.flags = definition->projectileFlags;
    projectile.clipDistance = definition->clipDistance;
    projectile.xRepeat = definition->repeat;
    projectile.yRepeat = definition->repeat;
    projectile.angle = static_cast<std::int16_t>(camera.angle & 2047);
    projectile.owner = static_cast<std::int16_t>(player_->GetPlayerSprite());
    projectile.xVelocity = static_cast<std::int16_t>(
        (sineX * definition->velocityNumerator) >> definition->velocityShift);
    projectile.yVelocity = static_cast<std::int16_t>(
        (sineY * definition->velocityNumerator) >> definition->velocityShift);
    projectile.zVelocity = static_cast<std::int16_t>(
        vertical * (1 << definition->verticalVelocityShift));
    projectile.lotag = KenBuildProjectileLifetime;
    projectile.hitag = definition->damage;
    if (imports_->sprites->Create(projectile) < 0)
    {
        switch (selectedWeapon_)
        {
            case KenBuildWeapon::Bomb: player_->AddBombs(1); break;
            case KenBuildWeapon::Missile: player_->AddMissiles(1); break;
            case KenBuildWeapon::Grabber: player_->AddGrabbers(1); break;
            default: break;
        }
        return;
    }

    if (sound_) sound_->PlayLocal(definition->sound, 4096, 192);
}

void KenBuildCombatSystem::UpdateProjectiles()
{
    if (!imports_ || !imports_->world || !imports_->geometry) return;
    BuildWorld &world = *imports_->world;

    for (std::size_t index = 0; index < world.sprites.size(); ++index)
    {
        BuildSprite &sprite = world.sprites[index];
        if (sprite.status != KenBuildPlayerStatus::Projectile) continue;

        const KenBuildWeaponDefinition *definition = nullptr;
        for (const KenBuildWeaponDefinition &candidate : KenBuildWeapons)
        {
            if (candidate.projectileTile == static_cast<std::uint16_t>(sprite.texture))
            {
                definition = &candidate;
                break;
            }
        }
        if (!definition || sprite.sector < 0 ||
            static_cast<std::size_t>(sprite.sector) >= world.sectors.size())
        {
            sprite.status = -1;
            sprite.sector = -1;
            continue;
        }

        const double dx = static_cast<double>(sprite.xVelocity) * KenBuildTicksPerFrame / 4.0;
        const double dy = static_cast<double>(sprite.yVelocity) * KenBuildTicksPerFrame / 4.0;
        const double dz = definition->gravity ? 0.0 :
            static_cast<double>(sprite.zVelocity) * KenBuildTicksPerFrame / 4.0;
        const double travelDistance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (travelDistance > 0.0)
        {
            const BuildVector3 direction{
                dx / travelDistance, dy / travelDistance, dz / travelDistance
            };
            const BuildRayHit hit = imports_->geometry->HitScan(
                sprite.position, sprite.sector, direction, travelDistance, true,
                KenBuildProjectileClipMask);
            if (hit.hit && hit.sprite != sprite.owner)
            {
                sprite.position = hit.position;
                if (hit.sprite >= 0 &&
                    static_cast<std::size_t>(hit.sprite) < world.sprites.size() &&
                    world.sprites[static_cast<std::size_t>(hit.sprite)].texture ==
                        KenBuildTiles::BrownMonster)
                    ApplyDamageToSprite(static_cast<std::size_t>(hit.sprite), sprite.hitag);
                ImpactProjectile(sprite);
                continue;
            }
        }

        const BuildMoveResult moved = imports_->geometry->ClipMove(
            sprite.position, sprite.sector, { dx, dy }, sprite.clipDistance,
            KenBuildProjectileClearance, KenBuildProjectileClearance,
            KenBuildProjectileClipMask);
        sprite.position = moved.position;
        sprite.sector = static_cast<std::int16_t>(moved.sector);
        if (moved.collided || moved.sector < 0)
        {
            ImpactProjectile(sprite);
            continue;
        }

        if (definition->gravity)
        {
            const BuildVerticalRange range = imports_->geometry->GetZRange(
                sprite.position, sprite.sector, sprite.clipDistance,
                KenBuildProjectileClipMask);
            sprite.position.z += static_cast<double>(sprite.zVelocity) *
                KenBuildTicksPerFrame / 4.0;
            sprite.zVelocity = static_cast<std::int16_t>(sprite.zVelocity + 384);
            if (sprite.position.z > range.floorZ - KenBuildProjectileClearance ||
                sprite.position.z < range.ceilingZ + KenBuildProjectileClearance)
                ImpactProjectile(sprite);
        } else
        {
            sprite.position.z += dz;
        }

        if (sprite.status == KenBuildPlayerStatus::Projectile)
        {
            sprite.lotag = static_cast<std::int16_t>(sprite.lotag - KenBuildTicksPerFrame);
            if (sprite.lotag <= 0)
            {
                sprite.status = -1;
                sprite.sector = -1;
            }
        }
    }
}

void KenBuildCombatSystem::UpdateExplosions()
{
    if (!imports_ || !imports_->world) return;
    for (BuildSprite &sprite : imports_->world->sprites)
    {
        if (sprite.status != KenBuildPlayerStatus::Explosion) continue;
        sprite.lotag = static_cast<std::int16_t>(sprite.lotag - KenBuildTicksPerFrame);
        if (sprite.lotag <= 0)
        {
            sprite.status = -1;
            sprite.sector = -1;
        }
    }
}

void KenBuildCombatSystem::ImpactProjectile(BuildSprite &sprite)
{
    const KenBuildWeaponDefinition *definition = nullptr;
    for (const KenBuildWeaponDefinition &candidate : KenBuildWeapons)
    {
        if (candidate.projectileTile == static_cast<std::uint16_t>(sprite.texture))
        {
            definition = &candidate;
            break;
        }
    }
    if (definition && definition->explodesOnImpact)
    {
        sprite.texture = static_cast<std::int16_t>(KenBuildTiles::Explosion);
        sprite.status = KenBuildPlayerStatus::Explosion;
        sprite.flags = 0;
        sprite.xRepeat = 64;
        sprite.yRepeat = 64;
        sprite.xVelocity = 0;
        sprite.yVelocity = 0;
        sprite.zVelocity = 0;
        sprite.lotag = KenBuildExplosionLifetime;
    } else
    {
        sprite.status = -1;
        sprite.sector = -1;
    }
}
