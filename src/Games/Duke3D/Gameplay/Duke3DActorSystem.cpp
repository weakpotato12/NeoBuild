#include "Duke3DActorSystem.h"

#include "Duke3DDataFile.h"
#include "Duke3DSpawnRules.h"
#include "Duke3DPlayerController.h"
#include "Duke3DPickupSystem.h"
#include "Duke3DConRuntime.h"
#include "Duke3DWorldObjectSystem.h"

#include <Core/BuildWorld.h>
#include <Geometry/BuildGeometry.h>
#include <Geometry/BuildSpriteSystem.h>
#include <Audio/BuildAudio.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>

namespace
{
constexpr double MovementClipHeight = 4.0 * 256.0;
constexpr std::uint32_t ActorClipMask = 0x00010001u;
constexpr std::uint32_t Duke3DHitscanClipMask = 0x01000040u;
constexpr std::uint16_t HiddenSpriteFlag = 0x8000u;
constexpr std::int16_t TransientSpriteExtra = INT16_MIN;
constexpr std::int16_t HolodukeSpriteStatus = 101;
constexpr std::int32_t HolodukeTile = 1348;
constexpr double HolodukeEyeHeight = 38.0 * 256.0;
constexpr double ShrunkMoveScale = 0.5;
constexpr double ExpandedDamageScale = 1.5;
constexpr std::int16_t ProjectileSpriteStatus = 98;
constexpr std::int16_t ImpactSpriteStatus = 99;
constexpr std::int16_t ConSpawnSpriteStatus = 100;
constexpr std::int16_t ConEffectSpriteStatus = 102;
constexpr std::int32_t GlassPiecesTile = 1031; // GLASSPIECES in NAMES.H.
constexpr std::size_t MaximumConSpawnSprites = 128;
constexpr std::size_t MaximumConSpawnActors = 4096;
constexpr std::size_t MaximumConEffectCount = 64;
constexpr std::size_t MaximumActiveConEffects = 256;
constexpr std::int32_t RespawnMapMarkerTile = 9;
constexpr std::int16_t RespawnMarkerInitialCount = 53;
constexpr std::int16_t RespawnMarkerStartCount = 54;
constexpr std::int16_t RespawnMarkerSpawnCount = 66;
constexpr std::int16_t RespawnMarkerConsumedCount = 67;
constexpr double ConEffectLifetime = 4.0;
constexpr double ConEffectGravity = 176.0;
constexpr std::int32_t ConWeaponDropExplosionTile = 1890;

std::uint32_t NextConEffectRandom(std::uint32_t &seed) noexcept
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}
constexpr double PlayerProjectileRadius = 160.0;

bool ParseAttackType(const std::string &name, Duke3DActorAttackType &type)
{
    if (name == "melee") type = Duke3DActorAttackType::Melee;
    else if (name == "ranged") type = Duke3DActorAttackType::Ranged;
    else if (name == "passive") type = Duke3DActorAttackType::Passive;
    else return false;
    return true;
}

bool ParseActorRole(const std::string &name, Duke3DActorRole &role)
{
    if (name == "chaser") role = Duke3DActorRole::Chaser;
    else if (name == "guard") role = Duke3DActorRole::Guard;
    else if (name == "patrol") role = Duke3DActorRole::Patrol;
    else if (name == "boss") role = Duke3DActorRole::Boss;
    else return false;
    return true;
}

bool IsBuiltInStayPutActorTile(std::int32_t tile) noexcept
{
    switch (tile)
    {
    case 1682: // LIZTROOPSTAYPUT
    case 1821: // OCTABRAINSTAYPUT
    case 1921: // COMMANDERSTAYPUT
    case 2001: // PIGCOPSTAYPUT
    case 2045: // PIGCOPDIVE
    case 2121: // LIZMANSTAYPUT
    case 2631: // BOSS1STAYPUT
    case 4741: // BOSS4STAYPUT
        return true;
    default:
        return false;
    }
}

bool UsesRespawnYVelocityTag(std::int32_t tile) noexcept
{
    switch (tile)
    {
    case 603:  // NAKED1
    case 753:  // STATUE
    case 1294: // PODFEM1
    case 1312: // FEM1
    case 1317: // FEM2
    case 1321: // FEM3
    case 1323: // FEM5
    case 1325: // FEM4
    case 1334: // FEM6
    case 1336: // FEM8
    case 1395: // FEM7
    case 3450: // FEM9
    case 4864: // FEM10
        return true;
    default:
        return false;
    }
}
}

bool Duke3DActorSystem::Initialize(const BuildGameImports &imports, Duke3DSoundBank *sounds)
{
    if (!imports.world || !imports.geometry || !imports.sprites)
        return false;

    imports_ = &imports;
    sounds_ = sounds;
    worldObjects_ = nullptr;
    holodukeSpriteIndex_ = -1;
    holodukeAnimationTicAccumulator_ = 0.0;
    actors_.clear();
    pendingActors_.clear();
    updatingActors_ = false;
    projectiles_.clear();
    impacts_.clear();
    conEffectParticles_.clear();
    conEffectRandomSeed_ = 0x9e3779b9u;
    conHitRadiusRandomSeed_ = 0x85ebca6bu;
    conWeaponDropRandomSeed_ = 0x243f6a88u;
    definitions_.clear();
    killCount_ = 0;
    difficulty_ = 1;
    mapActorsBuilt_ = false;

    // These are the standard actor tile numbers, with simple rules so maps
    // can be played without first writing a separate actor list.
    const auto addActors = [this](const int *tiles, std::size_t count,
        std::int32_t health, double speed, std::int32_t contactDamage,
        double attackRange, double radius, Duke3DActorAttackType attackType,
        double projectileSpeed, std::int32_t projectileDamage,
        Duke3DActorRole role = Duke3DActorRole::Chaser)
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            Duke3DActorDefinition definition;
            definition.tile = tiles[index];
            definition.health = health;
            definition.moveSpeed = speed;
            definition.contactDamage = contactDamage;
            definition.attackRange = attackRange;
            definition.collisionRadius = radius;
            definition.attackType = attackType;
            definition.projectileSpeed = projectileSpeed;
            definition.projectileDamage = projectileDamage;
            definition.role = role;
            definition.attackInterval = 1.0;
            definition.detectionRange = 4096.0;
            RegisterDefinition(definition);
        }
    };

    const int sharkTiles[] = { 1550 };
    const int lizardTiles[] = { 1680, 1681, 1682, 1715, 1725, 1741, 1742, 1744 };
    const int octabrainTiles[] = { 1820, 1821 };
    const int droneTiles[] = { 1880 };
    const int commanderTiles[] = { 1920, 1921 };
    const int reconTiles[] = { 1960 };
    const int tankTiles[] = { 1975 };
    const int pigcopTiles[] = { 2000, 2001, 2045 };
    const int rotateGunTiles[] = { 2360 };
    const int lizmanTiles[] = { 2120, 2121, 2150, 2160, 2165 };
    const int bossOneTiles[] = { 2630, 2631, 2660, 2670 };
    const int bossTwoTiles[] = { 2710 };
    const int bossThreeTiles[] = { 2760 };
    const int beastTiles[] = { 4610, 4611, 4690 };
    const int bossFourTiles[] = { 4740, 4741 };

    addActors(sharkTiles, std::size(sharkTiles), 60, 90.0, 10, 112.0, 96.0,
              Duke3DActorAttackType::Melee, 0.0, 10);
    addActors(lizardTiles, std::size(lizardTiles), 35, 70.0, 8, 96.0, 96.0,
              Duke3DActorAttackType::Melee, 0.0, 8);
    addActors(octabrainTiles, std::size(octabrainTiles), 100, 45.0, 10, 760.0, 112.0,
              Duke3DActorAttackType::Ranged, 620.0, 10);
    addActors(droneTiles, std::size(droneTiles), 40, 115.0, 8, 640.0, 64.0,
              Duke3DActorAttackType::Ranged, 780.0, 8);
    addActors(commanderTiles, std::size(commanderTiles), 120, 55.0, 12, 900.0, 112.0,
              Duke3DActorAttackType::Ranged, 560.0, 12);
    addActors(reconTiles, std::size(reconTiles), 100, 65.0, 10, 1024.0, 128.0,
              Duke3DActorAttackType::Ranged, 720.0, 12, Duke3DActorRole::Guard);
    addActors(tankTiles, std::size(tankTiles), 250, 28.0, 18, 1200.0, 192.0,
              Duke3DActorAttackType::Ranged, 520.0, 22, Duke3DActorRole::Boss);
    addActors(pigcopTiles, std::size(pigcopTiles), 80, 60.0, 10, 760.0, 112.0,
              Duke3DActorAttackType::Ranged, 640.0, 10);
    addActors(lizmanTiles, std::size(lizmanTiles), 90, 85.0, 12, 112.0, 112.0,
              Duke3DActorAttackType::Melee, 0.0, 12);
    addActors(bossOneTiles, std::size(bossOneTiles), 350, 40.0, 25, 820.0, 160.0,
              Duke3DActorAttackType::Ranged, 500.0, 20, Duke3DActorRole::Boss);
    addActors(bossTwoTiles, std::size(bossTwoTiles), 450, 45.0, 25, 900.0, 160.0,
              Duke3DActorAttackType::Ranged, 520.0, 22, Duke3DActorRole::Boss);
    addActors(bossThreeTiles, std::size(bossThreeTiles), 550, 48.0, 30, 960.0, 176.0,
              Duke3DActorAttackType::Ranged, 540.0, 24, Duke3DActorRole::Boss);
    addActors(beastTiles, std::size(beastTiles), 75, 105.0, 14, 112.0, 96.0,
              Duke3DActorAttackType::Melee, 0.0, 14);
    addActors(bossFourTiles, std::size(bossFourTiles), 650, 52.0, 32, 1024.0, 176.0,
              Duke3DActorAttackType::Ranged, 580.0, 28, Duke3DActorRole::Boss);
    addActors(rotateGunTiles, std::size(rotateGunTiles), 120, 0.0, 0, 1100.0, 96.0,
              Duke3DActorAttackType::Ranged, 650.0, 12, Duke3DActorRole::Guard);

    std::string definitionText;
    if (Duke3DReadTextFile(imports, "DUKE3D.ACTORS", definitionText))
    {
        std::istringstream input(definitionText);
        std::string line;
        std::size_t lineNumber = 0;

        while (std::getline(input, line))
        {
            ++lineNumber;
            const std::size_t comment = line.find('#');
            if (comment != std::string::npos) line.erase(comment);

            std::istringstream row(line);
            Duke3DActorDefinition definition;
            if (!(row >> definition.tile)) continue;
            if (!(row >> definition.health >> definition.moveSpeed >>
                  definition.contactDamage >> definition.attackRange >>
                  definition.collisionRadius))
            {
                std::cerr << "Duke3D: invalid actor definition at line "
                          << lineNumber << '\n';
                continue;
            }

            // Extra columns are optional so older definition files keep working.
            row >> definition.detectionRange >> definition.attackInterval;
            std::string attackType;
            if (row >> attackType && !ParseAttackType(attackType, definition.attackType))
            {
                std::cerr << "Duke3D: unknown actor attack type at line "
                          << lineNumber << '\n';
                continue;
            }
            row >> definition.painDuration;
            row >> definition.projectileSpeed >> definition.projectileDamage >>
                definition.projectileTile >> definition.impactTile;
            std::string roleName;
            if (row >> roleName && !ParseActorRole(roleName, definition.role))
            {
                std::cerr << "Duke3D: unknown actor role at line "
                          << lineNumber << '\n';
                continue;
            }
            row >> definition.patrolRadius;
            std::int32_t stayPut = 0;
            if (row >> stayPut)
            {
                if (stayPut != 0 && stayPut != 1)
                {
                    std::cerr << "Duke3D: invalid stay-put flag at line "
                              << lineNumber << '\n';
                    continue;
                }
                definition.stayPut = stayPut != 0;
            }

            if (!RegisterDefinition(definition))
                std::cerr << "Duke3D: ignored invalid actor definition at line "
                          << lineNumber << '\n';
        }
    }

    BuildActorsFromMap();
    mapActorsBuilt_ = true;
    SetDifficulty(difficulty_);
    return true;
}

void Duke3DActorSystem::Shutdown() noexcept
{
    for (const ConEffectParticle &particle : conEffectParticles_)
        HideProjectileSprite(particle.spriteIndex);
    conEffectParticles_.clear();
    HideHolodukeSprite();
    imports_ = nullptr;
    sounds_ = nullptr;
    conRuntime_ = nullptr;
    worldObjects_ = nullptr;
    definitions_.clear();
    actors_.clear();
    pendingActors_.clear();
    updatingActors_ = false;
    projectiles_.clear();
    impacts_.clear();
    conSpawnedSprites_.clear();
    conEffectRandomSeed_ = 0x9e3779b9u;
    conHitRadiusRandomSeed_ = 0x85ebca6bu;
    conWeaponDropRandomSeed_ = 0x243f6a88u;
    killCount_ = 0;
    mapActorsBuilt_ = false;
}

void Duke3DActorSystem::SetDifficulty(std::uint8_t difficulty) noexcept
{
    static constexpr double HealthScale[] = { 0.75, 1.0, 1.25, 1.5 };
    difficulty_ = std::min<std::uint8_t>(difficulty, 3);
    const double scale = HealthScale[difficulty_];

    for (Actor &actor : actors_)
    {
        const BuildSprite *sprite = imports_ && imports_->sprites
            ? imports_->sprites->Get(actor.spriteIndex) : nullptr;
        const Duke3DActorDefinition *definition = sprite
            ? FindDefinition(sprite->texture) : nullptr;
        if (!definition) continue;
        actor.maximumHealth = std::max(1, static_cast<std::int32_t>(
            std::lround(static_cast<double>(definition->health) * scale)));
        if (actor.alive) actor.health = actor.maximumHealth;
    }
}

bool Duke3DActorSystem::RegisterDefinition(const Duke3DActorDefinition &definition)
{
    if (definition.tile < 0 || definition.health <= 0 ||
        !std::isfinite(definition.moveSpeed) || definition.moveSpeed < 0.0 ||
        definition.contactDamage < 0 ||
        !std::isfinite(definition.attackRange) || definition.attackRange < 0.0 ||
        !std::isfinite(definition.collisionRadius) || definition.collisionRadius <= 0.0 ||
        !std::isfinite(definition.detectionRange) ||
        definition.detectionRange < definition.attackRange ||
        !std::isfinite(definition.attackInterval) || definition.attackInterval <= 0.0 ||
        !std::isfinite(definition.painDuration) || definition.painDuration < 0.0 ||
        !std::isfinite(definition.patrolRadius) || definition.patrolRadius < 0.0 ||
        !std::isfinite(definition.projectileSpeed) || definition.projectileSpeed < 0.0 ||
        definition.projectileDamage < 0 || definition.projectileTile < -1 ||
        definition.impactTile < -1 ||
        definition.projectileTile > INT16_MAX || definition.impactTile > INT16_MAX)
        return false;

    Duke3DActorDefinition registeredDefinition = definition;
    registeredDefinition.stayPut =
        registeredDefinition.stayPut || IsBuiltInStayPutActorTile(definition.tile);
    definitions_[registeredDefinition.tile] = registeredDefinition;
    if (mapActorsBuilt_ && imports_ && imports_->world)
    {
        for (std::size_t index = 0; index < imports_->world->sprites.size(); ++index)
        {
            const BuildSprite &sprite = imports_->world->sprites[index];
            if (sprite.texture != definition.tile || sprite.sector < 0 ||
                (sprite.flags & HiddenSpriteFlag) != 0 || IsActor(index))
                continue;
            Actor actor;
            actor.spriteIndex = index;
            actor.baseTile = sprite.texture;
            actor.health = registeredDefinition.health;
            actor.maximumHealth = registeredDefinition.health;
            actor.homePosition = sprite.position;
            actor.stayPutSector = registeredDefinition.stayPut ? sprite.sector : -1;
            actor.patrolOutbound = true;
            actors_.push_back(actor);
        }
        SetDifficulty(difficulty_);
    }
    return true;
}

bool Duke3DActorSystem::SetActorStrength(std::int32_t tile, std::int32_t strength) noexcept
{
    auto definition = definitions_.find(tile);
    if (definition == definitions_.end() || strength <= 0 || strength > 1000000)
        return false;

    definition->second.health = strength;
    for (Actor &actor : actors_)
    {
        if (!imports_ || !imports_->sprites) break;
        const BuildSprite *sprite = imports_->sprites->Get(actor.spriteIndex);
        if (!sprite || actor.baseTile != tile) continue;
        const std::int32_t previousMaximum = actor.maximumHealth;
        if (actor.health == previousMaximum) actor.health = strength;
        else actor.health = std::min(actor.health, strength);
        actor.maximumHealth = strength;
    }
    return true;
}

std::size_t Duke3DActorSystem::BuildActorsFromMap()
{
    if (!imports_ || !imports_->world) return 0;

    actors_.clear();
    pendingActors_.clear();
    updatingActors_ = false;
    BuildWorld &world = *imports_->world;
    for (std::size_t index = 0; index < world.sprites.size(); ++index)
    {
        BuildSprite &sprite = world.sprites[index];
        if (sprite.texture == RespawnMapMarkerTile &&
            sprite.extra < RespawnMarkerInitialCount)
            sprite.extra = RespawnMarkerInitialCount;
        const Duke3DActorDefinition *definition = FindDefinition(sprite.texture);
        if (!definition || sprite.sector < 0 ||
            (sprite.flags & HiddenSpriteFlag) != 0)
            continue;
        if (Duke3DSpawnRules::IsAboveSkill(sprite, spawnSkill_))
        {
            Duke3DSpawnRules::Remove(sprite);
            continue;
        }

        // Mark configured actors as hittable by the engine's ray tests.
        sprite.flags = static_cast<std::uint16_t>(sprite.flags | 1u);
        if (sprite.xRepeat == 0) sprite.xRepeat = 16;
        if (sprite.yRepeat == 0) sprite.yRepeat = 32;
        if (sprite.clipDistance == 0) sprite.clipDistance = 32;

        Actor actor;
        actor.spriteIndex = index;
        actor.baseTile = sprite.texture;
        actor.health = definition->health;
        actor.maximumHealth = definition->health;
        actor.homePosition = sprite.position;
        actor.stayPutSector = definition->stayPut ? sprite.sector : -1;
        actor.patrolOutbound = true;
        actors_.push_back(actor);
    }

    return actors_.size();
}

bool Duke3DActorSystem::ApplyDamage(std::size_t spriteIndex,
                                    std::int32_t amount,
                                    bool byPlayerWeapon,
                                    std::int32_t damageSourceTile) noexcept
{
    if (amount <= 0) return false;

    Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive) return false;

    const BuildSprite *sprite = imports_ && imports_->sprites
        ? imports_->sprites->Get(spriteIndex) : nullptr;
    const Duke3DActorDefinition *definition = actor
        ? FindDefinition(actor->baseTile) : nullptr;
    const BuildVector3 soundPosition = sprite ? sprite->position : BuildVector3{};
    const std::int32_t soundSector = sprite ? sprite->sector : -1;
    double scaledAmount = static_cast<double>(amount);
    if (actor->effect == Duke3DActorEffect::Expanded)
        scaledAmount *= ExpandedDamageScale;

    const std::int32_t finalDamage = static_cast<std::int32_t>(std::min<double>(
        static_cast<double>(INT32_MAX), std::ceil(scaledAmount)));
    actor->wasHitByWeapon = actor->wasHitByWeapon || byPlayerWeapon;
    if (damageSourceTile >= 0)
        actor->lastDamageSourceTile = damageSourceTile;
    actor->health = std::max(0, actor->health - finalDamage);
    if (actor->health == 0)
    {
        actor->alive = false;
        if (conRuntime_) conRuntime_->ForgetActorState(spriteIndex);
        actor->state = Duke3DActorState::Dead;
        actor->stateTimer = 0.0;
        actor->effect = Duke3DActorEffect::None;
        actor->effectRemaining = 0.0;
        RemoveActorFromWorld(*actor);
        ++killCount_;
        if (sounds_ && sprite)
            sounds_->PlayAt("enemy_death", soundPosition, soundSector, {}, static_cast<std::int32_t>(spriteIndex));
    } else
    {
        actor->state = Duke3DActorState::Pain;
        actor->stateTimer = definition ? definition->painDuration : 0.2;
        if (sounds_ && sprite)
            sounds_->PlayAt("enemy_pain", soundPosition, soundSector, {}, static_cast<std::int32_t>(spriteIndex));
    }
    return true;
}


bool Duke3DActorSystem::SetActorHealth(std::size_t spriteIndex,
                                       std::int32_t health) noexcept
{
    Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive) return false;
    if (health <= 0) return KillActor(spriteIndex);
    actor->health = std::clamp(health, 1, 1000000);
    actor->maximumHealth = std::max(actor->maximumHealth, actor->health);
    return true;
}

bool Duke3DActorSystem::AddActorHealth(std::size_t spriteIndex,
                                       std::int32_t amount) noexcept
{
    Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive || amount == 0) return false;
    const std::int64_t updated = static_cast<std::int64_t>(actor->health) + amount;
    if (updated <= 0) return KillActor(spriteIndex);
    return SetActorHealth(spriteIndex, static_cast<std::int32_t>(
        std::min<std::int64_t>(updated, 1000000)));
}

bool Duke3DActorSystem::KillActor(std::size_t spriteIndex) noexcept
{
    Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive) return false;
    actor->health = 0;
    actor->alive = false;
    if (conRuntime_) conRuntime_->ForgetActorState(spriteIndex);
    actor->state = Duke3DActorState::Dead;
    actor->stateTimer = 0.0;
    actor->effect = Duke3DActorEffect::None;
    actor->effectRemaining = 0.0;
    RemoveActorFromWorld(*actor);
    ++killCount_;
    return true;
}

bool Duke3DActorSystem::StompActor(std::size_t spriteIndex,
                                   const Duke3DPlayerController &player) noexcept
{
    if (!IsActor(spriteIndex) || !imports_ || !imports_->sprites)
        return false;

    const BuildSprite *target = imports_->sprites->Get(spriteIndex);
    const std::int32_t playerSpriteIndex = player.GetPlayerSpriteIndex();
    const BuildSprite *playerSprite = playerSpriteIndex >= 0
        ? imports_->sprites->Get(static_cast<std::size_t>(playerSpriteIndex)) : nullptr;
    if (!target || !playerSprite || target->sector < 0 || playerSprite->sector < 0)
        return false;

    // Original pstomp completes only while the bound target is within 1400
    // horizontal BUILD units. Its initial visibility check is performed by
    // Duke3DPlayerController::StartStomp.
    if (std::hypot(target->position.x - playerSprite->position.x,
                   target->position.y - playerSprite->position.y) >= 1400.0)
        return false;

    return KillActor(spriteIndex);
}

bool Duke3DActorSystem::ConsumeWasHitByWeapon(std::size_t spriteIndex) noexcept
{
    Actor *actor = FindActor(spriteIndex);
    if (!actor) return false;
    const bool wasHit = actor->wasHitByWeapon;
    actor->wasHitByWeapon = false;
    return wasHit;
}

bool Duke3DActorSystem::WasActorBlockedByWall(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor && actor->lastMoveHitWall;
}

bool Duke3DActorSystem::CanRespawnTaggedActors(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive || !imports_ || !imports_->world ||
        !imports_->sprites || spriteIndex > static_cast<std::size_t>(INT16_MAX))
        return false;

    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    return sprite && sprite->sector >= 0 &&
        static_cast<std::size_t>(sprite->sector) < imports_->world->sectors.size();
}

bool Duke3DActorSystem::RespawnTaggedActors(std::size_t spriteIndex)
{
    if (!CanRespawnTaggedActors(spriteIndex))
        return false;

    const BuildSprite *source = imports_->sprites->Get(spriteIndex);
    if (!source) return false;

    const bool usesYVelocity = UsesRespawnYVelocityTag(source->texture);
    const std::int32_t tag = usesYVelocity ? source->yVelocity : source->hitag;
    if ((usesYVelocity && tag == 0) || (!usesYVelocity && tag < 0))
        return true;

    for (BuildSprite &marker : imports_->world->sprites)
    {
        if (marker.texture != RespawnMapMarkerTile ||
            marker.palette == 1 ||
            marker.lotag != tag ||
            marker.extra >= RespawnMarkerStartCount)
            continue;

        marker.extra = RespawnMarkerStartCount;
    }

    return true;
}

bool Duke3DActorSystem::CanTossCurrentWeapon(
    std::size_t playerSpriteIndex) const noexcept
{
    if (!imports_ || !imports_->world || !imports_->sprites ||
        playerSpriteIndex > static_cast<std::size_t>(INT16_MAX) ||
        playerSpriteIndex >= imports_->world->sprites.size() ||
        imports_->world->sprites.size() >= BuildMaxSprites)
        return false;

    const BuildSprite *playerSprite = imports_->sprites->Get(playerSpriteIndex);
    return playerSprite && playerSprite->sector >= 0 &&
        static_cast<std::size_t>(playerSprite->sector) < imports_->world->sectors.size();
}

bool Duke3DActorSystem::TossCurrentWeapon(
    std::size_t playerSpriteIndex, Duke3DWeapon weapon,
    const Duke3DPickupSystem &pickups)
{
    if (!CanTossCurrentWeapon(playerSpriteIndex))
        return false;

    std::int32_t pickupTile = -1;
    switch (weapon)
    {
    case Duke3DWeapon::Pistol: pickupTile = 21; break;       // FIRSTGUNSPRITE
    case Duke3DWeapon::Shotgun: pickupTile = 28; break;      // SHOTGUNSPRITE
    case Duke3DWeapon::Chaingun: pickupTile = 22; break;     // CHAINGUNSPRITE
    case Duke3DWeapon::RPG: pickupTile = 23; break;          // RPGSPRITE
    case Duke3DWeapon::PipeBomb: pickupTile = 26; break;     // HEAVYHBOMB
    case Duke3DWeapon::Shrinker: pickupTile = 25; break;     // SHRINKERSPRITE
    case Duke3DWeapon::Devastator: pickupTile = 29; break;   // DEVISTATORSPRITE
    case Duke3DWeapon::TripMine: pickupTile = 27; break;     // TRIPBOMBSPRITE
    case Duke3DWeapon::FreezeRay: pickupTile = 24; break;    // FREEZESPRITE
    case Duke3DWeapon::Kick:
    case Duke3DWeapon::Expander:
        // KNEE is not dropped. The original GROW/EXPANDER sprite resolves
        // through the shared SHRINKER tile, whose pickup meaning is not
        // represented independently by this module.
        return true;
    case Duke3DWeapon::Count:
    default:
        return false;
    }

    const std::uint32_t randomValue = NextConEffectRandom(conWeaponDropRandomSeed_);
    if ((randomValue & 1u) != 0)
    {
        if (!pickups.IsPickupTile(pickupTile) ||
            imports_->world->sprites.size() >= BuildMaxSprites)
            return false;

        const BuildSprite *playerSource = imports_->sprites->Get(playerSpriteIndex);
        if (!playerSource) return false;
        BuildSprite dropped = *playerSource;
        dropped.texture = static_cast<std::int16_t>(pickupTile);
        dropped.status = 1;
        dropped.owner = static_cast<std::int16_t>(playerSpriteIndex);
        dropped.flags = static_cast<std::uint16_t>(
            (dropped.flags & ~HiddenSpriteFlag) | 1u);
        dropped.extra = 0;
        dropped.xVelocity = 0;
        dropped.yVelocity = 0;
        dropped.zVelocity = 0;
        dropped.voxelAsset = -1;
        dropped.voxelScale = 32.0;

        auto &worldSprites = imports_->world->sprites;
        const auto firstTransient = std::find_if(
            worldSprites.begin(), worldSprites.end(),
            [](const BuildSprite &sprite)
            { return sprite.extra == TransientSpriteExtra; });
        const std::size_t createdIndex = static_cast<std::size_t>(
            std::distance(worldSprites.begin(), firstTransient));
        if (playerSpriteIndex >= createdIndex)
            return false;

        worldSprites.insert(firstTransient, dropped);

        const auto shiftTransientIndex = [createdIndex](std::int32_t &index)
        {
            if (index >= 0 && static_cast<std::size_t>(index) >= createdIndex)
                ++index;
        };
        for (Projectile &projectile : projectiles_)
            shiftTransientIndex(projectile.spriteIndex);
        for (ImpactEffect &impact : impacts_)
            shiftTransientIndex(impact.spriteIndex);
        for (ConEffectParticle &particle : conEffectParticles_)
            shiftTransientIndex(particle.spriteIndex);
        for (std::int32_t &index : conSpawnedSprites_)
            shiftTransientIndex(index);
        shiftTransientIndex(holodukeSpriteIndex_);
        return true;
    }

    if (weapon == Duke3DWeapon::RPG || weapon == Duke3DWeapon::PipeBomb)
    {
        const BuildSprite *playerSprite = imports_->sprites->Get(playerSpriteIndex);
        if (!playerSprite) return false;
        const std::int32_t visualIndex = AcquireProjectileSprite(
            ConWeaponDropExplosionTile, playerSprite->position, playerSprite->sector);
        if (visualIndex < 0) return false;
        BuildSprite *visual = imports_->sprites->Get(
            static_cast<std::size_t>(visualIndex));
        if (!visual) return false;
        visual->status = ImpactSpriteStatus;
        visual->owner = static_cast<std::int16_t>(playerSpriteIndex);
        impacts_.push_back({ visualIndex, 0.18 });
    }

    return true;
}

bool Duke3DActorSystem::CanSpawnConSprite(std::size_t parentSpriteIndex,
                                          std::int32_t tile) const noexcept
{
    if (!imports_ || !imports_->world || !imports_->sprites ||
        tile < 0 || tile > INT16_MAX ||
        parentSpriteIndex > static_cast<std::size_t>(INT16_MAX) ||
        !FindActor(parentSpriteIndex) ||
        !FindActor(parentSpriteIndex)->alive)
        return false;

    const BuildSprite *parent = imports_->sprites->Get(parentSpriteIndex);
    if (!parent || parent->sector < 0 ||
        static_cast<std::size_t>(parent->sector) >= imports_->world->sectors.size())
        return false;

    // Registered actor tiles create persistent gameplay actors. Decorative
    // tiles continue to use the bounded transient visual pool.
    if (FindDefinition(tile))
        return actors_.size() + pendingActors_.size() < MaximumConSpawnActors &&
            imports_->world->sprites.size() < BuildMaxSprites;

    for (const std::int32_t index : conSpawnedSprites_)
    {
        const BuildSprite *sprite = index >= 0
            ? imports_->sprites->Get(static_cast<std::size_t>(index)) : nullptr;
        if (sprite && sprite->texture < 0 &&
            sprite->status == ConSpawnSpriteStatus)
            return true;
    }

    return conSpawnedSprites_.size() < MaximumConSpawnSprites &&
        imports_->world->sprites.size() < BuildMaxSprites;
}

std::int32_t Duke3DActorSystem::SpawnConSprite(std::size_t parentSpriteIndex,
                                               std::int32_t tile)
{
    if (!CanSpawnConSprite(parentSpriteIndex, tile))
        return -1;

    BuildSprite *parent = imports_->sprites->Get(parentSpriteIndex);
    if (!parent) return -1;

    BuildSprite spawned = *parent;
    spawned.texture = static_cast<std::int16_t>(tile);
    spawned.owner = static_cast<std::int16_t>(parentSpriteIndex);
    spawned.xVelocity = 0;
    spawned.yVelocity = 0;
    spawned.zVelocity = 0;
    spawned.voxelAsset = -1;
    spawned.voxelScale = 32.0;

    if (const Duke3DActorDefinition *definition = FindDefinition(tile))
    {
        spawned.status = 1;
        spawned.flags = static_cast<std::uint16_t>(spawned.flags | 1u);
        spawned.extra = 0;
        if (spawned.xRepeat == 0) spawned.xRepeat = 16;
        if (spawned.yRepeat == 0) spawned.yRepeat = 32;
        if (spawned.clipDistance == 0) spawned.clipDistance = 32;

        // Persistent sprites must remain before the runtime-only transient
        // tail so save files retain stable sprite indexes. Insert the actor
        // immediately before the first transient sprite, if one exists.
        auto &worldSprites = imports_->world->sprites;
        const auto firstTransient = std::find_if(
            worldSprites.begin(), worldSprites.end(),
            [](const BuildSprite &sprite)
            { return sprite.extra == TransientSpriteExtra; });
        const std::size_t createdIndex = static_cast<std::size_t>(
            std::distance(worldSprites.begin(), firstTransient));
        worldSprites.insert(firstTransient, spawned);

        // Existing transient visuals move one slot; keep their owning systems'
        // handles synchronized with the shifted world sprite indexes.
        const auto shiftTransientIndex = [createdIndex](std::int32_t &index)
        {
            if (index >= 0 && static_cast<std::size_t>(index) >= createdIndex)
                ++index;
        };
        for (Projectile &projectile : projectiles_)
            shiftTransientIndex(projectile.spriteIndex);
        for (ImpactEffect &impact : impacts_)
            shiftTransientIndex(impact.spriteIndex);
        for (ConEffectParticle &particle : conEffectParticles_)
            shiftTransientIndex(particle.spriteIndex);
        for (std::int32_t &index : conSpawnedSprites_)
            shiftTransientIndex(index);
        shiftTransientIndex(holodukeSpriteIndex_);

        const std::int32_t created = static_cast<std::int32_t>(createdIndex);
        static constexpr double HealthScale[] = { 0.75, 1.0, 1.25, 1.5 };
        const double scale = HealthScale[std::min<std::uint8_t>(difficulty_, 3)];
        Actor actor;
        actor.spriteIndex = createdIndex;
        actor.baseTile = tile;
        actor.health = std::max(1, static_cast<std::int32_t>(
            std::lround(static_cast<double>(definition->health) * scale)));
        actor.maximumHealth = actor.health;
        actor.homePosition = spawned.position;
        actor.stayPutSector = definition->stayPut ? spawned.sector : -1;
        actor.patrolOutbound = true;
        if (updatingActors_)
            pendingActors_.push_back(actor);
        else
            actors_.push_back(actor);
        return created;
    }

    spawned.status = ConSpawnSpriteStatus;
    spawned.flags = 0;
    spawned.extra = TransientSpriteExtra;
    if (spawned.xRepeat == 0) spawned.xRepeat = 8;
    if (spawned.yRepeat == 0) spawned.yRepeat = 8;

    for (const std::int32_t index : conSpawnedSprites_)
    {
        BuildSprite *reusable = index >= 0
            ? imports_->sprites->Get(static_cast<std::size_t>(index)) : nullptr;
        if (!reusable || reusable->texture >= 0 ||
            reusable->status != ConSpawnSpriteStatus)
            continue;
        *reusable = spawned;
        return index;
    }

    const std::int32_t created = imports_->sprites->Create(spawned);
    if (created >= 0)
        conSpawnedSprites_.push_back(created);
    return created;
}

bool Duke3DActorSystem::CanSpawnConEffect(
    std::size_t parentSpriteIndex, std::int32_t tile,
    std::int32_t count, bool guts) const noexcept
{
    if (!imports_ || !imports_->world || !imports_->sprites ||
        !imports_->geometry || tile < 0 ||
        tile > (guts ? INT16_MAX : INT16_MAX - 2) ||
        count < 0 || static_cast<std::size_t>(count) > MaximumConEffectCount ||
        parentSpriteIndex > static_cast<std::size_t>(INT16_MAX) ||
        imports_->world->sprites.size() > BuildMaxSprites)
        return false;

    const Actor *parentActor = FindActor(parentSpriteIndex);
    const BuildSprite *parent = imports_->sprites->Get(parentSpriteIndex);
    if (!parentActor || !parentActor->alive || !parent || parent->sector < 0 ||
        static_cast<std::size_t>(parent->sector) >= imports_->world->sectors.size())
        return false;

    if (conEffectParticles_.size() + static_cast<std::size_t>(count) >
        MaximumActiveConEffects)
        return false;

    const std::size_t reusable = static_cast<std::size_t>(std::count_if(
        imports_->world->sprites.begin(), imports_->world->sprites.end(),
        [](const BuildSprite &sprite)
        {
            return sprite.status == ConEffectSpriteStatus && sprite.texture < 0 &&
                (sprite.flags & HiddenSpriteFlag) != 0;
        }));
    const std::size_t requiredNew = static_cast<std::size_t>(count) > reusable
        ? static_cast<std::size_t>(count) - reusable : 0;
    return requiredNew <= BuildMaxSprites - imports_->world->sprites.size();
}

bool Duke3DActorSystem::SpawnConEffect(
    std::size_t parentSpriteIndex, std::int32_t tile, std::int32_t count,
    bool guts, std::int32_t playerSpriteIndex)
{
    if (!CanSpawnConEffect(parentSpriteIndex, tile, count, guts))
        return false;
    if (count == 0) return true;

    const BuildSprite *parentPointer = imports_->sprites->Get(parentSpriteIndex);
    if (!parentPointer) return false;
    const BuildSprite parent = *parentPointer;
    const double floorZ = imports_->geometry->GetFloorZ(
        parent.sector, parent.position.x, parent.position.y);
    double gutsOriginZ = parent.position.z - 8.0 * 256.0;
    if (gutsOriginZ > floorZ - 8.0 * 256.0)
        gutsOriginZ = floorZ - 8.0 * 256.0;
    if (parent.texture == 1920)
        gutsOriginZ -= 24.0 * 256.0;

    const double turnScale = 6.28318530717958647692 / 2048.0;
    const std::int32_t effectOwner = guts && playerSpriteIndex >= 0
        ? playerSpriteIndex : static_cast<std::int32_t>(parentSpriteIndex);
    const bool bloodPalette = guts && IsBadGuy(parentSpriteIndex) &&
        parent.palette == 6;
    const std::size_t firstNewParticle = conEffectParticles_.size();
    conEffectParticles_.reserve(firstNewParticle + static_cast<std::size_t>(count));

    for (std::int32_t item = 0; item < count; ++item)
    {
        const std::uint32_t first = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t second = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t third = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t fourth = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t fifth = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t sixth = NextConEffectRandom(conEffectRandomSeed_);
        const std::int32_t angle = static_cast<std::int32_t>(first & 2047u);
        const std::int32_t horizontalSpeed = guts
            ? 48 + static_cast<std::int32_t>(second & 31u)
            : 32 + static_cast<std::int32_t>(second & 127u);
        const double angleRadians = static_cast<double>(angle) * turnScale;

        BuildSprite visual;
        visual.position.x = parent.position.x +
            static_cast<double>(static_cast<std::int32_t>(third & 255u) - 128);
        visual.position.y = parent.position.y +
            static_cast<double>(static_cast<std::int32_t>(fourth & 255u) - 128);
        visual.position.z = guts
            ? gutsOriginZ - static_cast<double>(fifth & 8191u)
            : parent.position.z - 8.0 * 256.0 -
                static_cast<double>(fifth & 8191u);
        visual.sector = parent.sector;
        visual.status = ConEffectSpriteStatus;
        visual.texture = static_cast<std::int16_t>(
            tile + (guts ? 0 : static_cast<std::int32_t>(sixth % 3u)));
        visual.flags = 0;
        visual.palette = guts ? (bloodPalette ? 6 : 0) : parent.palette;
        visual.shade = guts ? -32 : parent.shade;
        visual.clipDistance = 0;
        visual.xRepeat = guts
            ? static_cast<std::uint8_t>(parent.xRepeat < 16 ? 8 : 32)
            : static_cast<std::uint8_t>(32 + (sixth & 15u));
        visual.yRepeat = guts
            ? static_cast<std::uint8_t>(parent.xRepeat < 16 ? 8 : 32)
            : static_cast<std::uint8_t>(32 + (first & 15u));
        visual.angle = static_cast<std::int16_t>(angle);
        visual.owner = static_cast<std::int16_t>(effectOwner);
        visual.xVelocity = static_cast<std::int16_t>(horizontalSpeed);
        visual.yVelocity = 0;
        visual.zVelocity = static_cast<std::int16_t>(guts
            ? -512 - static_cast<std::int32_t>(third & 2047u)
            : -static_cast<std::int32_t>(third & 2047u));
        visual.extra = TransientSpriteExtra;
        visual.voxelAsset = -1;
        visual.voxelScale = 32.0;

        std::int32_t spriteIndex = -1;
        for (std::size_t index = 0; index < imports_->world->sprites.size(); ++index)
        {
            BuildSprite &candidate = imports_->world->sprites[index];
            if (candidate.status != ConEffectSpriteStatus || candidate.texture >= 0 ||
                (candidate.flags & HiddenSpriteFlag) == 0)
                continue;
            candidate = visual;
            spriteIndex = static_cast<std::int32_t>(index);
            break;
        }
        if (spriteIndex < 0)
            spriteIndex = imports_->sprites->Create(visual);
        if (spriteIndex < 0)
        {
            for (std::size_t index = conEffectParticles_.size();
                 index > firstNewParticle; --index)
                HideProjectileSprite(conEffectParticles_[index - 1].spriteIndex);
            conEffectParticles_.resize(firstNewParticle);
            return false;
        }

        ConEffectParticle particle;
        particle.spriteIndex = spriteIndex;
        particle.velocity = {
            std::cos(angleRadians) * horizontalSpeed,
            std::sin(angleRadians) * horizontalSpeed,
            static_cast<double>(visual.zVelocity)
        };
        particle.remaining = ConEffectLifetime;
        conEffectParticles_.push_back(particle);
    }
    return true;
}


bool Duke3DActorSystem::CanSpawnConScatter(
    std::size_t parentSpriteIndex, std::int32_t tile,
    std::int32_t count) const noexcept
{
    constexpr std::int32_t MoneyTile = 1233;
    constexpr std::int32_t MailTile = 4410;
    constexpr std::int32_t PaperTile = 4460;
    const bool supportedTile = tile == MoneyTile || tile == MailTile ||
        tile == PaperTile;
    if (!supportedTile || !imports_ || !imports_->world || !imports_->sprites ||
        count < 0 || static_cast<std::size_t>(count) > MaximumConEffectCount ||
        imports_->world->sprites.size() > BuildMaxSprites ||
        parentSpriteIndex > static_cast<std::size_t>(INT16_MAX))
        return false;

    const Actor *parentActor = FindActor(parentSpriteIndex);
    const BuildSprite *parent = imports_->sprites->Get(parentSpriteIndex);
    if (!parentActor || !parentActor->alive || !parent || parent->sector < 0 ||
        static_cast<std::size_t>(parent->sector) >= imports_->world->sectors.size())
        return false;

    if (conEffectParticles_.size() + static_cast<std::size_t>(count) >
        MaximumActiveConEffects)
        return false;

    const std::size_t reusable = static_cast<std::size_t>(std::count_if(
        imports_->world->sprites.begin(), imports_->world->sprites.end(),
        [](const BuildSprite &sprite)
        {
            return sprite.status == ConEffectSpriteStatus && sprite.texture < 0 &&
                (sprite.flags & HiddenSpriteFlag) != 0;
        }));
    const std::size_t requiredNew = static_cast<std::size_t>(count) > reusable
        ? static_cast<std::size_t>(count) - reusable : 0;
    return requiredNew <= BuildMaxSprites - imports_->world->sprites.size();
}

bool Duke3DActorSystem::SpawnConScatter(std::size_t parentSpriteIndex,
                                        std::int32_t tile,
                                        std::int32_t count)
{
    if (!CanSpawnConScatter(parentSpriteIndex, tile, count))
        return false;
    if (count == 0) return true;

    const BuildSprite *parentPointer = imports_->sprites->Get(parentSpriteIndex);
    if (!parentPointer) return false;
    const BuildSprite parent = *parentPointer;
    const double turnScale = 6.28318530717958647692 / 2048.0;
    const std::size_t firstNewParticle = conEffectParticles_.size();
    conEffectParticles_.reserve(firstNewParticle + static_cast<std::size_t>(count));

    for (std::int32_t item = 0; item < count; ++item)
    {
        const std::uint32_t heightRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t angleRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t speedRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t spinRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::int32_t angle = static_cast<std::int32_t>(angleRandom & 2047u);
        const double angleRadians = static_cast<double>(angle) * turnScale;
        const double horizontalSpeed = static_cast<double>(speedRandom & 7u) +
            1.0 + static_cast<double>((spinRandom >> 8) & 3u);

        BuildSprite visual = parent;
        visual.position.z -= static_cast<double>(heightRandom % (47u << 8));
        visual.status = ConEffectSpriteStatus;
        visual.texture = static_cast<std::int16_t>(tile);
        visual.flags = static_cast<std::uint16_t>(spinRandom & 12u);
        visual.shade = -32;
        visual.clipDistance = 0;
        visual.xRepeat = 8;
        visual.yRepeat = 8;
        visual.angle = static_cast<std::int16_t>(angle);
        visual.owner = static_cast<std::int16_t>(parentSpriteIndex);
        visual.xVelocity = static_cast<std::int16_t>(
            std::clamp(std::lround(horizontalSpeed), 0l, 32767l));
        visual.yVelocity = 0;
        visual.zVelocity = static_cast<std::int16_t>(
            -static_cast<std::int32_t>(spinRandom & 511u));
        visual.extra = TransientSpriteExtra;
        visual.voxelAsset = -1;
        visual.voxelScale = 32.0;

        std::int32_t spriteIndex = -1;
        for (std::size_t index = 0; index < imports_->world->sprites.size(); ++index)
        {
            BuildSprite &candidate = imports_->world->sprites[index];
            if (candidate.status != ConEffectSpriteStatus || candidate.texture >= 0 ||
                (candidate.flags & HiddenSpriteFlag) == 0)
                continue;
            candidate = visual;
            spriteIndex = static_cast<std::int32_t>(index);
            break;
        }
        if (spriteIndex < 0)
            spriteIndex = imports_->sprites->Create(visual);
        if (spriteIndex < 0)
        {
            for (std::size_t index = conEffectParticles_.size();
                 index > firstNewParticle; --index)
                HideProjectileSprite(conEffectParticles_[index - 1].spriteIndex);
            conEffectParticles_.resize(firstNewParticle);
            return false;
        }

        ConEffectParticle particle;
        particle.spriteIndex = spriteIndex;
        particle.velocity = {
            std::cos(angleRadians) * horizontalSpeed,
            std::sin(angleRadians) * horizontalSpeed,
            static_cast<double>(visual.zVelocity)
        };
        particle.remaining = ConEffectLifetime;
        conEffectParticles_.push_back(particle);
    }
    return true;
}

bool Duke3DActorSystem::CanShootFromCon(std::size_t spriteIndex,
                                        std::int32_t projectileTile) const noexcept
{
    if (projectileTile < 0 || projectileTile > INT16_MAX)
        return false;

    const Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive || !imports_ || !imports_->sprites)
        return false;

    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    const Duke3DActorDefinition *definition = FindDefinition(actor->baseTile);
    return sprite && sprite->sector >= 0 && definition &&
        definition->attackType == Duke3DActorAttackType::Ranged &&
        definition->projectileSpeed > 0.0 &&
        definition->projectileDamage > 0;
}

bool Duke3DActorSystem::ShootFromCon(std::size_t spriteIndex,
                                     std::int32_t projectileTile)
{
    if (!CanShootFromCon(spriteIndex, projectileTile))
        return false;

    const Actor *actor = FindActor(spriteIndex);
    if (!actor) return false;

    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    const Duke3DActorDefinition *registered = FindDefinition(actor->baseTile);
    if (!sprite || !registered)
        return false;

    Duke3DActorDefinition shotDefinition = *registered;
    shotDefinition.projectileTile = projectileTile;
    LaunchProjectile(*actor, *sprite, shotDefinition, imports_->world->camera.position);
    return true;
}

bool Duke3DActorSystem::CanPlayConSound(std::size_t spriteIndex,
                                        std::int32_t soundNumber) const noexcept
{
    if (soundNumber < 0 || soundNumber > 449)
        return false;

    const Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive || !imports_ || !imports_->sprites)
        return false;

    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    return sprite && sprite->sector >= 0 &&
        imports_->world &&
        static_cast<std::size_t>(sprite->sector) < imports_->world->sectors.size();
}

bool Duke3DActorSystem::CanPlayGlobalConSound(std::int32_t soundNumber) const noexcept
{
    return soundNumber >= 0 && soundNumber <= 449;
}

bool Duke3DActorSystem::PlayConSound(std::size_t spriteIndex,
                                     std::int32_t soundNumber,
                                     bool onlyIfNotPlaying)
{
    if (!CanPlayConSound(spriteIndex, soundNumber) || !sounds_)
        return false;

    if (onlyIfNotPlaying && sounds_->IsNumberedPlaying(soundNumber))
        return false;

    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!sprite) return false;
    return sounds_->PlayNumberedAt(soundNumber, sprite->position,
        sprite->sector, {}, false, static_cast<std::int32_t>(spriteIndex)) > 0;
}

bool Duke3DActorSystem::CanPlayConSoundFromYVelocity(
    std::size_t spriteIndex) const noexcept
{
    const BuildSprite *sprite = imports_ && imports_->sprites
        ? imports_->sprites->Get(spriteIndex) : nullptr;
    return sprite && CanPlayConSound(spriteIndex, sprite->yVelocity);
}

bool Duke3DActorSystem::PlayConSoundFromYVelocity(std::size_t spriteIndex)
{
    if (!CanPlayConSoundFromYVelocity(spriteIndex))
        return false;
    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    return sprite && PlayConSound(spriteIndex, sprite->yVelocity, true);
}

bool Duke3DActorSystem::PlayGlobalConSound(std::int32_t soundNumber,
                                           std::int32_t playerSpriteIndex)
{
    if (!CanPlayGlobalConSound(soundNumber) || !sounds_)
        return false;

    if (playerSpriteIndex >= 0 && imports_ && imports_->sprites)
    {
        const BuildSprite *playerSprite = imports_->sprites->Get(
            static_cast<std::size_t>(playerSpriteIndex));
        if (playerSprite && playerSprite->sector >= 0)
            return sounds_->PlayNumberedAt(soundNumber, playerSprite->position,
                playerSprite->sector, {}, false, playerSpriteIndex) > 0;
    }

    // Headless/menu contexts have no player sprite; retain the command as a
    // centered direct sound rather than failing the containing actor script.
    return sounds_->PlayNumbered(soundNumber) > 0;
}

bool Duke3DActorSystem::StopConSound(std::int32_t soundNumber)
{
    if (!CanPlayGlobalConSound(soundNumber) || !sounds_)
        return false;
    return sounds_->StopAllNumbered(soundNumber) > 0;
}

bool Duke3DActorSystem::CanMutateActorSprite(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive || !imports_ || !imports_->sprites)
        return false;
    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    return sprite && sprite->texture >= 0 && sprite->sector >= 0;
}

bool Duke3DActorSystem::CanSetActorSleepTime(std::size_t spriteIndex,
                                                std::int32_t ticks) const noexcept
{
    if (ticks < 0 || ticks > INT16_MAX || !imports_ || !imports_->world ||
        !imports_->sprites)
        return false;

    const Actor *actor = FindActor(spriteIndex);
    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    return actor && actor->alive && sprite && sprite->sector >= 0 &&
        static_cast<std::size_t>(sprite->sector) < imports_->world->sectors.size();
}

bool Duke3DActorSystem::SetActorSleepTime(std::size_t spriteIndex,
                                          std::int32_t ticks) noexcept
{
    if (!CanSetActorSleepTime(spriteIndex, ticks))
        return false;

    Actor *actor = FindActor(spriteIndex);
    if (!actor) return false;
    actor->sleepTimerTicks = ticks;
    actor->sleepTicAccumulator = 0.0;
    actor->sleepTimerArmed = ticks > 0;
    actor->sleeping = false;
    return true;
}

bool Duke3DActorSystem::IsActorSleeping(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor && actor->alive && actor->sleeping;
}

std::int32_t Duke3DActorSystem::GetActorSleepTimerTicks(
    std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor ? actor->sleepTimerTicks : -1;
}

bool Duke3DActorSystem::CanFallFromCon(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive || !imports_ || !imports_->world ||
        !imports_->sprites || !imports_->geometry)
        return false;

    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    return sprite && sprite->sector >= 0 &&
        static_cast<std::size_t>(sprite->sector) < imports_->world->sectors.size();
}

bool Duke3DActorSystem::ApplyConFall(std::size_t spriteIndex,
                                     std::int32_t gravity) noexcept
{
    if (!CanFallFromCon(spriteIndex) || gravity < 0 || gravity > 1000000)
        return false;

    Actor *actor = FindActor(spriteIndex);
    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!actor || !sprite)
        return false;

    const BuildSector &sector =
        imports_->world->sectors[static_cast<std::size_t>(sprite->sector)];
    const bool floorSpace = (sector.floorFlags & 1u) != 0 &&
        sector.ceilingPalette == 0 &&
        (sector.floorTexture == 80 || sector.floorTexture == 84);
    const bool ceilingSpace = (sector.ceilingFlags & 1u) != 0 &&
        sector.ceilingPalette == 0 &&
        (sector.ceilingTexture == 80 || sector.ceilingTexture == 84);

    std::int32_t gravityStep = gravity;
    if (floorSpace)
        gravityStep = 0;
    else if (ceilingSpace || sector.lotag == 2)
        gravityStep /= 6;

    if (sector.lotag == 2 && actor->verticalVelocity > 3122.0)
        actor->verticalVelocity = 3144.0;
    if (actor->verticalVelocity < 6144.0)
        actor->verticalVelocity = std::min(
            6144.0, actor->verticalVelocity + static_cast<double>(gravityStep));
    else
        actor->verticalVelocity = 6144.0;

    actor->conFallActiveThisTick = true;
    sprite->xOffset = 0;
    sprite->yOffset = 0;
    return true;
}

bool Duke3DActorSystem::CanAdjustActorHeight(const BuildSprite &sprite) const noexcept
{
    if (!imports_ || !imports_->world || sprite.texture < 0 ||
        static_cast<std::size_t>(sprite.texture) >= imports_->world->artTiles.size() ||
        sprite.sector < 0 ||
        static_cast<std::size_t>(sprite.sector) >= imports_->world->sectors.size())
        return false;

    const BuildArtTileInfo &tile =
        imports_->world->artTiles[static_cast<std::size_t>(sprite.texture)];
    if (!tile.valid || tile.height == 0)
        return false;

    const BuildSector &sector =
        imports_->world->sectors[static_cast<std::size_t>(sprite.sector)];
    const std::int64_t clearance = static_cast<std::int64_t>(sector.floorZ) -
        static_cast<std::int64_t>(sector.ceilingZ);
    const std::int64_t currentHeight =
        static_cast<std::int64_t>(sprite.yRepeat) *
        (static_cast<std::int64_t>(tile.height) + 8) * 4;
    return clearance > currentHeight;
}

bool Duke3DActorSystem::SetActorSizeTo(std::size_t spriteIndex,
                                       std::int32_t xRepeat,
                                       std::int32_t yRepeat) noexcept
{
    if (!CanMutateActorSprite(spriteIndex) || xRepeat < 0 || xRepeat > 255 ||
        yRepeat < 0 || yRepeat > 255)
        return false;

    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!sprite) return false;

    if (sprite->xRepeat < xRepeat) ++sprite->xRepeat;
    else if (sprite->xRepeat > xRepeat) --sprite->xRepeat;

    if (sprite->yRepeat > yRepeat)
        --sprite->yRepeat;
    else if (sprite->yRepeat < yRepeat && CanAdjustActorHeight(*sprite))
        ++sprite->yRepeat;

    return true;
}

bool Duke3DActorSystem::SetActorSizeAt(std::size_t spriteIndex,
                                       std::int32_t xRepeat,
                                       std::int32_t yRepeat) noexcept
{
    if (!CanMutateActorSprite(spriteIndex) || xRepeat < 0 || xRepeat > 255 ||
        yRepeat < 0 || yRepeat > 255)
        return false;

    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!sprite) return false;
    sprite->xRepeat = static_cast<std::uint8_t>(xRepeat);
    sprite->yRepeat = static_cast<std::uint8_t>(yRepeat);
    return true;
}

bool Duke3DActorSystem::SetActorCstat(std::size_t spriteIndex,
                                      std::int32_t flags) noexcept
{
    if (!CanMutateActorSprite(spriteIndex) ||
        flags < std::numeric_limits<std::int16_t>::min() ||
        flags > std::numeric_limits<std::uint16_t>::max())
        return false;

    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!sprite) return false;
    sprite->flags = static_cast<std::uint16_t>(flags);
    return true;
}

bool Duke3DActorSystem::AddActorCstat(std::size_t spriteIndex,
                                      std::int32_t flags) noexcept
{
    if (!CanMutateActorSprite(spriteIndex) ||
        flags < std::numeric_limits<std::int16_t>::min() ||
        flags > std::numeric_limits<std::uint16_t>::max())
        return false;

    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!sprite) return false;
    sprite->flags = static_cast<std::uint16_t>(
        sprite->flags | static_cast<std::uint16_t>(flags));
    return true;
}

bool Duke3DActorSystem::SetActorPalette(std::size_t spriteIndex,
                                        std::int32_t palette) noexcept
{
    if (!CanMutateActorSprite(spriteIndex) || palette < 0 || palette > 255)
        return false;

    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    Actor *actor = FindActor(spriteIndex);
    if (!sprite || !actor || !actor->alive) return false;
    actor->previousPalette = sprite->palette;
    sprite->palette = static_cast<std::uint8_t>(palette);
    return true;
}

bool Duke3DActorSystem::RestoreActorPalette(std::size_t spriteIndex) noexcept
{
    if (!CanMutateActorSprite(spriteIndex))
        return false;

    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    Actor *actor = FindActor(spriteIndex);
    if (!sprite || !actor || !actor->alive)
        return false;

    sprite->palette = actor->previousPalette;
    actor->previousPalette = 0;
    return true;
}

bool Duke3DActorSystem::SetActorClipDistance(
    std::size_t spriteIndex, std::int32_t distance) noexcept
{
    if (!CanMutateActorSprite(spriteIndex) || distance < 0 || distance > 255)
        return false;

    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!sprite) return false;
    sprite->clipDistance = static_cast<std::uint8_t>(distance);
    return true;
}

bool Duke3DActorSystem::ApplyEffect(std::size_t spriteIndex,
                                    Duke3DActorEffect effect,
                                    double durationSeconds) noexcept
{
    if (!std::isfinite(durationSeconds) || durationSeconds <= 0.0 ||
        effect == Duke3DActorEffect::None)
        return false;

    Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive) return false;

    actor->effect = effect;
    actor->effectRemaining = std::min(durationSeconds, 120.0);
    if (effect == Duke3DActorEffect::Frozen)
    {
        actor->state = Duke3DActorState::Pain;
        actor->stateTimer = actor->effectRemaining;
    }
    return true;
}

bool Duke3DActorSystem::HasLivingActorWithinRadius(const BuildVector3 &position,
                                                    std::int32_t sector,
                                                    double radius) const noexcept
{
    if (!imports_ || !imports_->sprites || !imports_->geometry || radius <= 0.0)
        return false;

    const double radiusSquared = radius * radius;
    for (const Actor &actor : actors_)
    {
        if (!actor.alive) continue;
        const BuildSprite *sprite = imports_->sprites->Get(actor.spriteIndex);
        if (!sprite || sprite->sector < 0) continue;

        const double dx = sprite->position.x - position.x;
        const double dy = sprite->position.y - position.y;
        const double actorEyeZ = sprite->position.z - 38.0 * 256.0;
        const double dz = actorEyeZ - position.z;
        if (dx * dx + dy * dy + dz * dz > radiusSquared) continue;
        if (sector >= 0 && !imports_->geometry->CanSee(
                position, sector,
                { sprite->position.x, sprite->position.y, actorEyeZ }, sprite->sector))
            continue;
        return true;
    }
    return false;
}

void Duke3DActorSystem::ApplyRadiusDamage(const BuildVector3 &position,
                                          std::int32_t sector,
                                          double radius,
                                          std::int32_t damage,
                                          bool byPlayerWeapon,
                                          std::int32_t damageSourceTile) noexcept
{
    if (!imports_ || !imports_->world || radius <= 0.0 || damage <= 0)
        return;

    const double radiusSquared = radius * radius;
    for (Actor &actor : actors_)
    {
        if (!actor.alive) continue;
        BuildSprite *sprite = imports_->sprites->Get(actor.spriteIndex);
        if (!sprite || sprite->sector < 0) continue;

        const BuildVector3 target{
            sprite->position.x,
            sprite->position.y,
            sprite->position.z - 38.0 * 256.0
        };
        const double dx = target.x - position.x;
        const double dy = target.y - position.y;
        const double dz = target.z - position.z;
        const double distanceSquared = dx * dx + dy * dy + dz * dz;
        if (distanceSquared > radiusSquared) continue;

        if (sector >= 0 && !imports_->geometry->CanSee(
                position, sector, target, sprite->sector))
            continue;

        const double distance = std::sqrt(distanceSquared);
        const double scale = std::max(0.0, 1.0 - distance / radius);
        const std::int32_t scaledDamage = std::max(1, static_cast<std::int32_t>(
            std::lround(static_cast<double>(damage) * scale)));
        ApplyDamage(actor.spriteIndex, scaledDamage, byPlayerWeapon,
                    damageSourceTile);
    }
}

bool Duke3DActorSystem::CanApplyConHitRadius(
    std::size_t sourceSpriteIndex, std::int32_t radius,
    std::int32_t weakest, std::int32_t weak,
    std::int32_t medium, std::int32_t tough) const noexcept
{
    if (!imports_ || !imports_->world || !imports_->geometry || !imports_->sprites ||
        radius <= 0 || radius > 65535 ||
        weakest <= 0 || weakest > weak || weak > medium || medium > tough ||
        tough > 1000000)
        return false;

    const BuildSprite *source = imports_->sprites->Get(sourceSpriteIndex);
    return source && source->texture >= 0 && source->texture != 1646 &&
        source->sector >= 0 &&
        static_cast<std::size_t>(source->sector) < imports_->world->sectors.size();
}

bool Duke3DActorSystem::ApplyConHitRadius(
    std::size_t sourceSpriteIndex, std::int32_t radius,
    std::int32_t weakest, std::int32_t weak,
    std::int32_t medium, std::int32_t tough,
    Duke3DPlayerController &player)
{
    if (!CanApplyConHitRadius(sourceSpriteIndex, radius, weakest, weak, medium, tough))
        return false;

    const BuildSprite *source = imports_->sprites->Get(sourceSpriteIndex);
    if (!source) return false;
    const BuildWorld &world = *imports_->world;
    const BuildVector3 sourceOrigin{
        source->position.x,
        source->position.y,
        source->position.z - 12.0 * 256.0
    };
    // Atomic records RPG as the source for rocket splash; other ordinary
    // radius damage is reported as RADIUSEXPLOSION. SHRINKSPARK is rejected
    // by CanApplyConHitRadius because its original effect is not HP damage.
    const std::int32_t damageSourceTile = source->texture == 2605 ? 2605 : 1670;

    const auto damageAtDistance = [this, radius, weakest, weak, medium, tough](
        double distance)
    {
        std::int32_t minimum = weakest;
        std::int32_t maximum = weak;
        if (distance < static_cast<double>(radius) / 3.0)
        {
            minimum = medium;
            maximum = tough;
        } else if (distance < static_cast<double>(radius) * (2.0 / 3.0))
        {
            minimum = weak;
            maximum = medium;
        }

        if (maximum == minimum) ++maximum;
        conHitRadiusRandomSeed_ =
            conHitRadiusRandomSeed_ * 1664525u + 1013904223u;
        return minimum + static_cast<std::int32_t>(
            conHitRadiusRandomSeed_ % static_cast<std::uint32_t>(maximum - minimum));
    };

    const auto knockbackSpeedAtDistance = [radius](double distance)
    {
        const double maximumSpeed = std::min(128.0,
            static_cast<double>(radius) * 0.0625);
        const double falloff = std::clamp(
            1.0 - distance / static_cast<double>(radius), 0.0, 1.0);
        return maximumSpeed * falloff;
    };

    const std::int32_t playerSpriteIndex = player.GetPlayerSpriteIndex();
    const BuildSprite *playerSprite = playerSpriteIndex >= 0 &&
        static_cast<std::size_t>(playerSpriteIndex) < world.sprites.size()
        ? &world.sprites[static_cast<std::size_t>(playerSpriteIndex)] : nullptr;
    const std::int32_t playerSector = playerSprite && playerSprite->sector >= 0
        ? playerSprite->sector : world.camera.sector;
    const BuildVector3 playerPosition = playerSprite
        ? playerSprite->position : world.camera.position;
    if (player.GetState().GetHealth() > 0 && playerSector >= 0 &&
        static_cast<std::size_t>(playerSector) < world.sectors.size())
    {
        const double dx = playerPosition.x - source->position.x;
        const double dy = playerPosition.y - source->position.y;
        const double distance = std::hypot(dx, dy);
        if (distance < static_cast<double>(radius))
        {
            BuildVector3 playerTarget = playerPosition;
            playerTarget.z -= 8.0 * 256.0;
            if (imports_->geometry->CanSee(sourceOrigin, source->sector,
                                           playerTarget, playerSector))
            {
                player.Damage(damageAtDistance(distance), Duke3DDamageType::Explosion);
                player.ApplyRadialKnockback({ dx, dy },
                    knockbackSpeedAtDistance(distance));
            }
        }
    }

    for (Actor &targetActor : actors_)
    {
        if (!targetActor.alive || targetActor.spriteIndex == sourceSpriteIndex)
            continue;
        BuildSprite *target = imports_->sprites->Get(targetActor.spriteIndex);
        if (!target || target->texture < 0 || target->sector < 0 ||
            static_cast<std::size_t>(target->sector) >= world.sectors.size())
            continue;

        const double dx = target->position.x - source->position.x;
        const double dy = target->position.y - source->position.y;
        const double distance = std::hypot(dx, dy);
        if (distance >= static_cast<double>(radius))
            continue;

        BuildVector3 targetPosition = target->position;
        targetPosition.z -= 8.0 * 256.0;
        if (!imports_->geometry->CanSee(sourceOrigin, source->sector,
                                        targetPosition, target->sector))
            continue;

        const std::int32_t damage = damageAtDistance(distance);
        (void)ApplyDamage(targetActor.spriteIndex, damage, false, damageSourceTile);

        // CON-controlled and native AI actors share this collision-clipped
        // outward shove. It is deliberately a one-tic approximation rather
        // than Atomic's mass-, vertical- and status-list-dependent impulse.
        if (targetActor.alive && distance > 1.0)
        {
            const double pushSpeed = knockbackSpeedAtDistance(distance);
            if (pushSpeed > 0.01)
            {
                const Duke3DActorDefinition *definition =
                    FindDefinition(targetActor.baseTile);
                const double collisionRadius = definition
                    ? definition->collisionRadius : 64.0;
                const BuildMoveResult pushed = imports_->geometry->ClipMove(
                    target->position, target->sector,
                    { dx / distance * pushSpeed, dy / distance * pushSpeed },
                    collisionRadius, 66.0 * 256.0, 0.0, ActorClipMask);
                if (targetActor.stayPutSector < 0 ||
                    pushed.sector == targetActor.stayPutSector)
                {
                    target->position = pushed.position;
                    target->sector = static_cast<std::int16_t>(pushed.sector);
                    targetActor.lastMoveHitWall = pushed.hitWall >= 0;
                }
            }
        }
    }

    // Registered breakables and explosives take the same damage path as
    // direct weapon hits, preserving broken tiles, save state and chain blasts.
    // Unregistered decorative sprites are deliberately not treated as props.
    if (worldObjects_)
    {
        for (std::size_t index = 0; index < world.sprites.size(); ++index)
        {
            if (index == sourceSpriteIndex || FindActor(index) ||
                !worldObjects_->CanDamage(index))
                continue;
            const BuildSprite *target = imports_->sprites->Get(index);
            if (!target || target->texture < 0 || target->status < 0 ||
                (target->flags & 0x8000u) != 0 || target->sector < 0 ||
                static_cast<std::size_t>(target->sector) >= world.sectors.size())
                continue;

            const double distance = std::hypot(
                target->position.x - source->position.x,
                target->position.y - source->position.y);
            if (distance >= static_cast<double>(radius))
                continue;

            BuildVector3 targetPosition = target->position;
            targetPosition.z -= 8.0 * 256.0;
            if (!imports_->geometry->CanSee(sourceOrigin, source->sector,
                                            targetPosition, target->sector))
                continue;

            (void)worldObjects_->ApplyDamage(index, damageAtDistance(distance));
        }
        (void)worldObjects_->ApplyRadiusGlassDamage(
            sourceOrigin, source->sector, static_cast<double>(radius),
            static_cast<std::int32_t>(sourceSpriteIndex));
    }
    return true;
}
const BuildSprite *Duke3DActorSystem::GetHolodukeSprite() const noexcept
{
    if (!imports_ || !imports_->sprites || holodukeSpriteIndex_ < 0)
        return nullptr;
    const BuildSprite *sprite = imports_->sprites->Get(
        static_cast<std::size_t>(holodukeSpriteIndex_));
    if (!sprite || sprite->texture != HolodukeTile ||
        sprite->extra != TransientSpriteExtra ||
        (sprite->flags & HiddenSpriteFlag) != 0)
        return nullptr;
    return sprite;
}

void Duke3DActorSystem::HideHolodukeSprite() noexcept
{
    if (imports_ && imports_->sprites && holodukeSpriteIndex_ >= 0)
    {
        BuildSprite *sprite = imports_->sprites->Get(
            static_cast<std::size_t>(holodukeSpriteIndex_));
        if (sprite)
        {
            sprite->texture = -1;
            sprite->flags = static_cast<std::uint16_t>(
                sprite->flags | HiddenSpriteFlag);
            sprite->extra = TransientSpriteExtra;
            sprite->status = HolodukeSpriteStatus;
        }
    }
    holodukeSpriteIndex_ = -1;
    holodukeAnimationTicAccumulator_ = 0.0;
}

void Duke3DActorSystem::UpdateHoloduke(const Duke3DPlayerController &player,
                                       double deltaSeconds)
{
    if (!imports_ || !imports_->world || !imports_->sprites)
        return;
    const Duke3DPlayerState &playerState = player.GetState();
    if (!playerState.IsHolodukeDeployed() ||
        playerState.GetInventoryCount(Duke3DInventoryItem::Holoduke) <= 0)
    {
        HideHolodukeSprite();
        return;
    }

    BuildSprite *sprite = holodukeSpriteIndex_ >= 0
        ? imports_->sprites->Get(static_cast<std::size_t>(holodukeSpriteIndex_))
        : nullptr;
    if (!sprite)
    {
        holodukeSpriteIndex_ = -1;
        for (std::size_t index = 0; index < imports_->world->sprites.size(); ++index)
        {
            BuildSprite &candidate = imports_->world->sprites[index];
            if (candidate.status == HolodukeSpriteStatus &&
                candidate.extra == TransientSpriteExtra &&
                (candidate.flags & HiddenSpriteFlag) != 0)
            {
                holodukeSpriteIndex_ = static_cast<std::int32_t>(index);
                sprite = &candidate;
                break;
            }
        }
    }

    if (!sprite)
    {
        BuildSprite decoy;
        decoy.position = {
            playerState.GetHolodukePositionX(),
            playerState.GetHolodukePositionY(),
            playerState.GetHolodukePositionZ()
        };
        decoy.sector = static_cast<std::int16_t>(playerState.GetHolodukeSector());
        decoy.angle = static_cast<std::int16_t>(playerState.GetHolodukeAngle());
        decoy.status = HolodukeSpriteStatus;
        decoy.texture = static_cast<std::int16_t>(HolodukeTile);
        decoy.owner = -1;
        decoy.flags = 1u;
        decoy.extra = TransientSpriteExtra;
        decoy.shade = -12;
        decoy.clipDistance = 64;
        decoy.xRepeat = 4;
        decoy.yRepeat = 4;
        holodukeSpriteIndex_ = imports_->sprites->Create(decoy);
        sprite = holodukeSpriteIndex_ >= 0
            ? imports_->sprites->Get(static_cast<std::size_t>(holodukeSpriteIndex_))
            : nullptr;
    }

    if (!sprite) return;
    if (sprite->texture < 0 || (sprite->flags & HiddenSpriteFlag) != 0)
    {
        sprite->position = {
            playerState.GetHolodukePositionX(),
            playerState.GetHolodukePositionY(),
            playerState.GetHolodukePositionZ()
        };
        sprite->sector = static_cast<std::int16_t>(playerState.GetHolodukeSector());
        sprite->angle = static_cast<std::int16_t>(playerState.GetHolodukeAngle());
        sprite->texture = static_cast<std::int16_t>(HolodukeTile);
        sprite->owner = -1;
        sprite->flags = 1u;
        sprite->extra = TransientSpriteExtra;
        sprite->shade = -12;
        sprite->clipDistance = 64;
        sprite->xRepeat = 4;
        sprite->yRepeat = 4;
    }

    if (std::isfinite(deltaSeconds) && deltaSeconds > 0.0)
    {
        holodukeAnimationTicAccumulator_ += std::min(deltaSeconds, 0.1) * 30.0;
        const std::int32_t animationTics = static_cast<std::int32_t>(
            std::floor(holodukeAnimationTicAccumulator_));
        if (animationTics > 0)
        {
            sprite->xRepeat = static_cast<std::uint8_t>(std::min(
                42, static_cast<std::int32_t>(sprite->xRepeat) + animationTics * 4));
            sprite->yRepeat = static_cast<std::uint8_t>(std::min(
                36, static_cast<std::int32_t>(sprite->yRepeat) + animationTics * 4));
            holodukeAnimationTicAccumulator_ -= animationTics;
        }
    }
}

bool Duke3DActorSystem::CanSpawnConGlass(
    std::size_t parentSpriteIndex, std::int32_t count) const noexcept
{
    return CanSpawnConEffect(parentSpriteIndex, GlassPiecesTile, count, false);
}

bool Duke3DActorSystem::SpawnConGlass(
    std::size_t parentSpriteIndex, std::int32_t count)
{
    if (!CanSpawnConGlass(parentSpriteIndex, count))
        return false;
    if (count == 0) return true;

    const BuildSprite *parentPointer = imports_->sprites->Get(parentSpriteIndex);
    if (!parentPointer) return false;
    const BuildSprite parent = *parentPointer;
    const std::size_t firstNewParticle = conEffectParticles_.size();
    conEffectParticles_.reserve(firstNewParticle + static_cast<std::size_t>(count));
    constexpr double TurnScale = 6.28318530717958647692 / 2048.0;

    for (std::int32_t remaining = count; remaining > 0; --remaining)
    {
        const std::uint32_t angleRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t heightRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t shadeRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t horizontalRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::uint32_t verticalRandom = NextConEffectRandom(conEffectRandomSeed_);
        const std::int32_t angle = static_cast<std::int32_t>(angleRandom & 2047u);
        const std::int32_t horizontalSpeed =
            32 + static_cast<std::int32_t>(horizontalRandom & 63u);
        const std::int32_t verticalSpeed =
            -512 - static_cast<std::int32_t>(verticalRandom & 2047u);

        BuildSprite visual;
        visual.position = parent.position;
        visual.position.z -= static_cast<double>((heightRandom & 16u) << 8);
        visual.sector = parent.sector;
        visual.status = ConEffectSpriteStatus;
        visual.texture = static_cast<std::int16_t>(
            GlassPiecesTile + (remaining % 3));
        visual.flags = 0;
        visual.palette = parent.palette;
        visual.shade = static_cast<std::int8_t>(shadeRandom & 15u);
        visual.clipDistance = 0;
        visual.xRepeat = 36;
        visual.yRepeat = 36;
        visual.angle = static_cast<std::int16_t>(angle);
        visual.owner = static_cast<std::int16_t>(parentSpriteIndex);
        visual.xVelocity = static_cast<std::int16_t>(horizontalSpeed);
        visual.yVelocity = 0;
        visual.zVelocity = static_cast<std::int16_t>(verticalSpeed);
        visual.extra = TransientSpriteExtra;
        visual.voxelAsset = -1;
        visual.voxelScale = 32.0;

        std::int32_t spriteIndex = -1;
        for (std::size_t index = 0; index < imports_->world->sprites.size(); ++index)
        {
            BuildSprite &candidate = imports_->world->sprites[index];
            if (candidate.status != ConEffectSpriteStatus || candidate.texture >= 0 ||
                (candidate.flags & HiddenSpriteFlag) == 0)
                continue;
            candidate = visual;
            spriteIndex = static_cast<std::int32_t>(index);
            break;
        }
        if (spriteIndex < 0)
            spriteIndex = imports_->sprites->Create(visual);
        if (spriteIndex < 0)
        {
            for (std::size_t index = conEffectParticles_.size();
                 index > firstNewParticle; --index)
                HideProjectileSprite(conEffectParticles_[index - 1].spriteIndex);
            conEffectParticles_.resize(firstNewParticle);
            return false;
        }

        const double angleRadians = static_cast<double>(angle) * TurnScale;
        ConEffectParticle particle;
        particle.spriteIndex = spriteIndex;
        particle.velocity = {
            std::cos(angleRadians) * horizontalSpeed,
            std::sin(angleRadians) * horizontalSpeed,
            static_cast<double>(verticalSpeed)
        };
        particle.remaining = ConEffectLifetime;
        conEffectParticles_.push_back(particle);
    }
    return true;
}

bool Duke3DActorSystem::SpawnGlassFragmentsAt(
    const BuildVector3 &position, std::int32_t sectorIndex, std::int32_t count,
    std::uint8_t palette, Duke3DGlassFragmentStyle style,
    std::int32_t sourceAngle, double sourceZ, std::int32_t tileVariant,
    std::int32_t ownerSpriteIndex)
{
    if (!imports_ || !imports_->world || !imports_->sprites ||
        !std::isfinite(position.x) || !std::isfinite(position.y) ||
        !std::isfinite(position.z) || !std::isfinite(sourceZ) || sectorIndex < 0 ||
        static_cast<std::size_t>(sectorIndex) >= imports_->world->sectors.size() ||
        count < 0 || count > static_cast<std::int32_t>(MaximumConEffectCount) ||
        conEffectParticles_.size() + static_cast<std::size_t>(count) >
            MaximumActiveConEffects ||
        (ownerSpriteIndex >= 0 &&
         (static_cast<std::size_t>(ownerSpriteIndex) >= imports_->world->sprites.size() ||
          ownerSpriteIndex > INT16_MAX)))
        return false;
    if (count == 0) return true;

    const std::size_t firstNewParticle = conEffectParticles_.size();
    conEffectParticles_.reserve(firstNewParticle + static_cast<std::size_t>(count));
    constexpr double TurnScale = 6.28318530717958647692 / 2048.0;
    const auto rollback = [this, firstNewParticle]()
    {
        for (std::size_t index = conEffectParticles_.size();
             index > firstNewParticle; --index)
        {
            const std::int32_t spriteIndex = conEffectParticles_[index - 1].spriteIndex;
            if (spriteIndex < 0) continue;
            BuildSprite *sprite = imports_->sprites->Get(
                static_cast<std::size_t>(spriteIndex));
            if (!sprite) continue;
            sprite->texture = -1;
            sprite->flags = static_cast<std::uint16_t>(sprite->flags | HiddenSpriteFlag);
            sprite->extra = TransientSpriteExtra;
            sprite->status = ConEffectSpriteStatus;
        }
        conEffectParticles_.resize(firstNewParticle);
    };

    const BuildSector &sector =
        imports_->world->sectors[static_cast<std::size_t>(sectorIndex)];
    for (std::int32_t piece = 0; piece < count; ++piece)
    {
        std::uint32_t angleRandom = 0;
        std::uint32_t heightRandom = 0;
        std::uint32_t shadeRandom = 0;
        std::uint32_t horizontalRandom = 0;
        std::uint32_t verticalRandom = 0;
        std::uint32_t paletteRandom = 0;

        switch (style)
        {
        case Duke3DGlassFragmentStyle::Sprite:
            angleRandom = NextConEffectRandom(conEffectRandomSeed_);
            heightRandom = NextConEffectRandom(conEffectRandomSeed_);
            shadeRandom = NextConEffectRandom(conEffectRandomSeed_);
            horizontalRandom = NextConEffectRandom(conEffectRandomSeed_);
            verticalRandom = NextConEffectRandom(conEffectRandomSeed_);
            break;
        case Duke3DGlassFragmentStyle::Ceiling:
            angleRandom = NextConEffectRandom(conEffectRandomSeed_);
            heightRandom = NextConEffectRandom(conEffectRandomSeed_);
            horizontalRandom = NextConEffectRandom(conEffectRandomSeed_);
            break;
        case Duke3DGlassFragmentStyle::Wall:
        case Duke3DGlassFragmentStyle::StainedWall:
            heightRandom = NextConEffectRandom(conEffectRandomSeed_);
            horizontalRandom = NextConEffectRandom(conEffectRandomSeed_);
            verticalRandom = NextConEffectRandom(conEffectRandomSeed_);
            if (style == Duke3DGlassFragmentStyle::StainedWall)
                paletteRandom = NextConEffectRandom(conEffectRandomSeed_);
            break;
        }

        std::int32_t angle = static_cast<std::int32_t>(angleRandom & 2047u);
        if (style == Duke3DGlassFragmentStyle::Wall ||
            style == Duke3DGlassFragmentStyle::StainedWall)
            angle = (sourceAngle - 1024) & 2047;

        std::int32_t horizontalSpeed = 32 +
            static_cast<std::int32_t>(horizontalRandom & 63u);
        std::int32_t verticalSpeed =
            -512 - static_cast<std::int32_t>(verticalRandom & 2047u);
        BuildVector3 fragmentPosition = position;
        std::int8_t fragmentShade = static_cast<std::int8_t>(shadeRandom & 15u);
        std::uint8_t fragmentPalette = palette;

        if (style == Duke3DGlassFragmentStyle::Ceiling)
        {
            horizontalSpeed = static_cast<std::int32_t>(horizontalRandom & 31u);
            verticalSpeed = 0;
            fragmentPosition.z += static_cast<double>((heightRandom & 15u) << 8);
            fragmentShade = -32;
        } else if (style == Duke3DGlassFragmentStyle::Wall ||
                   style == Duke3DGlassFragmentStyle::StainedWall)
        {
            const std::int64_t verticalSpan = std::llabs(
                static_cast<std::int64_t>(sector.ceilingZ) - sector.floorZ);
            const std::uint32_t zMask = static_cast<std::uint32_t>(
                std::min<std::int64_t>(verticalSpan, INT32_MAX));
            std::int64_t z = static_cast<std::int64_t>(sector.floorZ) -
                static_cast<std::int64_t>(heightRandom & zMask);
            if (z < -(32ll << 8) || z > (32ll << 8))
            {
                const std::uint32_t fallbackRandom =
                    NextConEffectRandom(conEffectRandomSeed_);
                z = static_cast<std::int64_t>(std::llround(sourceZ)) -
                    (32ll << 8) + static_cast<std::int64_t>(fallbackRandom & ((64u << 8) - 1u));
            }
            fragmentPosition.z = static_cast<double>(z);
            fragmentShade = -32;
            verticalSpeed = style == Duke3DGlassFragmentStyle::StainedWall
                ? -static_cast<std::int32_t>(verticalRandom & 2047u)
                : -static_cast<std::int32_t>(verticalRandom & 1023u);
            if (style == Duke3DGlassFragmentStyle::StainedWall)
                fragmentPalette = static_cast<std::uint8_t>(paletteRandom & 7u);
        }

        const std::int32_t variant = tileVariant >= 0
            ? tileVariant % 3 : (count - piece) % 3;
        BuildSprite visual;
        visual.position = fragmentPosition;
        visual.sector = static_cast<std::int16_t>(sectorIndex);
        visual.status = ConEffectSpriteStatus;
        visual.texture = static_cast<std::int16_t>(GlassPiecesTile + variant);
        visual.flags = 0;
        visual.palette = fragmentPalette;
        visual.shade = fragmentShade;
        visual.clipDistance = 0;
        visual.xRepeat = 36;
        visual.yRepeat = 36;
        visual.angle = static_cast<std::int16_t>(angle);
        visual.owner = static_cast<std::int16_t>(ownerSpriteIndex);
        visual.xVelocity = static_cast<std::int16_t>(horizontalSpeed);
        visual.yVelocity = 0;
        visual.zVelocity = static_cast<std::int16_t>(verticalSpeed);
        visual.extra = TransientSpriteExtra;
        visual.voxelAsset = -1;
        visual.voxelScale = 32.0;

        std::int32_t spriteIndex = -1;
        for (std::size_t index = 0; index < imports_->world->sprites.size(); ++index)
        {
            BuildSprite &candidate = imports_->world->sprites[index];
            if (candidate.status != ConEffectSpriteStatus || candidate.texture >= 0 ||
                (candidate.flags & HiddenSpriteFlag) == 0)
                continue;
            candidate = visual;
            spriteIndex = static_cast<std::int32_t>(index);
            break;
        }
        if (spriteIndex < 0)
            spriteIndex = imports_->sprites->Create(visual);
        if (spriteIndex < 0)
        {
            rollback();
            return false;
        }

        const double radians = static_cast<double>(angle) * TurnScale;
        ConEffectParticle particle;
        particle.spriteIndex = spriteIndex;
        particle.velocity = {
            std::cos(radians) * horizontalSpeed,
            std::sin(radians) * horizontalSpeed,
            static_cast<double>(verticalSpeed)
        };
        particle.remaining = ConEffectLifetime;
        conEffectParticles_.push_back(particle);
    }
    return true;
}

bool Duke3DActorSystem::SpawnWallGlassFragments(
    std::int32_t wallIndex, std::int32_t sectorIndex, std::int32_t count,
    std::uint8_t palette, bool stainedGlass, std::int32_t sourceAngle,
    double sourceZ, std::int32_t ownerSpriteIndex)
{
    if (!imports_ || !imports_->world || !imports_->geometry || !imports_->sprites ||
        wallIndex < 0 ||
        static_cast<std::size_t>(wallIndex) >= imports_->world->walls.size() ||
        count < 0 || count > static_cast<std::int32_t>(MaximumConEffectCount) ||
        !std::isfinite(sourceZ) ||
        conEffectParticles_.size() + static_cast<std::size_t>(count) >
            MaximumActiveConEffects)
        return false;
    if (count == 0) return true;
    if (sectorIndex < 0)
        sectorIndex = imports_->geometry->FindSectorOfWall(wallIndex);
    if (sectorIndex < 0 ||
        static_cast<std::size_t>(sectorIndex) >= imports_->world->sectors.size())
        return false;

    const BuildWall &wall = imports_->world->walls[static_cast<std::size_t>(wallIndex)];
    if (wall.point2 >= imports_->world->walls.size())
        return false;
    const BuildWall &end = imports_->world->walls[wall.point2];
    const std::int64_t wallDeltaX = static_cast<std::int64_t>(end.x) - wall.x;
    const std::int64_t wallDeltaY = static_cast<std::int64_t>(end.y) - wall.y;
    const auto sign = [](std::int64_t value) noexcept
    {
        return (value > 0) - (value < 0);
    };

    // Match lotsofglass/lotsofcolourglass: start one map unit off the wall's
    // interior normal, then use integer division by count + 1 for each shard.
    std::int64_t x = static_cast<std::int64_t>(wall.x) - sign(wallDeltaY);
    std::int64_t y = static_cast<std::int64_t>(wall.y) + sign(wallDeltaX);
    const std::int64_t stepX = wallDeltaX / (static_cast<std::int64_t>(count) + 1);
    const std::int64_t stepY = wallDeltaY / (static_cast<std::int64_t>(count) + 1);
    const std::size_t firstNewParticle = conEffectParticles_.size();
    const auto rollback = [this, firstNewParticle]()
    {
        for (std::size_t index = conEffectParticles_.size();
             index > firstNewParticle; --index)
            HideProjectileSprite(conEffectParticles_[index - 1].spriteIndex);
        conEffectParticles_.resize(firstNewParticle);
    };

    const Duke3DGlassFragmentStyle style = stainedGlass
        ? Duke3DGlassFragmentStyle::StainedWall
        : Duke3DGlassFragmentStyle::Wall;
    for (std::int32_t piece = count; piece > 0; --piece)
    {
        x += stepX;
        y += stepY;
        const std::int32_t fragmentSector = imports_->geometry->FindSector(
            { static_cast<double>(x), static_cast<double>(y) }, sectorIndex);
        if (fragmentSector < 0 ||
            static_cast<std::size_t>(fragmentSector) >= imports_->world->sectors.size())
            continue;

        if (!SpawnGlassFragmentsAt(
                { static_cast<double>(x), static_cast<double>(y), sourceZ },
                fragmentSector, 1, palette, style, sourceAngle, sourceZ,
                piece % 3, ownerSpriteIndex))
        {
            rollback();
            return false;
        }
    }
    return true;
}

bool Duke3DActorSystem::SpawnCeilingGlass(
    std::int32_t sectorIndex, std::int32_t count,
    std::int32_t ownerSpriteIndex)
{
    if (!imports_ || !imports_->world || !imports_->sprites || sectorIndex < 0 ||
        static_cast<std::size_t>(sectorIndex) >= imports_->world->sectors.size() ||
        count < 0 || count > static_cast<std::int32_t>(MaximumConEffectCount) ||
        ownerSpriteIndex < -1 ||
        (ownerSpriteIndex >= 0 &&
         (ownerSpriteIndex > INT16_MAX ||
          static_cast<std::size_t>(ownerSpriteIndex) >= imports_->world->sprites.size())))
        return false;
    if (count == 0) return true;

    const BuildSector &sector =
        imports_->world->sectors[static_cast<std::size_t>(sectorIndex)];
    if (sector.wallCount < 2 ||
        static_cast<std::uint64_t>(sector.firstWall) + sector.wallCount >
            imports_->world->walls.size())
        return false;

    // Atomic ceilingglass emits N shards between each sequential wall pair,
    // excluding the final closing edge. Reduce the total evenly only when the
    // native per-edge batch would exceed the shared transient-particle budgets.
    const std::size_t edgeCount = sector.wallCount - 1;
    const std::size_t requestedPieces =
        edgeCount * static_cast<std::size_t>(count);
    const std::size_t availablePieces =
        conEffectParticles_.size() < MaximumActiveConEffects
        ? MaximumActiveConEffects - conEffectParticles_.size() : 0;
    const std::size_t pieceCount = std::min({
        requestedPieces, MaximumConEffectCount, availablePieces
    });
    if (pieceCount == 0)
        return requestedPieces == 0;

    const std::size_t firstNewParticle = conEffectParticles_.size();
    const auto rollback = [this, firstNewParticle]()
    {
        for (std::size_t index = conEffectParticles_.size();
             index > firstNewParticle; --index)
            HideProjectileSprite(conEffectParticles_[index - 1].spriteIndex);
        conEffectParticles_.resize(firstNewParticle);
    };

    for (std::size_t edge = 0; edge < edgeCount; ++edge)
    {
        const std::size_t firstPiece = edge * pieceCount / edgeCount;
        const std::size_t endPiece = (edge + 1) * pieceCount / edgeCount;
        const std::size_t edgePieceCount = endPiece - firstPiece;
        if (edgePieceCount == 0)
            continue;

        const std::size_t wallIndex =
            static_cast<std::size_t>(sector.firstWall) + edge;
        const BuildWall &wall = imports_->world->walls[wallIndex];
        const BuildWall &end = imports_->world->walls[wallIndex + 1];
        const std::int64_t stepX =
            (static_cast<std::int64_t>(end.x) - wall.x) /
            static_cast<std::int64_t>(edgePieceCount + 1);
        const std::int64_t stepY =
            (static_cast<std::int64_t>(end.y) - wall.y) /
            static_cast<std::int64_t>(edgePieceCount + 1);
        std::int64_t x = wall.x;
        std::int64_t y = wall.y;
        for (std::size_t piece = 0; piece < edgePieceCount; ++piece)
        {
            x += stepX;
            y += stepY;
            const BuildVector3 position{
                static_cast<double>(x),
                static_cast<double>(y),
                static_cast<double>(sector.ceilingZ)
            };
            // The stock loop counts j down from N to 1 and uses j modulo 3.
            const std::int32_t tileVariant =
                static_cast<std::int32_t>((edgePieceCount - piece) % 3);
            if (!SpawnGlassFragmentsAt(
                    position, sectorIndex, 1, sector.ceilingPalette,
                    Duke3DGlassFragmentStyle::Ceiling, 0, 0.0,
                    tileVariant, ownerSpriteIndex))
            {
                rollback();
                return false;
            }
        }
    }
    return true;
}

void Duke3DActorSystem::UpdateConEffects(double deltaSeconds)
{
    if (!imports_ || !imports_->world || !imports_->geometry || !imports_->sprites ||
        deltaSeconds <= 0.0)
        return;

    const double ticScale = std::clamp(deltaSeconds * 30.0, 0.0, 3.0);
    const double gravity = conRuntime_
        ? static_cast<double>(conRuntime_->GetGravity()) : ConEffectGravity;
    for (auto particle = conEffectParticles_.begin();
         particle != conEffectParticles_.end();)
    {
        BuildSprite *sprite = particle->spriteIndex >= 0
            ? imports_->sprites->Get(static_cast<std::size_t>(particle->spriteIndex))
            : nullptr;
        particle->remaining -= deltaSeconds;
        if (!sprite || particle->remaining <= 0.0 || sprite->sector < 0 ||
            static_cast<std::size_t>(sprite->sector) >= imports_->world->sectors.size())
        {
            HideProjectileSprite(particle->spriteIndex);
            particle = conEffectParticles_.erase(particle);
            continue;
        }

        const BuildMoveResult moved = imports_->geometry->ClipMove(
            sprite->position, sprite->sector,
            { particle->velocity.x * ticScale, particle->velocity.y * ticScale },
            4.0, 0.0, 0.0, ActorClipMask);
        if (moved.sector < 0 ||
            static_cast<std::size_t>(moved.sector) >= imports_->world->sectors.size())
        {
            HideProjectileSprite(particle->spriteIndex);
            particle = conEffectParticles_.erase(particle);
            continue;
        }
        sprite->position.x = moved.position.x;
        sprite->position.y = moved.position.y;
        sprite->sector = static_cast<std::int16_t>(moved.sector);
        if (moved.hitWall >= 0)
        {
            particle->velocity.x *= -0.35;
            particle->velocity.y *= -0.35;
        }

        particle->velocity.z += gravity * ticScale;
        sprite->position.z += particle->velocity.z * ticScale;
        const BuildVerticalRange range = imports_->geometry->GetZRange(
            sprite->position, sprite->sector, 4.0, ActorClipMask);
        const double ceilingLimit = range.ceilingZ + 64.0;
        const double floorLimit = range.floorZ - 64.0;
        if (sprite->position.z < ceilingLimit)
        {
            sprite->position.z = ceilingLimit;
            particle->velocity.z = std::abs(particle->velocity.z) * 0.25;
        } else if (sprite->position.z > floorLimit)
        {
            sprite->position.z = floorLimit;
            particle->velocity.z = -std::abs(particle->velocity.z) * 0.3;
            particle->velocity.x *= 0.72;
            particle->velocity.y *= 0.72;
            if (std::abs(particle->velocity.z) < 32.0)
                particle->velocity.z = 0.0;
        }

        sprite->angle = static_cast<std::int16_t>(
            (static_cast<std::int32_t>(sprite->angle) + 24) & 2047);
        sprite->xVelocity = static_cast<std::int16_t>(std::clamp(
            std::lround(std::hypot(particle->velocity.x, particle->velocity.y)),
            0l, static_cast<long>(INT16_MAX)));
        sprite->zVelocity = static_cast<std::int16_t>(std::clamp(
            std::lround(particle->velocity.z),
            static_cast<long>(INT16_MIN), static_cast<long>(INT16_MAX)));
        ++particle;
    }
}

void Duke3DActorSystem::FixedUpdate(double deltaSeconds,
                                    Duke3DPlayerController &player)
{
    if (!imports_ || !imports_->world || !imports_->geometry || deltaSeconds <= 0.0)
        return;

    const double step = std::clamp(deltaSeconds, 0.0, 0.1);
    UpdateHoloduke(player, step);
    updatingActors_ = true;
    for (Actor &actor : actors_)
        if (actor.alive) UpdateActor(actor, step, player);
    updatingActors_ = false;
    if (!pendingActors_.empty())
    {
        actors_.insert(actors_.end(), pendingActors_.begin(), pendingActors_.end());
        pendingActors_.clear();
    }
    UpdateRespawnMarkers();
    UpdateProjectiles(step, player);
    UpdateConEffects(step);
}

void Duke3DActorSystem::UpdateRespawnMarkers()
{
    if (!imports_ || !imports_->world || !imports_->sprites)
        return;

    std::vector<std::size_t> readyMarkers;
    auto &sprites = imports_->world->sprites;
    for (std::size_t index = 0; index < sprites.size(); ++index)
    {
        BuildSprite &marker = sprites[index];
        if (marker.texture != RespawnMapMarkerTile ||
            marker.palette == 1 ||
            marker.extra < RespawnMarkerStartCount ||
            marker.extra >= RespawnMarkerConsumedCount)
            continue;

        if (marker.extra < RespawnMarkerSpawnCount)
            ++marker.extra;
        if (marker.extra >= RespawnMarkerSpawnCount)
            readyMarkers.push_back(index);
    }

    for (const std::size_t markerIndex : readyMarkers)
    {
        if (!SpawnRespawnedSprite(markerIndex))
        {
            BuildSprite *marker = imports_->sprites->Get(markerIndex);
            if (marker && marker->texture == RespawnMapMarkerTile)
                marker->extra = static_cast<std::int16_t>(
                    RespawnMarkerSpawnCount - 1);
        }
    }
}

bool Duke3DActorSystem::SpawnRespawnedSprite(std::size_t markerIndex)
{
    if (!imports_ || !imports_->world || !imports_->sprites ||
        imports_->world->sprites.size() >= BuildMaxSprites ||
        markerIndex >= imports_->world->sprites.size() ||
        markerIndex > static_cast<std::size_t>(INT16_MAX))
        return false;

    const BuildSprite marker = imports_->world->sprites[markerIndex];
    const std::int32_t tile = marker.hitag;
    if (marker.texture != RespawnMapMarkerTile ||
        marker.extra < RespawnMarkerSpawnCount ||
        tile < 0 || tile > INT16_MAX)
        return false;

    const Duke3DActorDefinition *definition = FindDefinition(tile);
    if (definition &&
        actors_.size() + pendingActors_.size() >= MaximumConSpawnActors)
        return false;

    BuildSprite spawned = marker;
    spawned.texture = static_cast<std::int16_t>(tile);
    spawned.status = 1;
    spawned.owner = static_cast<std::int16_t>(markerIndex);
    spawned.flags = static_cast<std::uint16_t>(marker.flags & ~HiddenSpriteFlag);
    if (definition)
        spawned.flags = static_cast<std::uint16_t>(spawned.flags | 1u);
    spawned.extra = 0;
    spawned.xVelocity = 0;
    spawned.yVelocity = 0;
    spawned.zVelocity = 0;
    spawned.voxelAsset = -1;
    spawned.voxelScale = 32.0;
    if (spawned.xRepeat == 0) spawned.xRepeat = 16;
    if (spawned.yRepeat == 0) spawned.yRepeat = 32;
    if (spawned.clipDistance == 0) spawned.clipDistance = 32;

    auto &worldSprites = imports_->world->sprites;
    const auto firstTransient = std::find_if(
        worldSprites.begin(), worldSprites.end(),
        [](const BuildSprite &sprite)
        { return sprite.extra == TransientSpriteExtra; });
    const std::size_t createdIndex = static_cast<std::size_t>(
        std::distance(worldSprites.begin(), firstTransient));
    if (markerIndex >= createdIndex)
        return false;

    BuildSprite *storedMarker = imports_->sprites->Get(markerIndex);
    if (!storedMarker) return false;
    storedMarker->flags = static_cast<std::uint16_t>(
        storedMarker->flags | HiddenSpriteFlag);
    storedMarker->extra = RespawnMarkerConsumedCount;

    worldSprites.insert(firstTransient, spawned);

    const auto shiftTransientIndex = [createdIndex](std::int32_t &index)
    {
        if (index >= 0 && static_cast<std::size_t>(index) >= createdIndex)
            ++index;
    };
    for (Projectile &projectile : projectiles_)
        shiftTransientIndex(projectile.spriteIndex);
    for (ImpactEffect &impact : impacts_)
        shiftTransientIndex(impact.spriteIndex);
    for (ConEffectParticle &particle : conEffectParticles_)
        shiftTransientIndex(particle.spriteIndex);
    for (std::int32_t &index : conSpawnedSprites_)
        shiftTransientIndex(index);
    shiftTransientIndex(holodukeSpriteIndex_);

    if (definition)
    {
        static constexpr double HealthScale[] = { 0.75, 1.0, 1.25, 1.5 };
        const double scale = HealthScale[std::min<std::uint8_t>(difficulty_, 3)];
        Actor actor;
        actor.spriteIndex = createdIndex;
        actor.baseTile = tile;
        actor.health = std::max(1, static_cast<std::int32_t>(
            std::lround(static_cast<double>(definition->health) * scale)));
        actor.maximumHealth = actor.health;
        actor.homePosition = spawned.position;
        actor.stayPutSector = definition->stayPut ? spawned.sector : -1;
        actor.patrolOutbound = true;
        actors_.push_back(actor);
    }
    return true;
}

bool Duke3DActorSystem::IsActor(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor && actor->alive;
}

bool Duke3DActorSystem::IsBadGuy(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive) return false;
    const Duke3DActorDefinition *definition = FindDefinition(actor->baseTile);
    return definition && definition->attackType != Duke3DActorAttackType::Passive;
}

bool Duke3DActorSystem::IsActorNotStayPut(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor && actor->alive && actor->stayPutSector == -1;
}

bool Duke3DActorSystem::CanClearActorStayPutMarker(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor && actor->alive;
}

bool Duke3DActorSystem::ClearActorStayPutMarker(std::size_t spriteIndex) noexcept
{
    Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive) return false;
    actor->stayPutSector = -1;
    return true;
}

bool Duke3DActorSystem::EnsureConActorDefinition(std::int32_t tile, std::int32_t health)
{
    if (tile < 0 || tile > INT16_MAX || health <= 0 || health > 1000000)
        return false;
    if (FindDefinition(tile)) return true;
    Duke3DActorDefinition definition;
    definition.tile = tile;
    definition.health = health;
    definition.attackType = Duke3DActorAttackType::Melee;
    definition.role = Duke3DActorRole::Chaser;
    definition.moveSpeed = 0.0;
    definition.contactDamage = 0;
    definition.attackRange = 0.0;
    definition.detectionRange = 0.0;
    return RegisterDefinition(definition);
}

bool Duke3DActorSystem::RegisterConActorSprites() noexcept
{
    if (!imports_ || !imports_->world) return false;
    try
    {
        BuildWorld &world = *imports_->world;
        for (std::size_t index = 0; index < world.sprites.size(); ++index)
        {
            if (FindActor(index)) continue;
            BuildSprite &sprite = world.sprites[index];
            const Duke3DActorDefinition *definition = FindDefinition(sprite.texture);
            if (!definition || sprite.sector < 0 ||
                (sprite.flags & HiddenSpriteFlag) != 0)
                continue;
            if (Duke3DSpawnRules::IsAboveSkill(sprite, spawnSkill_))
            {
                Duke3DSpawnRules::Remove(sprite);
                continue;
            }
            sprite.flags = static_cast<std::uint16_t>(sprite.flags | 1u);
            if (sprite.xRepeat == 0) sprite.xRepeat = 16;
            if (sprite.yRepeat == 0) sprite.yRepeat = 32;
            if (sprite.clipDistance == 0) sprite.clipDistance = 32;
            Actor actor;
            actor.spriteIndex = index;
            actor.baseTile = sprite.texture;
            actor.health = definition->health;
            actor.maximumHealth = definition->health;
            actor.homePosition = sprite.position;
            actor.stayPutSector = definition->stayPut ? sprite.sector : -1;
            actor.patrolOutbound = true;
            actors_.push_back(actor);
        }
    } catch (...)
    {
        return false;
    }
    return true;
}

bool Duke3DActorSystem::CanSetActorTile(std::size_t spriteIndex,
                                       std::int32_t tile) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    if (!actor || !actor->alive || tile < 0 || tile > INT16_MAX ||
        !imports_ || !imports_->sprites)
        return false;
    const BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    return sprite && sprite->sector >= 0;
}

bool Duke3DActorSystem::SetActorTile(std::size_t spriteIndex,
                                     std::int32_t tile) noexcept
{
    if (!CanSetActorTile(spriteIndex, tile)) return false;
    Actor *actor = FindActor(spriteIndex);
    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!actor || !sprite) return false;
    if (!FindDefinition(tile))
    {
        const Duke3DActorDefinition *current = FindDefinition(actor->baseTile);
        Duke3DActorDefinition replacement = current
            ? *current : Duke3DActorDefinition{};
        replacement.tile = tile;
        if (!current)
        {
            replacement.health = std::max(1, actor->maximumHealth);
            replacement.attackType = Duke3DActorAttackType::Passive;
            replacement.moveSpeed = 0.0;
            replacement.contactDamage = 0;
            replacement.attackRange = 0.0;
            replacement.detectionRange = 0.0;
        }
        try { definitions_.emplace(tile, replacement); }
        catch (...) { return false; }
    }
    const Duke3DActorDefinition *definition = FindDefinition(tile);
    actor->baseTile = tile;
    if (definition)
    {
        actor->maximumHealth = std::max(1, definition->health);
        actor->health = std::min(actor->health, actor->maximumHealth);
    }
    sprite->texture = static_cast<std::int16_t>(tile);
    return true;
}

bool Duke3DActorSystem::IsActorSoundPlaying(std::size_t spriteIndex) noexcept
{
    return sounds_ && spriteIndex <= static_cast<std::size_t>(INT32_MAX) &&
        sounds_->IsAnyPlayingFromOwner(static_cast<std::int32_t>(spriteIndex));
}

bool Duke3DActorSystem::IsPlayerProjectileNear(std::size_t spriteIndex) const noexcept
{
    if (!imports_ || !imports_->world || spriteIndex >= imports_->world->sprites.size())
        return false;
    const BuildWorld &world = *imports_->world;
    const BuildSprite &actor = world.sprites[spriteIndex];
    if (actor.sector < 0) return false;
    const std::size_t angle = static_cast<std::size_t>(actor.angle) & 2047u;
    const double actorX = world.sineTable[(angle + 512u) & 2047u];
    const double actorY = world.sineTable[angle];
    for (std::size_t index = 0; index < world.sprites.size(); ++index)
    {
        if (index == spriteIndex) continue;
        const BuildSprite &bullet = world.sprites[index];
        if (bullet.status != 96 || bullet.sector != actor.sector ||
            bullet.texture < 0 || (bullet.flags & HiddenSpriteFlag) != 0 ||
            bullet.owner == static_cast<std::int16_t>(spriteIndex))
            continue;
        const double dx = bullet.position.x - actor.position.x;
        const double dy = bullet.position.y - actor.position.y;
        if (dx * dx + dy * dy <= 1.0) continue;
        const std::size_t bulletAngle = static_cast<std::size_t>(bullet.angle) & 2047u;
        const double bx = world.sineTable[(bulletAngle + 512u) & 2047u];
        const double by = world.sineTable[bulletAngle];
        if (actorX * dx + actorY * dy < 0.0 || bx * dx + by * dy >= 0.0)
            continue;
        if (std::abs(bx * dy - by * dx) < 65536.0 * 64.0)
            return true;
    }
    return false;
}

bool Duke3DActorSystem::DodgeActorFromProjectile(
    std::size_t spriteIndex, std::int32_t turnAmount) noexcept
{
    if (!IsPlayerProjectileNear(spriteIndex) || !imports_ || !imports_->sprites)
        return false;
    BuildSprite *sprite = imports_->sprites->Get(spriteIndex);
    if (!sprite) return false;
    const std::int32_t turn = std::clamp(turnAmount, 512, 1536);
    sprite->angle = static_cast<std::int16_t>(
        (static_cast<std::int32_t>(sprite->angle) - turn + 2048) & 2047);
    return true;
}

std::int32_t Duke3DActorSystem::GetHealth(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor ? actor->health : 0;
}

Duke3DActorState Duke3DActorSystem::GetState(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor ? actor->state : Duke3DActorState::Dead;
}

Duke3DActorEffect Duke3DActorSystem::GetEffect(std::size_t spriteIndex) const noexcept
{
    const Actor *actor = FindActor(spriteIndex);
    return actor ? actor->effect : Duke3DActorEffect::None;
}

std::size_t Duke3DActorSystem::GetLivingActorCount() const noexcept
{
    return static_cast<std::size_t>(std::count_if(actors_.begin(), actors_.end(),
        [](const Actor &actor) { return actor.alive; }));
}

std::size_t Duke3DActorSystem::GetKillCount() const noexcept
{
    return killCount_;
}

std::size_t Duke3DActorSystem::GetActiveProjectileCount() const noexcept
{
    return static_cast<std::size_t>(std::count_if(projectiles_.begin(), projectiles_.end(),
        [](const Projectile &projectile) { return projectile.active; }));
}

void Duke3DActorSystem::ResetTransientState() noexcept
{
    conHitRadiusRandomSeed_ = 0x85ebca6bu;
    conWeaponDropRandomSeed_ = 0x243f6a88u;
    for (const Projectile &projectile : projectiles_)
        HideProjectileSprite(projectile.spriteIndex);
    for (const ImpactEffect &impact : impacts_)
        HideProjectileSprite(impact.spriteIndex);
    for (const std::int32_t spriteIndex : conSpawnedSprites_)
        HideProjectileSprite(spriteIndex);
    for (const ConEffectParticle &particle : conEffectParticles_)
        HideProjectileSprite(particle.spriteIndex);
    projectiles_.clear();
    impacts_.clear();
    conEffectParticles_.clear();
    conEffectRandomSeed_ = 0x9e3779b9u;
    conSpawnedSprites_.clear();
    pendingActors_.clear();
    updatingActors_ = false;
    HideHolodukeSprite();
}

std::vector<Duke3DActorSaveState> Duke3DActorSystem::CaptureSaveState() const
{
    std::vector<Duke3DActorSaveState> state;
    state.reserve(actors_.size());
    for (const Actor &actor : actors_)
    {
        state.push_back({ actor.spriteIndex, actor.baseTile, actor.stayPutSector,
            actor.health, actor.horizontalVelocity, actor.verticalVelocity,
            actor.attackCooldown, actor.stateTimer, actor.effectRemaining,
            actor.sleepTimerTicks, actor.sleepTimerArmed, actor.sleeping,
            actor.state, actor.effect, actor.alive, actor.previousPalette });
    }
    return state;
}

bool Duke3DActorSystem::RestoreSaveState(
    const std::vector<Duke3DActorSaveState> &state) noexcept
{
    const std::size_t existingActorCount = actors_.size();
    if (state.size() < existingActorCount || state.size() > BuildMaxSprites ||
        (state.size() > existingActorCount &&
         (!imports_ || !imports_->world || !imports_->sprites)))
        return false;

    for (std::size_t index = 0; index < state.size(); ++index)
    {
        const Duke3DActorSaveState &saved = state[index];
        if ((index < existingActorCount &&
             saved.spriteIndex != actors_[index].spriteIndex) ||
            saved.baseTile < 0 || saved.baseTile > INT16_MAX || saved.health < 0 ||
            (saved.stayPutSector != -2 &&
             (saved.stayPutSector < -1 ||
              (saved.stayPutSector >= 0 &&
               (!imports_ || !imports_->world ||
                static_cast<std::size_t>(saved.stayPutSector) >=
                    imports_->world->sectors.size())))) ||
            !std::isfinite(saved.horizontalVelocity) ||
            !std::isfinite(saved.verticalVelocity) ||
            std::abs(saved.horizontalVelocity) > 1000000.0 ||
            std::abs(saved.verticalVelocity) > 1000000.0 ||
            (saved.alive && saved.health == 0) || (!saved.alive && saved.health != 0) ||
            !std::isfinite(saved.attackCooldown) || saved.attackCooldown < 0.0 ||
            !std::isfinite(saved.stateTimer) || saved.stateTimer < 0.0 ||
            !std::isfinite(saved.effectRemaining) || saved.effectRemaining < 0.0 ||
            saved.sleepTimerTicks < 0 || saved.sleepTimerTicks > INT16_MAX ||
            (saved.sleepTimerArmed && (saved.sleeping || saved.sleepTimerTicks == 0)) ||
            (!saved.sleepTimerArmed && !saved.sleeping && saved.sleepTimerTicks != 0) ||
            static_cast<std::uint8_t>(saved.state) > static_cast<std::uint8_t>(Duke3DActorState::Dead) ||
            static_cast<std::uint8_t>(saved.effect) > static_cast<std::uint8_t>(Duke3DActorEffect::Expanded) ||
            (saved.alive && saved.state == Duke3DActorState::Dead) ||
            (!saved.alive && saved.state != Duke3DActorState::Dead) ||
            (saved.effect == Duke3DActorEffect::None && saved.effectRemaining != 0.0) ||
            (saved.effect != Duke3DActorEffect::None && saved.effectRemaining <= 0.0))
            return false;

        if (index >= existingActorCount)
        {
            if (saved.spriteIndex >= imports_->world->sprites.size() ||
                FindDefinition(saved.baseTile) == nullptr ||
                FindActor(saved.spriteIndex))
                return false;
            for (std::size_t previous = existingActorCount; previous < index; ++previous)
                if (state[previous].spriteIndex == saved.spriteIndex)
                    return false;
            const BuildSprite *sprite = imports_->sprites->Get(saved.spriteIndex);
            if (!sprite || sprite->sector < 0 ||
                static_cast<std::size_t>(sprite->sector) >= imports_->world->sectors.size())
                return false;
        }
    }

    std::unordered_map<std::int32_t, Duke3DActorDefinition> replacementDefinitions;
    std::vector<Actor> restoredActors;
    try
    {
        replacementDefinitions = definitions_;
        for (std::size_t index = 0; index < state.size(); ++index)
        {
            const std::int32_t tile = state[index].baseTile;
            if (replacementDefinitions.find(tile) != replacementDefinitions.end())
                continue;
            if (index >= existingActorCount) return false;
            const auto original = replacementDefinitions.find(actors_[index].baseTile);
            if (original == replacementDefinitions.end()) return false;
            Duke3DActorDefinition definition = original->second;
            definition.tile = tile;
            replacementDefinitions.emplace(tile, definition);
        }

        restoredActors = actors_;
        restoredActors.reserve(state.size());
        for (std::size_t index = existingActorCount; index < state.size(); ++index)
        {
            const Duke3DActorSaveState &saved = state[index];
            const BuildSprite *sprite = imports_->sprites->Get(saved.spriteIndex);
            const auto definition = replacementDefinitions.find(saved.baseTile);
            if (!sprite || definition == replacementDefinitions.end())
                return false;

            Actor actor;
            actor.spriteIndex = saved.spriteIndex;
            actor.baseTile = saved.baseTile;
            actor.health = saved.health;
            actor.maximumHealth = definition->second.health;
            actor.homePosition = sprite->position;
            actor.stayPutSector = definition->second.stayPut ? sprite->sector : -1;
            actor.patrolOutbound = true;
            restoredActors.push_back(actor);
        }
    }
    catch (...)
    {
        return false;
    }
    definitions_.swap(replacementDefinitions);
    actors_.swap(restoredActors);

    killCount_ = 0;
    for (std::size_t index = 0; index < state.size(); ++index)
    {
        Actor &actor = actors_[index];
        actor.baseTile = state[index].baseTile;
        if (state[index].stayPutSector != -2)
            actor.stayPutSector = state[index].stayPutSector;
        const Duke3DActorDefinition *definition = FindDefinition(actor.baseTile);
        if (definition) actor.maximumHealth = definition->health;
        actor.health = state[index].health;
        actor.horizontalVelocity = state[index].horizontalVelocity;
        actor.verticalVelocity = state[index].verticalVelocity;
        actor.attackCooldown = state[index].attackCooldown;
        actor.stateTimer = state[index].stateTimer;
        actor.effectRemaining = state[index].effectRemaining;
        actor.sleepTimerTicks = state[index].sleepTimerTicks;
        actor.sleepTicAccumulator = 0.0;
        actor.sleepTimerArmed = state[index].sleepTimerArmed;
        actor.sleeping = state[index].sleeping;
        actor.state = state[index].state;
        actor.effect = state[index].effect;
        actor.alive = state[index].alive;
        actor.previousPalette = state[index].previousPalette;
        actor.lastMoveHitWall = false;
        if (actor.alive && imports_ && imports_->sprites)
        {
            BuildSprite *sprite = imports_->sprites->Get(actor.spriteIndex);
            if (sprite) sprite->texture = static_cast<std::int16_t>(actor.baseTile);
        }
        if (!actor.alive) ++killCount_;
    }
    return true;
}

const Duke3DActorDefinition *Duke3DActorSystem::FindDefinition(
    std::int32_t tile) const noexcept
{
    const auto found = definitions_.find(tile);
    return found == definitions_.end() ? nullptr : &found->second;
}

Duke3DActorSystem::Actor *Duke3DActorSystem::FindActor(std::size_t spriteIndex) noexcept
{
    const auto found = std::find_if(actors_.begin(), actors_.end(),
        [spriteIndex](const Actor &actor) { return actor.spriteIndex == spriteIndex; });
    return found == actors_.end() ? nullptr : &*found;
}

const Duke3DActorSystem::Actor *Duke3DActorSystem::FindActor(
    std::size_t spriteIndex) const noexcept
{
    const auto found = std::find_if(actors_.begin(), actors_.end(),
        [spriteIndex](const Actor &actor) { return actor.spriteIndex == spriteIndex; });
    return found == actors_.end() ? nullptr : &*found;
}

void Duke3DActorSystem::UpdateConMovement(Actor &actor, BuildSprite &sprite,
                                          double deltaSeconds,
                                          const Duke3DPlayerController &player)
{
    if (!conRuntime_ || !imports_ || !imports_->geometry || !imports_->world)
        return;

    Duke3DActorMotion motion;
    if (!conRuntime_->GetActorMotion(actor.spriteIndex, &motion) ||
        !motion.supported)
        return;

    const auto applyMoveResult = [&actor, &sprite](const BuildMoveResult &moved)
    {
        if (actor.stayPutSector >= 0 && moved.sector != actor.stayPutSector)
        {
            actor.lastMoveHitWall = true;
            return;
        }
        sprite.position = moved.position;
        sprite.sector = static_cast<std::int16_t>(moved.sector);
        actor.lastMoveHitWall = moved.hitWall >= 0;
    };

    const double ticScale = std::clamp(deltaSeconds * 30.0, 0.0, 4.0);
    if (ticScale <= 0.0) return;

    constexpr double FullTurn = 6.28318530717958647692;
    constexpr double AngleScale = FullTurn / 2048.0;
    constexpr double MaximumHitScanDistance = 1048576.0;
    constexpr double ActorHeight = 66.0 * 256.0;

    std::int32_t randomAngle = 0;
    if (motion.randomAngle &&
        conRuntime_->ConsumeActorRandomAngle(actor.spriteIndex, &randomAngle))
        sprite.angle = static_cast<std::int16_t>(randomAngle);

    if (motion.dodgeBullet && IsPlayerProjectileNear(actor.spriteIndex))
    {
        const std::uint32_t randomTurn =
            conRuntime_->ConsumeActorRandomValue(actor.spriteIndex);
        (void)DodgeActorFromProjectile(actor.spriteIndex,
            512 + static_cast<std::int32_t>(randomTurn & 1024u));
    }

    const BuildCamera &camera = imports_->world->camera;
    double targetX = camera.position.x;
    double targetY = camera.position.y;
    const BuildVector3 actorEye{
        sprite.position.x, sprite.position.y, sprite.position.z - HolodukeEyeHeight
    };
    if (const BuildSprite *holoduke = GetHolodukeSprite())
    {
        const BuildVector3 holodukeEye{
            holoduke->position.x, holoduke->position.y,
            holoduke->position.z - HolodukeEyeHeight
        };
        const double playerDx = camera.position.x - sprite.position.x;
        const double playerDy = camera.position.y - sprite.position.y;
        const double holodukeDx = holodukeEye.x - sprite.position.x;
        const double holodukeDy = holodukeEye.y - sprite.position.y;
        if (holodukeDx * holodukeDx + holodukeDy * holodukeDy <
                playerDx * playerDx + playerDy * playerDy &&
            imports_->geometry->CanSee(actorEye, sprite.sector,
                                       holodukeEye, holoduke->sector))
        {
            targetX = holodukeEye.x;
            targetY = holodukeEye.y;
        }
    }
    const auto angleToPlayer = [&](double targetXValue, double targetYValue)
    {
        return imports_->geometry->GetAngle(
            static_cast<std::int32_t>(targetXValue - sprite.position.x),
            static_cast<std::int32_t>(targetYValue - sprite.position.y)) & 2047;
    };
    const auto angleDifference = [](std::int32_t current, std::int32_t target)
    {
        return ((target - current + 3072) & 2047) - 1024;
    };
    const auto turnQuarter = [&](std::int32_t targetAngle)
    {
        const std::int32_t current = sprite.angle & 2047;
        const std::int32_t difference = angleDifference(current, targetAngle);
        std::int32_t turn = difference >= 0
            ? difference / 4 : -((-difference + 3) / 4);
        if (turn > -8 && turn < 0) turn = 0;
        sprite.angle = static_cast<std::int16_t>((current + turn) & 2047);
    };

    // Atomic move() handles the flags independently, rather than collapsing
    // all player-facing modes into one direct angle assignment.
    if (motion.facePlayer)
        turnQuarter(angleToPlayer(targetX, targetY));

    if (motion.spin)
    {
        const std::size_t phase = static_cast<std::size_t>(
            (motion.moveCounter << 3) & 2047);
        // Atomic uses the shared BUILD sine table and arithmetic >> 6.
        const std::int32_t spinStep = imports_->world->sineTable[phase] >> 6;
        sprite.angle = static_cast<std::int16_t>(
            (static_cast<std::int32_t>(sprite.angle) + spinStep) & 2047);
    }

    if (motion.facePlayerSlow)
    {
        const std::int32_t current = sprite.angle & 2047;
        const std::int32_t difference = angleDifference(
            current, angleToPlayer(targetX, targetY));
        const std::int32_t turn = difference == 0 ? 0 : (difference > 0 ? 32 : -32);
        sprite.angle = static_cast<std::int16_t>(
            (current + static_cast<std::int32_t>(std::lround(turn * ticScale))) & 2047);
    }

    if (motion.jumpToPlayer && motion.moveCounter < 16)
    {
        const std::size_t phase = static_cast<std::size_t>(
            (512 + (motion.moveCounter << 4)) & 2047);
        // Atomic applies the integer sine-table impulse with arithmetic >> 5.
        actor.verticalVelocity -= imports_->world->sineTable[phase] >> 5;
    }

    if (motion.facePlayerSmart)
    {
        const BuildVector2 velocity = player.GetHorizontalVelocity();
        turnQuarter(angleToPlayer(
            targetX + velocity.x / 768.0,
            targetY + velocity.y / 768.0));
    }

    // alterang() uses integer BUILD velocities: geth/getv apply a signed
    // half-delta first, then the baseline motor applies a /5 delta (truncating
    // toward zero). Preserve those exact operations for full game tics; only
    // fractional sub-tic updates use the bounded interpolated fallback.
    const double substepCount = std::max(1.0, std::ceil(ticScale));
    const double subTicScale = ticScale / substepCount;
    const auto clampConVelocity = [](std::int64_t value)
    {
        return static_cast<std::int32_t>(std::clamp<std::int64_t>(
            value, INT32_MIN, INT32_MAX));
    };
    const auto toConVelocity = [](double value)
    {
        if (!std::isfinite(value)) return std::int32_t{ 0 };
        const double bounded = std::clamp(value,
            static_cast<double>(INT32_MIN), static_cast<double>(INT32_MAX));
        return static_cast<std::int32_t>(bounded);
    };
    const std::int32_t targetHorizontal = motion.horizontalSpeed;
    const std::int32_t targetVertical = clampConVelocity(
        static_cast<std::int64_t>(motion.verticalSpeed) * 16);
    for (std::int32_t step = 0;
         step < static_cast<std::int32_t>(substepCount); ++step)
    {
        if (std::abs(subTicScale - 1.0) < 0.000001)
        {
            std::int32_t horizontal = toConVelocity(actor.horizontalVelocity);
            std::int32_t vertical = toConVelocity(actor.verticalVelocity);
            std::int64_t horizontalDelta =
                static_cast<std::int64_t>(targetHorizontal) - horizontal;
            std::int64_t verticalDelta =
                static_cast<std::int64_t>(targetVertical) - vertical;
            if (motion.accelerateHorizontal)
            {
                horizontal = clampConVelocity(
                    static_cast<std::int64_t>(horizontal) + (horizontalDelta >> 1));
                horizontalDelta = static_cast<std::int64_t>(targetHorizontal) - horizontal;
            }
            horizontal = clampConVelocity(
                static_cast<std::int64_t>(horizontal) + horizontalDelta / 5);
            if (motion.accelerateVertical)
            {
                vertical = clampConVelocity(
                    static_cast<std::int64_t>(vertical) + (verticalDelta >> 1));
                verticalDelta = static_cast<std::int64_t>(targetVertical) - vertical;
            }
            if (!actor.conFallActiveThisTick && vertical < 648)
                vertical = clampConVelocity(
                    static_cast<std::int64_t>(vertical) + verticalDelta / 5);
            actor.horizontalVelocity = static_cast<double>(horizontal);
            actor.verticalVelocity = static_cast<double>(vertical);
        } else
        {
            const double horizontalTarget = static_cast<double>(targetHorizontal);
            const double verticalTarget = static_cast<double>(targetVertical);
            if (motion.accelerateHorizontal)
                actor.horizontalVelocity +=
                    (horizontalTarget - actor.horizontalVelocity) * (subTicScale / 2.0);
            actor.horizontalVelocity +=
                (horizontalTarget - actor.horizontalVelocity) * (subTicScale / 5.0);
            if (motion.accelerateVertical)
                actor.verticalVelocity +=
                    (verticalTarget - actor.verticalVelocity) * (subTicScale / 2.0);
            if (!actor.conFallActiveThisTick && actor.verticalVelocity < 648.0)
                actor.verticalVelocity +=
                    (verticalTarget - actor.verticalVelocity) * (subTicScale / 5.0);
        }
    }

    // alterang() seeks periodically while moving and faces directly while stopped.
    // Holoduke/last-shot ownership is outside this bounded clean-room slice.
    if (motion.seekPlayer)
    {
        const std::int32_t seekTic = motion.moveCounter & 31;
        const std::int32_t targetAngle = angleToPlayer(targetX, targetY);
        if (std::abs(actor.horizontalVelocity) < 1.0)
            sprite.angle = static_cast<std::int16_t>(targetAngle);
        else if (seekTic > 18 && seekTic < 26)
            turnQuarter(targetAngle);
    }

    // Both fleeenemy and furthestdir use the original two-direction
    // furthestangle selection every 32 move tics. Non-player actors alternate
    // between a simple half-turn and a geometry scan on the 64-tic phase.
    if ((motion.fleeEnemy || motion.furthestDirection) &&
        (motion.moveCounter & 31) == 0)
    {
        if ((motion.moveCounter & 63) > 2)
        {
            sprite.angle = static_cast<std::int16_t>(
                (static_cast<std::int32_t>(sprite.angle) + 1024) & 2047);
        } else
        {
            const BuildVector3 origin{
                sprite.position.x,
                sprite.position.y,
                sprite.position.z - 8.0 * 256.0
            };
            const std::int32_t startingAngle = sprite.angle & 2047;
            double furthestDistance = -1.0;
            std::int32_t furthestAngle = startingAngle;
            for (std::int32_t candidate = 0; candidate < 2; ++candidate)
            {
                const std::int32_t angle = (startingAngle + candidate * 1024) & 2047;
                const double radians = static_cast<double>(angle) * AngleScale;
                const BuildVector3 direction{
                    std::cos(radians), std::sin(radians), 0.0
                };
                const BuildRayHit hit = imports_->geometry->HitScan(
                    origin, sprite.sector, direction, MaximumHitScanDistance,
                    true, Duke3DHitscanClipMask);
                const double hitX = hit.hit
                    ? hit.position.x : origin.x + direction.x * MaximumHitScanDistance;
                const double hitY = hit.hit
                    ? hit.position.y : origin.y + direction.y * MaximumHitScanDistance;
                // The original furthestangle routine compares the sum of the
                // absolute X/Y offsets, not the ray's Euclidean distance.
                const double distance = std::abs(hitX - sprite.position.x) +
                    std::abs(hitY - sprite.position.y);
                if (distance > furthestDistance)
                {
                    furthestDistance = distance;
                    furthestAngle = angle;
                }
            }
            sprite.angle = static_cast<std::int16_t>(furthestAngle);
        }

        // Only furthestdir changes owner; fleeenemy shares the angle selection
        // but retains the existing owner sprite.
        if (motion.furthestDirection)
        {
            const std::size_t playerSpriteIndex = player.GetPlayerSpriteIndex();
            if (playerSpriteIndex < imports_->world->sprites.size() &&
                playerSpriteIndex <= static_cast<std::size_t>(INT16_MAX))
                sprite.owner = static_cast<std::int16_t>(playerSpriteIndex);
        }
    }

    double horizontalDistance = actor.horizontalVelocity * ticScale;
    if (actor.effect == Duke3DActorEffect::Shrunk)
        horizontalDistance *= ShrunkMoveScale;

    if (std::abs(horizontalDistance) > 0.001)
    {
        const double radians = static_cast<double>(sprite.angle & 2047) * AngleScale;
        const BuildVector2 delta{
            std::cos(radians) * horizontalDistance,
            std::sin(radians) * horizontalDistance
        };
        const Duke3DActorDefinition *definition = FindDefinition(actor.baseTile);
        const double radius = definition ? definition->collisionRadius : 64.0;
        const BuildMoveResult moved = imports_->geometry->ClipMove(
            sprite.position, sprite.sector, delta, radius,
            ActorHeight, 0.0, ActorClipMask);
        applyMoveResult(moved);
    }

    if (actor.conFallActiveThisTick)
        IntegrateConFall(actor, sprite, deltaSeconds);
    else if (std::abs(actor.verticalVelocity) > 0.001)
    {
        sprite.position.z += actor.verticalVelocity * ticScale;
        const Duke3DActorDefinition *definition = FindDefinition(actor.baseTile);
        const double radius = definition ? definition->collisionRadius : 64.0;
        const BuildVerticalRange range = imports_->geometry->GetZRange(
            sprite.position, sprite.sector, radius, ActorClipMask);
        const double ceilingLimit = range.ceilingZ + ActorHeight;
        const double floorLimit = range.floorZ;
        if (sprite.position.z < ceilingLimit)
        {
            sprite.position.z = ceilingLimit;
            if (actor.verticalVelocity < 0.0)
                actor.verticalVelocity *= 0.5;
        } else if (sprite.position.z > floorLimit)
        {
            sprite.position.z = floorLimit;
            if (actor.verticalVelocity > 0.0)
                actor.verticalVelocity = 0.0;
        }
    }
}

void Duke3DActorSystem::IntegrateConFall(Actor &actor, BuildSprite &sprite,
                                         double deltaSeconds)
{
    if (!imports_ || !imports_->world || !imports_->geometry ||
        sprite.sector < 0 ||
        static_cast<std::size_t>(sprite.sector) >= imports_->world->sectors.size())
    {
        actor.conFallActiveThisTick = false;
        return;
    }

    const double ticScale = std::clamp(deltaSeconds * 30.0, 0.0, 4.0);
    if (ticScale <= 0.0)
    {
        actor.conFallActiveThisTick = false;
        return;
    }

    constexpr double ActorHeight = 66.0 * 256.0;
    const Duke3DActorDefinition *definition = FindDefinition(actor.baseTile);
    const double radius = definition ? definition->collisionRadius : 64.0;
    sprite.position.z += actor.verticalVelocity * ticScale;

    const BuildVerticalRange range = imports_->geometry->GetZRange(
        sprite.position, sprite.sector, radius, ActorClipMask);
    const double ceilingLimit = range.ceilingZ + ActorHeight;
    const double floorLimit = range.floorZ - 256.0;
    if (sprite.position.z < ceilingLimit)
    {
        sprite.position.z = ceilingLimit;
        if (actor.verticalVelocity < 0.0)
            actor.verticalVelocity = 0.0;
    } else if (sprite.position.z >= floorLimit)
    {
        sprite.position.z = floorLimit;
        const BuildSector &sector =
            imports_->world->sectors[static_cast<std::size_t>(sprite.sector)];
        if (sector.lotag == 1)
        {
            const bool floatsAtWaterSurface = actor.baseTile == 1820 ||
                actor.baseTile == 1821 || actor.baseTile == 1880 ||
                actor.baseTile == 1920 || actor.baseTile == 1921;
            if (!floatsAtWaterSurface)
                sprite.position.z += 24.0 * 256.0;
        } else if (actor.verticalVelocity > 0.0)
            actor.verticalVelocity = 0.0;
    }
    actor.conFallActiveThisTick = false;
}

void Duke3DActorSystem::UpdateActor(Actor &actor, double deltaSeconds,
                                    Duke3DPlayerController &player)
{
    BuildSprite *sprite = imports_->sprites->Get(actor.spriteIndex);
    if (!sprite || actor.baseTile < 0 || actor.baseTile > INT16_MAX) return;

    // Keep the source tile stable for script and actor-definition lookup.
    // The displayed texture may be an animated frame from the same tile family.
    sprite->texture = static_cast<std::int16_t>(actor.baseTile);
    const Duke3DActorDefinition *definition = FindDefinition(actor.baseTile);
    if (!definition) return;

    const auto applyMoveResult = [this, &actor](const BuildMoveResult &moved)
    {
        BuildSprite *currentSprite = imports_->sprites->Get(actor.spriteIndex);
        if (!currentSprite) return;
        if (actor.stayPutSector >= 0 && moved.sector != actor.stayPutSector)
        {
            actor.lastMoveHitWall = true;
            return;
        }
        currentSprite->position = moved.position;
        currentSprite->sector = static_cast<std::int16_t>(moved.sector);
        actor.lastMoveHitWall = moved.hitWall >= 0;
    };

    actor.conFallActiveThisTick = false;
    actor.attackCooldown = std::max(0.0, actor.attackCooldown - deltaSeconds);
    actor.stateTimer = std::max(0.0, actor.stateTimer - deltaSeconds);
    actor.effectRemaining = std::max(0.0, actor.effectRemaining - deltaSeconds);
    if (actor.effectRemaining <= 0.0)
        actor.effect = Duke3DActorEffect::None;

    const BuildCamera &camera = imports_->world->camera;
    BuildVector3 targetPosition = camera.position;
    double dx = targetPosition.x - sprite->position.x;
    double dy = targetPosition.y - sprite->position.y;
    double distance = std::sqrt(dx * dx + dy * dy);

    const BuildVector3 actorEye{
        sprite->position.x,
        sprite->position.y,
        sprite->position.z - HolodukeEyeHeight
    };
    bool canSeePlayer = imports_->geometry->CanSee(
        actorEye, sprite->sector, camera.position, camera.sector);
    bool holodukeTarget = false;
    if (const BuildSprite *holoduke = GetHolodukeSprite())
    {
        BuildVector3 holodukeEye = holoduke->position;
        holodukeEye.z -= HolodukeEyeHeight;
        const double holodukeDx = holodukeEye.x - sprite->position.x;
        const double holodukeDy = holodukeEye.y - sprite->position.y;
        const double holodukeDistance = std::sqrt(
            holodukeDx * holodukeDx + holodukeDy * holodukeDy);
        if (holodukeDistance < distance &&
            imports_->geometry->CanSee(actorEye, sprite->sector,
                                       holodukeEye, holoduke->sector))
        {
            targetPosition = holodukeEye;
            dx = holodukeDx;
            dy = holodukeDy;
            distance = holodukeDistance;
            canSeePlayer = true;
            holodukeTarget = true;
        }
    }

    actor.sleepTicAccumulator += std::max(0.0, deltaSeconds) * 30.0;
    const std::int32_t elapsedSleepTics = static_cast<std::int32_t>(
        std::floor(actor.sleepTicAccumulator + 1.0e-9));
    if (elapsedSleepTics > 0)
        actor.sleepTicAccumulator -= static_cast<double>(elapsedSleepTics);

    bool enteredSleepThisUpdate = false;
    if (actor.sleepTimerArmed)
    {
        for (std::int32_t tic = 0; tic < elapsedSleepTics; ++tic)
        {
            if (actor.sleepTimerTicks > 1)
                --actor.sleepTimerTicks;
            else if (actor.sleepTimerTicks == 1)
            {
                actor.sleepTimerTicks = 0;
                actor.sleepTimerArmed = false;
                actor.sleeping = true;
                enteredSleepThisUpdate = true;
                break;
            }
        }
    }
    if (actor.sleeping)
    {
        if (enteredSleepThisUpdate)
            return;

        if (elapsedSleepTics > 0 && distance < 30000.0)
        {
            actor.sleepTimerTicks = std::min<std::int32_t>(
                INT16_MAX, actor.sleepTimerTicks + elapsedSleepTics);
            const std::int32_t wakeThreshold = std::max<std::int32_t>(
                1, static_cast<std::int32_t>(distance / 256.0));
            if (actor.sleepTimerTicks >= wakeThreshold)
            {
                actor.sleepTimerTicks = 0;
                if (canSeePlayer)
                    actor.sleeping = false;
            }
        }
        if (actor.sleeping)
            return;
    }

    // A supported actor CON body owns this update. Visibility and the one-tick
    // weapon-hit flag are sampled before the script; unsupported bodies remain
    // wholly non-executable and fall back to the independent AI.
    const bool hitByWeapon = actor.wasHitByWeapon;
    actor.wasHitByWeapon = false;
    bool conOwnsActorUpdate = false;
    const bool actorScriptExecuted = conRuntime_ && conRuntime_->RunActor(
        actor.spriteIndex, actor.baseTile, distance, canSeePlayer,
        hitByWeapon, actor.health, &conOwnsActorUpdate,
        actor.lastDamageSourceTile);
    // CON spawn can append to the world's sprite vector and invalidate the
    // pointer acquired at the start of this update.
    sprite = imports_->sprites->Get(actor.spriteIndex);
    if (!sprite) return;
    if (conRuntime_)
    {
        sprite->flags &= static_cast<std::uint16_t>(~4u);
        std::int32_t actionTile = actor.baseTile;
        bool mirrorActionView = false;
        if (conRuntime_->GetActorActionTile(actor.spriteIndex, actor.baseTile,
                                            &actionTile, &mirrorActionView))
        {
            sprite->texture = static_cast<std::int16_t>(actionTile);
            if (mirrorActionView)
                sprite->flags |= 4u;
            else
                sprite->flags &= static_cast<std::uint16_t>(~4u);
        }
    }
    if (actorScriptExecuted && conOwnsActorUpdate)
    {
        if (actor.effect != Duke3DActorEffect::Frozen)
            UpdateConMovement(actor, *sprite, deltaSeconds, player);
        if (actor.conFallActiveThisTick)
            IntegrateConFall(actor, *sprite, deltaSeconds);
        return;
    }

    if (actor.effect == Duke3DActorEffect::Frozen)
        return;

    if (actor.state == Duke3DActorState::Pain && actor.stateTimer > 0.0)
        return;

    if (definition->attackType == Duke3DActorAttackType::Passive)
    {
        actor.state = Duke3DActorState::Dormant;
        return;
    }

    const bool targetDetected = canSeePlayer && distance <= definition->detectionRange;
    if (!targetDetected)
    {
        actor.state = Duke3DActorState::Dormant;
        if (definition->role == Duke3DActorRole::Patrol && definition->patrolRadius > 0.0 &&
            definition->moveSpeed > 0.0)
        {
            const double legX = actor.homePosition.x + definition->patrolRadius;
            const double targetX = actor.patrolOutbound ? legX : actor.homePosition.x;
            const double targetY = actor.homePosition.y;
            const double patrolDx = targetX - sprite->position.x;
            const double patrolDy = targetY - sprite->position.y;
            const double patrolDistance = std::sqrt(patrolDx * patrolDx + patrolDy * patrolDy);
            if (patrolDistance < 48.0)
                actor.patrolOutbound = !actor.patrolOutbound;
            else if (patrolDistance > 1.0)
            {
                const double speed = definition->moveSpeed * 0.35 * deltaSeconds;
                const BuildMoveResult moved = imports_->geometry->ClipMove(
                    sprite->position, sprite->sector,
                    { patrolDx / patrolDistance * speed, patrolDy / patrolDistance * speed },
                    definition->collisionRadius, MovementClipHeight,
                    MovementClipHeight, ActorClipMask);
                applyMoveResult(moved);
                sprite->angle = static_cast<std::int16_t>(imports_->geometry->GetAngle(
                    static_cast<std::int32_t>(patrolDx), static_cast<std::int32_t>(patrolDy)) & 2047);
            }
        } else if (definition->role == Duke3DActorRole::Guard)
        {
            const double homeDx = actor.homePosition.x - sprite->position.x;
            const double homeDy = actor.homePosition.y - sprite->position.y;
            const double homeDistance = std::sqrt(homeDx * homeDx + homeDy * homeDy);
            if (homeDistance > 64.0 && definition->moveSpeed > 0.0)
            {
                const double speed = definition->moveSpeed * deltaSeconds;
                const BuildMoveResult moved = imports_->geometry->ClipMove(
                    sprite->position, sprite->sector,
                    { homeDx / homeDistance * speed, homeDy / homeDistance * speed },
                    definition->collisionRadius, MovementClipHeight,
                    MovementClipHeight, ActorClipMask);
                applyMoveResult(moved);
            }
        }
        return;
    }

    if (actor.state == Duke3DActorState::Dormant)
    {
        actor.state = Duke3DActorState::Alert;
        actor.stateTimer = 0.15;
        return;
    }
    if (actor.state == Duke3DActorState::Alert)
    {
        if (actor.stateTimer > 0.0) return;
        actor.state = Duke3DActorState::Chase;
    }

    if (distance <= definition->attackRange)
    {
        actor.state = Duke3DActorState::Attack;
        if (actor.attackCooldown <= 0.0)
        {
            if (definition->attackType == Duke3DActorAttackType::Ranged &&
                definition->projectileSpeed > 0.0)
            {
                LaunchProjectile(actor, *sprite, *definition, targetPosition);
                const bool enragedBoss = definition->role == Duke3DActorRole::Boss &&
                    actor.health * 2 <= definition->health;
                actor.attackCooldown = definition->attackInterval *
                    (enragedBoss ? 0.65 : 1.0);
            } else if (holodukeTarget)
                actor.attackCooldown = definition->attackInterval;
            else if (definition->contactDamage > 0)
            {
                static constexpr double DamageScale[] = { 0.65, 1.0, 1.25, 1.5 };
                const std::int32_t damage = std::max(1, static_cast<std::int32_t>(
                    std::lround(definition->contactDamage * DamageScale[difficulty_])));
                player.Damage(damage, Duke3DDamageType::Melee);
                if (sounds_) sounds_->Play("player_pain");
                actor.attackCooldown = definition->attackInterval;
            }
        }
        return;
    }

    actor.state = Duke3DActorState::Chase;
    if (definition->moveSpeed <= 0.0 || distance <= 1.0)
        return;

    double speed = definition->moveSpeed;
    if (actor.effect == Duke3DActorEffect::Shrunk)
        speed *= ShrunkMoveScale;

    const double moveX = dx / distance * speed * deltaSeconds;
    const double moveY = dy / distance * speed * deltaSeconds;
    const BuildMoveResult moved = imports_->geometry->ClipMove(
        sprite->position, sprite->sector, { moveX, moveY },
        definition->collisionRadius, MovementClipHeight,
        MovementClipHeight, ActorClipMask);
    applyMoveResult(moved);
    sprite->angle = static_cast<std::int16_t>(imports_->geometry->GetAngle(
        static_cast<std::int32_t>(dx), static_cast<std::int32_t>(dy)) & 2047);
}

void Duke3DActorSystem::LaunchProjectile(const Actor &actor,
                                            const BuildSprite &sprite,
                                            const Duke3DActorDefinition &definition,
                                            const BuildVector3 &targetPosition)
{
    const BuildVector3 origin{
        sprite.position.x,
        sprite.position.y,
        sprite.position.z - HolodukeEyeHeight
    };
    const double dx = targetPosition.x - origin.x;
    const double dy = targetPosition.y - origin.y;
    const double dz = targetPosition.z - origin.z;
    const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (length <= 1.0) return;

    const BuildVector3 direction{ dx / length, dy / length, dz / length };
    Projectile projectile;
    const double spawnDistance = std::max(96.0, definition.collisionRadius + 32.0);
    projectile.position = {
        origin.x + direction.x * spawnDistance,
        origin.y + direction.y * spawnDistance,
        origin.z + direction.z * spawnDistance
    };
    projectile.velocity = {
        direction.x * definition.projectileSpeed,
        direction.y * definition.projectileSpeed,
        direction.z * definition.projectileSpeed
    };
    projectile.sector = sprite.sector;
    projectile.ownerSprite = actor.spriteIndex;
    const bool enragedBoss = definition.role == Duke3DActorRole::Boss &&
        actor.health * 2 <= definition.health;
    static constexpr double DamageScale[] = { 0.65, 1.0, 1.25, 1.5 };
    const std::int32_t baseDamage = static_cast<std::int32_t>(
        std::ceil(definition.projectileDamage * DamageScale[difficulty_]));
    projectile.damage = enragedBoss
        ? static_cast<std::int32_t>(std::ceil(baseDamage * 1.5))
        : baseDamage;
    projectile.projectileTile = definition.projectileTile;
    projectile.impactTile = definition.impactTile;
    if (sounds_)
        sounds_->PlayAt("enemy_fire", sprite.position, sprite.sector, {},
            static_cast<std::int32_t>(actor.spriteIndex));
    if (definition.projectileTile >= 0)
        projectile.spriteIndex = AcquireProjectileSprite(definition.projectileTile,
            projectile.position, projectile.sector);
    projectiles_.push_back(projectile);
}

void Duke3DActorSystem::UpdateProjectiles(double deltaSeconds,
                                          Duke3DPlayerController &player)
{
    const BuildVector3 playerPosition = imports_->world->camera.position;
    for (Projectile &projectile : projectiles_)
    {
        if (!projectile.active) continue;
        projectile.age += deltaSeconds;
        if (projectile.age > 8.0)
        {
            projectile.active = false;
            HideProjectileSprite(projectile.spriteIndex);
            continue;
        }

        const BuildVector3 movement{
            projectile.velocity.x * deltaSeconds,
            projectile.velocity.y * deltaSeconds,
            projectile.velocity.z * deltaSeconds
        };
        const double distance = std::sqrt(movement.x * movement.x +
            movement.y * movement.y + movement.z * movement.z);
        if (distance <= 0.001) continue;
        const BuildVector3 direction{
            movement.x / distance, movement.y / distance, movement.z / distance
        };

        const double segmentLengthSquared = movement.x * movement.x +
            movement.y * movement.y + movement.z * movement.z;
        const double toPlayerX = playerPosition.x - projectile.position.x;
        const double toPlayerY = playerPosition.y - projectile.position.y;
        const double toPlayerZ = playerPosition.z - projectile.position.z;
        const double segmentT = std::clamp((toPlayerX * movement.x +
            toPlayerY * movement.y + toPlayerZ * movement.z) /
            segmentLengthSquared, 0.0, 1.0);
        const double nearestX = projectile.position.x + movement.x * segmentT;
        const double nearestY = projectile.position.y + movement.y * segmentT;
        const double nearestZ = projectile.position.z + movement.z * segmentT;
        const double playerDX = nearestX - playerPosition.x;
        const double playerDY = nearestY - playerPosition.y;
        const double playerDZ = nearestZ - playerPosition.z;
        const bool hitPlayer = playerDX * playerDX + playerDY * playerDY +
            playerDZ * playerDZ <= PlayerProjectileRadius * PlayerProjectileRadius;

        const BuildRayHit hit = imports_->geometry->HitScan(
            projectile.position, projectile.sector, direction, distance, true, ActorClipMask);
        bool impacted = false;
        BuildVector3 impactPosition = projectile.position;
        std::int32_t impactSector = projectile.sector;
        if (hitPlayer)
        {
            if (projectile.projectileTile == 1646)
                player.GetMutableState().ApplyShrinkEffect(5.0);
            else
            {
                player.Damage(projectile.damage, Duke3DDamageType::Projectile);
                if (sounds_) sounds_->Play("player_pain");
            }
            impactPosition = { nearestX, nearestY, nearestZ };
            impacted = true;
        } else if (hit.hit)
        {
            impactPosition = hit.position;
            impactSector = hit.sector;
            if (hit.type == BuildRayHit::Type::Sprite && hit.sprite >= 0 &&
                static_cast<std::size_t>(hit.sprite) != projectile.ownerSprite)
            {
                const std::size_t hitSpriteIndex =
                    static_cast<std::size_t>(hit.sprite);
                if (projectile.projectileTile == 1646)
                    (void)ApplyEffect(hitSpriteIndex,
                                      Duke3DActorEffect::Shrunk, 5.0);
                else if (!ApplyDamage(hitSpriteIndex, projectile.damage) &&
                         worldObjects_ && worldObjects_->CanDamage(hitSpriteIndex))
                    (void)worldObjects_->ApplyDamage(hitSpriteIndex,
                                                     projectile.damage);
            } else if (worldObjects_ && hit.type == BuildRayHit::Type::Wall)
            {
                const BuildSprite *sourceSprite = imports_->sprites->Get(
                    projectile.ownerSprite);
                const std::int32_t sourceAngle = imports_->geometry->GetAngle(
                    static_cast<std::int32_t>(std::lround(projectile.velocity.x)),
                    static_cast<std::int32_t>(std::lround(projectile.velocity.y)));
                (void)worldObjects_->ApplyWallImpact(
                    hit.wall, hit.position, hit.sector, sourceAngle,
                    sourceSprite ? sourceSprite->position.z : projectile.position.z,
                    static_cast<std::int32_t>(projectile.ownerSprite));
            }
            else if (worldObjects_ && hit.type == BuildRayHit::Type::Ceiling)
                (void)worldObjects_->ApplyCeilingImpact(
                    hit.sector, static_cast<std::int32_t>(projectile.ownerSprite));
            impacted = true;
        }

        if (impacted)
        {
            projectile.active = false;
            if (sounds_)
                sounds_->PlayAt("enemy_impact", impactPosition, impactSector, {},
                    static_cast<std::int32_t>(projectile.ownerSprite));
            if (projectile.spriteIndex >= 0 && projectile.impactTile >= 0)
            {
                BuildSprite *visual = imports_->sprites->Get(
                    static_cast<std::size_t>(projectile.spriteIndex));
                if (visual)
                {
                    visual->position = impactPosition;
                    visual->sector = static_cast<std::int16_t>(impactSector);
                    visual->texture = static_cast<std::int16_t>(projectile.impactTile);
                    visual->status = ImpactSpriteStatus;
                    impacts_.push_back({ projectile.spriteIndex, 0.18 });
                }
            } else
            {
                HideProjectileSprite(projectile.spriteIndex);
            }
            continue;
        }

        projectile.position.x += movement.x;
        projectile.position.y += movement.y;
        projectile.position.z += movement.z;
        const std::int32_t nextSector = imports_->geometry->FindSector(
            { projectile.position.x, projectile.position.y }, projectile.sector);
        if (nextSector < 0)
        {
            projectile.active = false;
            HideProjectileSprite(projectile.spriteIndex);
            continue;
        }
        projectile.sector = nextSector;
        if (projectile.spriteIndex >= 0)
        {
            BuildSprite *visual = imports_->sprites->Get(
                static_cast<std::size_t>(projectile.spriteIndex));
            if (visual)
            {
                visual->position = projectile.position;
                visual->sector = static_cast<std::int16_t>(projectile.sector);
            }
        }
    }

    projectiles_.erase(std::remove_if(projectiles_.begin(), projectiles_.end(),
        [](const Projectile &projectile) { return !projectile.active; }), projectiles_.end());

    for (ImpactEffect &impact : impacts_)
    {
        impact.remaining -= deltaSeconds;
        if (impact.remaining <= 0.0)
        {
            HideProjectileSprite(impact.spriteIndex);
            impact.spriteIndex = -1;
        }
    }
    impacts_.erase(std::remove_if(impacts_.begin(), impacts_.end(),
        [](const ImpactEffect &impact) { return impact.spriteIndex < 0; }), impacts_.end());
}

std::int32_t Duke3DActorSystem::AcquireProjectileSprite(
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

void Duke3DActorSystem::HideProjectileSprite(std::int32_t spriteIndex) noexcept
{
    if (spriteIndex < 0 || !imports_ || !imports_->sprites) return;
    BuildSprite *sprite = imports_->sprites->Get(static_cast<std::size_t>(spriteIndex));
    if (!sprite) return;
    sprite->texture = -1;
    sprite->flags = static_cast<std::uint16_t>(sprite->flags | HiddenSpriteFlag);
    sprite->extra = TransientSpriteExtra;
    if (sprite->status != ImpactSpriteStatus &&
        sprite->status != ConSpawnSpriteStatus &&
        sprite->status != ConEffectSpriteStatus)
        sprite->status = ProjectileSpriteStatus;
}

void Duke3DActorSystem::RemoveActorFromWorld(Actor &actor) noexcept
{
    if (!imports_ || !imports_->sprites) return;
    BuildSprite *sprite = imports_->sprites->Get(actor.spriteIndex);
    if (!sprite) return;

    // Keep this sprite slot in place so other systems can keep their indexes.
    sprite->texture = -1;
    sprite->flags = static_cast<std::uint16_t>(sprite->flags | HiddenSpriteFlag);
}
