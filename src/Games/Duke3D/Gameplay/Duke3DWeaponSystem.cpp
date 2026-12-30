#include "Duke3DWeaponSystem.h"

#include "Duke3DActorSystem.h"
#include "Duke3DPlayerController.h"
#include "Duke3DDataFile.h"
#include "Duke3DWorldObjectSystem.h"

#include <Assets/BuildAssetManager.h>
#include <Core/BuildWorld.h>
#include <Geometry/BuildGeometry.h>
#include <Geometry/BuildSpriteSystem.h>
#include <Audio/BuildAudio.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace
{
constexpr double FullTurn = 6.28318530717958647692;
constexpr double AngleUnitsPerTurn = 2048.0;
constexpr double AimHeightScale = 0.008;
constexpr double ProjectileStepLimit = 0.1;
constexpr double MineArmingTime = 0.6;
constexpr std::uint8_t PrimaryMouseButton = 1;
constexpr std::uint32_t ProjectileClipMask = 0xffffffffu;
constexpr std::int32_t FreezeBlastTile = 1641;
constexpr std::int32_t MirrorTile = 560;
constexpr double FreezeRaySpeedPerSecond = 644.0 * 30.0;
constexpr double FreezeRayMaximumLifetime = 8.0;
constexpr std::int16_t ProjectileSpriteStatus = 96;
constexpr std::int16_t ImpactSpriteStatus = 97;
constexpr std::uint16_t HiddenSpriteFlag = 0x8000u;
constexpr std::int16_t TransientSpriteExtra = INT16_MIN;
constexpr double ImpactDuration = 0.18;
constexpr std::size_t WeaponCount = static_cast<std::size_t>(Duke3DWeapon::Count);
}

bool Duke3DWeaponSystem::Initialize(const BuildGameImports &imports,
                                    Duke3DPlayerController &player,
                                    Duke3DActorSystem &actors,
                                    Duke3DWorldObjectSystem *worldObjects,
                                     Duke3DSoundBank *sounds)
{
    if (!imports.world || !imports.geometry) return false;

    imports_ = &imports;
    player_ = &player;
    actors_ = &actors;
    worldObjects_ = worldObjects;
    sounds_ = sounds;
    projectiles_.clear();
    impacts_.clear();
    blastRadiusOverrides_.fill(-1.0);
    freezeBounceCount_ = 3;
    freezeHurtsOwner_ = false;
    visuals_.assign(WeaponCount, WeaponVisual{});
    visualOverrides_.fill(false);

    // Standard ART weapon frames are used unless a game data file overrides them.
    static constexpr std::int32_t IdleTiles[] = {
        2521, 2524, 2613, 2536, 2544, 2573, 2556, 2510, 2566, 2548, 2556
    };
    static constexpr std::int32_t FireTiles[] = {
        2521, 2528, 2614, 2537, 2545, 2574, 2557, 2511, 2567, 2549, 2557
    };
    for (std::size_t index = 0; index < visuals_.size(); ++index)
    {
        visuals_[index].idleTile = IdleTiles[index];
        visuals_[index].fireTile = FireTiles[index];
    }
    visuals_[static_cast<std::size_t>(Duke3DWeapon::FreezeRay)].projectileTile =
        FreezeBlastTile;
    visuals_[static_cast<std::size_t>(Duke3DWeapon::FreezeRay)].impactTile = 1630;

    if (!LoadVisualDefinitions())
        return false;

    for (std::size_t index = 0; index < visuals_.size(); ++index)
    {
        WeaponVisual &visual = visuals_[index];
        if (imports.assets)
        {
            const auto hasTile = [&](std::int32_t tile)
            {
                if (tile < 0) return false;
                const BuildTile *asset = imports.assets->GetTile(static_cast<std::size_t>(tile));
                return asset && asset->width > 0 && asset->height > 0 &&
                    static_cast<std::uint64_t>(asset->width) * asset->height == asset->pixels.size();
            };

            const bool hasIdle = visual.idleTile < 0 || hasTile(visual.idleTile);
            const bool hasFire = visual.fireTile < 0 || hasTile(visual.fireTile);
            if (!hasIdle || !hasFire)
            {
                if (visualOverrides_[index])
                {
                    const std::int32_t missingTile = !hasIdle ? visual.idleTile : visual.fireTile;
                    std::cerr << "Duke3D: configured weapon ART tile " << missingTile
                              << " is missing or empty\n";
                    return false;
                }

                std::cerr << "Duke3D: disabling "
                          << GetDefaultFireSound(static_cast<Duke3DWeapon>(index))
                          << " weapon presentation; this ART frame is not present in this edition\n";
                visual.idleTile = -1;
                visual.fireTile = -1;
                visual.projectileTile = -1;
                visual.impactTile = -1;
                continue;
            }

            if (visual.idleTile < 0)
                continue;

            if (visual.projectileTile >= 0 && !hasTile(visual.projectileTile))
            {
                std::cerr << "Duke3D: configured projectile ART tile "
                          << visual.projectileTile << " is missing or empty\n";
                return false;
            }
            if (visual.impactTile >= 0 && !hasTile(visual.impactTile))
            {
                std::cerr << "Duke3D: configured impact ART tile "
                          << visual.impactTile << " is missing or empty\n";
                return false;
            }
        }

        if (visual.idleTile >= 0 && sounds_)
        {
            const char *defaultSound = GetDefaultFireSound(static_cast<Duke3DWeapon>(index));
            const std::string soundName = visual.fireSound.empty()
                ? defaultSound : visual.fireSound;
            if (!sounds_->HasSound(soundName))
            {
                if (visualOverrides_[index])
                {
                    std::cerr << "Duke3D: configured weapon sound alias '"
                              << soundName << "' is missing\n";
                    return false;
                }

                std::cerr << "Duke3D: disabling " << soundName
                          << " weapon presentation; this sound is not available in this edition\n";
                visual.idleTile = -1;
                visual.fireTile = -1;
                visual.projectileTile = -1;
                visual.impactTile = -1;
            }
        }
    }
    fireCooldown_ = 0.0;
    fireAnimationRemaining_ = 0.0;
    switchRemaining_ = 0.0;
    pendingWeapon_ = Duke3DWeapon::Count;
    state_ = Duke3DWeaponState::Ready;
    fireHeld_ = false;
    fireRequested_ = false;
    return true;
}

void Duke3DWeaponSystem::SetStartupBlastRadii(
    const std::array<std::int32_t, 7> &radii) noexcept
{
    blastRadiusOverrides_.fill(-1.0);
    blastRadiusOverrides_[static_cast<std::size_t>(Duke3DWeapon::RPG)] = radii[0];
    blastRadiusOverrides_[static_cast<std::size_t>(Duke3DWeapon::PipeBomb)] = radii[1];
    blastRadiusOverrides_[static_cast<std::size_t>(Duke3DWeapon::TripMine)] = radii[3];
    blastRadiusOverrides_[static_cast<std::size_t>(Duke3DWeapon::Devastator)] = radii[6];
}

void Duke3DWeaponSystem::SetStartupFreezeOptions(
    std::int32_t bounceCount, bool hurtsOwner) noexcept
{
    freezeBounceCount_ = std::clamp(bounceCount, 0, 32);
    freezeHurtsOwner_ = hurtsOwner;
}

void Duke3DWeaponSystem::Shutdown() noexcept
{
    ResetTransientState();
    freezeBounceCount_ = 3;
    freezeHurtsOwner_ = false;
    imports_ = nullptr;
    player_ = nullptr;
    actors_ = nullptr;
    worldObjects_ = nullptr;
    sounds_ = nullptr;
    visuals_.clear();
    fireCooldown_ = 0.0;
    fireAnimationRemaining_ = 0.0;
    switchRemaining_ = 0.0;
    pendingWeapon_ = Duke3DWeapon::Count;
    state_ = Duke3DWeaponState::Ready;
    fireHeld_ = false;
    fireRequested_ = false;
}

void Duke3DWeaponSystem::HandleInput(const BuildInputEvent &event) noexcept
{
    if (!imports_ || !player_) return;

    if (event.type == BuildInputEventType::MouseButtonDown &&
        event.mouseButton == PrimaryMouseButton)
    {
        holstered_ = false;
        fireHeld_ = true;
        fireRequested_ = true;
    } else if (event.type == BuildInputEventType::MouseButtonUp &&
               event.mouseButton == PrimaryMouseButton)
    {
        fireHeld_ = false;
    } else if (event.type == BuildInputEventType::KeyDown && !event.repeat)
    {
        Duke3DWeapon weapon;
        if (GetWeaponForKey(event.key, weapon))
            RequestWeapon(weapon);
    } else if (event.type == BuildInputEventType::MouseWheel && event.wheelY != 0)
    {
        Duke3DPlayerState &state = player_->GetMutableState();
        const int direction = event.wheelY > 0 ? 1 : -1;
        const int count = static_cast<int>(Duke3DWeapon::Count);
        int current = static_cast<int>(state.GetCurrentWeapon());
        for (int attempt = 0; attempt < count; ++attempt)
        {
            current = (current + direction + count) % count;
            const Duke3DWeapon candidate = static_cast<Duke3DWeapon>(current);
            const std::size_t candidateIndex = static_cast<std::size_t>(candidate);
            if (IsWeaponSupported(candidate) && state.OwnsWeapon(candidate) &&
                candidateIndex < visuals_.size() && visuals_[candidateIndex].idleTile >= 0)
            {
                RequestWeapon(candidate);
                break;
            }
        }
    }
}

void Duke3DWeaponSystem::FixedUpdate(double deltaSeconds)
{
    if (!imports_ || !player_ || !actors_ || deltaSeconds <= 0.0) return;

    const double step = std::clamp(deltaSeconds, 0.0, ProjectileStepLimit);
    fireCooldown_ = std::max(0.0, fireCooldown_ - step);
    fireAnimationRemaining_ = std::max(0.0, fireAnimationRemaining_ - step);
    switchRemaining_ = std::max(0.0, switchRemaining_ - step);
    UpdateProjectiles(step);
    if (player_->ConsumeQuickKickAttack())
    {
        const WeaponProfile kickProfile = GetProfile(Duke3DWeapon::Kick);
        if (kickProfile.supported)
        {
            PlaySound(GetDefaultFireSound(Duke3DWeapon::Kick));
            FireHitscan(kickProfile);
        }
    }

    if (state_ == Duke3DWeaponState::Switching)
    {
        if (switchRemaining_ <= 0.0)
        {
            if (pendingWeapon_ != Duke3DWeapon::Count)
                player_->GetMutableState().SelectWeapon(pendingWeapon_);
            pendingWeapon_ = Duke3DWeapon::Count;
            state_ = Duke3DWeaponState::Ready;
        }
        fireRequested_ = false;
        return;
    }

    if (state_ == Duke3DWeaponState::Firing && fireAnimationRemaining_ <= 0.0)
        state_ = fireCooldown_ > 0.0 ? Duke3DWeaponState::Cooldown : Duke3DWeaponState::Ready;
    else if (state_ == Duke3DWeaponState::Cooldown && fireCooldown_ <= 0.0)
        state_ = Duke3DWeaponState::Ready;

    if ((fireHeld_ || fireRequested_) && fireCooldown_ <= 0.0 &&
        state_ != Duke3DWeaponState::Switching)
        FireCurrentWeapon();

    fireRequested_ = false;
}

void Duke3DWeaponSystem::ResetTransientState() noexcept
{
    if (player_) player_->CancelQuickKick();
    for (const Projectile &projectile : projectiles_)
        HideProjectileSprite(projectile.spriteIndex);
    for (const Projectile &impact : impacts_)
        HideProjectileSprite(impact.spriteIndex);
    projectiles_.clear();
    impacts_.clear();
    fireCooldown_ = 0.0;
    fireAnimationRemaining_ = 0.0;
    switchRemaining_ = 0.0;
    pendingWeapon_ = Duke3DWeapon::Count;
    state_ = Duke3DWeaponState::Ready;
    fireHeld_ = false;
    fireRequested_ = false;
    holstered_ = false;
}

void Duke3DWeaponSystem::ClearFireInput() noexcept
{
    fireHeld_ = false;
    fireRequested_ = false;
}

void Duke3DWeaponSystem::SelectDmoWeapon(Duke3DWeapon weapon) noexcept
{
    if (!player_ || !IsWeaponSupported(weapon) ||
        !player_->GetState().OwnsWeapon(weapon))
        return;
    RequestWeapon(weapon);
}

void Duke3DWeaponSystem::ToggleHolster() noexcept
{
    holstered_ = !holstered_;
    if (holstered_) ClearFireInput();
}

bool Duke3DWeaponSystem::IsHolstered() const noexcept
{
    return holstered_;
}

void Duke3DWeaponSystem::QuickKick()
{
    if (!player_ || !imports_) return;
    holstered_ = false;
    fireHeld_ = false;
    fireRequested_ = false;
    player_->StartQuickKick();
}

bool Duke3DWeaponSystem::IsFiring() const noexcept
{
    return state_ == Duke3DWeaponState::Firing || fireHeld_ || fireRequested_;
}

Duke3DWeaponState Duke3DWeaponSystem::GetState() const noexcept
{
    return state_;
}

float Duke3DWeaponSystem::GetSwitchProgress() const noexcept
{
    if (switchDuration_ <= 0.0 || state_ != Duke3DWeaponState::Switching) return 1.0f;
    return static_cast<float>(std::clamp(1.0 - switchRemaining_ / switchDuration_, 0.0, 1.0));
}

std::int32_t Duke3DWeaponSystem::GetHudTile() const noexcept
{
    if (holstered_ || !player_ || visuals_.size() != WeaponCount) return -1;
    const std::size_t index = static_cast<std::size_t>(player_->GetState().GetCurrentWeapon());
    if (index >= visuals_.size()) return -1;
    const WeaponVisual &visual = visuals_[index];
    return state_ == Duke3DWeaponState::Firing && visual.fireTile >= 0
        ? visual.fireTile : visual.idleTile;
}

float Duke3DWeaponSystem::GetHudRecoil() const noexcept
{
    if (fireAnimationDuration_ <= 0.0 || fireAnimationRemaining_ <= 0.0) return 0.0f;
    const double amount = fireAnimationRemaining_ / fireAnimationDuration_;
    return static_cast<float>(std::clamp(amount, 0.0, 1.0));
}

std::size_t Duke3DWeaponSystem::GetActiveProjectileCount() const noexcept
{
    return static_cast<std::size_t>(std::count_if(projectiles_.begin(), projectiles_.end(),
        [](const Projectile &projectile) { return projectile.active; }));
}

std::size_t Duke3DWeaponSystem::GetActiveMineCount() const noexcept
{
    return static_cast<std::size_t>(std::count_if(projectiles_.begin(), projectiles_.end(),
        [](const Projectile &projectile) {
            return projectile.active && projectile.proximityMine;
        }));
}

bool Duke3DWeaponSystem::IsWeaponSupported(Duke3DWeapon weapon) noexcept
{
    return GetProfile(weapon).supported;
}

const char *Duke3DWeaponSystem::GetDefaultFireSound(Duke3DWeapon weapon) noexcept
{
    switch (weapon)
    {
    case Duke3DWeapon::Kick: return "kick_fire";
    case Duke3DWeapon::Pistol: return "pistol_fire";
    case Duke3DWeapon::Shotgun: return "shotgun_fire";
    case Duke3DWeapon::Chaingun: return "chaingun_fire";
    case Duke3DWeapon::RPG: return "rpg_fire";
    case Duke3DWeapon::PipeBomb: return "pipebomb_throw";
    case Duke3DWeapon::Shrinker: return "shrinker_fire";
    case Duke3DWeapon::Devastator: return "devastator_fire";
    case Duke3DWeapon::TripMine: return "tripmine_place";
    case Duke3DWeapon::FreezeRay: return "freeze_fire";
    case Duke3DWeapon::Expander: return "expander_fire";
    default: return "weapon_fire";
    }
}

bool Duke3DWeaponSystem::ParseWeaponName(const std::string &name,
                                         Duke3DWeapon &weapon) noexcept
{
    std::string value = name;
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    static constexpr const char *names[] = {
        "kick", "pistol", "shotgun", "chaingun", "rpg", "pipebomb",
        "shrinker", "devastator", "tripmine", "freezeray", "expander"
    };
    for (std::size_t index = 0; index < WeaponCount; ++index)
    {
        if (value == names[index])
        {
            weapon = static_cast<Duke3DWeapon>(index);
            return true;
        }
    }
    return false;
}

bool Duke3DWeaponSystem::LoadVisualDefinitions()
{
    if (!imports_) return false;
    std::string definitionText;
    if (!Duke3DReadTextFile(*imports_, "DUKE3D.WEAPONS", definitionText))
        return true;

    std::istringstream input(definitionText);
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line))
    {
        ++lineNumber;
        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) line.erase(comment);
        std::istringstream row(line);
        std::string weaponName;
        if (!(row >> weaponName)) continue;

        Duke3DWeapon weapon;
        WeaponVisual visual;
        if (!ParseWeaponName(weaponName, weapon) ||
            !(row >> visual.idleTile >> visual.fireTile >> visual.projectileTile >> visual.impactTile))
        {
            std::cerr << "Duke3D: invalid weapon visual at line " << lineNumber << '\n';
            continue;
        }
        row >> visual.fireSound;
        const auto validTile = [](std::int32_t tile)
        {
            return tile >= -1 && tile <= INT16_MAX;
        };
        if (!validTile(visual.idleTile) || !validTile(visual.fireTile) ||
            !validTile(visual.projectileTile) || !validTile(visual.impactTile))
        {
            std::cerr << "Duke3D: ignored out-of-range weapon tile at line "
                      << lineNumber << '\n';
            continue;
        }
        const std::size_t index = static_cast<std::size_t>(weapon);
        visuals_[index] = std::move(visual);
        visualOverrides_[index] = true;
    }
    return true;
}

std::int32_t Duke3DWeaponSystem::GetProjectileTile(Duke3DWeapon weapon) const noexcept
{
    const std::size_t index = static_cast<std::size_t>(weapon);
    return index < visuals_.size() ? visuals_[index].projectileTile : -1;
}

std::int32_t Duke3DWeaponSystem::GetImpactTile(Duke3DWeapon weapon) const noexcept
{
    const std::size_t index = static_cast<std::size_t>(weapon);
    return index < visuals_.size() ? visuals_[index].impactTile : -1;
}

Duke3DWeaponSystem::WeaponProfile Duke3DWeaponSystem::GetProfile(
    Duke3DWeapon weapon) noexcept
{
    WeaponProfile profile;
    switch (weapon)
    {
    case Duke3DWeapon::Kick:
        profile.damage = 12;
        profile.weaponSourceTile = 2521;
        profile.fireInterval = 0.45;
        profile.range = 160.0;
        profile.supported = true;
        break;
    case Duke3DWeapon::Pistol:
        profile.weaponSourceTile = 2595;
        profile.ammo = Duke3DAmmo::Bullets;
        profile.ammoCost = 1;
        profile.damage = 20;
        profile.fireInterval = 0.32;
        profile.range = 8192.0;
        profile.supported = true;
        break;
    case Duke3DWeapon::Shotgun:
        profile.weaponSourceTile = 2595;
        profile.ammo = Duke3DAmmo::Shells;
        profile.ammoCost = 1;
        profile.damage = 8;
        profile.pelletCount = 7;
        profile.fireInterval = 0.85;
        profile.range = 4096.0;
        profile.supported = true;
        break;
    case Duke3DWeapon::Chaingun:
        profile.weaponSourceTile = 2595;
        profile.ammo = Duke3DAmmo::Bullets;
        profile.ammoCost = 1;
        profile.damage = 10;
        profile.fireInterval = 0.11;
        profile.range = 8192.0;
        profile.supported = true;
        break;
    case Duke3DWeapon::RPG:
        profile.weaponSourceTile = 2605;
        profile.ammo = Duke3DAmmo::Rockets;
        profile.ammoCost = 1;
        profile.damage = 100;
        profile.fireInterval = 0.9;
        profile.projectileSpeed = 3200.0;
        profile.explosionRadius = 512.0;
        profile.projectile = true;
        profile.supported = true;
        break;
    case Duke3DWeapon::PipeBomb:
        profile.weaponSourceTile = 1670;
        profile.ammo = Duke3DAmmo::PipeBombs;
        profile.ammoCost = 1;
        profile.damage = 120;
        profile.fireInterval = 0.65;
        profile.projectileSpeed = 1500.0;
        profile.projectileGravity = 1800.0;
        profile.explosionRadius = 640.0;
        profile.projectileFuse = 2.5;
        profile.projectile = true;
        profile.supported = true;
        break;
    case Duke3DWeapon::Shrinker:
        profile.weaponSourceTile = 1646;
        profile.ammo = Duke3DAmmo::ShrinkerCells;
        profile.ammoCost = 1;
        profile.damage = 4;
        profile.fireInterval = 0.22;
        profile.range = 6144.0;
        profile.effect = Duke3DActorEffect::Shrunk;
        profile.effectDuration = 5.0;
        profile.supported = true;
        break;
    case Duke3DWeapon::Devastator:
        profile.weaponSourceTile = 1642;
        profile.ammo = Duke3DAmmo::DevastatorRounds;
        profile.ammoCost = 2;
        profile.damage = 60;
        profile.fireInterval = 0.75;
        profile.projectileSpeed = 2800.0;
        profile.explosionRadius = 360.0;
        profile.projectileCount = 2;
        profile.projectile = true;
        profile.supported = true;
        break;
    case Duke3DWeapon::TripMine:
        profile.weaponSourceTile = 1670;
        profile.ammo = Duke3DAmmo::TripMines;
        profile.ammoCost = 1;
        profile.damage = 150;
        profile.fireInterval = 0.6;
        profile.explosionRadius = 520.0;
        profile.projectileFuse = 30.0;
        profile.mineTriggerRadius = 240.0;
        profile.proximityMine = true;
        profile.projectile = true;
        profile.supported = true;
        break;
    case Duke3DWeapon::FreezeRay:
        profile.weaponSourceTile = FreezeBlastTile;
        profile.ammo = Duke3DAmmo::FreezerCells;
        profile.ammoCost = 1;
        profile.damage = 5;
        profile.fireInterval = 0.15;
        profile.projectileSpeed = FreezeRaySpeedPerSecond;
        profile.effect = Duke3DActorEffect::Frozen;
        profile.effectDuration = 3.0;
        profile.projectile = true;
        profile.supported = true;
        break;
    case Duke3DWeapon::Expander:
        profile.weaponSourceTile = 1360;
        profile.ammo = Duke3DAmmo::ExpanderCells;
        profile.ammoCost = 1;
        profile.damage = 8;
        profile.fireInterval = 0.25;
        profile.range = 6144.0;
        profile.effect = Duke3DActorEffect::Expanded;
        profile.effectDuration = 6.0;
        profile.supported = true;
        break;
    case Duke3DWeapon::Count:
    default:
        break;
    }
    return profile;
}

bool Duke3DWeaponSystem::GetWeaponForKey(BuildKey key,
                                         Duke3DWeapon &weapon) noexcept
{
    switch (key)
    {
    case BuildKey::Digit1: weapon = Duke3DWeapon::Kick; return true;
    case BuildKey::Digit2: weapon = Duke3DWeapon::Pistol; return true;
    case BuildKey::Digit3: weapon = Duke3DWeapon::Shotgun; return true;
    case BuildKey::Digit4: weapon = Duke3DWeapon::Chaingun; return true;
    case BuildKey::Digit5: weapon = Duke3DWeapon::RPG; return true;
    case BuildKey::Digit6: weapon = Duke3DWeapon::PipeBomb; return true;
    case BuildKey::Digit7: weapon = Duke3DWeapon::Shrinker; return true;
    case BuildKey::Digit8: weapon = Duke3DWeapon::Devastator; return true;
    case BuildKey::Digit9: weapon = Duke3DWeapon::TripMine; return true;
    case BuildKey::Digit0: weapon = Duke3DWeapon::FreezeRay; return true;
    case BuildKey::Minus: weapon = Duke3DWeapon::Expander; return true;
    default: return false;
    }
}

void Duke3DWeaponSystem::RequestWeapon(Duke3DWeapon weapon) noexcept
{
    const std::size_t index = static_cast<std::size_t>(weapon);
    if (!player_ || index >= visuals_.size() || !IsWeaponSupported(weapon) ||
        visuals_[index].idleTile < 0 || !player_->GetState().OwnsWeapon(weapon) ||
        weapon == player_->GetState().GetCurrentWeapon() ||
        state_ == Duke3DWeaponState::Switching)
        return;

    pendingWeapon_ = weapon;
    holstered_ = false;
    switchRemaining_ = switchDuration_;
    fireHeld_ = false;
    fireRequested_ = false;
    fireAnimationRemaining_ = 0.0;
    state_ = Duke3DWeaponState::Switching;
}

BuildVector3 Duke3DWeaponSystem::GetAimDirection(std::int32_t angleOffset,
                                                  double verticalOffset) const noexcept
{
    const BuildCamera &camera = imports_->world->camera;
    const double angle = static_cast<double>((camera.angle + angleOffset) & 2047) *
        (FullTurn / AngleUnitsPerTurn);
    BuildVector3 direction{
        std::cos(angle),
        std::sin(angle),
        -(static_cast<double>(camera.horizon - 100) * AimHeightScale + verticalOffset)
    };

    const double length = std::sqrt(direction.x * direction.x +
        direction.y * direction.y + direction.z * direction.z);
    if (length > 0.0)
    {
        direction.x /= length;
        direction.y /= length;
        direction.z /= length;
    }
    return direction;
}

bool Duke3DWeaponSystem::FireCurrentWeapon()
{
    const Duke3DWeapon weapon = player_->GetState().GetCurrentWeapon();
    WeaponProfile profile = GetProfile(weapon);
    const std::size_t visualIndex = static_cast<std::size_t>(weapon);
    if (visualIndex < blastRadiusOverrides_.size() &&
        blastRadiusOverrides_[visualIndex] >= 0.0)
        profile.explosionRadius = blastRadiusOverrides_[visualIndex];
    if (!profile.supported || visualIndex >= visuals_.size() ||
        visuals_[visualIndex].idleTile < 0)
        return false;

    Duke3DPlayerState &state = player_->GetMutableState();
    if (profile.ammoCost > 0 && !state.SpendAmmo(profile.ammo, profile.ammoCost))
    {
        fireCooldown_ = 0.12;
        return false;
    }

    fireCooldown_ = profile.fireInterval;
    fireAnimationDuration_ = std::min(0.22, std::max(0.08, profile.fireInterval * 0.45));
    fireAnimationRemaining_ = fireAnimationDuration_;
    state_ = Duke3DWeaponState::Firing;

    const WeaponVisual *visual = &visuals_[visualIndex];
    const std::string soundName = visual && !visual->fireSound.empty()
        ? visual->fireSound : GetDefaultFireSound(weapon);
    PlaySound(soundName);

    if (profile.projectile)
    {
        for (std::int32_t index = 0; index < profile.projectileCount; ++index)
        {
            const std::int32_t spread = profile.projectileCount > 1
                ? (index == 0 ? -18 : 18) : 0;
            LaunchProjectile(profile, spread, GetProjectileTile(weapon), GetImpactTile(weapon));
        }
    } else
    {
        FireHitscan(profile);
    }
    return true;
}

void Duke3DWeaponSystem::FireHitscan(const WeaponProfile &profile)
{
    const BuildCamera &camera = imports_->world->camera;
    static constexpr std::int32_t spreadOffsets[] = { 0, -26, 26, -52, 52, -78, 78 };

    for (std::int32_t pellet = 0; pellet < profile.pelletCount; ++pellet)
    {
        const std::int32_t offset = profile.pelletCount > 1
            ? spreadOffsets[pellet % (sizeof(spreadOffsets) / sizeof(spreadOffsets[0]))] : 0;
        const double verticalSpread = profile.pelletCount > 1
            ? static_cast<double>((pellet % 3) - 1) * 0.015 : 0.0;
        const BuildVector3 direction = GetAimDirection(offset, verticalSpread);
        const BuildRayHit hit = imports_->geometry->HitScan(
            camera.position, camera.sector, direction, profile.range, true,
            ProjectileClipMask);
        if (!hit.hit) continue;
        PlaySound("bullet_impact", &hit.position, hit.sector);
        if (worldObjects_ && hit.type == BuildRayHit::Type::Wall)
        {
            const std::int32_t ownerSpriteIndex = player_->GetPlayerSpriteIndex();
            const BuildSprite *sourceSprite = ownerSpriteIndex >= 0
                ? imports_->sprites->Get(static_cast<std::size_t>(ownerSpriteIndex))
                : nullptr;
            const std::int32_t sourceAngle = imports_->geometry->GetAngle(
                static_cast<std::int32_t>(std::lround(direction.x * 65536.0)),
                static_cast<std::int32_t>(std::lround(direction.y * 65536.0)));
            (void)worldObjects_->ApplyWallImpact(
                hit.wall, hit.position, hit.sector, sourceAngle,
                sourceSprite ? sourceSprite->position.z : camera.position.z,
                ownerSpriteIndex);
            continue;
        }
        if (worldObjects_ && hit.type == BuildRayHit::Type::Ceiling)
        {
            (void)worldObjects_->ApplyCeilingImpact(
                hit.sector, player_->GetPlayerSpriteIndex());
            continue;
        }
        if (hit.type != BuildRayHit::Type::Sprite || hit.sprite < 0)
            continue;

        const std::size_t spriteIndex = static_cast<std::size_t>(hit.sprite);
        if (profile.effect != Duke3DActorEffect::None)
            actors_->ApplyEffect(spriteIndex, profile.effect, profile.effectDuration);
        if (profile.damage > 0 &&
            !actors_->ApplyDamage(spriteIndex, profile.damage, true,
                                  profile.weaponSourceTile) && worldObjects_)
            worldObjects_->ApplyDamage(spriteIndex, profile.damage);
    }
}

void Duke3DWeaponSystem::LaunchProjectile(const WeaponProfile &profile,
                                          std::int32_t angleOffset,
                                          std::int32_t projectileTile,
                                          std::int32_t impactTile)
{
    const BuildCamera &camera = imports_->world->camera;
    const BuildVector3 direction = GetAimDirection(angleOffset);

    Projectile projectile;
    projectile.position = camera.position;
    projectile.velocity = {
        direction.x * profile.projectileSpeed,
        direction.y * profile.projectileSpeed,
        direction.z * profile.projectileSpeed
    };
    projectile.sector = camera.sector;
    projectile.damage = profile.damage;
    projectile.explosionRadius = profile.explosionRadius;
    projectile.gravity = profile.projectileGravity;
    projectile.fuse = profile.projectileFuse;
    projectile.triggerRadius = profile.mineTriggerRadius;
    projectile.proximityMine = profile.proximityMine;
    projectile.impactTile = impactTile;
    projectile.weaponSourceTile = profile.weaponSourceTile;
    projectile.freezeRay = profile.weaponSourceTile == FreezeBlastTile;
    if (projectile.freezeRay)
    {
        projectile.ownerSpriteIndex = player_->GetPlayerSpriteIndex();
        projectile.freezeBouncesRemaining = freezeBounceCount_;
        projectile.freezeEnergy = 16;
        // PLAYER.C spawns FREEZEBLAST a little in front of Duke and one
        // BUILD unit (256 Z units) above the weapon origin.
        projectile.position.x += direction.x * 36.0;
        projectile.position.y += direction.y * 36.0;
        projectile.position.z -= 256.0;
    }

    if (projectile.proximityMine)
    {
        projectile.position.x += direction.x * 192.0;
        projectile.position.y += direction.y * 192.0;
        projectile.position.z += direction.z * 192.0;
        const std::int32_t targetSector = imports_->geometry->FindSector(
            { projectile.position.x, projectile.position.y }, projectile.sector);
        if (targetSector >= 0) projectile.sector = targetSector;
    }
    if (projectileTile >= 0)
        projectile.spriteIndex = AcquireProjectileSprite(projectileTile,
            projectile.position, projectile.sector);
    projectiles_.push_back(projectile);
}

void Duke3DWeaponSystem::UpdateProjectiles(double deltaSeconds)
{
    for (Projectile &projectile : projectiles_)
    {
        if (!projectile.active) continue;

        projectile.age += deltaSeconds;
        if (projectile.freezeRay &&
            (projectile.freezeBouncesRemaining < 1 ||
             projectile.freezeEnergy < 2 ||
             projectile.age >= FreezeRayMaximumLifetime))
        {
            ShowImpact(projectile, projectile.position, projectile.sector);
            projectile.active = false;
            continue;
        }
        if (projectile.proximityMine)
        {
            const bool expired = projectile.fuse > 0.0 && projectile.age >= projectile.fuse;
            const bool triggered = projectile.age >= MineArmingTime &&
                actors_->HasLivingActorWithinRadius(projectile.position,
                    projectile.sector, projectile.triggerRadius);
            if (expired || triggered)
            {
                Explode(projectile);
                ShowImpact(projectile, projectile.position, projectile.sector);
                projectile.active = false;
            }
            continue;
        }

        if (projectile.fuse > 0.0 && projectile.age >= projectile.fuse)
        {
            Explode(projectile);
            ShowImpact(projectile, projectile.position, projectile.sector);
            projectile.active = false;
            continue;
        }

        // A thrown explosive follows a simple falling arc.
        projectile.velocity.z += projectile.gravity * deltaSeconds;
        const BuildVector3 movement{
            projectile.velocity.x * deltaSeconds,
            projectile.velocity.y * deltaSeconds,
            projectile.velocity.z * deltaSeconds
        };
        const double distance = std::sqrt(movement.x * movement.x +
            movement.y * movement.y + movement.z * movement.z);
        if (distance <= 0.001) continue;

        const BuildVector3 direction{
            movement.x / distance,
            movement.y / distance,
            movement.z / distance
        };
        // checkhit() ignores the owner sprite when freezerhurtowner is zero.
        // The first-person player sprite normally has no ART tile, so when the
        // option is enabled, synthesize its collision from the player's body
        // bounds rather than relying on a renderable sprite.
        const std::int32_t ignoredOwner = projectile.freezeRay && !freezeHurtsOwner_
            ? projectile.ownerSpriteIndex : -1;
        BuildRayHit hit = imports_->geometry->HitScan(
            projectile.position, projectile.sector, direction, distance, true,
            ProjectileClipMask, ignoredOwner);
        if (projectile.freezeRay && freezeHurtsOwner_ &&
            projectile.ownerSpriteIndex >= 0 && movement.x * movement.x +
                movement.y * movement.y > 0.001)
        {
            const BuildSprite *owner = imports_->sprites->Get(
                static_cast<std::size_t>(projectile.ownerSpriteIndex));
            if (owner && owner->sector >= 0)
            {
                const double segmentLengthSquared =
                    movement.x * movement.x + movement.y * movement.y;
                const double ownerAlong = (
                    (owner->position.x - projectile.position.x) * movement.x +
                    (owner->position.y - projectile.position.y) * movement.y) /
                    segmentLengthSquared;
                if (ownerAlong >= 0.0 && ownerAlong <= 1.0)
                {
                    const BuildVector3 ownerClosest{
                        projectile.position.x + movement.x * ownerAlong,
                        projectile.position.y + movement.y * ownerAlong,
                        projectile.position.z + movement.z * ownerAlong
                    };
                    const double offsetX = ownerClosest.x - owner->position.x;
                    const double offsetY = ownerClosest.y - owner->position.y;
                    const double ownerRadius = std::max(
                        64.0, static_cast<double>(owner->clipDistance) * 4.0);
                    constexpr double PlayerSpriteHeight = 66.0 * 256.0;
                    const bool withinBodyHeight =
                        ownerClosest.z >= owner->position.z - PlayerSpriteHeight &&
                        ownerClosest.z <= owner->position.z;
                    const double ownerDistance = ownerAlong * distance;
                    if (offsetX * offsetX + offsetY * offsetY <=
                            ownerRadius * ownerRadius &&
                        withinBodyHeight &&
                        (!hit.hit || ownerDistance < hit.distance))
                    {
                        hit.hit = true;
                        hit.distance = ownerDistance;
                        hit.position = ownerClosest;
                        hit.sector = owner->sector;
                        hit.wall = -1;
                        hit.sprite = projectile.ownerSpriteIndex;
                        hit.type = BuildRayHit::Type::Sprite;
                    }
                }
            }
        }
        if (hit.hit)
        {
            projectile.position = hit.position;
            projectile.sector = hit.sector;
            if (projectile.freezeRay)
            {
                const auto syncProjectileSprite = [this, &projectile]()
                {
                    if (projectile.spriteIndex < 0 || !imports_ || !imports_->sprites)
                        return;
                    BuildSprite *sprite = imports_->sprites->Get(
                        static_cast<std::size_t>(projectile.spriteIndex));
                    if (sprite)
                    {
                        sprite->position = projectile.position;
                        sprite->sector = static_cast<std::int16_t>(projectile.sector);
                    }
                };

                if (hit.type == BuildRayHit::Type::Sprite && hit.sprite >= 0)
                {
                    const std::size_t spriteIndex = static_cast<std::size_t>(hit.sprite);
                    if (static_cast<std::int32_t>(spriteIndex) ==
                        projectile.ownerSpriteIndex)
                    {
                        player_->Damage(projectile.damage);
                        ShowImpact(projectile, hit.position, hit.sector);
                        projectile.active = false;
                        continue;
                    }

                    const BuildSprite *target = imports_->sprites->Get(spriteIndex);
                    if (target && target->palette == 1 &&
                        actors_->IsBadGuy(spriteIndex))
                    {
                        ShowImpact(projectile, hit.position, hit.sector);
                        projectile.active = false;
                        continue;
                    }

                    if (actors_->IsActor(spriteIndex))
                    {
                        actors_->ApplyEffect(spriteIndex, Duke3DActorEffect::Frozen, 3.0);
                        (void)actors_->ApplyDamage(spriteIndex, projectile.damage, true,
                                                   projectile.weaponSourceTile);
                    } else if (worldObjects_)
                        worldObjects_->ApplyDamage(spriteIndex, projectile.damage);

                    ShowImpact(projectile, hit.position, hit.sector);
                    projectile.active = false;
                    continue;
                }

                if (hit.type == BuildRayHit::Type::Wall &&
                    hit.wall >= 0 &&
                    static_cast<std::size_t>(hit.wall) < imports_->world->walls.size())
                {
                    const BuildWall &wall =
                        imports_->world->walls[static_cast<std::size_t>(hit.wall)];
                    if (wall.point2 >= imports_->world->walls.size())
                    {
                        ShowImpact(projectile, hit.position, hit.sector);
                        projectile.active = false;
                        continue;
                    }
                    const BuildWall &end =
                        imports_->world->walls[static_cast<std::size_t>(wall.point2)];
                    const double tangentX = static_cast<double>(end.x - wall.x);
                    const double tangentY = static_cast<double>(end.y - wall.y);
                    const double tangentLength =
                        std::sqrt(tangentX * tangentX + tangentY * tangentY);
                    if (tangentLength <= 0.001)
                    {
                        ShowImpact(projectile, hit.position, hit.sector);
                        projectile.active = false;
                        continue;
                    }

                    const double unitX = tangentX / tangentLength;
                    const double unitY = tangentY / tangentLength;
                    const double alongWall =
                        projectile.velocity.x * unitX + projectile.velocity.y * unitY;
                    projectile.velocity.x = 2.0 * alongWall * unitX -
                        projectile.velocity.x;
                    projectile.velocity.y = 2.0 * alongWall * unitY -
                        projectile.velocity.y;

                    const bool mirror = wall.texture == MirrorTile ||
                        wall.overTexture == MirrorTile;
                    if (!mirror)
                    {
                        --projectile.freezeBouncesRemaining;
                        projectile.freezeEnergy >>= 1;
                        projectile.damage = std::max(1, projectile.damage >> 1);
                    }

                    const double reflectedLength = std::sqrt(
                        projectile.velocity.x * projectile.velocity.x +
                        projectile.velocity.y * projectile.velocity.y +
                        projectile.velocity.z * projectile.velocity.z);
                    if (reflectedLength <= 0.001)
                    {
                        ShowImpact(projectile, hit.position, hit.sector);
                        projectile.active = false;
                        continue;
                    }
                    projectile.position.x = hit.position.x +
                        (projectile.velocity.x / reflectedLength) * 2.0;
                    projectile.position.y = hit.position.y +
                        (projectile.velocity.y / reflectedLength) * 2.0;
                    projectile.position.z = hit.position.z +
                        (projectile.velocity.z / reflectedLength) * 2.0;
                    syncProjectileSprite();
                    continue;
                }

                if (hit.type == BuildRayHit::Type::Ceiling ||
                    hit.type == BuildRayHit::Type::Floor)
                {
                    if (hit.type == BuildRayHit::Type::Ceiling &&
                        hit.sector >= 0 &&
                        static_cast<std::size_t>(hit.sector) <
                            imports_->world->sectors.size())
                    {
                        const BuildSector &sector = imports_->world->sectors[
                            static_cast<std::size_t>(hit.sector)];
                        if ((sector.ceilingFlags & 1u) != 0 &&
                            sector.ceilingPalette == 0)
                        {
                            // The original kills a FREEZEBLAST on an
                            // unpaletted parallax ceiling without a star.
                            HideProjectileSprite(projectile.spriteIndex);
                            projectile.spriteIndex = -1;
                            projectile.active = false;
                            continue;
                        }
                    }

                    projectile.velocity.z = -projectile.velocity.z;
                    --projectile.freezeBouncesRemaining;
                    projectile.freezeEnergy >>= 1;
                    projectile.damage = std::max(1, projectile.damage >> 1);
                    if (projectile.spriteIndex >= 0)
                    {
                        BuildSprite *sprite = imports_->sprites->Get(
                            static_cast<std::size_t>(projectile.spriteIndex));
                        if (sprite)
                        {
                            sprite->xRepeat = static_cast<std::uint8_t>(
                                std::max(8, static_cast<int>(sprite->xRepeat) - 2));
                            sprite->yRepeat = static_cast<std::uint8_t>(
                                std::max(8, static_cast<int>(sprite->yRepeat) - 2));
                        }
                    }
                    projectile.position = hit.position;
                    projectile.position.z += hit.type == BuildRayHit::Type::Floor
                        ? -2.0 : 2.0;
                    syncProjectileSprite();
                    continue;
                }

                ShowImpact(projectile, hit.position, hit.sector);
                projectile.active = false;
                continue;
            }

            if (projectile.explosionRadius > 0.0)
                Explode(projectile);
            else if (hit.type == BuildRayHit::Type::Sprite && hit.sprite >= 0)
            {
                const std::size_t spriteIndex = static_cast<std::size_t>(hit.sprite);
                if (!actors_->ApplyDamage(spriteIndex, projectile.damage, true,
                                          projectile.weaponSourceTile) && worldObjects_)
                    worldObjects_->ApplyDamage(spriteIndex, projectile.damage);
            }
            if (worldObjects_ && hit.type == BuildRayHit::Type::Wall)
            {
                const BuildSprite *sourceSprite =
                    projectile.ownerSpriteIndex >= 0
                    ? imports_->sprites->Get(
                        static_cast<std::size_t>(projectile.ownerSpriteIndex))
                    : nullptr;
                const std::int32_t sourceAngle = imports_->geometry->GetAngle(
                    static_cast<std::int32_t>(std::lround(projectile.velocity.x)),
                    static_cast<std::int32_t>(std::lround(projectile.velocity.y)));
                (void)worldObjects_->ApplyWallImpact(
                    hit.wall, hit.position, hit.sector, sourceAngle,
                    sourceSprite ? sourceSprite->position.z : projectile.position.z,
                    projectile.ownerSpriteIndex);
            }
            else if (worldObjects_ && hit.type == BuildRayHit::Type::Ceiling)
                (void)worldObjects_->ApplyCeilingImpact(
                    hit.sector, projectile.ownerSpriteIndex);
            ShowImpact(projectile, projectile.position, projectile.sector);
            projectile.active = false;
            continue;
        }

        projectile.position.x += movement.x;
        projectile.position.y += movement.y;
        projectile.position.z += movement.z;
        const std::int32_t nextSector = imports_->geometry->FindSector(
            { projectile.position.x, projectile.position.y }, projectile.sector);
        if (nextSector < 0)
        {
            if (projectile.explosionRadius > 0.0) Explode(projectile);
            if (projectile.freezeRay)
                ShowImpact(projectile, projectile.position, projectile.sector);
            else
                HideProjectileSprite(projectile.spriteIndex);
            projectile.active = false;
        } else
        {
            projectile.sector = nextSector;
            if (projectile.spriteIndex >= 0)
            {
                BuildSprite *sprite = imports_->sprites->Get(
                    static_cast<std::size_t>(projectile.spriteIndex));
                if (sprite)
                {
                    sprite->position = projectile.position;
                    sprite->sector = static_cast<std::int16_t>(projectile.sector);
                }
            }
        }
    }

    projectiles_.erase(std::remove_if(projectiles_.begin(), projectiles_.end(),
        [](const Projectile &projectile) { return !projectile.active; }), projectiles_.end());

    for (Projectile &impact : impacts_)
    {
        impact.age += deltaSeconds;
        if (impact.age >= ImpactDuration)
        {
            HideProjectileSprite(impact.spriteIndex);
            impact.spriteIndex = -1;
        }
    }
    impacts_.erase(std::remove_if(impacts_.begin(), impacts_.end(),
        [](const Projectile &impact) { return impact.spriteIndex < 0; }), impacts_.end());
}

void Duke3DWeaponSystem::Explode(const Projectile &projectile)
{
    actors_->ApplyRadiusDamage(projectile.position, projectile.sector,
        projectile.explosionRadius, projectile.damage, true,
        projectile.weaponSourceTile);
    if (worldObjects_)
        (void)worldObjects_->ApplyRadiusGlassDamage(
            projectile.position, projectile.sector, projectile.explosionRadius,
            projectile.ownerSpriteIndex);
    PlaySound("explosion", &projectile.position, projectile.sector);
}

std::int32_t Duke3DWeaponSystem::AcquireProjectileSprite(
    std::int32_t tile, const BuildVector3 &position, std::int32_t sector)
{
    if (!imports_ || !imports_->world || !imports_->sprites || tile < 0 ||
        sector < 0 || static_cast<std::size_t>(sector) >= imports_->world->sectors.size())
        return -1;

    BuildWorld &world = *imports_->world;
    for (std::size_t index = 0; index < world.sprites.size(); ++index)
    {
        BuildSprite &sprite = world.sprites[index];
        if (sprite.status != ProjectileSpriteStatus || sprite.texture >= 0 ||
            (sprite.flags & HiddenSpriteFlag) == 0)
            continue;
        sprite.position = position;
        sprite.sector = static_cast<std::int16_t>(sector);
        sprite.texture = static_cast<std::int16_t>(tile);
        sprite.flags = 0;
        sprite.extra = TransientSpriteExtra;
        sprite.xRepeat = 8;
        sprite.yRepeat = 8;
        return static_cast<std::int32_t>(index);
    }

    if (world.sprites.size() >= BuildMaxSprites) return -1;
    BuildSprite sprite;
    sprite.position = position;
    sprite.sector = static_cast<std::int16_t>(sector);
    sprite.status = ProjectileSpriteStatus;
    sprite.texture = static_cast<std::int16_t>(tile);
    sprite.extra = TransientSpriteExtra;
    sprite.xRepeat = 8;
    sprite.yRepeat = 8;
    return imports_->sprites->Create(sprite);
}

void Duke3DWeaponSystem::HideProjectileSprite(std::int32_t spriteIndex) noexcept
{
    if (spriteIndex < 0 || !imports_ || !imports_->sprites) return;
    BuildSprite *sprite = imports_->sprites->Get(static_cast<std::size_t>(spriteIndex));
    if (!sprite) return;
    sprite->texture = -1;
    sprite->flags = static_cast<std::uint16_t>(sprite->flags | HiddenSpriteFlag);
    sprite->extra = TransientSpriteExtra;
    sprite->status = ProjectileSpriteStatus;
}

void Duke3DWeaponSystem::ShowImpact(Projectile &projectile,
                                   const BuildVector3 &position,
                                   std::int32_t sector)
{
    if (projectile.spriteIndex < 0 || projectile.impactTile < 0 || !imports_ ||
        !imports_->sprites)
    {
        HideProjectileSprite(projectile.spriteIndex);
        return;
    }

    BuildSprite *sprite = imports_->sprites->Get(
        static_cast<std::size_t>(projectile.spriteIndex));
    if (!sprite)
    {
        projectile.spriteIndex = -1;
        return;
    }
    sprite->position = position;
    sprite->sector = static_cast<std::int16_t>(sector);
    sprite->texture = static_cast<std::int16_t>(projectile.impactTile);
    sprite->status = ImpactSpriteStatus;
    if (projectile.freezeRay)
    {
        // The stock FREEZEBLAST terminates in the palette-1 transporter star.
        sprite->palette = 1;
        sprite->xRepeat = 32;
        sprite->yRepeat = 32;
    }
    projectile.age = 0.0;
    impacts_.push_back(projectile);
    projectile.spriteIndex = -1;
}

void Duke3DWeaponSystem::PlaySound(const std::string &name,
                                   const BuildVector3 *position,
                                   std::int32_t sector)
{
    if (!sounds_) return;
    if (name.empty() || !sounds_->HasSound(name))
        throw std::runtime_error("Duke3D is missing required sound asset '" + name + "'");
    if (position) sounds_->PlayAt(name, *position, sector);
    else sounds_->Play(name);
}
