#include "Duke3DConRuntime.h"

#include "Duke3DActorSystem.h"
#include "Duke3DDataFile.h"
#include "Duke3DEpisodeSystem.h"
#include "Duke3DPlayerController.h"
#include "Duke3DPickupSystem.h"
#include "Duke3DWorldInteraction.h"

#include <Core/BuildWorld.h>
#include <Geometry/BuildGeometry.h>
#include <Systems/BuildConsole.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

namespace
{
constexpr std::size_t MaximumSourceBytes = 4u * 1024u * 1024u;
constexpr std::size_t MaximumTokens = 131072;
constexpr std::size_t MaximumLines = 16384;
constexpr std::size_t MaximumHandlers = 64;
constexpr std::size_t MaximumInstructions = 65536;
constexpr std::size_t MaximumVariables = 256;
constexpr std::size_t MaximumDefinitions = 2048;
constexpr std::size_t MaximumActorStates = 4096;
// Keep script structure and recursive include expansion independently bounded.
// Stock Atomic actor scripts can contain deeply nested conditional branches.
constexpr std::size_t MaximumInstructionNesting = 256;
constexpr std::size_t MaximumIncludeDepth = 32;
constexpr std::size_t MaximumExecutionSteps = 2048;
constexpr std::uint32_t Duke3DHitscanClipMask = 0x01000040u;
constexpr std::size_t MaximumMessageLength = 160;

struct Token
{
    std::string value;
    std::size_t line = 0;
    bool quoted = false;
};

using TokenLines = std::vector<std::vector<Token>>;

std::int32_t WrapInt32(std::int64_t value) noexcept
{
    const std::uint32_t bits = static_cast<std::uint32_t>(
        static_cast<std::uint64_t>(value));
    std::int32_t result = 0;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

std::string Lowercase(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character)
    {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool IsSupportedPlayerFlag(const std::string &flag)
{
    static const std::set<std::string> supportedFlags = {
        "palive", "pdead", "pfacing", "phigher",
        "pwalking", "pwalkingback", "prunning", "prunningback",
        "pjumping", "pducking", "ponsteroids", "pstanding",
        "pjetpack", "ponground", "pfalling", "pkicking", "pshrunk"
    };
    return supportedFlags.find(flag) != supportedFlags.end();
}

bool IsName(const std::string &value)
{
    if (value.empty() || value.size() > 64) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character)
    {
        return std::isalnum(character) || character == '_';
    });
}

bool IsRecognizedConControl(const std::string &operation)
{
    static const char *operations[] = {
        "{", "}", "else", "break", "fall", "fall", "move", "action", "ai",
        "cstat", "cstator", "cactor", "spritepal", "strength", "sizeat",
        "resetactioncount", "resetcount", "stop", "killit", "lotsofglass",
        "spawn", "debris", "guts", "shoot", "sound",
        "soundonce", "mikesnd", "pkick", "getlastpal", "operate", "randomangle",
        "getv", "geth", "setactor", "setvarvar", "addvarvar",
        "subvar", "mulvar", "divvar", "modvar", "andvar", "orvar", "xorvar",
        "subvarvar", "mulvarvar", "divvarvar", "modvarvar",
        "andvarvar", "orvarvar", "xorvarvar",
        "set", "add", "sub", "mul", "div", "mod", "and", "or", "xor",
        "rand", "randvar", "randvarvar",
        "ifaction", "ifactioncount", "ifactor", "ifai", "ifangdif",
        "ifcansee", "ifcanseetarget", "ifcount", "ifgapzl", "ifhitweapon",
        "ifinouterspace", "ifinwater", "ifmove", "ifnotmoving", "ifp",
        "ifpdistl", "ifpdistg", "ifpinventory", "ifphealthl", "ifphealthg",
        "ifplayersl", "ifplayersg",
        "ifrespawn", "ifrnd", "ifwasweapon", "ifoutside", "iffloordistl",
        "ifstrength", "ifdeployed", "ifnummenemies", "ifhealth",
        "ifbulletnear", "ifclient", "ifgoto", "ifinrange", "ifv",
        "hitradius", "wackplayer", "addkills", "resetplayer",
        "addinventory", "giveweapon", "jib", "addammo", "showview",
        "palfrom", "flash", "quake", "screenshake", "spawn", "tip",
        "headaspl", "sleeptime", "paper", "mail", "tip", "getuserdef",
        "setuserdef", "findnearactor", "findotherplayer",
        "ifsquished", "ifdead", "ifkillable", "ifnotmoving",
        "checkactivator", "checktouchingsector", "setsector", "activateswitch",
        "nullop", "shadeto", "sizeto", "ifspawnedby", "ifgotweaponce", "ifhitspace",
        "ifactornotstayput", "ifcanshoottarget", "ifspritepal", "ifnosounds",
        "ifmultiplayer", "ifonwater", "ifdead", "ifceilingdistl",
        "ifawayfromwall", "ifinrange", "ifpdistg", "ifpdistl", "ifpinventory",
        "addphealth", "addweapon", "addkills", "addstrength", "tossweapon",
        "money", "endofgame", "respawnhitag", "count", "palfrom", "stopsound",
        "mikesnd", "betaname",
        "resetplayer", "clipdist", "pstomp", "seekplayer", "globalsound"
    };
    for (const char *name : operations)
        if (operation == name) return true;
    return false;
}

bool ParseInteger(const std::string &text, std::int32_t &value)
{
    return Duke3DParseInteger(text, value);
}

std::string NormalizeActorMoveFlag(const std::string &name)
{
    std::string normalized = Lowercase(name);
    normalized.erase(std::remove(normalized.begin(), normalized.end(), '_'),
                     normalized.end());
    return normalized;
}

bool IsActorMoveFlagName(const std::string &name)
{
    const std::string flag = NormalizeActorMoveFlag(name);
    return flag == "geth" || flag == "getv" || flag == "faceplayer" ||
        flag == "faceplayerslow" || flag == "faceplayersmart" ||
        flag == "jumptoplayer" || flag == "spin" || flag == "randomangle" ||
        flag == "seekplayer" || flag == "fleeenemy" || flag == "fleeplayer" ||
        flag == "looking" || flag == "dodgebullet" || flag == "furthestdir";
}

bool AddActorMoveFlag(const std::string &name, Duke3DActorMotion &motion)
{
    const std::string flag = NormalizeActorMoveFlag(name);
    if (!IsActorMoveFlagName(flag)) return false;
    if (flag == "geth") motion.accelerateHorizontal = true;
    else if (flag == "getv") motion.accelerateVertical = true;
    else if (flag == "faceplayer") motion.facePlayer = true;
    else if (flag == "faceplayerslow") motion.facePlayerSlow = true;
    else if (flag == "faceplayersmart") motion.facePlayerSmart = true;
    else if (flag == "jumptoplayer") motion.jumpToPlayer = true;
    else if (flag == "spin") motion.spin = true;
    else if (flag == "randomangle") motion.randomAngle = true;
    else if (flag == "seekplayer") motion.seekPlayer = true;
    else if (flag == "fleeenemy" || flag == "fleeplayer") motion.fleeEnemy = true;
    else if (flag == "looking") motion.facePlayer = true;
    else if (flag == "furthestdir") motion.furthestDirection = true;
    else if (flag == "dodgebullet") motion.dodgeBullet = true;
    return true;
}

bool IsSupportedActionViewType(std::int32_t viewType) noexcept
{
    switch (viewType)
    {
    case 0: case 1: case 2: case 3: case 4: case 5: case 7: case 8:
    case 9: case 12: case 16:
        return true;
    default:
        return false;
    }
}

bool AddActorMoveFlagsFromMask(std::uint32_t flags,
                               Duke3DActorMotion &motion)
{
    constexpr std::uint32_t KnownFlags =
        1u | 2u | 4u | 8u | 16u | 32u | 64u | 128u |
        256u | 512u | 1024u | 2048u | 4096u;
    if ((flags & ~KnownFlags) != 0u ||
        ((flags & 256u) != 0u && (flags & 1u) == 0u))
        return false;

    if ((flags & 257u) == 257u) motion.jumpToPlayer = true;
    else if ((flags & 1u) != 0u) motion.facePlayer = true;
    if ((flags & 2u) != 0u) motion.accelerateHorizontal = true;
    if ((flags & 4u) != 0u) motion.accelerateVertical = true;
    if ((flags & 8u) != 0u) motion.randomAngle = true;
    if ((flags & 16u) != 0u) motion.facePlayerSlow = true;
    if ((flags & 32u) != 0u) motion.spin = true;
    if ((flags & 64u) != 0u) motion.facePlayerSmart = true;
    if ((flags & 128u) != 0u) motion.fleeEnemy = true;
    if ((flags & 512u) != 0u) motion.seekPlayer = true;
    if ((flags & 1024u) != 0u) motion.furthestDirection = true;
    // Older CON sets used 2048 for the looking/player-facing mode.
    if ((flags & 2048u) != 0u) motion.facePlayer = true;
    if ((flags & 4096u) != 0u) motion.dodgeBullet = true;
    return true;
}

bool Lex(const std::string &source, TokenLines &lines, std::string *error)
{
    lines.clear();
    std::vector<Token> lineTokens;
    std::string token;
    std::size_t lineNumber = 1;
    std::size_t tokenCount = 0;
    bool quoted = false;
    bool escaped = false;
    bool blockComment = false;
    bool tokenStarted = false;
    bool tokenQuoted = false;

    const auto fail = [error, &lineNumber](const std::string &message)
    {
        if (error)
            *error = "line " + std::to_string(lineNumber) + ": " + message;
        return false;
    };
    const auto appendToken = [&]()
    {
        if (!tokenStarted) return true;
        if (token.size() > 4096 || ++tokenCount > MaximumTokens) return false;
        lineTokens.push_back({ std::move(token), lineNumber, tokenQuoted });
        token.clear();
        tokenStarted = false;
        tokenQuoted = false;
        return true;
    };
    const auto finishLine = [&]()
    {
        if (!lineTokens.empty()) lines.push_back(std::move(lineTokens));
        lineTokens.clear();
        ++lineNumber;
        return lines.size() <= MaximumLines;
    };

    for (std::size_t index = 0; index < source.size(); ++index)
    {
        const char character = source[index];
        const char next = index + 1 < source.size() ? source[index + 1] : '\0';

        if (blockComment)
        {
            if (character == '*' && next == '/')
            {
                blockComment = false;
                ++index;
            } else if (character == '\n' && !finishLine())
                return fail("too many lines");
            continue;
        }
        if (escaped)
        {
            if (character != '\n') token.push_back(character);
            else if (!finishLine()) return fail("too many lines");
            escaped = false;
            continue;
        }
        if (quoted && character == '\\')
        {
            escaped = true;
            continue;
        }
        if (character == '"')
        {
            if (quoted)
            {
                if (!appendToken()) return fail("token limit exceeded");
                quoted = false;
            } else
            {
                if (tokenStarted) return fail("quote must begin a token");
                quoted = true;
                tokenStarted = true;
                tokenQuoted = true;
                continue;
            }
            continue;
        }
        if (!quoted && character == '/' && next == '*')
        {
            blockComment = true;
            ++index;
            continue;
        }
        if (!quoted && ((character == '/' && next == '/') || character == '#'))
        {
            while (index < source.size() && source[index] != '\n') ++index;
            if (index < source.size() && !finishLine()) return fail("too many lines");
            continue;
        }
        if (!quoted && (character == '{' || character == '}'))
        {
            if (!appendToken()) return fail("token limit exceeded");
            if (++tokenCount > MaximumTokens) return fail("token limit exceeded");
            lineTokens.push_back({ std::string(1, character), lineNumber, false });
            continue;
        }
        if (character == '\n' && !quoted)
        {
            if (!appendToken()) return fail("token limit exceeded");
            if (!finishLine()) return fail("too many lines");
            continue;
        }
        if (character == '\n' && quoted) return fail("quoted strings cannot span lines");
        if (!quoted && std::isspace(static_cast<unsigned char>(character)))
        {
            if (!appendToken()) return fail("token limit exceeded");
            continue;
        }
        token.push_back(character);
        tokenStarted = true;
    }

    if (quoted || escaped) return fail("unfinished quoted string");
    if (blockComment) return fail("unfinished block comment");
    if (!appendToken()) return fail("token limit exceeded");
    if (!lineTokens.empty()) lines.push_back(std::move(lineTokens));
    if (lines.size() > MaximumLines) return fail("too many lines");
    return true;
}

bool ExpandIncludes(const BuildGameImports &imports,
                    const std::string &name,
                    std::set<std::string> &active,
                    std::size_t &fileCount,
                    std::string &expanded,
                    std::string *error,
                    std::size_t depth = 0)
{
    if (depth > MaximumIncludeDepth || fileCount >= 32)
    {
        if (error) *error = "CON include depth or file count exceeds the limit";
        return false;
    }
    const std::string key = Lowercase(name);
    if (!active.insert(key).second)
    {
        if (error) *error = "CON include cycle at " + name;
        return false;
    }

    std::string contents;
    if (!Duke3DReadTextFile(imports, name.c_str(), contents))
    {
        active.erase(key);
        if (error) *error = "could not read included CON file " + name;
        return false;
    }
    if (contents.size() > MaximumSourceBytes ||
        expanded.size() > MaximumSourceBytes - contents.size())
    {
        active.erase(key);
        if (error) *error = "expanded CON data exceeds the 4 MiB limit";
        return false;
    }
    ++fileCount;

    std::istringstream input(contents);
    std::string line;
    while (std::getline(input, line))
    {
        std::string uncommented = line;
        const std::size_t comment = uncommented.find("//");
        if (comment != std::string::npos) uncommented.erase(comment);
        const std::size_t hash = uncommented.find('#');
        if (hash != std::string::npos) uncommented.erase(hash);

        std::istringstream row(uncommented);
        std::string command;
        std::string includeName;
        if ((row >> command) && Lowercase(command) == "include")
        {
            if (!(row >> includeName))
            {
                active.erase(key);
                if (error) *error = "CON include is missing a filename";
                return false;
            }
            if (includeName.size() >= 2 && includeName.front() == '"' &&
                includeName.back() == '"')
                includeName = includeName.substr(1, includeName.size() - 2);
            if (includeName.empty() || includeName.size() > 64 ||
                includeName.find_first_of("/\\:") != std::string::npos ||
                includeName.find("..") != std::string::npos ||
                !std::all_of(includeName.begin(), includeName.end(), [](unsigned char character)
                {
                    return std::isalnum(character) || character == '_' ||
                           character == '-' || character == '.';
                }))
            {
                active.erase(key);
                if (error) *error = "CON include filename is invalid";
                return false;
            }
            if (!ExpandIncludes(imports, includeName, active, fileCount, expanded,
                                error, depth + 1))
            {
                active.erase(key);
                return false;
            }
            continue;
        }
        expanded += line;
        expanded.push_back('\n');
    }
    active.erase(key);
    return true;
}

bool CanActorShootTarget(const BuildGameImports &imports,
                         const Duke3DActorSystem *actors,
                         std::size_t spriteIndex,
                         double playerDistance)
{
    // The original predicate short-circuits at this distance, even when
    // the actor's facing direction is obstructed.
    if (playerDistance <= 1024.0) return true;
    if (!imports.world || !imports.geometry ||
        spriteIndex >= imports.world->sprites.size())
        return false;

    const BuildWorld &world = *imports.world;
    const BuildSprite &sprite = world.sprites[spriteIndex];
    if (sprite.sector < 0) return false;

    const bool badGuy = actors && actors->IsBadGuy(spriteIndex);
    const bool largeBadGuy = badGuy && sprite.xRepeat > 56;
    const double threshold = largeBadGuy ? 3084.0 : 768.0;
    const std::int32_t angleOffset = largeBadGuy ? 48 : 16;
    BuildVector3 origin = sprite.position;
    if (badGuy) origin.z -= 42.0 * 256.0;

    // The original hitasprite query checks the complete map ray: the short
    // clearance threshold does not limit detection of distant same-tile
    // sprites or the special mirror-wall result.
    double maximumDistance = threshold + 1.0;
    const auto includeMapPoint = [&](double x, double y)
    {
        const double range = std::hypot(x - origin.x, y - origin.y);
        if (std::isfinite(range))
            maximumDistance = std::max(maximumDistance, range + 1.0);
    };
    for (const BuildWall &wall : world.walls)
        includeMapPoint(static_cast<double>(wall.x), static_cast<double>(wall.y));
    for (const BuildSprite &candidate : world.sprites)
    {
        if (candidate.texture < 0 || (candidate.flags & 0x8000u) != 0)
            continue;
        includeMapPoint(candidate.position.x, candidate.position.y);
    }

    const auto trace = [&](std::int32_t offset)
    {
        const std::size_t angle = static_cast<std::uint32_t>(
            static_cast<std::int32_t>(sprite.angle) + offset) & 2047u;
        const BuildVector3 direction{
            static_cast<double>(world.sineTable[(angle + 512u) & 2047u]),
            static_cast<double>(world.sineTable[angle]),
            0.0
        };
        return imports.geometry->HitScan(origin, sprite.sector, direction,
            maximumDistance, true, Duke3DHitscanClipMask,
            static_cast<std::int32_t>(spriteIndex));
    };
    const auto isMaskedEnemyWall = [&world, badGuy](const BuildRayHit &hit)
    {
        return badGuy && hit.hit && hit.type == BuildRayHit::Type::Wall &&
            hit.wall >= 0 && static_cast<std::size_t>(hit.wall) < world.walls.size() &&
            (world.walls[static_cast<std::size_t>(hit.wall)].flags & 16u) != 0;
    };
    const auto distance = [&](const BuildRayHit &hit)
    {
        // Atomic's hitasprite returns the large mirror-wall sentinel for
        // enemies. The first ray short-circuits on it; angled rays therefore
        // treat it as clear rather than as a near blocking wall.
        return hit.hit && !isMaskedEnemyWall(hit)
            ? hit.distance : maximumDistance;
    };
    const auto hitsSameTile = [&world, &sprite](const BuildRayHit &hit)
    {
        return hit.hit && hit.type == BuildRayHit::Type::Sprite &&
            hit.sprite >= 0 &&
            static_cast<std::size_t>(hit.sprite) < world.sprites.size() &&
            world.sprites[static_cast<std::size_t>(hit.sprite)].texture == sprite.texture;
    };

    const BuildRayHit forward = trace(0);
    if (isMaskedEnemyWall(forward))
        return true;

    if (distance(forward) <= threshold || hitsSameTile(forward))
        return false;

    const BuildRayHit positive = trace(angleOffset);
    if (distance(positive) <= threshold || hitsSameTile(positive))
        return false;

    const BuildRayHit negative = trace(-angleOffset);
    return distance(negative) > 768.0 && !hitsSameTile(negative);
}
}

bool Duke3DConRuntime::Initialize(const BuildGameImports &imports,
                                  Duke3DPlayerController &player,
                                  Duke3DWorldInteraction &interactions,
                                  Duke3DActorSystem &actors,
                                  std::string *error)
{
    std::string source;
    if (!Duke3DReadTextFile(imports, "GAME.CON", source))
    {
        Shutdown();
        imports_ = &imports;
        player_ = &player;
        interactions_ = &interactions;
        actors_ = &actors;
        if (error) error->clear();
        return true;
    }

    std::string expanded;
    std::set<std::string> active;
    std::size_t fileCount = 0;
    if (!ExpandIncludes(imports, "GAME.CON", active, fileCount, expanded, error))
    {
        std::cerr << "Duke3D: optional GAME.CON runtime subset was not loaded: "
                  << (error && !error->empty() ? *error : "include expansion failed") << '\n';
        Shutdown();
        imports_ = &imports;
        player_ = &player;
        interactions_ = &interactions;
        actors_ = &actors;
        if (error) error->clear();
        return true;
    }
    if (!LoadFromText(imports, player, interactions, actors, expanded, error))
    {
        std::cerr << "Duke3D: optional GAME.CON runtime subset was not loaded: "
                  << (error && !error->empty() ? *error : "unsupported or malformed declarations") << '\n';
        Shutdown();
        imports_ = &imports;
        player_ = &player;
        interactions_ = &interactions;
        actors_ = &actors;
        if (error) error->clear();
        return true;
    }
    if (unsupportedCommandCount_ > 0)
        std::cerr << "Duke3D: original CON runtime skipped "
                  << unsupportedCommandCount_ << " unsupported commands\n";
    return true;
}

bool Duke3DConRuntime::LoadFromText(const BuildGameImports &imports,
                                    Duke3DPlayerController &player,
                                    Duke3DWorldInteraction &interactions,
                                    Duke3DActorSystem &actors,
                                    const std::string &source,
                                    std::string *error)
{
    Shutdown();
    imports_ = &imports;
    player_ = &player;
    interactions_ = &interactions;
    actors_ = &actors;
    if (!Parse(source, error))
    {
        Shutdown();
        return false;
    }
    return true;
}

void Duke3DConRuntime::Shutdown() noexcept
{
    imports_ = nullptr;
    player_ = nullptr;
    interactions_ = nullptr;
    actors_ = nullptr;
    pickups_ = nullptr;
    episode_ = nullptr;
    respawnMonsters_ = false;
    respawnItems_ = false;
    respawnInventory_ = false;
    variables_.clear();
    globalVariableDefaults_.clear();
    playerVariables_.clear();
    playerVariableDefaults_.clear();
    constants_.clear();
    states_.clear();
    actions_.clear();
    moves_.clear();
    aiDefinitions_.clear();
    actorScripts_.clear();
    actorDefaults_.clear();
    actorStates_.clear();
    actorVariableDefaults_.clear();
    actorScopedVariables_.clear();
    playerScopedVariables_.clear();
    readOnlyVariables_.clear();
    activeActorSpriteIndex_ = static_cast<std::size_t>(-1);
    actorScriptRunning_ = false;
    activeActorStateErasePending_ = false;
    randomSeed_ = 0x6d2b79f5u;
    handlers_.clear();
    startup_.clear();
    actorStrengths_.clear();
    quotes_.clear();
    message_.clear();
    betaName_.clear();
    unsupportedCommandCount_ = 0;
    startupRun_ = false;
    messageSerial_ = 0;
}

void Duke3DConRuntime::TriggerMapStart()
{
    if (!startupRun_)
    {
        startupRun_ = true;
        Run(startup_);
    }
    RunEvent(Event::MapStart);
}

bool Duke3DConRuntime::RunActor(std::size_t spriteIndex,
                                std::int32_t tile,
                                double playerDistance,
                                bool canSeePlayer,
                                bool hitByWeapon,
                                std::int32_t actorHealth,
                                bool *ownsActorUpdate,
                                std::int32_t damageSourceTile)
{
    if (ownsActorUpdate) *ownsActorUpdate = false;
    const auto script = actorScripts_.find(tile);
    if (script == actorScripts_.end()) return false;

    std::uint8_t actorSpritePalette = 0;
    if (imports_ && imports_->world &&
        spriteIndex < imports_->world->sprites.size())
        actorSpritePalette = imports_->world->sprites[spriteIndex].palette;

    std::set<std::string> activeStates;
    std::set<std::string> createdVariables;
    bool requiresShootTargetQuery = false;
    bool requiresSeeTargetQuery = false;
    std::function<bool(const std::vector<Instruction> &, std::size_t,
                       std::size_t &)> isSupported;
    isSupported = [&](const std::vector<Instruction> &instructions,
                      std::size_t depth, std::size_t &executionCost)
    {
        executionCost = 0;
        if (depth >= MaximumInstructionNesting) return false;
        for (const Instruction &instruction : instructions)
        {
            if (instruction.operation == Operation::Conditional &&
                instruction.nativeCondition == NativeCondition::CanShootTarget)
                requiresShootTargetQuery = true;
            if (instruction.operation == Operation::Conditional &&
                instruction.nativeCondition == NativeCondition::CanSeeTarget)
                requiresSeeTargetQuery = true;
            if (instruction.operation == Operation::NoOp)
                return false;
            if (instruction.operation == Operation::AddPlayerAmmo ||
                instruction.operation == Operation::AddPlayerWeapon)
            {
                if (instruction.value <= 0 ||
                    instruction.value >= static_cast<std::int32_t>(Duke3DWeapon::Count) ||
                    instruction.value2 < 0)
                    return false;
            }
            if (instruction.operation == Operation::SetActorTile &&
                (!actors_ || !actors_->CanSetActorTile(spriteIndex, instruction.value)))
                return false;
            if ((instruction.operation == Operation::EndEpisode ||
                 instruction.operation == Operation::EndLevel) &&
                (!episode_ || instruction.value < 0 || instruction.value > 93600))
                return false;
            if (instruction.operation == Operation::RestartPlayer && !episode_)
                return false;
            if (instruction.operation == Operation::SetPlayerPaletteFlash && !player_)
                return false;
            if (instruction.operation == Operation::AddPlayerInventory)
            {
                const bool supportedInventory = instruction.value == 0 ||
                    instruction.value == 1 || instruction.value == 2 ||
                    instruction.value == 3 || instruction.value == 4 ||
                    instruction.value == 6 || instruction.value == 7 ||
                    instruction.value == 9 || instruction.value == 10;
                if (!supportedInventory || instruction.value2 < 0)
                    return false;
                if (instruction.value == 6 &&
                    actorSpritePalette != 0 &&
                    actorSpritePalette != 21 &&
                    actorSpritePalette != 23)
                    return false;
            }
            if (instruction.operation == Operation::ApplyActorFall &&
                (!actors_ || !actors_->CanFallFromCon(spriteIndex) ||
                 gravity_ < 0 || gravity_ > 1000000))
                return false;
            if (instruction.operation == Operation::ApplyActorHitRadius &&
                (!actors_ || !actors_->CanApplyConHitRadius(spriteIndex,
                    instruction.arguments[0], instruction.arguments[1],
                    instruction.arguments[2], instruction.arguments[3],
                    instruction.arguments[4])))
                return false;
            if (instruction.operation == Operation::AddEpisodeKillCredit &&
                (!episode_ || !actors_ ||
                 !actors_->CanClearActorStayPutMarker(spriteIndex)))
                return false;
            if (instruction.operation == Operation::OperateFromActor &&
                (!interactions_ || !actors_ || !actors_->IsActor(spriteIndex)))
                return false;
            if (instruction.operation == Operation::RespawnTaggedActors &&
                (!actors_ || !actors_->CanRespawnTaggedActors(spriteIndex)))
                return false;
            if (instruction.operation == Operation::TossCurrentWeapon &&
                (!actors_ || !player_ || !pickups_ ||
                 !actors_->CanTossCurrentWeapon(player_->GetPlayerSpriteIndex())))
                return false;
            if (instruction.operation == Operation::SpawnConSprite)
            {
                if (instruction.value < 0 || instruction.value > INT16_MAX ||
                    !actors_ ||
                    !actors_->CanSpawnConSprite(spriteIndex, instruction.value))
                    return false;
            }
            if (instruction.operation == Operation::SpawnConScatter &&
                (!actors_ || !actors_->CanSpawnConScatter(
                    spriteIndex, instruction.value, instruction.value2)))
                return false;
            if (instruction.operation == Operation::SetActorSleepTime &&
                (!actors_ || !actors_->CanSetActorSleepTime(spriteIndex, instruction.value)))
                return false;
            if ((instruction.operation == Operation::StartPlayerTip ||
                 instruction.operation == Operation::StartPlayerQuickKick ||
                 instruction.operation == Operation::StartPlayerStomp ||
                 instruction.operation == Operation::WackPlayer) && !player_)
                return false;
            if (instruction.operation == Operation::SpawnConDebris ||
                instruction.operation == Operation::SpawnConGuts)
            {
                const bool guts = instruction.operation == Operation::SpawnConGuts;
                if (!actors_ ||
                    !actors_->CanSpawnConEffect(spriteIndex, instruction.value,
                                                instruction.value2, guts))
                    return false;
            }
            if (instruction.operation == Operation::SpawnConGlass &&
                (!actors_ || !actors_->CanSpawnConGlass(spriteIndex, instruction.value)))
                return false;
            if (instruction.operation == Operation::ShootConProjectile)
            {
                if (instruction.value < 0 || instruction.value > INT16_MAX ||
                    !actors_ ||
                    !actors_->CanShootFromCon(spriteIndex, instruction.value))
                    return false;
            }
            if (instruction.operation == Operation::PlayActorSound ||
                instruction.operation == Operation::PlayActorSoundOnce)
            {
                if (!actors_ ||
                    !actors_->CanPlayConSound(spriteIndex, instruction.value))
                    return false;
            }
            if (instruction.operation == Operation::PlayActorSoundFromYVelocity &&
                (!actors_ || !actors_->CanPlayConSoundFromYVelocity(spriteIndex)))
                return false;
            if ((instruction.operation == Operation::StopNumberedSound ||
                 instruction.operation == Operation::PlayGlobalSound) &&
                (!actors_ || !actors_->CanPlayGlobalConSound(instruction.value)))
                return false;
            if (instruction.operation == Operation::SetActorSizeTo ||
                instruction.operation == Operation::SetActorSizeAt)
            {
                if (!actors_ || !actors_->CanMutateActorSprite(spriteIndex) ||
                    instruction.value < 0 || instruction.value > 255 ||
                    instruction.value2 < 0 || instruction.value2 > 255)
                    return false;
            }
            if (instruction.operation == Operation::SetActorCstat ||
                instruction.operation == Operation::AddActorCstat)
            {
                if (!actors_ || !actors_->CanMutateActorSprite(spriteIndex) ||
                    instruction.value < std::numeric_limits<std::int16_t>::min() ||
                    instruction.value > std::numeric_limits<std::uint16_t>::max())
                    return false;
            }
            if (instruction.operation == Operation::SetActorPalette ||
                instruction.operation == Operation::SetActorClipDistance ||
                instruction.operation == Operation::RestoreActorPalette)
            {
                if (!actors_ || !actors_->CanMutateActorSprite(spriteIndex))
                    return false;
                if (instruction.operation != Operation::RestoreActorPalette &&
                    (instruction.value < 0 || instruction.value > 255))
                    return false;
            }
            if (instruction.operation == Operation::SetActorAction &&
                instruction.name != "0" &&
                actions_.find(instruction.name) == actions_.end())
                return false;
            if (instruction.operation == Operation::SetActorAI)
            {
                const auto definition = aiDefinitions_.find(instruction.name);
                if (definition == aiDefinitions_.end() ||
                    !definition->second.motion.supported)
                    return false;
                if (definition->second.action != "0" &&
                    actions_.find(definition->second.action) == actions_.end())
                    return false;
                if (definition->second.move != "0" &&
                    moves_.find(definition->second.move) == moves_.end())
                    return false;
            }
            if (instruction.operation == Operation::SetActorMove)
            {
                if ((instruction.name != "0" &&
                     moves_.find(instruction.name) == moves_.end()) ||
                    !instruction.motion.supported)
                    return false;
            }

            std::size_t instructionCost = 1;
            if (instruction.operation == Operation::SetVariable ||
                instruction.operation == Operation::AddVariable ||
                instruction.operation == Operation::SetVariableFromVariable ||
                instruction.operation == Operation::AddVariableFromVariable ||
                instruction.operation == Operation::ModifyVariable ||
                instruction.operation == Operation::RandomVariable)
            {
                if (readOnlyVariables_.find(instruction.name) != readOnlyVariables_.end())
                    return false;
                if (actorScopedVariables_.find(instruction.name) ==
                        actorScopedVariables_.end() &&
                    playerScopedVariables_.find(instruction.name) ==
                        playerScopedVariables_.end() &&
                    variables_.find(instruction.name) == variables_.end())
                    createdVariables.insert(instruction.name);
            }

            if (instruction.operation == Operation::Conditional)
            {
                if (!instruction.conditionSupported)
                    return false;
                std::size_t trueBranchCost = 0;
                std::size_t falseBranchCost = 0;
                if (!isSupported(instruction.body, depth + 1, trueBranchCost) ||
                    !isSupported(instruction.alternative, depth + 1, falseBranchCost))
                    return false;
                instructionCost += std::max(trueBranchCost, falseBranchCost);
            } else if (instruction.operation == Operation::CallState)
            {
                const auto state = states_.find(instruction.name);
                if (state != states_.end())
                {
                    if (!activeStates.insert(instruction.name).second)
                        return false;
                    std::size_t stateCost = 0;
                    const bool stateSupported =
                        isSupported(state->second, depth + 1, stateCost);
                    activeStates.erase(instruction.name);
                    if (!stateSupported) return false;
                    instructionCost += stateCost;
                }
            }

            if (instructionCost > MaximumExecutionSteps - executionCost)
                return false;
            executionCost += instructionCost;
        }
        return true;
    };

    // Never execute a partial actor routine. Validate both sides of every
    // conditional, but budget only the worst path because runtime takes one side.
    std::size_t worstCaseExecutionCost = 0;
    if (!isSupported(script->second, 0, worstCaseExecutionCost) ||
        variables_.size() + playerVariables_.size() +
            actorVariableDefaults_.size() + createdVariables.size() > MaximumVariables)
        return false;

    auto [actorState, inserted] = actorStates_.try_emplace(spriteIndex);
    ActorLocalState &state = actorState->second;
    if (inserted || state.scriptTile != tile)
    {
        state.scriptTile = tile;
        state.action = "0";
        state.ai = "0";
        state.move = "0";
        state.motion = {};
        const auto defaults = actorDefaults_.find(tile);
        if (defaults != actorDefaults_.end())
        {
            state.action = defaults->second.action;
            state.move = defaults->second.move;
            state.motion = defaults->second.motion;
        }
        state.actionFrameOffset = 0;
        state.actionCount = 0;
        state.moveCount = 0;
        state.randomAnglePending = false;
    }

    // Atomic increments sprite.lotag by TICSPERFRAME (120 / 26 == 4)
    // before parsing the actor body. Its strict > comparison means delays
    // 0..3 advance every update, 4..7 every second update, and so on.
    if (imports_ && imports_->world && spriteIndex < imports_->world->sprites.size())
    {
        BuildSprite &sprite = imports_->world->sprites[spriteIndex];
        const auto activeAction = actions_.find(state.action);
        if (activeAction != actions_.end())
        {
            const ActionDefinition &definition = activeAction->second;
            const std::int32_t nextActionClock = std::min<std::int32_t>(
                INT16_MAX, static_cast<std::int32_t>(sprite.lotag) + 4);
            sprite.lotag = static_cast<std::int16_t>(nextActionClock);
            if (nextActionClock > definition.delay)
            {
                sprite.lotag = 0;
                if (state.actionCount < INT32_MAX) ++state.actionCount;
                const std::int64_t nextFrameOffset =
                    static_cast<std::int64_t>(state.actionFrameOffset) + definition.frameIncrement;
                state.actionFrameOffset = static_cast<std::int32_t>(
                    std::clamp<std::int64_t>(nextFrameOffset, INT32_MIN, INT32_MAX));
                const std::int64_t animationCycle =
                    static_cast<std::int64_t>(definition.frameCount) * definition.frameIncrement;
                if (std::abs(static_cast<std::int64_t>(state.actionFrameOffset)) >=
                    std::abs(animationCycle))
                    state.actionFrameOffset = 0;
            }
        }
    }

    for (const auto &entry : actorVariableDefaults_)
        state.variables.try_emplace(entry.first, entry.second);
    // The original move() increments the movement counter after the CON
    // script has run, so repeated move/ai commands can reset it first.
    state.terminated = false;
    std::int16_t sectorLotag = 0;
    std::uint16_t ceilingFlags = 0;
    std::uint16_t floorFlags = 0;
    std::uint8_t spritePalette = 0;
    std::int32_t verticalGapZ = 0;
    double floorDistanceZ = 0.0;
    double ceilingDistanceZ = 0.0;
    bool verticalRangeValid = false;
    bool lastMoveHitWall = false;
    bool awayFromWall = false;
    std::int32_t spawnedByTile = -1;
    if (actors_)
        lastMoveHitWall = actors_->WasActorBlockedByWall(spriteIndex);

    if (imports_ && imports_->world &&
        spriteIndex < imports_->world->sprites.size())
    {
        const BuildSprite &sprite = imports_->world->sprites[spriteIndex];
        if (sprite.sector >= 0 &&
            static_cast<std::size_t>(sprite.sector) < imports_->world->sectors.size())
        {
            const BuildSector &sector = imports_->world->sectors[
                static_cast<std::size_t>(sprite.sector)];
            sectorLotag = sector.lotag;
            ceilingFlags = sector.ceilingFlags;
            floorFlags = sector.floorFlags;
            spritePalette = sprite.palette;
            if (sprite.owner >= 0 &&
                static_cast<std::size_t>(sprite.owner) < imports_->world->sprites.size())
            {
                spawnedByTile = imports_->world->sprites[
                    static_cast<std::size_t>(sprite.owner)].texture;
            }
            const std::int64_t gap = (static_cast<std::int64_t>(sector.floorZ) -
                static_cast<std::int64_t>(sector.ceilingZ)) >> 8;
            verticalGapZ = static_cast<std::int32_t>(std::clamp<std::int64_t>(
                gap, INT32_MIN, INT32_MAX));

            if (imports_->geometry)
            {
                constexpr BuildVector2 WallProbeOffsets[] = {
                    { 108.0, 108.0 },
                    { -108.0, -108.0 },
                    { 108.0, -108.0 },
                    { -108.0, 108.0 }
                };
                awayFromWall = true;
                for (const BuildVector2 &offset : WallProbeOffsets)
                {
                    const BuildVector2 probe{
                        sprite.position.x + offset.x,
                        sprite.position.y + offset.y
                    };
                    if (imports_->geometry->FindSector(probe, sprite.sector) !=
                        sprite.sector)
                    {
                        awayFromWall = false;
                        break;
                    }
                }

                BuildVector3 zRangePosition = sprite.position;
                zRangePosition.z -= 256.0;
                const BuildVerticalRange range =
                    imports_->geometry->GetZRange(zRangePosition, sprite.sector,
                                                   127.0, 0x00010001u);
                floorDistanceZ = range.floorZ - sprite.position.z;
                ceilingDistanceZ = sprite.position.z - range.ceilingZ;
                verticalRangeValid = true;
            }
        }
    }
    const bool canShootTarget = requiresShootTargetQuery && imports_ && actors_ &&
        CanActorShootTarget(*imports_, actors_, spriteIndex, playerDistance);
    bool canSeeTarget = false;
    if (requiresSeeTargetQuery && imports_ && imports_->geometry &&
        imports_->world && spriteIndex < imports_->world->sprites.size())
    {
        const BuildSprite &sprite = imports_->world->sprites[spriteIndex];
        const BuildCamera &camera = imports_->world->camera;
        state.randomSeed = state.randomSeed * 1664525u + 1013904223u;
        BuildVector3 origin = sprite.position;
        origin.z -= static_cast<double>(state.randomSeed & 41u) * 256.0;
        canSeeTarget = imports_->geometry->CanSee(
            origin, sprite.sector, camera.position, camera.sector);
    }
    const ActorContext context{
        spriteIndex,
        tile,
        spawnedByTile,
        std::max(0.0, playerDistance),
        canSeePlayer,
        canSeeTarget,
        canShootTarget,
        hitByWeapon,
        damageSourceTile,
        actorHealth,
        sectorLotag,
        ceilingFlags,
        floorFlags,
        spritePalette,
        verticalGapZ,
        floorDistanceZ,
        ceilingDistanceZ,
        verticalRangeValid,
        lastMoveHitWall,
        awayFromWall,
        &state
    };
    std::size_t executionSteps = 0;
    actorScriptRunning_ = true;
    activeActorSpriteIndex_ = spriteIndex;
    activeActorStateErasePending_ = false;
    const bool executed = Run(script->second, 0, executionSteps, &context);
    if (state.moveCount < INT32_MAX) ++state.moveCount;
    state.motion.moveCounter = state.moveCount;
    const bool terminated = state.terminated;
    const bool eraseActiveState = terminated || activeActorStateErasePending_;
    actorScriptRunning_ = false;
    activeActorSpriteIndex_ = static_cast<std::size_t>(-1);
    activeActorStateErasePending_ = false;
    if (eraseActiveState) actorStates_.erase(spriteIndex);
    if (ownsActorUpdate)
        *ownsActorUpdate = executed;
    return executed;
}

bool Duke3DConRuntime::GetActorActionTile(std::size_t spriteIndex,
                                          std::int32_t baseTile,
                                          std::int32_t *tile,
                                          bool *mirrorView) const noexcept
{
    if (!tile || baseTile < 0 || baseTile > INT16_MAX)
        return false;
    if (mirrorView) *mirrorView = false;

    const auto actor = actorStates_.find(spriteIndex);
    if (actor == actorStates_.end() || actor->second.action.empty())
        return false;

    const auto action = actions_.find(actor->second.action);
    if (action == actions_.end())
        return false;

    const ActionDefinition &definition = action->second;
    if (definition.frameCount <= 0)
        return false;

    const std::int64_t frameOffset = actor->second.actionFrameOffset;

    std::int64_t viewIndex = 0;
    bool mirrored = false;
    if (definition.viewType > 1 && imports_ && imports_->world &&
        imports_->geometry && spriteIndex < imports_->world->sprites.size())
    {
        const BuildSprite &sprite = imports_->world->sprites[spriteIndex];
        const BuildVector3 &viewPosition = imports_->world->camera.position;
        const auto toInt32 = [](double value)
        {
            return static_cast<std::int32_t>(std::clamp<std::int64_t>(
                static_cast<std::int64_t>(std::llround(value)),
                INT32_MIN, INT32_MAX));
        };
        const std::int32_t deltaX = toInt32(viewPosition.x - sprite.position.x);
        const std::int32_t deltaY = toInt32(viewPosition.y - sprite.position.y);
        const std::int32_t viewAngle =
            imports_->geometry->GetAngle(deltaX, deltaY) & 2047;
        const std::int32_t relativeAngle =
            (viewAngle - static_cast<std::int32_t>(sprite.angle)) & 2047;
        const std::int32_t octant = ((relativeAngle + 128) >> 8) & 7;

        switch (definition.viewType)
        {
        case 2:
            viewIndex = octant & 1;
            break;
        case 3:
        case 4:
        {
            const std::int32_t direction = ((relativeAngle + 64) >> 7) & 15;
            if (direction < 4)
            {
                viewIndex = direction;
                mirrored = true;
            } else if (direction < 8)
            {
                viewIndex = 7 - direction;
            } else if (direction < 12)
            {
                viewIndex = direction - 8;
                mirrored = true;
            } else
                viewIndex = 15 - direction;
            break;
        }
        case 5:
        {
            static constexpr std::int8_t views[8] = { 0, 1, 2, 3, 4, 3, 2, 1 };
            viewIndex = views[octant];
            mirrored = octant >= 5;
            break;
        }
        case 7:
        {
            const std::int64_t direction =
                ((static_cast<std::int64_t>(relativeAngle) * 12 + 1024) / 2048) % 12;
            if (direction < 7)
                viewIndex = direction;
            else
            {
                viewIndex = 12 - direction;
                mirrored = true;
            }
            break;
        }
        case 8:
            viewIndex = octant;
            break;
        case 9:
        {
            const std::int32_t direction = ((relativeAngle + 64) >> 7) & 15;
            viewIndex = direction <= 8 ? direction : 16 - direction;
            mirrored = direction >= 9;
            break;
        }
        case 12:
            viewIndex = ((static_cast<std::int64_t>(relativeAngle) * 12 + 1024) /
                         2048) % 12;
            break;
        case 16:
            viewIndex = ((relativeAngle + 64) >> 7) & 15;
            break;
        default:
            break;
        }
    }

    // Each directional view owns a complete animation-frame run. The
    // increment changes frames inside that run, not the start of the next view.
    const std::int64_t frameStride =
        static_cast<std::int64_t>(definition.frameCount) *
        std::max<std::int64_t>(1, std::abs(
            static_cast<std::int64_t>(definition.frameIncrement)));
    const std::int64_t relativeFrame =
        static_cast<std::int64_t>(definition.startFrame) +
        viewIndex * frameStride + frameOffset;
    const std::int64_t resolvedTile = static_cast<std::int64_t>(baseTile) +
        relativeFrame;
    if (resolvedTile < 0 || resolvedTile > INT16_MAX)
        return false;

    *tile = static_cast<std::int32_t>(resolvedTile);
    if (mirrorView) *mirrorView = mirrored;
    return true;
}

bool Duke3DConRuntime::GetActorMotion(std::size_t spriteIndex,
                                      Duke3DActorMotion *motion) const noexcept
{
    if (!motion) return false;
    *motion = {};

    const auto actor = actorStates_.find(spriteIndex);
    if (actor == actorStates_.end()) return false;

    *motion = actor->second.motion;
    motion->moveCounter = actor->second.moveCount;
    const bool hasMoveDefinition =
        actor->second.move != "0" && !actor->second.move.empty();
    if (hasMoveDefinition)
    {
        const auto definition = moves_.find(actor->second.move);
        if (definition == moves_.end()) return false;
        motion->horizontalSpeed = definition->second.horizontalSpeed;
        motion->verticalSpeed = definition->second.verticalSpeed;
    }

    // A zero-speed move is still active: alterang() converges existing actor
    // velocity toward zero even when no optional movement flags are set.
    return hasMoveDefinition || motion->horizontalSpeed != 0 || motion->verticalSpeed != 0 ||
        motion->accelerateHorizontal || motion->accelerateVertical ||
        motion->facePlayer || motion->facePlayerSlow || motion->facePlayerSmart ||
        motion->jumpToPlayer || motion->spin || motion->seekPlayer ||
        motion->fleeEnemy || motion->furthestDirection || motion->randomAngle ||
        motion->dodgeBullet;
}

std::uint32_t Duke3DConRuntime::ConsumeActorRandomValue(
    std::size_t spriteIndex) noexcept
{
    const auto actor = actorStates_.find(spriteIndex);
    if (actor == actorStates_.end()) return 0;
    actor->second.randomSeed = actor->second.randomSeed * 1664525u + 1013904223u;
    return (actor->second.randomSeed >> 16) & 0xffffu;
}

bool Duke3DConRuntime::ConsumeActorRandomAngle(std::size_t spriteIndex,
                                                std::int32_t *angle) noexcept
{
    if (!angle) return false;
    const auto actor = actorStates_.find(spriteIndex);
    if (actor == actorStates_.end() || !actor->second.randomAnglePending)
        return false;

    ActorLocalState &state = actor->second;
    state.randomSeed = state.randomSeed * 1664525u + 1013904223u;
    *angle = static_cast<std::int32_t>((state.randomSeed >> 16) & 2047u);
    state.randomAnglePending = false;
    return true;
}

std::int32_t Duke3DConRuntime::GetPlayerVariable(const std::string &name) const
{
    const std::string key = Lowercase(name);
    const auto value = playerVariables_.find(key);
    if (value != playerVariables_.end()) return value->second;
    const auto initial = playerVariableDefaults_.find(key);
    return initial == playerVariableDefaults_.end() ? 0 : initial->second;
}

Duke3DConRuntimeSaveState Duke3DConRuntime::CaptureSaveState() const
{
    Duke3DConRuntimeSaveState state;
    state.globalVariables = variables_;
    state.playerVariables = playerVariables_;
    state.randomSeed = randomSeed_;
    state.startupRun = startupRun_;
    state.actors.reserve(actorStates_.size());
    for (const auto &entry : actorStates_)
    {
        const ActorLocalState &actor = entry.second;
        Duke3DConActorSaveState saved;
        saved.spriteIndex = static_cast<std::uint32_t>(entry.first);
        saved.scriptTile = actor.scriptTile;
        saved.action = actor.action;
        saved.ai = actor.ai;
        saved.move = actor.move;
        saved.motion = actor.motion;
        saved.count = 0;
        saved.actionFrameOffset = actor.actionFrameOffset;
        saved.actionCount = actor.actionCount;
        saved.moveCount = actor.moveCount;
        saved.randomSeed = actor.randomSeed;
        saved.randomAnglePending = actor.randomAnglePending;
        saved.terminated = actor.terminated;
        saved.variables = actor.variables;
        state.actors.push_back(std::move(saved));
    }
    return state;
}

bool Duke3DConRuntime::CanRestoreSaveState(
    const Duke3DConRuntimeSaveState &state,
    std::size_t spriteCount, std::string *error) const
{
    const auto fail = [error](const std::string &message)
    {
        if (error) *error = message;
        return false;
    };
    if (state.globalVariables.size() + state.playerVariables.size() +
            actorVariableDefaults_.size() > MaximumVariables ||
        state.actors.size() > MaximumActorStates ||
        state.actors.size() > spriteCount ||
        globalVariableDefaults_.size() + playerVariableDefaults_.size() +
            actorVariableDefaults_.size() > MaximumVariables)
        return fail("CON save state exceeds the runtime variable or actor limit");

    for (const auto &variable : state.globalVariables)
    {
        if (!IsName(variable.first) ||
            actorScopedVariables_.find(variable.first) != actorScopedVariables_.end() ||
            playerScopedVariables_.find(variable.first) != playerScopedVariables_.end())
            return fail("CON save state contains an invalid global variable");
    }
    for (const auto &variable : state.playerVariables)
    {
        if (!IsName(variable.first) ||
            playerScopedVariables_.find(variable.first) == playerScopedVariables_.end())
            return fail("CON save state contains an invalid per-player variable");
    }

    std::set<std::uint32_t> savedSprites;
    for (const Duke3DConActorSaveState &actor : state.actors)
    {
        if (actor.spriteIndex >= spriteCount ||
            !savedSprites.insert(actor.spriteIndex).second ||
            actor.scriptTile < 0 ||
            actorScripts_.find(actor.scriptTile) == actorScripts_.end() ||
            actor.action.size() > 64 || actor.ai.size() > 64 ||
            actor.move.size() > 64 || actor.terminated)
            return fail("CON save state contains an invalid actor script record");
        if (!actor.action.empty() && actor.action != "0" &&
            actions_.find(actor.action) == actions_.end())
            return fail("CON save state references an unknown actor action");
        if (!actor.ai.empty() && actor.ai != "0" &&
            aiDefinitions_.find(actor.ai) == aiDefinitions_.end())
            return fail("CON save state references an unknown actor AI");
        if (!actor.move.empty() && actor.move != "0" &&
            moves_.find(actor.move) == moves_.end())
            return fail("CON save state references an unknown actor move");
        if (actor.variables.size() > MaximumVariables)
            return fail("CON save state contains too many actor variables");
        for (const auto &variable : actor.variables)
        {
            if (!IsName(variable.first) ||
                actorScopedVariables_.find(variable.first) ==
                    actorScopedVariables_.end())
                return fail("CON save state contains an invalid actor-local variable");
        }
    }
    if (error) error->clear();
    return true;
}

void Duke3DConRuntime::ResetSaveState(bool startupAlreadyRun)
{
    variables_ = globalVariableDefaults_;
    playerVariables_ = playerVariableDefaults_;
    actorStates_.clear();
    activeActorSpriteIndex_ = static_cast<std::size_t>(-1);
    actorScriptRunning_ = false;
    activeActorStateErasePending_ = false;
    randomSeed_ = 0x6d2b79f5u;
    startupRun_ = startupAlreadyRun;
}

void Duke3DConRuntime::RestoreSaveState(
    const Duke3DConRuntimeSaveState &state)
{
    ResetSaveState();
    randomSeed_ = state.randomSeed;
    startupRun_ = state.startupRun;

    for (const auto &variable : state.globalVariables)
        variables_[variable.first] = variable.second;
    for (const auto &variable : state.playerVariables)
        playerVariables_[variable.first] = variable.second;

    for (const Duke3DConActorSaveState &saved : state.actors)
    {
        ActorLocalState actor;
        actor.scriptTile = saved.scriptTile;
        actor.action = saved.action;
        actor.ai = saved.ai;
        actor.move = saved.move;
        actor.motion = saved.motion;
        actor.actionFrameOffset = saved.actionFrameOffset;
        actor.actionCount = saved.actionCount;
        actor.moveCount = saved.moveCount;
        actor.randomSeed = saved.randomSeed;
        actor.randomAnglePending = saved.randomAnglePending;
        actor.terminated = false;
        actor.variables = saved.variables;
        actorStates_.emplace(saved.spriteIndex, std::move(actor));
    }
}

std::int32_t Duke3DConRuntime::GetActorVariable(
    std::size_t spriteIndex, const std::string &name) const
{
    const auto actor = actorStates_.find(spriteIndex);
    const std::string key = Lowercase(name);
    if (actor == actorStates_.end())
    {
        const auto initial = actorVariableDefaults_.find(key);
        return initial == actorVariableDefaults_.end() ? 0 : initial->second;
    }
    const auto value = actor->second.variables.find(key);
    if (value != actor->second.variables.end()) return value->second;
    const auto initial = actorVariableDefaults_.find(key);
    return initial == actorVariableDefaults_.end() ? 0 : initial->second;
}

void Duke3DConRuntime::ForgetActorState(std::size_t spriteIndex) noexcept
{
    if (actorScriptRunning_ && activeActorSpriteIndex_ == spriteIndex)
        activeActorStateErasePending_ = true;
    else
        actorStates_.erase(spriteIndex);
}

void Duke3DConRuntime::TriggerActorKilled()
{
    RunEvent(Event::ActorKilled);
}

void Duke3DConRuntime::TriggerPickupCollected()
{
    RunEvent(Event::PickupCollected);
}

void Duke3DConRuntime::FixedUpdate()
{
    RunEvent(Event::Tick);
}

const std::map<std::string, std::int32_t> &Duke3DConRuntime::GetVariables() const noexcept
{
    return variables_;
}

std::size_t Duke3DConRuntime::GetUnsupportedCommandCount() const noexcept
{
    return unsupportedCommandCount_;
}

const std::string &Duke3DConRuntime::GetMessage() const noexcept
{
    return message_;
}

bool Duke3DConRuntime::Parse(const std::string &source, std::string *error)
{
    if (source.size() > MaximumSourceBytes)
    {
        if (error) *error = "CON source exceeds the 4 MiB limit";
        return false;
    }
    gravity_ = 176;
    startupSettings_ = {};
    constants_["no"] = 0;
    constants_["yes"] = 1;

    TokenLines tokenLines;
    if (!Lex(source, tokenLines, error)) return false;
    std::vector<Token> tokens;
    for (const auto &line : tokenLines)
        tokens.insert(tokens.end(), line.begin(), line.end());

    std::size_t instructionCount = 0;
    std::vector<Duke3DActorDefinition> userActorDefinitions;
    const auto fail = [error](const Token &token, const std::string &reason)
    {
        if (error)
            *error = "line " + std::to_string(token.line) + ": " + reason;
        return false;
    };
    const auto parseValue = [this](const Token &token, std::int32_t &value)
    {
        if (ParseInteger(token.value, value)) return true;
        const auto definition = constants_.find(Lowercase(token.value));
        if (definition == constants_.end()) return false;
        value = definition->second;
        return true;
    };
    const auto isVariableCondition = [](const std::string &operation)
    {
        static const std::set<std::string> conditions = {
            "ife", "ifn", "ifl", "ifle", "ifg", "ifge",
            "ifa", "ifae", "ifb", "ifbe", "ifand", "ifor",
            "ifxor", "ifboth", "ifeither",
            "ifvare", "ifvarn", "ifvarl", "ifvarle", "ifvarg", "ifvarge",
            "ifvara", "ifvarae", "ifvarb", "ifvarbe", "ifvarand",
            "ifvaror", "ifvarxor", "ifvarboth", "ifvareither",
            "ifvarvare", "ifvarvarn", "ifvarvarl", "ifvarvarle",
            "ifvarvarg", "ifvarvarge", "ifvarvara", "ifvarvarae",
            "ifvarvarb", "ifvarvarbe", "ifvarvarand", "ifvarvaror",
            "ifvarvarxor", "ifvarvarboth", "ifvarvareither"
        };
        return conditions.find(operation) != conditions.end();
    };
    const auto conditionArgumentCount = [&](const std::string &operation)
        -> std::optional<std::size_t>
    {
        if (isVariableCondition(operation)) return 2;
        if (operation == "ifpinventory") return 2;
        if (operation == "ifp") return 1;
        if (operation == "ifwasweapon") return 1;
        if (operation == "ifrnd" || operation == "ifpdistl" ||
            operation == "ifpdistg" || operation == "ifai" ||
            operation == "ifaction" || operation == "ifactioncount" ||
            operation == "ifmove" || operation == "ifcount" ||
            operation == "ifactor" || operation == "ifstrength" ||
            operation == "ifspawnedby" || operation == "ifgapzl" ||
            operation == "iffloordistl" || operation == "ifceilingdistl" ||
            operation == "ifphealthl" || operation == "ifphealthg" ||
            operation == "ifplayersl" || operation == "ifplayersg" ||
            operation == "ifspritepal" ||
            operation == "ifgotweaponce" || operation == "ifangdiffl")
            return 1;
        if (operation == "ifcansee" || operation == "ifhitweapon" ||
            operation == "ifdead" || operation == "ifsquished" ||
            operation == "ifonwater" || operation == "ifinwater" ||
            operation == "ifcanshoottarget" || operation == "ifactornotstayput" ||
            operation == "ifhitspace" || operation == "ifoutside" ||
            operation == "ifmultiplayer" || operation == "ifinspace" ||
            operation == "ifbulletnear" || operation == "ifrespawn" ||
            operation == "ifnotmoving" || operation == "ifawayfromwall" ||
            operation == "ifcanseetarget" || operation == "ifnosounds" ||
            operation == "ifinouterspace" || operation == "ifdeployed")
            return 0;
        return std::nullopt;
    };
    const auto isKeyword = [&](const std::string &operation)
    {
        if (operation == "define" || operation == "gamevar" ||
            operation == "var" || operation == "definequote" ||
            operation == "betaname" || operation == "actor" ||
            operation == "useractor" || operation == "state" ||
            operation == "gamestartup" || operation == "onevent" ||
            operation == "enda" || operation == "ends" ||
            operation == "{" || operation == "}" ||
            operation == "else" || operation == "include" ||
            operation == "action" || operation == "ai" || operation == "move" ||
            operation == "addammo" || operation == "addweapon" ||
            operation == "addinventory" ||
            operation == "definelevelname" || operation == "definevolumename" ||
            operation == "defineskillname" || operation == "definesound" ||
            operation == "music" || operation == "money" ||
            operation == "mail" || operation == "paper" || operation == "tip" ||
            operation == "nullop" ||
            operation == "endofgame" || operation == "endoflevel" ||
            operation == "respawnhitag" ||
            operation == "runningspeed" || operation == "startarmorhealth" ||
            operation == "clipdist" || operation == "pstomp" ||
            operation == "seekplayer" || operation == "resetplayer")
            return true;
        if (conditionArgumentCount(operation).has_value()) return true;
        return IsRecognizedConControl(operation);
    };
    const auto parseActorHeader = [&](std::size_t &position,
                                      const Token &commandToken,
                                      std::int32_t &strength,
                                      ActorDefaults &defaults)
    {
        const auto hasHeaderToken = [&]()
        {
            return position < tokens.size() &&
                tokens[position].line == commandToken.line;
        };
        const auto canReadHeaderField = [&]()
        {
            if (!hasHeaderToken()) return false;
            const std::string name = Lowercase(tokens[position].value);
            return !isKeyword(name) && !IsActorMoveFlagName(name);
        };
        if (canReadHeaderField())
        {
            std::int32_t value = 0;
            if (!parseValue(tokens[position], value) || value < 0)
                return fail(commandToken, "actor header strength must be a non-negative integer");
            if (value > 0) strength = value;
            ++position;
        }
        if (canReadHeaderField())
        {
            std::int32_t value = 0;
            const std::string name = Lowercase(tokens[position].value);
            if (ParseInteger(name, value) && value == 0)
                defaults.action = "0";
            else if (IsName(name))
                defaults.action = name;
            else
                return fail(commandToken, "actor header action name is invalid");
            ++position;
        }
        if (canReadHeaderField())
        {
            std::int32_t value = 0;
            const std::string name = Lowercase(tokens[position].value);
            if (ParseInteger(name, value) && value == 0)
                defaults.move = "0";
            else if (IsName(name))
                defaults.move = name;
            else
                return fail(commandToken, "actor header move name is invalid");
            ++position;
        }

        std::uint32_t numericFlags = 0;
        while (hasHeaderToken())
        {
            const std::string name = Lowercase(tokens[position].value);
            if (IsActorMoveFlagName(name))
            {
                if (!AddActorMoveFlag(name, defaults.motion))
                    return fail(commandToken, "actor header contains an unsupported movement flag");
                ++position;
                continue;
            }
            if (isKeyword(name))
                break;

            std::int32_t flags = 0;
            if (!parseValue(tokens[position], flags))
                break;
            if (flags < 0)
                return fail(commandToken, "actor header movement flags cannot be negative");
            numericFlags |= static_cast<std::uint32_t>(flags);
            ++position;
        }
        if (!AddActorMoveFlagsFromMask(numericFlags, defaults.motion))
            return fail(commandToken, "actor header contains unsupported movement flag bits");
        return true;
    };
    const auto commandArgumentCount = [&](const std::string &operation)
        -> std::optional<std::size_t>
    {
        if (operation == "break" || operation == "fall" ||
            operation == "killit" || operation == "resetactioncount" ||
            operation == "resetcount" || operation == "stop" ||
            operation == "operate" || operation == "randomangle" ||
            operation == "resetplayer" || operation == "headaspl" ||
            operation == "nullop" ||
            operation == "tip")
            return 0;
        if (operation == "strength" || operation == "shoot" ||
            operation == "addphealth" || operation == "spawn" ||
            operation == "cstat" || operation == "count" ||
            operation == "endofgame" || operation == "spritepal" ||
            operation == "cactor" ||
            operation == "addkills" ||
            operation == "addstrength" || operation == "cstator" ||
            operation == "mail" || operation == "paper" ||
            operation == "clipdist" ||
            operation == "sound" || operation == "soundonce" ||
            operation == "stopsound" || operation == "globalsound" ||
            operation == "lotsofglass")
            return 1;
        if (operation == "debris" || operation == "guts")
            return 2;
        if (operation == "sizeto" || operation == "sizeat" ||
            operation == "quake")
            return 1;
        if (operation == "flash")
            return 2;
        if (operation == "hitradius") return 5;
        if (operation == "action") return 5;
        if (operation == "ai") return 1;
        return std::nullopt;
    };
    const auto appendInstruction = [&](const Token &token,
                                       std::vector<Instruction> &destination,
                                       Instruction instruction)
    {
        if (++instructionCount > MaximumInstructions)
            return fail(token, "instruction limit exceeded");
        destination.push_back(std::move(instruction));
        return true;
    };

    std::function<bool(std::size_t &, std::vector<Instruction> &,
                       const std::string &, std::size_t)> parseBody;
    std::function<bool(std::size_t &, std::vector<Instruction> &,
                       std::size_t)> parseBranch;
    std::function<bool(std::size_t &, std::vector<Instruction> &,
                       std::size_t)> parseStatement;

    parseBody = [&](std::size_t &cursor,
                    std::vector<Instruction> &destination,
                    const std::string &terminator,
                    std::size_t depth)
    {
        while (cursor < tokens.size())
        {
            const std::string operation = Lowercase(tokens[cursor].value);
            if (operation == terminator)
            {
                ++cursor;
                return true;
            }
            if (operation == "}" || operation == "ends" || operation == "enda")
                return fail(tokens[cursor], "unexpected block terminator");
            if (operation == "else")
            {
                // Atomic also permits an else-if chain to continue after a
                // braced alternative whose final statement is itself a
                // conditional (for example ORGANTIC in GAME.CON). Attach the
                // next alternative to that nested condition rather than
                // treating the second else as an unmatched block token.
                Instruction *pending = destination.empty()
                    ? nullptr : &destination.back();
                if (!pending || pending->operation != Operation::Conditional)
                    return fail(tokens[cursor], "else has no matching condition");

                while (!pending->alternative.empty() &&
                       pending->alternative.back().operation == Operation::Conditional)
                    pending = &pending->alternative.back();
                if (!pending->alternative.empty())
                    return fail(tokens[cursor], "else has no unmatched nested condition");

                ++cursor;
                if (!parseBranch(cursor, pending->alternative, depth + 1))
                    return false;
                continue;
            }
            if (!parseStatement(cursor, destination, depth))
                return false;
        }

        if (terminator == "}")
        {
            if (error)
            {
                const std::size_t lastLine = tokens.empty() ? 1 : tokens.back().line;
                *error = "line " + std::to_string(lastLine) +
                         ": unterminated CON conditional block";
            }
            return false;
        }
        if (error)
        {
            const std::size_t lastLine = tokens.empty() ? 1 : tokens.back().line;
            *error = "line " + std::to_string(lastLine) +
                     ": missing CON block terminator " + terminator;
        }
        return false;
    };

    parseBranch = [&](std::size_t &cursor,
                      std::vector<Instruction> &destination,
                      std::size_t depth)
    {
        if (cursor >= tokens.size())
        {
            if (error) *error = "CON conditional has no following statement";
            return false;
        }
        if (tokens[cursor].value == "{")
        {
            if (depth >= MaximumInstructionNesting)
                return fail(tokens[cursor], "conditional nesting limit exceeded");
            ++cursor;
            return parseBody(cursor, destination, "}", depth);
        }
        if (tokens[cursor].value == "else" ||
            tokens[cursor].value == "}" ||
            tokens[cursor].value == "ends" ||
            tokens[cursor].value == "enda")
            return fail(tokens[cursor], "conditional has no following statement");
        return parseStatement(cursor, destination, depth);
    };

    parseStatement = [&](std::size_t &cursor,
                         std::vector<Instruction> &destination,
                         std::size_t depth)
    {
        if (cursor >= tokens.size())
            return false;
        if (depth >= MaximumInstructionNesting)
            return fail(tokens[cursor], "conditional nesting limit exceeded");

        const Token commandToken = tokens[cursor];
        const std::string operation = Lowercase(commandToken.value);
        if (operation == "{" || operation == "}" ||
            operation == "ends" || operation == "enda" ||
            operation == "else")
            return fail(commandToken, "unexpected " + operation);

        if (operation.size() > 2 && operation.compare(0, 2, "if") == 0)
        {
            const auto argumentCount = conditionArgumentCount(operation);
            if (!argumentCount)
            {
                ++unsupportedCommandCount_;
                Instruction conditional;
                conditional.operation = Operation::Conditional;
                conditional.conditionSupported = false;
                ++cursor;
                while (cursor < tokens.size() &&
                       tokens[cursor].value != "{" &&
                       tokens[cursor].value != "}" &&
                       Lowercase(tokens[cursor].value) != "else" &&
                       !isKeyword(Lowercase(tokens[cursor].value)))
                    ++cursor;
                if (!parseBranch(cursor, conditional.body, depth + 1))
                    return false;
                if (cursor < tokens.size() &&
                    Lowercase(tokens[cursor].value) == "else")
                {
                    ++cursor;
                    if (!parseBranch(cursor, conditional.alternative, depth + 1))
                        return false;
                }
                return appendInstruction(commandToken, destination,
                                         std::move(conditional));
            }

            ++cursor;
            if (tokens.size() - cursor < *argumentCount)
                return fail(commandToken, "conditional is missing its operands");

            Instruction conditional;
            conditional.operation = Operation::Conditional;
            conditional.conditionSupported = isVariableCondition(operation) ||
                operation == "ifp" || operation == "ifwasweapon" ||
                operation == "ifpdistl" || operation == "ifpdistg" ||
                operation == "ifcansee" || operation == "ifcanshoottarget" ||
                operation == "ifcanseetarget" || operation == "ifbulletnear" ||
                operation == "ifnosounds" || operation == "ifrespawn" ||
                operation == "ifsquished" || operation == "ifhitspace" ||
                operation == "ifmultiplayer" || operation == "ifinspace" ||
                operation == "ifinouterspace" || operation == "ifactornotstayput" ||
                operation == "ifdeployed" || operation == "ifhitweapon" ||
                operation == "ifdead" || operation == "ifnotmoving" ||
                operation == "ifawayfromwall" || operation == "ifactor" ||
                operation == "ifspawnedby" || operation == "ifonwater" ||
                operation == "ifinwater" || operation == "ifoutside" ||
                operation == "ifgapzl" || operation == "iffloordistl" ||
                operation == "ifceilingdistl" || operation == "ifpinventory" ||
                operation == "ifgotweaponce" || operation == "ifspritepal" ||
                operation == "ifangdiffl" || operation == "ifai" ||
                operation == "ifaction" || operation == "ifmove" ||
                operation == "ifactioncount" || operation == "ifcount" ||
                operation == "ifstrength" || operation == "ifphealthl" ||
                operation == "ifphealthg" || operation == "ifplayersl" ||
                operation == "ifplayersg" || operation == "ifrnd";
            if (operation == "ifp")
            {
                if (!IsName(tokens[cursor].value))
                    return fail(commandToken, "invalid ifp player-state flag");
                conditional.conditionName = Lowercase(tokens[cursor].value);
                conditional.nativeCondition = NativeCondition::PlayerFlag;
                conditional.conditionSupported =
                    IsSupportedPlayerFlag(conditional.conditionName);
                if (!conditional.conditionSupported)
                    ++unsupportedCommandCount_;
            } else if (isVariableCondition(operation))
            {
                if (!IsName(tokens[cursor].value))
                    return fail(commandToken, "invalid variable condition");
                conditional.conditionName = Lowercase(tokens[cursor].value);
                const auto isAny = [&operation](std::initializer_list<const char *> names)
                {
                    return std::any_of(names.begin(), names.end(),
                        [&operation](const char *name) { return operation == name; });
                };
                if (isAny({"ife", "ifvare", "ifvarvare"}))
                    conditional.comparison = Comparison::Equal;
                else if (isAny({"ifn", "ifvarn", "ifvarvarn"}))
                    conditional.comparison = Comparison::NotEqual;
                else if (isAny({"ifl", "ifvarl", "ifvarvarl"}))
                    conditional.comparison = Comparison::Less;
                else if (isAny({"ifle", "ifvarle", "ifvarvarle"}))
                    conditional.comparison = Comparison::LessEqual;
                else if (isAny({"ifg", "ifvarg", "ifvarvarg"}))
                    conditional.comparison = Comparison::Greater;
                else if (isAny({"ifge", "ifvarge", "ifvarvarge"}))
                    conditional.comparison = Comparison::GreaterEqual;
                else if (isAny({"ifa", "ifvara", "ifvarvara"}))
                    conditional.comparison = Comparison::Above;
                else if (isAny({"ifae", "ifvarae", "ifvarvarae"}))
                    conditional.comparison = Comparison::AboveEqual;
                else if (isAny({"ifb", "ifvarb", "ifvarvarb"}))
                    conditional.comparison = Comparison::Below;
                else if (isAny({"ifbe", "ifvarbe", "ifvarvarbe"}))
                    conditional.comparison = Comparison::BelowEqual;
                else if (isAny({"ifand", "ifvarand", "ifvarvarand"}))
                    conditional.comparison = Comparison::BitAnd;
                else if (isAny({"ifor", "ifvaror", "ifvarvaror"}))
                    conditional.comparison = Comparison::BitOr;
                else if (isAny({"ifxor", "ifvarxor", "ifvarvarxor"}))
                    conditional.comparison = Comparison::BitXor;
                else if (isAny({"ifboth", "ifvarboth", "ifvarvarboth"}))
                    conditional.comparison = Comparison::LogicalBoth;
                else if (isAny({"ifeither", "ifvareither", "ifvarvareither"}))
                    conditional.comparison = Comparison::LogicalEither;

                const bool requiresVariableOperand =
                    operation.find("varvar") != std::string::npos;
                if (requiresVariableOperand)
                {
                    if (!IsName(tokens[cursor + 1].value))
                        return fail(commandToken, "invalid comparison gamevar");
                    conditional.compareVariable = true;
                    conditional.compareVariableName = Lowercase(tokens[cursor + 1].value);
                } else if (!parseValue(tokens[cursor + 1], conditional.compareValue))
                {
                    if (!IsName(tokens[cursor + 1].value))
                        return fail(commandToken, "invalid comparison value or gamevar");
                    conditional.compareVariable = true;
                    conditional.compareVariableName = Lowercase(tokens[cursor + 1].value);
                }
            } else if (operation == "ifwasweapon")
            {
                if (!parseValue(tokens[cursor], conditional.compareValue) ||
                    conditional.compareValue < 0 || conditional.compareValue > INT16_MAX)
                    return fail(commandToken, "invalid ifwasweapon tile operand");
                conditional.nativeCondition = NativeCondition::DamageSourceTileEquals;
            } else if (operation == "ifpdistl" || operation == "ifpdistg")
            {
                if (!parseValue(tokens[cursor], conditional.compareValue))
                    return fail(commandToken, "invalid player-distance threshold");
                conditional.nativeCondition = operation == "ifpdistl"
                    ? NativeCondition::PlayerDistanceLess
                    : NativeCondition::PlayerDistanceGreater;
            } else if (operation == "iffloordistl" || operation == "ifceilingdistl")
            {
                if (!parseValue(tokens[cursor], conditional.compareValue))
                    return fail(commandToken, "invalid " + operation + " threshold");
                conditional.nativeCondition = operation == "iffloordistl"
                    ? NativeCondition::FloorDistanceLessOrEqual
                    : NativeCondition::CeilingDistanceLessOrEqual;
            } else if (operation == "ifgotweaponce")
            {
                if (!parseValue(tokens[cursor], conditional.compareValue) ||
                    conditional.compareValue < 0)
                    return fail(commandToken, "invalid ifgotweaponce operand");
                conditional.nativeCondition = NativeCondition::Multiplayer;
            } else if (operation == "ifpinventory")
            {
                if (!parseValue(tokens[cursor], conditional.value) ||
                    !parseValue(tokens[cursor + 1], conditional.compareValue) ||
                    conditional.value < 0 || conditional.value > 10 ||
                    conditional.compareValue < 0)
                    return fail(commandToken, "invalid ifpinventory operands");
                conditional.nativeCondition = NativeCondition::PlayerInventory;
            } else if (operation == "ifactor" || operation == "ifgapzl" ||
                       operation == "ifspawnedby" || operation == "ifspritepal")
            {
                if (!parseValue(tokens[cursor], conditional.compareValue))
                    return fail(commandToken, "invalid " + operation + " operand");
                conditional.nativeCondition = operation == "ifactor"
                    ? NativeCondition::ActorTileEquals
                    : operation == "ifgapzl" ? NativeCondition::GapZLess
                    : operation == "ifspritepal" ? NativeCondition::SpritePaletteEquals
                                                 : NativeCondition::SpawnedByTile;
            } else if (operation == "ifangdiffl")
            {
                if (!parseValue(tokens[cursor], conditional.compareValue) ||
                    conditional.compareValue < 0)
                    return fail(commandToken, "invalid ifangdiffl operand");
                conditional.nativeCondition = NativeCondition::AngleDifferenceLessOrEqual;
            } else if (operation == "ifnotmoving")
                conditional.nativeCondition = NativeCondition::LastMoveHitWall;
            else if (operation == "ifawayfromwall")
                conditional.nativeCondition = NativeCondition::AwayFromWall;
            else if (operation == "ifonwater")
                conditional.nativeCondition = NativeCondition::OnWater;
            else if (operation == "ifinwater")
                conditional.nativeCondition = NativeCondition::InWater;
            else if (operation == "ifoutside")
                conditional.nativeCondition = NativeCondition::Outside;
            else if (operation == "ifcansee")
                conditional.nativeCondition = NativeCondition::CanSeePlayer;
            else if (operation == "ifcanshoottarget")
                conditional.nativeCondition = NativeCondition::CanShootTarget;
            else if (operation == "ifcanseetarget")
                conditional.nativeCondition = NativeCondition::CanSeeTarget;
            else if (operation == "ifbulletnear")
                conditional.nativeCondition = NativeCondition::BulletNear;
            else if (operation == "ifnosounds")
                conditional.nativeCondition = NativeCondition::NoSounds;
            else if (operation == "ifrespawn")
                conditional.nativeCondition = NativeCondition::Respawn;
            else if (operation == "ifsquished")
                conditional.nativeCondition = NativeCondition::IsSquished;
            else if (operation == "ifhitspace")
                conditional.nativeCondition = NativeCondition::PlayerHitSpace;
            else if (operation == "ifmultiplayer")
                conditional.nativeCondition = NativeCondition::Multiplayer;
            else if (operation == "ifinspace")
                conditional.nativeCondition = NativeCondition::InSpace;
            else if (operation == "ifinouterspace")
                conditional.nativeCondition = NativeCondition::InOuterSpace;
            else if (operation == "ifactornotstayput")
                conditional.nativeCondition = NativeCondition::ActorNotStayPut;
            else if (operation == "ifdeployed")
                conditional.nativeCondition = NativeCondition::HolodukeDeployed;
            else if (operation == "ifhitweapon")
                conditional.nativeCondition = NativeCondition::HitByWeapon;
            else if (operation == "ifdead")
                conditional.nativeCondition = NativeCondition::IsDead;
            else if (operation == "ifai" || operation == "ifaction" ||
                     operation == "ifmove")
            {
                conditional.conditionName = Lowercase(tokens[cursor].value);
                conditional.nativeCondition = operation == "ifai"
                    ? NativeCondition::AIEquals
                    : operation == "ifaction" ? NativeCondition::ActionEquals
                                               : NativeCondition::MoveEquals;
            } else if (operation == "ifactioncount" || operation == "ifcount" ||
                       operation == "ifstrength" || operation == "ifphealthl" ||
                       operation == "ifphealthg" || operation == "ifplayersl" ||
                       operation == "ifplayersg" || operation == "ifrnd")
            {
                if (!parseValue(tokens[cursor], conditional.compareValue))
                    return fail(commandToken, "invalid " + operation + " operand");
                if (operation == "ifrnd" &&
                    (conditional.compareValue < 0 || conditional.compareValue > 256))
                    return fail(commandToken, "ifrnd requires a threshold from 0 to 256");
                if (operation == "ifactioncount")
                    conditional.nativeCondition = NativeCondition::ActionCountGreater;
                else if (operation == "ifcount")
                    conditional.nativeCondition = NativeCondition::CountGreater;
                else if (operation == "ifstrength")
                    conditional.nativeCondition = NativeCondition::StrengthLessOrEqual;
                else if (operation == "ifphealthl")
                    conditional.nativeCondition = NativeCondition::PlayerHealthLess;
                else if (operation == "ifphealthg")
                    conditional.nativeCondition = NativeCondition::PlayerHealthGreater;
                else if (operation == "ifplayersl")
                    conditional.nativeCondition = NativeCondition::PlayerCountLess;
                else if (operation == "ifplayersg")
                    conditional.nativeCondition = NativeCondition::PlayerCountGreater;
                else
                    conditional.nativeCondition = NativeCondition::RandomThreshold;
            }
            cursor += *argumentCount;
            if (!parseBranch(cursor, conditional.body, depth + 1))
                return false;

            if (cursor < tokens.size() && Lowercase(tokens[cursor].value) == "else")
            {
                ++cursor;
                if (!parseBranch(cursor, conditional.alternative, depth + 1))
                    return false;
            }
            return appendInstruction(commandToken, destination, std::move(conditional));
        }

        Instruction instruction;
        if ((operation == "setvarvar" || operation == "addvarvar") &&
            cursor + 2 < tokens.size())
        {
            instruction.operation = operation == "setvarvar"
                ? Operation::SetVariableFromVariable
                : Operation::AddVariableFromVariable;
            instruction.name = Lowercase(tokens[cursor + 1].value);
            instruction.sourceVariable = Lowercase(tokens[cursor + 2].value);
            if (!IsName(instruction.name) || !IsName(instruction.sourceVariable))
                return fail(commandToken, "invalid variable operand");
            cursor += 3;
        } else if ((operation == "setvar" || operation == "addvar") &&
                   cursor + 2 < tokens.size())
        {
            instruction.operation = operation == "setvar"
                ? Operation::SetVariable : Operation::AddVariable;
            instruction.name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(instruction.name) ||
                !parseValue(tokens[cursor + 2], instruction.value))
                return fail(commandToken, "invalid gamevar operand");
            cursor += 3;
        } else if (operation == "subvarvar" || operation == "mulvarvar" ||
                   operation == "divvarvar" || operation == "modvarvar" ||
                   operation == "andvarvar" || operation == "orvarvar" ||
                   operation == "xorvarvar")
        {
            instruction.operation = Operation::ModifyVariable;
            instruction.variableOperand = true;
            instruction.variableOperator = operation == "subvarvar"
                ? VariableOperator::Subtract
                : operation == "mulvarvar" ? VariableOperator::Multiply
                : operation == "divvarvar" ? VariableOperator::Divide
                : operation == "modvarvar" ? VariableOperator::Modulo
                : operation == "andvarvar" ? VariableOperator::BitAnd
                : operation == "orvarvar" ? VariableOperator::BitOr
                                           : VariableOperator::BitXor;
            if (cursor + 2 >= tokens.size())
                return fail(commandToken, "missing variable-to-variable operator operands");
            instruction.name = Lowercase(tokens[cursor + 1].value);
            instruction.sourceVariable = Lowercase(tokens[cursor + 2].value);
            if (!IsName(instruction.name) || !IsName(instruction.sourceVariable))
                return fail(commandToken, "invalid variable-to-variable operator operands");
            cursor += 3;
        } else if (operation == "subvar" || operation == "mulvar" ||
                   operation == "divvar" || operation == "modvar" ||
                   operation == "andvar" || operation == "orvar" ||
                   operation == "xorvar")
        {
            instruction.operation = Operation::ModifyVariable;
            instruction.variableOperator = operation == "subvar"
                ? VariableOperator::Subtract
                : operation == "mulvar" ? VariableOperator::Multiply
                : operation == "divvar" ? VariableOperator::Divide
                : operation == "modvar" ? VariableOperator::Modulo
                : operation == "andvar" ? VariableOperator::BitAnd
                : operation == "orvar" ? VariableOperator::BitOr
                                        : VariableOperator::BitXor;
            if (cursor + 2 >= tokens.size())
                return fail(commandToken, "missing gamevar operator operands");
            instruction.name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(instruction.name) ||
                !parseValue(tokens[cursor + 2], instruction.value))
                return fail(commandToken, "invalid gamevar operator operands");
            cursor += 3;
        } else if (operation == "set" && cursor + 2 < tokens.size())
        {
            instruction.name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(instruction.name))
                return fail(commandToken, "invalid set destination gamevar");
            if (parseValue(tokens[cursor + 2], instruction.value))
                instruction.operation = Operation::SetVariable;
            else if (IsName(tokens[cursor + 2].value))
            {
                instruction.operation = Operation::SetVariableFromVariable;
                instruction.sourceVariable = Lowercase(tokens[cursor + 2].value);
            } else
                return fail(commandToken, "invalid set source value");
            cursor += 3;
        } else if (operation == "add" || operation == "sub" ||
                   operation == "mul" || operation == "div" ||
                   operation == "mod" || operation == "and" ||
                   operation == "or" || operation == "xor")
        {
            if (cursor + 2 >= tokens.size())
                return fail(commandToken, "missing gamevar operator operands");
            instruction.operation = Operation::ModifyVariable;
            instruction.variableOperator = operation == "add"
                ? VariableOperator::Add
                : operation == "sub" ? VariableOperator::Subtract
                : operation == "mul" ? VariableOperator::Multiply
                : operation == "div" ? VariableOperator::Divide
                : operation == "mod" ? VariableOperator::Modulo
                : operation == "and" ? VariableOperator::BitAnd
                : operation == "or" ? VariableOperator::BitOr
                                     : VariableOperator::BitXor;
            instruction.name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(instruction.name))
                return fail(commandToken, "invalid gamevar operator destination");
            if (parseValue(tokens[cursor + 2], instruction.value))
                instruction.variableOperand = false;
            else if (IsName(tokens[cursor + 2].value))
            {
                instruction.variableOperand = true;
                instruction.sourceVariable = Lowercase(tokens[cursor + 2].value);
            } else
                return fail(commandToken, "invalid gamevar operator source");
            cursor += 3;
        } else if (operation == "rand" || operation == "randvar" ||
                   operation == "randvarvar")
        {
            if (cursor + 2 >= tokens.size())
                return fail(commandToken, "missing randvar operands");
            instruction.operation = Operation::RandomVariable;
            instruction.name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(instruction.name))
                return fail(commandToken, "invalid randvar destination");
            if (operation == "randvarvar")
            {
                instruction.variableOperand = true;
                instruction.sourceVariable = Lowercase(tokens[cursor + 2].value);
                if (!IsName(instruction.sourceVariable))
                    return fail(commandToken, "invalid randvar source gamevar");
            } else if (!parseValue(tokens[cursor + 2], instruction.value))
                return fail(commandToken, "invalid randvar maximum");
            cursor += 3;
        } else if (operation == "quote" && cursor + 1 < tokens.size())
        {
            instruction.operation = Operation::Message;
            std::int32_t quoteId = 0;
            const auto quote = parseValue(tokens[cursor + 1], quoteId)
                ? quotes_.find(quoteId) : quotes_.end();
            instruction.text = quote == quotes_.end()
                ? tokens[cursor + 1].value : quote->second;
            ++cursor;
            cursor += 1;
        } else if (operation == "addhealth" && cursor + 1 < tokens.size())
        {
            instruction.operation = Operation::AddHealth;
            if (!parseValue(tokens[cursor + 1], instruction.value))
                return fail(commandToken, "invalid addhealth operand");
            cursor += 2;
        } else if (operation == "addphealth" && cursor + 1 < tokens.size())
        {
            instruction.operation = Operation::AddPlayerHealth;
            if (!parseValue(tokens[cursor + 1], instruction.value))
                return fail(commandToken, "invalid addphealth operand");
            cursor += 2;
        } else if (operation == "cactor" && cursor + 1 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value) ||
                instruction.value < 0 || instruction.value > INT16_MAX)
                return fail(commandToken, "invalid cactor tile");
            instruction.operation = Operation::SetActorTile;
            cursor += 2;
        } else if ((operation == "addammo" || operation == "addweapon" ||
                    operation == "addinventory") && cursor + 2 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value) ||
                !parseValue(tokens[cursor + 2], instruction.value2))
                return fail(commandToken, "invalid " + operation + " operands");
            instruction.operation = operation == "addammo" ? Operation::AddPlayerAmmo
                : operation == "addweapon" ? Operation::AddPlayerWeapon
                                           : Operation::AddPlayerInventory;
            cursor += 3;
        } else if (operation == "lotsofglass" && cursor + 1 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value) ||
                instruction.value < 0 || instruction.value > 64)
                return fail(commandToken, "invalid lotsofglass count");
            instruction.operation = Operation::SpawnConGlass;
            cursor += 2;
        } else if ((operation == "debris" || operation == "guts") &&
                   cursor + 2 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value) ||
                !parseValue(tokens[cursor + 2], instruction.value2) ||
                instruction.value < 0 ||
                instruction.value > (operation == "debris" ? INT16_MAX - 2 : INT16_MAX) ||
                instruction.value2 < 0 || instruction.value2 > 64)
                return fail(commandToken, "invalid " + operation + " tile/count operands");
            instruction.operation = operation == "debris"
                ? Operation::SpawnConDebris : Operation::SpawnConGuts;
            cursor += 3;
        } else if ((operation == "spawn" || operation == "shoot") &&
                   cursor + 1 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value) ||
                instruction.value < 0 || instruction.value > INT16_MAX)
                return fail(commandToken, "invalid " + operation + " tile");
            instruction.operation = operation == "spawn"
                ? Operation::SpawnConSprite : Operation::ShootConProjectile;
            cursor += 2;
        } else if ((operation == "sizeto" || operation == "sizeat") &&
                   cursor + 2 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value) ||
                !parseValue(tokens[cursor + 2], instruction.value2) ||
                instruction.value < 0 || instruction.value > 255 ||
                instruction.value2 < 0 || instruction.value2 > 255)
                return fail(commandToken, "invalid " + operation + " repeat values");
            instruction.operation = operation == "sizeto"
                ? Operation::SetActorSizeTo : Operation::SetActorSizeAt;
            cursor += 3;
        } else if ((operation == "cstat" || operation == "cstator" ||
                    operation == "spritepal" || operation == "clipdist") &&
                   cursor + 1 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value))
                return fail(commandToken, "invalid " + operation + " value");
            if ((operation == "spritepal" || operation == "clipdist") &&
                (instruction.value < 0 || instruction.value > 255))
                return fail(commandToken, "out-of-range " + operation + " value");
            if (operation == "cstat" || operation == "cstator")
            {
                if (instruction.value < std::numeric_limits<std::int16_t>::min() ||
                    instruction.value > std::numeric_limits<std::uint16_t>::max())
                    return fail(commandToken, "out-of-range " + operation + " value");
            }
            instruction.operation = operation == "cstat" ? Operation::SetActorCstat
                : operation == "cstator" ? Operation::AddActorCstat
                : operation == "spritepal" ? Operation::SetActorPalette
                                            : Operation::SetActorClipDistance;
            cursor += 2;
        } else if ((operation == "sound" || operation == "soundonce" ||
                    operation == "stopsound" || operation == "globalsound") &&
                   cursor + 1 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value) ||
                instruction.value < 0 || instruction.value > 449)
                return fail(commandToken, "invalid " + operation + " sound number");
            instruction.operation = operation == "sound" ? Operation::PlayActorSound
                : operation == "soundonce" ? Operation::PlayActorSoundOnce
                : operation == "stopsound" ? Operation::StopNumberedSound
                : Operation::PlayGlobalSound;
            cursor += 2;
        } else if ((operation == "count" || operation == "strength" ||
                    operation == "addstrength" || operation == "addkills") &&
                   cursor + 1 < tokens.size())
        {
            if (!parseValue(tokens[cursor + 1], instruction.value))
                return fail(commandToken, "invalid " + operation + " value");
            instruction.operation = operation == "count" ? Operation::SetActorCount
                : operation == "strength" ? Operation::SetActorStrength
                : operation == "addstrength" ? Operation::AddActorStrength
                                              : Operation::AddEpisodeKillCredit;
            cursor += 2;
        } else if (operation == "respawnhitag")
        {
            instruction.operation = Operation::RespawnTaggedActors;
            ++cursor;
        } else if (operation == "tossweapon")
        {
            instruction.operation = Operation::TossCurrentWeapon;
            ++cursor;
        } else if (operation == "mikesnd")
        {
            instruction.operation = Operation::PlayActorSoundFromYVelocity;
            ++cursor;
        } else if (operation == "nullop")
        {
            instruction.operation = Operation::NullOperation;
            ++cursor;
        } else if (operation == "shadeto")
        {
            if (cursor + 1 >= tokens.size() ||
                !parseValue(tokens[cursor + 1], instruction.value) ||
                instruction.value < -127 || instruction.value > 127)
                return fail(commandToken, "shadeto requires a shade value from -127 to 127");
            // Atomic-era scripts can retain this retired command; current behavior is inert.
            instruction.operation = Operation::NullOperation;
            cursor += 2;
        } else if (operation == "tip")
        {
            instruction.operation = Operation::StartPlayerTip;
            ++cursor;
        } else if (operation == "pkick")
        {
            instruction.operation = Operation::StartPlayerQuickKick;
            ++cursor;
        } else if (operation == "wackplayer")
        {
            instruction.operation = Operation::WackPlayer;
            ++cursor;
        } else if (operation == "getlastpal")
        {
            instruction.operation = Operation::RestoreActorPalette;
            ++cursor;
        } else if (operation == "resetplayer")
        {
            instruction.operation = Operation::RestartPlayer;
            ++cursor;
        } else if (operation == "pstomp")
        {
            instruction.operation = Operation::StartPlayerStomp;
            ++cursor;
        } else if (operation == "sleeptime")
        {
            if (cursor + 1 >= tokens.size() ||
                !parseValue(tokens[cursor + 1], instruction.value) ||
                instruction.value < 0 || instruction.value > INT16_MAX)
                return fail(commandToken, "sleeptime requires a tic count from 0 to 32767");
            instruction.operation = Operation::SetActorSleepTime;
            cursor += 2;
        } else if (operation == "money" || operation == "mail" ||
                   operation == "paper")
        {
            if (cursor + 1 >= tokens.size() ||
                !parseValue(tokens[cursor + 1], instruction.value2) ||
                instruction.value2 < 0 || instruction.value2 > 64)
                return fail(commandToken, operation + " requires a count from 0 to 64");
            instruction.value = operation == "money" ? 1233
                : operation == "mail" ? 4410 : 4460;
            instruction.operation = Operation::SpawnConScatter;
            cursor += 2;
        } else if (operation == "hitradius" && cursor + 5 < tokens.size())
        {
            for (std::size_t index = 0; index < instruction.arguments.size(); ++index)
            {
                if (!parseValue(tokens[cursor + index + 1], instruction.arguments[index]))
                    return fail(commandToken, "invalid hitradius operand");
            }
            const auto &arguments = instruction.arguments;
            if (arguments[0] <= 0 || arguments[0] > 65535 ||
                arguments[1] <= 0 || arguments[1] > 1000000 ||
                arguments[2] < arguments[1] || arguments[2] > 1000000 ||
                arguments[3] < arguments[2] || arguments[3] > 1000000 ||
                arguments[4] < arguments[3] || arguments[4] > 1000000)
                return fail(commandToken, "hitradius requires a positive radius and ordered positive damage bands");
            instruction.operation = Operation::ApplyActorHitRadius;
            cursor += 6;
        } else if (operation == "palfrom")
        {
            instruction.operation = Operation::SetPlayerPaletteFlash;
            ++cursor;
            for (std::size_t index = 0; index < 4 && cursor < tokens.size(); ++index)
            {
                std::int32_t operand = 0;
                if (!parseValue(tokens[cursor], operand))
                    break;
                const std::int32_t maximum = index == 0 ? 32767 : 63;
                if (operand < 0 || operand > maximum)
                    return fail(commandToken, "palfrom operand is out of range");
                instruction.arguments[index] = operand;
                ++cursor;
            }
        } else if (operation == "debug")
        {
            if (cursor + 1 >= tokens.size() ||
                !parseValue(tokens[cursor + 1], instruction.value))
                return fail(commandToken, "debug requires one numeric operand");
            instruction.operation = Operation::DebugConsoleOutput;
            cursor += 2;
        } else if (operation == "endofgame" || operation == "endoflevel")
        {
            if (cursor + 1 >= tokens.size() ||
                !parseValue(tokens[cursor + 1], instruction.value) ||
                instruction.value < 0 || instruction.value > 93600)
                return fail(commandToken, operation + " requires a delay from 0 to 93600 tics");
            instruction.operation = operation == "endofgame"
                ? Operation::EndEpisode : Operation::EndLevel;
            cursor += 2;
        } else if (operation == "operate")
        {
            instruction.operation = Operation::OperateFromActor;
            ++cursor;
        } else if (operation == "fall")
        {
            instruction.operation = Operation::ApplyActorFall;
            ++cursor;
        } else if (operation == "break")
        {
            instruction.operation = Operation::BreakActorScript;
            ++cursor;
        } else if (operation == "resetcount" || operation == "resetactioncount" ||
                   operation == "killit")
        {
            instruction.operation = operation == "resetcount"
                ? Operation::ResetActorCount
                : operation == "resetactioncount" ? Operation::ResetActorActionCount
                                                    : Operation::KillActor;
            ++cursor;
        } else if ((operation == "action" || operation == "ai") &&
                   cursor + 1 < tokens.size())
        {
            instruction.name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(instruction.name))
                return fail(commandToken, "invalid actor " + operation + " name");
            instruction.operation = operation == "action" ? Operation::SetActorAction
                                                            : Operation::SetActorAI;
            cursor += 2;
        } else if (operation == "move" && cursor + 1 < tokens.size())
        {
            instruction.name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(instruction.name))
                return fail(commandToken, "invalid actor move name");
            instruction.operation = Operation::SetActorMove;
            const std::size_t line = commandToken.line;
            cursor += 2;
            while (cursor < tokens.size() && tokens[cursor].line == line &&
                   IsActorMoveFlagName(Lowercase(tokens[cursor].value)))
            {
                AddActorMoveFlag(Lowercase(tokens[cursor].value),
                                 instruction.motion);
                ++cursor;
            }
        } else if (operation == "state" && cursor + 1 < tokens.size())
        {
            instruction.operation = Operation::CallState;
            instruction.name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(instruction.name))
                return fail(commandToken, "invalid state name");
            cursor += 2;
        } else if (const auto argumentCount = commandArgumentCount(operation))
        {
            if (tokens.size() - cursor - 1 < *argumentCount)
                return fail(commandToken, operation + " is missing its operands");
            cursor += *argumentCount + 1;
            if (++unsupportedCommandCount_ > MaximumInstructions)
                return fail(commandToken, "unsupported command limit exceeded");
            instruction.operation = Operation::NoOp;
        } else if (isKeyword(operation))
        {
            ++unsupportedCommandCount_;
            ++cursor;
            while (cursor < tokens.size() &&
                   !isKeyword(Lowercase(tokens[cursor].value)) &&
                   tokens[cursor].value != "{" && tokens[cursor].value != "}")
                ++cursor;
            instruction.operation = Operation::NoOp;
        } else
        {
            ++unsupportedCommandCount_;
            ++cursor;
            while (cursor < tokens.size() &&
                   tokens[cursor].value != "{" &&
                   tokens[cursor].value != "}" &&
                   !isKeyword(Lowercase(tokens[cursor].value)))
                ++cursor;
            instruction.operation = Operation::NoOp;
        }

        return appendInstruction(commandToken, destination, std::move(instruction));
    };

    std::size_t cursor = 0;
    while (cursor < tokens.size())
    {
        const Token commandToken = tokens[cursor];
        const std::string command = Lowercase(commandToken.value);
        if (command == "{" || command == "}" ||
            command == "else" || command == "ends" || command == "enda")
            return fail(commandToken, "unexpected top-level " + command);

        // The bundled shareware USER.CON uses 22 named settings, while later
        // Atomic scripts may provide the full 30-value settings record. Consume
        // values only while they parse as constants/numbers, leaving the next
        // top-level declaration untouched.
        std::int32_t startupValue = 0;
        if (command == "gamestartup" && cursor + 1 < tokens.size() &&
            parseValue(tokens[cursor + 1], startupValue))
        {
            constexpr std::size_t SharewareStartupValueCount = 22;
            constexpr std::size_t AtomicStartupValueCount = 30;
            std::array<std::int32_t, AtomicStartupValueCount> startupValues{};
            std::size_t startupValueCount = 0;
            while (startupValueCount < AtomicStartupValueCount &&
                   cursor + 1 < tokens.size() &&
                   parseValue(tokens[cursor + 1], startupValue))
            {
                startupValues[startupValueCount++] = startupValue;
                ++cursor;
            }
            if (startupValueCount != SharewareStartupValueCount &&
                startupValueCount != AtomicStartupValueCount)
                return fail(commandToken,
                    "gamestartup requires either 22 shareware or 30 Atomic settings");
            const bool atomicLayout = startupValueCount == AtomicStartupValueCount;
            const auto inRange = [&startupValues](std::size_t index,
                                                  std::int32_t minimum,
                                                  std::int32_t maximum)
            {
                return startupValues[index] >= minimum &&
                    startupValues[index] <= maximum;
            };
            if (!inRange(0, 0, 4096) || !inRange(1, 0, 32767) ||
                !inRange(2, 1, 200) || !inRange(4, 0, 65535) ||
                !inRange(5, 0, 65535) || !inRange(6, 1, 65535))
                return fail(commandToken, "gamestartup common settings are out of range");

            Duke3DConStartupSettings settings;
            settings.configured = true;
            settings.atomicLayout = atomicLayout;
            settings.defaultVisibility = startupValues[0];
            settings.genericImpactDamage = startupValues[1];
            settings.maximumPlayerHealth = startupValues[2];
            settings.respawnActorTime = startupValues[4];
            settings.respawnItemTime = startupValues[5];
            settings.runningFriction = startupValues[6];

            const std::size_t radiusStart = atomicLayout ? 8 : 7;
            for (std::size_t index = 0; index < settings.blastRadii.size(); ++index)
            {
                if (!inRange(radiusStart + index, 0, 32767))
                    return fail(commandToken, "gamestartup blast radius is out of range");
                settings.blastRadii[index] = startupValues[radiusStart + index];
            }

            if (atomicLayout)
            {
                if (!inRange(3, 0, 100) || !inRange(7, 0, 1000000))
                    return fail(commandToken, "gamestartup maximum armor or gravity is out of range");
                // Atomic slot four is max_armour_amount; only shareware uses
                // STARTARMORHEALTH in that position.
                settings.maximumArmor = startupValues[3];
                settings.startingArmor = 0;
                settings.gravity = startupValues[7];
                if (!inRange(26, 0, 32767) || !inRange(29, 0, 2))
                    return fail(commandToken, "gamestartup freezer or laser settings are out of range");
                settings.cameraShitable = startupValues[25] != 0;
                settings.numFreezeBounces = startupValues[26];
                settings.freezerHurtsOwner = startupValues[27] != 0;
                settings.spriteQueueAmount = std::clamp<std::int32_t>(
                    startupValues[28], 0, 1024);
                settings.laserMode = startupValues[29];
                for (std::size_t index = 15; index < 25; ++index)
                    if (!inRange(index, 0, 999))
                        return fail(commandToken, "gamestartup ammo limit is out of range");
                // Duke's pistol and chaingun share one bullet pool in this module.
                settings.maximumAmmo[0] = std::max(startupValues[15], startupValues[17]);
                settings.maximumAmmo[1] = startupValues[16];
                settings.maximumAmmo[2] = startupValues[18];
                settings.maximumAmmo[3] = startupValues[19];
                settings.maximumAmmo[4] = startupValues[20];
                settings.maximumAmmo[5] = startupValues[21];
                settings.maximumAmmo[6] = startupValues[22];
                settings.maximumAmmo[7] = startupValues[23];
                settings.maximumAmmo[8] = startupValues[24];
                gravity_ = settings.gravity;
            } else
            {
                if (!inRange(3, 0, 100))
                    return fail(commandToken, "gamestartup starting armor is out of range");
                settings.maximumArmor = 100;
                settings.startingArmor = startupValues[3];
                for (std::size_t index = 14; index < 22; ++index)
                    if (!inRange(index, 0, 999))
                        return fail(commandToken, "gamestartup ammo limit is out of range");
                // The shareware format declares separate pistol/chaingun caps,
                // but those weapons share bullets in this player-state model.
                settings.maximumAmmo[0] = std::max(startupValues[14], startupValues[16]);
                settings.maximumAmmo[1] = startupValues[15];
                settings.maximumAmmo[2] = startupValues[17];
                settings.maximumAmmo[3] = startupValues[18];
                settings.maximumAmmo[4] = startupValues[19];
                settings.maximumAmmo[6] = startupValues[21];
                // Flame fuel is not a modeled ammo type; unrepresented ammo
                // caps retain the safe default.
            }
            startupSettings_ = settings;
            ++cursor;
            continue;
        }

        if (command == "betaname")
        {
            const std::size_t declarationLine = commandToken.line;
            std::string value;
            ++cursor;
            while (cursor < tokens.size() && tokens[cursor].line == declarationLine)
            {
                if (!value.empty()) value.push_back(' ');
                value += tokens[cursor].value;
                ++cursor;
            }
            if (value.size() > 79)
                return fail(commandToken, "betaname exceeds the original 79-byte limit");
            betaName_ = std::move(value);
        } else if (command == "define" && cursor + 2 < tokens.size())
        {
            std::int32_t value = 0;
            if (!parseValue(tokens[cursor + 2], value) ||
                !IsName(tokens[cursor + 1].value) ||
                (constants_.find(Lowercase(tokens[cursor + 1].value)) == constants_.end() &&
                 constants_.size() >= MaximumDefinitions))
                return fail(commandToken, "invalid or excessive define declaration");
            constants_[Lowercase(tokens[cursor + 1].value)] = value;
            cursor += 3;
        } else if ((command == "gamevar" || command == "var") &&
                   cursor + 1 < tokens.size())
        {
            std::int32_t value = 0;
            std::int32_t flags = 0;
            if (!IsName(tokens[cursor + 1].value))
                return fail(commandToken, "invalid gamevar name");
            const std::string name = Lowercase(tokens[cursor + 1].value);
            std::size_t consumed = 2;
            if (cursor + consumed < tokens.size() &&
                tokens[cursor + consumed].line == commandToken.line &&
                parseValue(tokens[cursor + consumed], value))
                ++consumed;
            while (cursor + consumed < tokens.size() &&
                   tokens[cursor + consumed].line == commandToken.line)
            {
                std::int32_t flag = 0;
                if (!parseValue(tokens[cursor + consumed], flag))
                    break;
                if (flag < 0 || (flags & flag) != 0)
                    return fail(commandToken, "invalid or duplicate gamevar flag");
                flags |= flag;
                ++consumed;
            }
            constexpr std::int32_t PerPlayerFlag = 1;
            constexpr std::int32_t PerActorFlag = 2;
            constexpr std::int32_t ReadOnlyFlag = 4096;
            constexpr std::int32_t SupportedFlags =
                PerPlayerFlag | PerActorFlag | ReadOnlyFlag;
            if ((flags & ~SupportedFlags) != 0 ||
                (flags & (PerPlayerFlag | PerActorFlag)) ==
                    (PerPlayerFlag | PerActorFlag))
                return fail(commandToken, "unsupported or conflicting gamevar flags");
            if (variables_.find(name) == variables_.end() &&
                playerVariables_.find(name) == playerVariables_.end() &&
                actorVariableDefaults_.find(name) == actorVariableDefaults_.end() &&
                variables_.size() + playerVariables_.size() +
                    actorVariableDefaults_.size() >= MaximumVariables)
                return fail(commandToken, "gamevar limit exceeded");
            if ((flags & ReadOnlyFlag) != 0)
                readOnlyVariables_.insert(name);
            else
                readOnlyVariables_.erase(name);
            if ((flags & PerActorFlag) != 0)
            {
                actorScopedVariables_.insert(name);
                actorVariableDefaults_[name] = value;
                variables_.erase(name);
                globalVariableDefaults_.erase(name);
                playerScopedVariables_.erase(name);
                playerVariables_.erase(name);
                playerVariableDefaults_.erase(name);
            } else if ((flags & PerPlayerFlag) != 0)
            {
                playerScopedVariables_.insert(name);
                playerVariableDefaults_[name] = value;
                playerVariables_[name] = value;
                actorScopedVariables_.erase(name);
                globalVariableDefaults_.erase(name);
                actorVariableDefaults_.erase(name);
                variables_.erase(name);
            } else
            {
                variables_[name] = value;
                globalVariableDefaults_[name] = value;
                actorScopedVariables_.erase(name);
                actorVariableDefaults_.erase(name);
                playerScopedVariables_.erase(name);
                playerVariables_.erase(name);
                playerVariableDefaults_.erase(name);
            }
            cursor += consumed;
        } else if (command == "definequote" && cursor + 1 < tokens.size())
        {
            std::int32_t id = 0;
            if (!parseValue(tokens[cursor + 1], id))
                return fail(commandToken, "invalid definequote id");
            std::string quote;
            const std::size_t line = commandToken.line;
            cursor += 2;
            while (cursor < tokens.size() && tokens[cursor].line == line)
            {
                if (!quote.empty()) quote.push_back(' ');
                quote += tokens[cursor].value;
                ++cursor;
            }
            if (quote.size() > MaximumMessageLength)
                return fail(commandToken, "quote exceeds the message limit");
            if (quotes_.size() >= MaximumDefinitions &&
                quotes_.find(id) == quotes_.end())
                return fail(commandToken, "quote definition limit exceeded");
            quotes_[id] = std::move(quote);
        } else if (command == "actor" && cursor + 1 < tokens.size())
        {
            std::int32_t tile = 0;
            std::int32_t strength = 0;
            if (!parseValue(tokens[cursor + 1], tile) || tile < 0 || tile > INT16_MAX)
                return fail(commandToken, "actor tile is invalid");

            cursor += 2;
            ActorDefaults defaults;
            if (!parseActorHeader(cursor, commandToken, strength, defaults))
                return false;

            std::vector<Instruction> body;
            if (!parseBody(cursor, body, "enda", 0))
                return fail(commandToken, "actor block is malformed");
            actorScripts_[tile] = std::move(body);
            actorDefaults_[tile] = std::move(defaults);
            if (strength > 0) actorStrengths_[tile] = strength;
        } else if (command == "useractor" && cursor + 1 < tokens.size())
        {
            std::int32_t actorType = 0;
            std::int32_t tile = 0;
            const std::string typeName = Lowercase(tokens[cursor + 1].value);
            if (!parseValue(tokens[cursor + 1], actorType))
            {
                if (typeName == "notbadguy" || typeName == "item") actorType = 0;
                else if (typeName == "enemy" || typeName == "badguy") actorType = 1;
                else if (typeName == "badguyjunk") actorType = 2;
                else return fail(commandToken, "useractor type is invalid");
            }
            if (cursor + 2 >= tokens.size() ||
                !parseValue(tokens[cursor + 2], tile) || tile < 0 || tile > INT16_MAX ||
                actorType < 0 || actorType > 3)
                return fail(commandToken, "useractor tile or type flags are invalid");

            cursor += 3;
            std::int32_t strength = 1;
            ActorDefaults defaults;
            if (!parseActorHeader(cursor, commandToken, strength, defaults))
                return false;

            std::vector<Instruction> body;
            if (!parseBody(cursor, body, "enda", 0))
                return fail(commandToken, "useractor block is malformed");
            actorScripts_[tile] = std::move(body);
            actorDefaults_[tile] = std::move(defaults);
            actorStrengths_[tile] = strength;
            Duke3DActorDefinition definition;
            definition.tile = tile;
            definition.health = strength;
            definition.attackType = actorType == 0
                ? Duke3DActorAttackType::Passive : Duke3DActorAttackType::Melee;
            // Atomic's useractor type bits classify type 1 and type 2
            // as badguys; bit 2 adds a stay-put sector, not Guard AI behavior.
            definition.role = Duke3DActorRole::Chaser;
            definition.stayPut = (actorType & 2) != 0;
            definition.moveSpeed = 0.0;
            definition.contactDamage = 0;
            definition.projectileSpeed = 0.0;
            userActorDefinitions.push_back(definition);
        } else if (command == "state" && cursor + 1 < tokens.size())
        {
            const std::string name = Lowercase(tokens[cursor + 1].value);
            if (!IsName(name)) return fail(commandToken, "invalid state name");
            cursor += 2;
            const std::size_t headerLine = commandToken.line;
            while (cursor < tokens.size() && tokens[cursor].line == headerLine &&
                   tokens[cursor].value != "{" && tokens[cursor].value != "}")
                ++cursor;
            std::vector<Instruction> body;
            if (cursor < tokens.size() && tokens[cursor].value == "{")
            {
                ++cursor;
                if (!parseBody(cursor, body, "}", 0)) return false;
                if (cursor < tokens.size() && tokens[cursor].value == "ends")
                    ++cursor;
            } else if (!parseBody(cursor, body, "ends", 0))
                return false;
            states_[name] = std::move(body);
        } else if (command == "gamestartup" ||
                   (command == "onevent" && cursor + 1 < tokens.size()))
        {
            Event event = Event::Startup;
            if (command == "onevent")
            {
                const std::string eventName = Lowercase(tokens[cursor + 1].value);
                if (eventName == "event_init" || eventName == "0") event = Event::MapStart;
                else if (eventName == "event_game" || eventName == "1") event = Event::Tick;
                else if (eventName == "event_kill" || eventName == "2") event = Event::ActorKilled;
                else if (eventName == "event_pickup" || eventName == "3") event = Event::PickupCollected;
                else
                {
                    ++unsupportedCommandCount_;
                    const std::size_t headerLine = commandToken.line;
                    cursor += 2;
                    while (cursor < tokens.size() && tokens[cursor].line == headerLine)
                        ++cursor;
                    continue;
                }
                cursor += 2;
            } else
                ++cursor;

            const std::size_t headerLine = commandToken.line;
            while (cursor < tokens.size() && tokens[cursor].line == headerLine &&
                   tokens[cursor].value != "{" && tokens[cursor].value != "}")
                ++cursor;

            std::vector<Instruction> body;
            if (cursor < tokens.size() && tokens[cursor].value == "{")
            {
                ++cursor;
                if (!parseBody(cursor, body, "}", 0)) return false;
                if (cursor < tokens.size() && tokens[cursor].value == "enda")
                    ++cursor;
            } else if (!parseBody(cursor, body, "enda", 0))
                return false;

            if (event == Event::Startup)
            {
                if (!startup_.empty())
                    return fail(commandToken, "only one gamestartup block is supported");
                startup_ = std::move(body);
            } else
            {
                if (handlers_.size() >= MaximumHandlers)
                    return fail(commandToken, "too many event handlers");
                handlers_.push_back({ event, std::move(body) });
            }
        } else if (command == "action")
        {
            if (cursor + 1 >= tokens.size() ||
                tokens[cursor + 1].line != commandToken.line ||
                !IsName(tokens[cursor + 1].value))
                return fail(commandToken, "action declaration is missing a valid name");

            const std::string name = Lowercase(tokens[cursor + 1].value);
            ActionDefinition definition;
            std::int32_t parameters[5] = { 0, 1, 0, 1, 0 };
            std::size_t parameterCount = 0;
            cursor += 2;
            while (cursor < tokens.size() && tokens[cursor].line == commandToken.line)
            {
                if (parameterCount >= 5 ||
                    !parseValue(tokens[cursor], parameters[parameterCount]))
                    return fail(commandToken, "invalid action declaration operands");
                ++parameterCount;
                ++cursor;
            }

            definition.startFrame = parameters[0];
            definition.frameCount = parameters[1];
            definition.viewType = parameters[2];
            definition.frameIncrement = parameters[3];
            definition.delay = parameters[4];
            if (definition.frameCount < 0 ||
                !IsSupportedActionViewType(definition.viewType) ||
                definition.delay < 0 || definition.delay > INT16_MAX - 4)
                return fail(commandToken, "action declaration has invalid frame, view type or delay values");
            // Older stock GAME.CON uses zero-frame actions as static poses.
            // Give each directional view one tile while keeping playback fixed.
            if (definition.frameCount == 0)
                definition.frameCount = 1;
            if (actions_.find(name) == actions_.end() &&
                actions_.size() >= MaximumDefinitions)
                return fail(commandToken, "action definition limit exceeded");
            actions_[name] = definition;
        } else if (command == "move")
        {
            if (cursor + 1 >= tokens.size() ||
                tokens[cursor + 1].line != commandToken.line ||
                !IsName(tokens[cursor + 1].value))
                return fail(commandToken, "move declaration is missing a valid name");

            const std::string name = Lowercase(tokens[cursor + 1].value);
            MoveDefinition definition;
            std::int32_t values[2] = { 0, 0 };
            std::size_t valueCount = 0;
            cursor += 2;
            while (cursor < tokens.size() && tokens[cursor].line == commandToken.line)
            {
                if (valueCount >= 2 ||
                    !parseValue(tokens[cursor], values[valueCount]))
                    return fail(commandToken, "invalid move declaration operands");
                ++valueCount;
                ++cursor;
            }
            if (values[0] < std::numeric_limits<std::int16_t>::min() ||
                values[0] > std::numeric_limits<std::int16_t>::max() ||
                values[1] < std::numeric_limits<std::int16_t>::min() ||
                values[1] > std::numeric_limits<std::int16_t>::max())
                return fail(commandToken, "move speed exceeds the supported signed 16-bit range");
            definition.horizontalSpeed = values[0];
            definition.verticalSpeed = values[1];
            if (moves_.find(name) == moves_.end() &&
                moves_.size() >= MaximumDefinitions)
                return fail(commandToken, "move definition limit exceeded");
            moves_[name] = definition;
        } else if (command == "ai")
        {
            if (cursor + 1 >= tokens.size() ||
                tokens[cursor + 1].line != commandToken.line ||
                !IsName(tokens[cursor + 1].value))
                return fail(commandToken, "AI declaration is missing a valid name");

            const std::string name = Lowercase(tokens[cursor + 1].value);
            AIDefinition definition;
            const std::size_t line = commandToken.line;
            cursor += 2;
            if (cursor < tokens.size() && tokens[cursor].line == line)
            {
                definition.action = Lowercase(tokens[cursor].value);
                if (!IsName(definition.action))
                    return fail(commandToken, "AI declaration has an invalid action reference");
                ++cursor;
            } else
                definition.action = "0";
            if (cursor < tokens.size() && tokens[cursor].line == line)
            {
                definition.move = Lowercase(tokens[cursor].value);
                if (!IsName(definition.move))
                    return fail(commandToken, "AI declaration has an invalid move reference");
                ++cursor;
            } else
                definition.move = "0";
            while (cursor < tokens.size() && tokens[cursor].line == line)
            {
                if (!AddActorMoveFlag(Lowercase(tokens[cursor].value),
                                      definition.motion))
                    return fail(commandToken, "unsupported AI movement flag " +
                        tokens[cursor].value);
                ++cursor;
            }
            if (aiDefinitions_.find(name) == aiDefinitions_.end() &&
                aiDefinitions_.size() >= MaximumDefinitions)
                return fail(commandToken, "AI definition limit exceeded");
            aiDefinitions_[name] = definition;
        } else if (command == "include" || command == "definelevelname" ||
                   command == "definevolumename" || command == "defineskillname" ||
                   command == "definesound" || command == "music" ||
                   command == "money" || command == "endofgame" ||
                   command == "respawnhitag" || command == "runningspeed" ||
                   command == "startarmorhealth" || command == "clipdist" ||
                   command == "pstomp" || command == "seekplayer" ||
                   command == "resetplayer")
        {
            const std::size_t line = commandToken.line;
            ++cursor;
            while (cursor < tokens.size() && tokens[cursor].line == line)
                ++cursor;
            if (command == "music")
            {
                while (cursor < tokens.size())
                {
                    const std::size_t continuationLine = tokens[cursor].line;
                    const std::string first = Lowercase(tokens[cursor].value);
                    if (continuationLine <= line || first.size() < 4 ||
                        first.compare(first.size() - 4, 4, ".mid") != 0)
                        break;
                    while (cursor < tokens.size() &&
                           tokens[cursor].line == continuationLine)
                        ++cursor;
                }
            }
        } else
        {
            ++unsupportedCommandCount_;
            const std::size_t line = commandToken.line;
            ++cursor;
            while (cursor < tokens.size() && tokens[cursor].line == line)
                ++cursor;
        }
    }

    for (const auto &entry : actorDefaults_)
    {
        const ActorDefaults &defaults = entry.second;
        if ((defaults.action != "0" &&
             actions_.find(defaults.action) == actions_.end()) ||
            (defaults.move != "0" &&
             moves_.find(defaults.move) == moves_.end()))
        {
            if (error) *error = "actor header references an unknown action or move";
            return false;
        }
    }

    for (const auto &entry : aiDefinitions_)
    {
        const AIDefinition &definition = entry.second;
        if ((definition.action != "0" &&
             actions_.find(definition.action) == actions_.end()) ||
            (definition.move != "0" &&
             moves_.find(definition.move) == moves_.end()))
        {
            if (error) *error = "AI definition references an unknown action or move";
            return false;
        }
    }

    if (variables_.size() > MaximumVariables ||
        actorVariableDefaults_.size() > MaximumVariables ||
        actorStrengths_.size() > MaximumDefinitions ||
        actorDefaults_.size() > MaximumDefinitions ||
        moves_.size() > MaximumDefinitions ||
        aiDefinitions_.size() > MaximumDefinitions)
    {
        if (error) *error = "CON definition table limit exceeded";
        return false;
    }
    if (actors_)
    {
        // Only register useractor definitions after the entire source has parsed.
        // A malformed later declaration must not mutate the live actor system.
        for (const Duke3DActorDefinition &definition : userActorDefinitions)
        {
            if (!actors_->RegisterDefinition(definition))
            {
                if (error) *error = "could not register a useractor tile";
                return false;
            }
        }
        for (const auto &entry : actorScripts_)
        {
            const auto strength = actorStrengths_.find(entry.first);
            const std::int32_t health = strength == actorStrengths_.end()
                ? 1 : strength->second;
            if (!actors_->EnsureConActorDefinition(entry.first, health))
            {
                if (error) *error = "could not register an actor CON tile";
                return false;
            }
        }
        if (!actors_->RegisterConActorSprites())
        {
            if (error) *error = "could not register map sprites declared by CON";
            return false;
        }
        for (const auto &entry : actorStrengths_)
            actors_->SetActorStrength(entry.first, entry.second);
    }
    if (error) error->clear();
    return true;
}

bool Duke3DConRuntime::Run(const std::vector<Instruction> &instructions,
                           std::size_t depth)
{
    std::size_t executionSteps = 0;
    return Run(instructions, depth, executionSteps, nullptr);
}

bool Duke3DConRuntime::Run(const std::vector<Instruction> &instructions,
                           std::size_t depth,
                           std::size_t &executionSteps,
                           const ActorContext *actorContext)
{
    if (depth >= MaximumInstructionNesting) return false;
    const auto readVariable = [this, actorContext](const std::string &name)
    {
        if (actorScopedVariables_.find(name) != actorScopedVariables_.end())
        {
            if (!actorContext || !actorContext->state) return actorVariableDefaults_.at(name);
            const auto value = actorContext->state->variables.find(name);
            return value == actorContext->state->variables.end()
                ? actorVariableDefaults_.at(name) : value->second;
        }
        if (playerScopedVariables_.find(name) != playerScopedVariables_.end())
        {
            const auto value = playerVariables_.find(name);
            return value == playerVariables_.end()
                ? playerVariableDefaults_.at(name) : value->second;
        }
        const auto value = variables_.find(name);
        return value == variables_.end() ? 0 : value->second;
    };
    const auto writeVariable = [this, actorContext](const std::string &name,
                                                    std::int32_t value)
    {
        if (readOnlyVariables_.find(name) != readOnlyVariables_.end())
            return false;
        if (actorScopedVariables_.find(name) != actorScopedVariables_.end())
        {
            if (!actorContext || !actorContext->state) return false;
            auto &locals = actorContext->state->variables;
            if (locals.find(name) == locals.end() && locals.size() >= MaximumVariables)
                return false;
            locals[name] = value;
            return true;
        }
        if (playerScopedVariables_.find(name) != playerScopedVariables_.end())
        {
            if (playerVariables_.find(name) == playerVariables_.end() &&
                playerVariables_.size() >= MaximumVariables)
                return false;
            playerVariables_[name] = value;
            return true;
        }
        if (variables_.find(name) == variables_.end() &&
            variables_.size() >= MaximumVariables)
            return false;
        variables_[name] = value;
        return true;
    };
    bool breakCurrentScope = false;
    for (const Instruction &instruction : instructions)
    {
        if (actorContext && actorContext->state &&
            actorContext->state->terminated)
            return true;
        if (breakCurrentScope)
            return true;
        if (++executionSteps > MaximumExecutionSteps) return false;

        if (instruction.operation == Operation::Conditional)
        {
            if (!instruction.conditionSupported)
                continue;

            bool condition = false;
            if (instruction.nativeCondition != NativeCondition::None)
            {
                if (!actorContext) continue;
                switch (instruction.nativeCondition)
                {
                case NativeCondition::PlayerDistanceLess:
                    condition = actorContext->playerDistance < instruction.compareValue;
                    break;
                case NativeCondition::PlayerDistanceGreater:
                    condition = actorContext->playerDistance > instruction.compareValue;
                    break;
                case NativeCondition::PlayerFlag:
                {
                    if (!player_) break;
                    const Duke3DPlayerState &playerState = player_->GetState();
                    const BuildWorld *world = imports_ ? imports_->world : nullptr;
                    const BuildSprite *actorSprite = world &&
                        actorContext->spriteIndex < world->sprites.size()
                        ? &world->sprites[actorContext->spriteIndex] : nullptr;
                    const std::string &flag = instruction.conditionName;
                    if (flag == "palive")
                        condition = playerState.GetHealth() > 0;
                    else if (flag == "pdead")
                        condition = playerState.GetHealth() <= 0;
                    else if (flag == "pfacing" && world && actorSprite)
                    {
                        const double dx = actorSprite->position.x - world->camera.position.x;
                        const double dy = actorSprite->position.y - world->camera.position.y;
                        if (dx * dx + dy * dy > 1.0e-12)
                        {
                            constexpr double BuildAngleScale =
                                1024.0 / 3.14159265358979323846;
                            const std::int32_t targetAngle = static_cast<std::int32_t>(
                                std::lround(std::atan2(dy, dx) * BuildAngleScale)) & 2047;
                            const std::int32_t playerAngle = world->camera.angle & 2047;
                            const std::int32_t delta =
                                ((targetAngle - playerAngle + 3072) & 2047) - 1024;
                            condition = std::abs(delta) <= 256;
                        }
                    } else if (flag == "phigher" && world && actorSprite)
                        condition = world->camera.position.z < actorSprite->position.z;
                    else if (flag == "pwalking")
                        condition = player_->IsMovingForward() && !player_->IsRunning();
                    else if (flag == "pwalkingback")
                        condition = player_->IsMovingBackward() && !player_->IsRunning();
                    else if (flag == "prunning")
                        condition = player_->IsMovingForward() && player_->IsRunning();
                    else if (flag == "prunningback")
                        condition = player_->IsMovingBackward() && player_->IsRunning();
                    else if (flag == "pjumping")
                        condition = player_->IsJumping();
                    else if (flag == "pducking")
                        condition = player_->IsCrouching();
                    else if (flag == "ponsteroids")
                        condition = playerState.HasSteroidsActive();
                    else if (flag == "pstanding")
                    {
                        const BuildVector2 velocity = player_->GetHorizontalVelocity();
                        condition = player_->IsGrounded() && !player_->IsCrouching() &&
                            std::hypot(velocity.x, velocity.y) <= 1.0;
                    } else if (flag == "pjetpack")
                        condition = playerState.HasJetpackActive();
                    else if (flag == "ponground")
                        condition = player_->IsGrounded();
                    else if (flag == "pfalling")
                        condition = player_->IsFalling();
                    else if (flag == "pkicking")
                        condition = player_->IsQuickKicking();
                    else if (flag == "pshrunk")
                        condition = playerState.IsShrunk();
                    break;
                }
                case NativeCondition::CanSeePlayer:
                    condition = actorContext->canSeePlayer;
                    break;
                case NativeCondition::CanSeeTarget:
                    condition = actorContext->canSeeTarget;
                    break;
                case NativeCondition::BulletNear:
                    condition = actors_ &&
                        actors_->IsPlayerProjectileNear(actorContext->spriteIndex);
                    break;
                case NativeCondition::NoSounds:
                    condition = !actors_ ||
                        !actors_->IsActorSoundPlaying(actorContext->spriteIndex);
                    break;
                case NativeCondition::Respawn:
                {
                    const std::int32_t currentTile = imports_ && imports_->world &&
                        actorContext->spriteIndex < imports_->world->sprites.size()
                        ? imports_->world->sprites[actorContext->spriteIndex].texture
                        : actorContext->tile;
                    if (actors_ && actors_->IsBadGuy(actorContext->spriteIndex))
                        condition = respawnMonsters_;
                    else if (pickups_ && pickups_->IsInventoryPickupTile(currentTile))
                        condition = respawnInventory_;
                    else
                        condition = respawnItems_;
                    break;
                }
                case NativeCondition::IsSquished:
                    condition = actorContext->verticalGapZ < 12 &&
                        actorContext->sectorLotag != 2 &&
                        actorContext->spritePalette != 1;
                    break;
                case NativeCondition::PlayerInventory:
                    if (player_)
                    {
                        const Duke3DPlayerState &state = player_->GetState();
                        std::int32_t current = 0;
                        switch (instruction.value)
                        {
                        case 0: current = state.GetInventoryCount(Duke3DInventoryItem::Steroids); break;
                        case 1: current = state.GetArmor(); break;
                        case 2: current = state.GetInventoryCount(Duke3DInventoryItem::ScubaGear); break;
                        case 3: current = state.GetInventoryCount(Duke3DInventoryItem::Holoduke); break;
                        case 4: current = state.GetInventoryCount(Duke3DInventoryItem::Jetpack); break;
                        case 6:
                            if (actorContext->spritePalette == 0)
                                current = state.HasKeycard(Duke3DKeycard::Red) ? 1 : 0;
                            else if (actorContext->spritePalette == 21)
                                current = state.HasKeycard(Duke3DKeycard::Blue) ? 1 : 0;
                            else if (actorContext->spritePalette == 23)
                                current = state.HasKeycard(Duke3DKeycard::Yellow) ? 1 : 0;
                            break;
                        case 7: current = state.GetInventoryCount(Duke3DInventoryItem::NightVision); break;
                        case 9: current = state.GetInventoryCount(Duke3DInventoryItem::Medkit); break;
                        case 10: current = state.GetInventoryCount(Duke3DInventoryItem::ProtectiveBoots); break;
                        default: break;
                        }
                        condition = instruction.value == 1
                            ? current != 100
                            : instruction.value == 6
                                ? current != 0
                                : current != instruction.compareValue;
                    }
                    break;
                case NativeCondition::PlayerHitSpace:
                    condition = player_ && player_->IsInputKeyDown(BuildKey::Space);
                    break;
                case NativeCondition::Multiplayer:
                    // Current module has no co-op/network session.
                    condition = false;
                    break;
                case NativeCondition::InSpace:
                    condition = (actorContext->ceilingFlags & 1u) != 0;
                    break;
                case NativeCondition::InOuterSpace:
                    condition = (actorContext->floorFlags & 1u) != 0;
                    break;
                case NativeCondition::ActorNotStayPut:
                    condition = actors_ &&
                        actors_->IsActorNotStayPut(actorContext->spriteIndex);
                    break;
                case NativeCondition::HolodukeDeployed:
                    condition = player_ && player_->GetState().IsHolodukeDeployed();
                    break;
                case NativeCondition::SpritePaletteEquals:
                    condition = actorContext->spritePalette == instruction.compareValue;
                    break;
                case NativeCondition::AngleDifferenceLessOrEqual:
                    if (imports_ && imports_->world &&
                        actorContext->spriteIndex < imports_->world->sprites.size())
                    {
                        const std::int32_t actorAngle =
                            imports_->world->sprites[actorContext->spriteIndex].angle & 2047;
                        const std::int32_t playerAngle = imports_->world->camera.angle & 2047;
                        const std::int32_t delta =
                            ((playerAngle - actorAngle + 3072) & 2047) - 1024;
                        condition = std::abs(delta) <= instruction.compareValue;
                    }
                    break;
                case NativeCondition::CanShootTarget:
                    condition = actorContext->canShootTarget;
                    break;
                case NativeCondition::HitByWeapon:
                    condition = actorContext->hitByWeapon;
                    break;
                case NativeCondition::DamageSourceTileEquals:
                    condition = actorContext->damageSourceTile == instruction.compareValue;
                    break;
                case NativeCondition::AIEquals:
                    condition = actorContext->state &&
                        actorContext->state->ai == instruction.conditionName;
                    break;
                case NativeCondition::ActionEquals:
                    condition = actorContext->state &&
                        actorContext->state->action == instruction.conditionName;
                    break;
                case NativeCondition::MoveEquals:
                    condition = actorContext->state &&
                        actorContext->state->move == instruction.conditionName;
                    break;
                case NativeCondition::ActionCountGreater:
                    condition = actorContext->state &&
                        actorContext->state->actionCount >= instruction.compareValue;
                    break;
                case NativeCondition::CountGreater:
                    condition = actorContext->state &&
                        actorContext->state->moveCount >= instruction.compareValue;
                    break;
                case NativeCondition::StrengthLessOrEqual:
                    condition = (actors_
                        ? actors_->GetHealth(actorContext->spriteIndex)
                        : actorContext->actorHealth) <= instruction.compareValue;
                    break;
                case NativeCondition::PlayerHealthLess:
                    condition = player_ &&
                        player_->GetState().GetHealth() < instruction.compareValue;
                    break;
                case NativeCondition::PlayerHealthGreater:
                    condition = player_ &&
                        player_->GetState().GetHealth() > instruction.compareValue;
                    break;
                case NativeCondition::PlayerCountLess:
                    // This module currently owns one local player and no co-op session.
                    condition = 1 < instruction.compareValue;
                    break;
                case NativeCondition::PlayerCountGreater:
                    condition = 1 > instruction.compareValue;
                    break;
                case NativeCondition::RandomThreshold:
                    if (actorContext->state)
                    {
                        auto &seed = actorContext->state->randomSeed;
                        seed = seed * 1664525u + 1013904223u;
                        const std::int32_t threshold =
                            std::clamp(instruction.compareValue, 0, 256);
                        const std::uint32_t randomByte = (seed >> 24) & 0xffu;
                        condition = randomByte < static_cast<std::uint32_t>(threshold);
                    }
                    break;
                case NativeCondition::IsDead:
                    condition = (actors_
                        ? actors_->GetHealth(actorContext->spriteIndex)
                        : actorContext->actorHealth) <= 0;
                    break;
                case NativeCondition::ActorTileEquals:
                    if (imports_ && imports_->world &&
                        actorContext->spriteIndex < imports_->world->sprites.size())
                        condition = imports_->world->sprites[
                            actorContext->spriteIndex].texture == instruction.compareValue;
                    else
                        condition = actorContext->tile == instruction.compareValue;
                    break;
                case NativeCondition::OnWater:
                    condition = actorContext->sectorLotag == 1;
                    break;
                case NativeCondition::InWater:
                    condition = actorContext->sectorLotag == 2;
                    break;
                case NativeCondition::Outside:
                    condition = (actorContext->ceilingFlags & 1u) != 0;
                    break;
                case NativeCondition::GapZLess:
                    condition = actorContext->verticalGapZ < instruction.compareValue;
                    break;
                case NativeCondition::FloorDistanceLessOrEqual:
                    condition = actorContext->verticalRangeValid &&
                        actorContext->floorDistanceZ <=
                        static_cast<double>(instruction.compareValue) * 256.0;
                    break;
                case NativeCondition::CeilingDistanceLessOrEqual:
                    condition = actorContext->verticalRangeValid &&
                        actorContext->ceilingDistanceZ <=
                        static_cast<double>(instruction.compareValue) * 256.0;
                    break;
                case NativeCondition::LastMoveHitWall:
                    condition = actorContext->lastMoveHitWall;
                    break;
                case NativeCondition::AwayFromWall:
                    condition = actorContext->awayFromWall;
                    break;
                case NativeCondition::SpawnedByTile:
                    condition = actorContext->spawnedByTile == instruction.compareValue;
                    break;
                case NativeCondition::None:
                    break;
                }
            } else
            {
                const std::int32_t value = readVariable(instruction.conditionName);
                std::int32_t compareValue = instruction.compareValue;
                if (instruction.compareVariable)
                    compareValue = readVariable(instruction.compareVariableName);

                switch (instruction.comparison)
                {
                case Comparison::Equal: condition = value == compareValue; break;
                case Comparison::NotEqual: condition = value != compareValue; break;
                case Comparison::Less: condition = value < compareValue; break;
                case Comparison::LessEqual: condition = value <= compareValue; break;
                case Comparison::Greater: condition = value > compareValue; break;
                case Comparison::GreaterEqual: condition = value >= compareValue; break;
                case Comparison::Above:
                    condition = static_cast<std::uint32_t>(value) >
                        static_cast<std::uint32_t>(compareValue);
                    break;
                case Comparison::AboveEqual:
                    condition = static_cast<std::uint32_t>(value) >=
                        static_cast<std::uint32_t>(compareValue);
                    break;
                case Comparison::Below:
                    condition = static_cast<std::uint32_t>(value) <
                        static_cast<std::uint32_t>(compareValue);
                    break;
                case Comparison::BelowEqual:
                    condition = static_cast<std::uint32_t>(value) <=
                        static_cast<std::uint32_t>(compareValue);
                    break;
                case Comparison::BitAnd:
                    condition = (static_cast<std::uint32_t>(value) &
                        static_cast<std::uint32_t>(compareValue)) != 0;
                    break;
                case Comparison::BitOr:
                    condition = (static_cast<std::uint32_t>(value) |
                        static_cast<std::uint32_t>(compareValue)) != 0;
                    break;
                case Comparison::BitXor:
                    condition = (static_cast<std::uint32_t>(value) ^
                        static_cast<std::uint32_t>(compareValue)) != 0;
                    break;
                case Comparison::LogicalBoth:
                    condition = value != 0 && compareValue != 0;
                    break;
                case Comparison::LogicalEither:
                    condition = value != 0 || compareValue != 0;
                    break;
                case Comparison::Always: condition = false; break;
                }
            }

            const std::vector<Instruction> &branch =
                condition ? instruction.body : instruction.alternative;
            if (!Run(branch, depth + 1, executionSteps, actorContext)) return false;
            continue;
        }

        switch (instruction.operation)
        {
        case Operation::NoOp:
            break;
        case Operation::Conditional:
            break;
        case Operation::BreakActorScript:
            breakCurrentScope = true;
            break;
        case Operation::ApplyActorFall:
            if (actors_ && actorContext)
                (void)actors_->ApplyConFall(actorContext->spriteIndex, gravity_);
            break;
        case Operation::ApplyActorHitRadius:
            if (actors_ && actorContext && player_)
                (void)actors_->ApplyConHitRadius(actorContext->spriteIndex,
                    instruction.arguments[0], instruction.arguments[1],
                    instruction.arguments[2], instruction.arguments[3],
                    instruction.arguments[4], *player_);
            break;
        case Operation::OperateFromActor:
            if (interactions_ && actorContext)
                (void)interactions_->OperateFromActor(actorContext->spriteIndex);
            break;
        case Operation::RespawnTaggedActors:
            if (actors_ && actorContext)
                (void)actors_->RespawnTaggedActors(actorContext->spriteIndex);
            break;
        case Operation::TossCurrentWeapon:
            if (actors_ && player_ && pickups_)
                (void)actors_->TossCurrentWeapon(
                    player_->GetPlayerSpriteIndex(),
                    player_->GetState().GetCurrentWeapon(), *pickups_);
            break;
        case Operation::EndEpisode:
            if (episode_)
                (void)episode_->EndGame(instruction.value);
            break;
        case Operation::EndLevel:
            if (episode_)
                (void)episode_->EndLevel(instruction.value);
            break;
        case Operation::DebugConsoleOutput:
            if (imports_ && imports_->console)
                imports_->console->AddLog(std::to_string(instruction.value));
            break;
        case Operation::RestartPlayer:
            if (episode_ && episode_->RequestPlayerRestart())
                breakCurrentScope = true;
            break;
        case Operation::WackPlayer:
            if (player_)
                player_->WackPlayer();
            break;
        case Operation::SetPlayerPaletteFlash:
            if (player_)
                player_->StartPaletteFlash(instruction.arguments[0],
                    instruction.arguments[1], instruction.arguments[2],
                    instruction.arguments[3]);
            break;
        case Operation::SetVariable:
            if (!writeVariable(instruction.name, instruction.value)) return false;
            break;
        case Operation::AddVariable:
        {
            const std::int64_t sum =
                static_cast<std::int64_t>(readVariable(instruction.name)) + instruction.value;
            if (!writeVariable(instruction.name, WrapInt32(sum)))
                return false;
            break;
        }
        case Operation::SetVariableFromVariable:
        {
            const std::int32_t sourceValue = readVariable(instruction.sourceVariable);
            if (!writeVariable(instruction.name, sourceValue)) return false;
            break;
        }
        case Operation::AddVariableFromVariable:
        {
            const std::int32_t sourceValue = readVariable(instruction.sourceVariable);
            const std::int64_t sum =
                static_cast<std::int64_t>(readVariable(instruction.name)) + sourceValue;
            if (!writeVariable(instruction.name, WrapInt32(sum)))
                return false;
            break;
        }
        case Operation::RandomVariable:
        {
            const std::int32_t maximum = instruction.variableOperand
                ? readVariable(instruction.sourceVariable) : instruction.value;
            if (maximum < 0) return false;
            std::uint32_t &seed = actorContext && actorContext->state
                ? actorContext->state->randomSeed : randomSeed_;
            seed = seed * 1664525u + 1013904223u;
            const std::uint64_t range = static_cast<std::uint64_t>(maximum) + 1u;
            const std::int32_t value = static_cast<std::int32_t>(
                static_cast<std::uint64_t>(seed) % range);
            if (!writeVariable(instruction.name, value)) return false;
            break;
        }
        case Operation::ModifyVariable:
        {
            const std::int32_t left = readVariable(instruction.name);
            const std::int32_t right = instruction.variableOperand
                ? readVariable(instruction.sourceVariable) : instruction.value;
            std::int64_t result = left;
            switch (instruction.variableOperator)
            {
            case VariableOperator::Add: result = static_cast<std::int64_t>(left) + right; break;
            case VariableOperator::Subtract: result = static_cast<std::int64_t>(left) - right; break;
            case VariableOperator::Multiply: result = static_cast<std::int64_t>(left) * right; break;
            case VariableOperator::Divide:
                if (right == 0) return false;
                result = static_cast<std::int64_t>(left) / right;
                break;
            case VariableOperator::Modulo:
                if (right == 0) return false;
                result = static_cast<std::int64_t>(left) % right;
                break;
            case VariableOperator::BitAnd:
                result = static_cast<std::uint32_t>(left) & static_cast<std::uint32_t>(right);
                break;
            case VariableOperator::BitOr:
                result = static_cast<std::uint32_t>(left) | static_cast<std::uint32_t>(right);
                break;
            case VariableOperator::BitXor:
                result = static_cast<std::uint32_t>(left) ^ static_cast<std::uint32_t>(right);
                break;
            }
            if (!writeVariable(instruction.name, WrapInt32(result)))
                return false;
            break;
        }
        case Operation::AddHealth:
            if (player_) player_->Heal(std::max(0, instruction.value));
            break;
        case Operation::AddPlayerHealth:
            if (player_)
            {
                bool atomicHealth = false;
                if (actorContext)
                {
                    const auto atomicTile = constants_.find("atomichealth");
                    atomicHealth = atomicTile != constants_.end() &&
                        actorContext->tile == atomicTile->second;
                }
                player_->GetMutableState().AdjustHealth(
                    instruction.value, atomicHealth);
            }
            break;
        case Operation::AddPlayerAmmo:
        case Operation::AddPlayerWeapon:
            if (player_ && instruction.value >= 1 &&
                instruction.value < static_cast<std::int32_t>(Duke3DWeapon::Count))
            {
                const Duke3DWeapon weapon =
                    static_cast<Duke3DWeapon>(instruction.value);
                const Duke3DAmmo ammunition = weapon == Duke3DWeapon::Pistol ||
                    weapon == Duke3DWeapon::Chaingun ? Duke3DAmmo::Bullets
                    : weapon == Duke3DWeapon::Shotgun ? Duke3DAmmo::Shells
                    : weapon == Duke3DWeapon::RPG ? Duke3DAmmo::Rockets
                    : weapon == Duke3DWeapon::PipeBomb ? Duke3DAmmo::PipeBombs
                    : weapon == Duke3DWeapon::Shrinker ? Duke3DAmmo::ShrinkerCells
                    : weapon == Duke3DWeapon::Devastator ? Duke3DAmmo::DevastatorRounds
                    : weapon == Duke3DWeapon::TripMine ? Duke3DAmmo::TripMines
                    : weapon == Duke3DWeapon::FreezeRay ? Duke3DAmmo::FreezerCells
                    : Duke3DAmmo::ExpanderCells;
                if (instruction.operation == Operation::AddPlayerWeapon)
                {
                    Duke3DPlayerState &state = player_->GetMutableState();
                    state.UnlockWeapon(weapon);
                    if (state.GetCurrentWeapon() == Duke3DWeapon::Kick)
                        state.SelectWeapon(weapon);
                }
                player_->GetMutableState().AddAmmo(ammunition, instruction.value2);
            }
            break;
        case Operation::SetActorTile:
            if (actors_ && actorContext)
                (void)actors_->SetActorTile(actorContext->spriteIndex, instruction.value);
            break;
        case Operation::AddPlayerInventory:
            if (player_ && instruction.value2 >= 0)
            {
                Duke3DPlayerState &state = player_->GetMutableState();
                switch (instruction.value)
                {
                case 0: state.SetInventoryCount(Duke3DInventoryItem::Steroids, instruction.value2); break;
                case 1: state.AddArmor(instruction.value2); break;
                case 2: state.SetInventoryCount(Duke3DInventoryItem::ScubaGear, instruction.value2); break;
                case 3: state.SetInventoryCount(Duke3DInventoryItem::Holoduke, instruction.value2); break;
                case 4: state.SetInventoryCount(Duke3DInventoryItem::Jetpack, instruction.value2); break;
                case 6:
                    if (actorContext)
                    {
                        if (actorContext->spritePalette == 0)
                            state.AddKeycard(Duke3DKeycard::Red);
                        else if (actorContext->spritePalette == 21)
                            state.AddKeycard(Duke3DKeycard::Blue);
                        else if (actorContext->spritePalette == 23)
                            state.AddKeycard(Duke3DKeycard::Yellow);
                    }
                    break;
                case 7: state.SetInventoryCount(Duke3DInventoryItem::NightVision, instruction.value2); break;
                case 9: state.SetInventoryCount(Duke3DInventoryItem::Medkit, instruction.value2); break;
                case 10: state.SetInventoryCount(Duke3DInventoryItem::ProtectiveBoots, instruction.value2); break;
                default: break;
                }
            }
            break;
        case Operation::SpawnConSprite:
            if (actors_ && actorContext)
                (void)actors_->SpawnConSprite(actorContext->spriteIndex,
                                               instruction.value);
            break;
        case Operation::SpawnConScatter:
            if (actors_ && actorContext)
                (void)actors_->SpawnConScatter(actorContext->spriteIndex,
                                               instruction.value,
                                               instruction.value2);
            break;
        case Operation::SetActorSleepTime:
            if (actors_ && actorContext)
                (void)actors_->SetActorSleepTime(actorContext->spriteIndex,
                                                 instruction.value);
            break;
        case Operation::NullOperation:
            break;
        case Operation::StartPlayerTip:
            if (player_) player_->StartTip();
            break;
        case Operation::StartPlayerQuickKick:
            if (player_) player_->StartQuickKick();
            break;
        case Operation::StartPlayerStomp:
            if (player_ && actorContext)
                (void)player_->StartStomp(actorContext->spriteIndex);
            break;
        case Operation::SpawnConDebris:
        case Operation::SpawnConGuts:
            if (actors_ && actorContext)
                (void)actors_->SpawnConEffect(actorContext->spriteIndex,
                    instruction.value, instruction.value2,
                    instruction.operation == Operation::SpawnConGuts,
                    player_ ? player_->GetPlayerSpriteIndex() : -1);
            break;
        case Operation::SpawnConGlass:
            if (actors_ && actorContext)
                (void)actors_->SpawnConGlass(actorContext->spriteIndex,
                                             instruction.value);
            break;
        case Operation::ShootConProjectile:
            if (actors_ && actorContext)
                (void)actors_->ShootFromCon(actorContext->spriteIndex,
                                            instruction.value);
            break;
        case Operation::PlayActorSound:
            if (actors_ && actorContext)
                (void)actors_->PlayConSound(actorContext->spriteIndex,
                                             instruction.value, false);
            break;
        case Operation::PlayActorSoundOnce:
            if (actors_ && actorContext)
                (void)actors_->PlayConSound(actorContext->spriteIndex,
                                             instruction.value, true);
            break;
        case Operation::PlayActorSoundFromYVelocity:
            if (actors_ && actorContext)
                (void)actors_->PlayConSoundFromYVelocity(actorContext->spriteIndex);
            break;
        case Operation::StopNumberedSound:
            if (actors_) (void)actors_->StopConSound(instruction.value);
            break;
        case Operation::PlayGlobalSound:
            if (actors_)
                (void)actors_->PlayGlobalConSound(instruction.value,
                    player_ ? player_->GetPlayerSpriteIndex() : -1);
            break;
        case Operation::SetActorSizeTo:
            if (actors_ && actorContext)
                (void)actors_->SetActorSizeTo(actorContext->spriteIndex,
                    instruction.value, instruction.value2);
            break;
        case Operation::SetActorSizeAt:
            if (actors_ && actorContext)
                (void)actors_->SetActorSizeAt(actorContext->spriteIndex,
                    instruction.value, instruction.value2);
            break;
        case Operation::SetActorCstat:
            if (actors_ && actorContext)
                (void)actors_->SetActorCstat(actorContext->spriteIndex,
                                             instruction.value);
            break;
        case Operation::AddActorCstat:
            if (actors_ && actorContext)
                (void)actors_->AddActorCstat(actorContext->spriteIndex,
                                             instruction.value);
            break;
        case Operation::SetActorPalette:
            if (actors_ && actorContext)
                (void)actors_->SetActorPalette(actorContext->spriteIndex,
                                               instruction.value);
            break;
        case Operation::RestoreActorPalette:
            if (actors_ && actorContext)
                (void)actors_->RestoreActorPalette(actorContext->spriteIndex);
            break;
        case Operation::SetActorClipDistance:
            if (actors_ && actorContext)
                (void)actors_->SetActorClipDistance(actorContext->spriteIndex,
                                                    instruction.value);
            break;
        case Operation::SetActorCount:
            if (actorContext && actorContext->state)
                actorContext->state->moveCount = instruction.value;
            break;
        case Operation::ResetActorCount:
            if (actorContext && actorContext->state)
                actorContext->state->moveCount = 0;
            break;
        case Operation::ResetActorActionCount:
            if (actorContext && actorContext->state)
                actorContext->state->actionCount = 0;
            break;
        case Operation::SetActorAction:
            if (actorContext && actorContext->state)
            {
                actorContext->state->action = instruction.name;
                actorContext->state->actionFrameOffset = 0;
                actorContext->state->actionCount = 0;
            }
            break;
        case Operation::SetActorAI:
            if (actorContext && actorContext->state)
            {
                const auto definition = aiDefinitions_.find(instruction.name);
                if (definition != aiDefinitions_.end())
                {
                    ActorLocalState &state = *actorContext->state;
                    state.ai = instruction.name;
                    state.action = definition->second.action;
                    state.move = definition->second.move;
                    state.motion = definition->second.motion;
                    state.actionFrameOffset = 0;
                    state.actionCount = 0;
                    state.moveCount = 0;
                    state.motion.moveCounter = 0;
                    state.randomAnglePending = state.motion.randomAngle;
                }
            }
            break;
        case Operation::SetActorMove:
            if (actorContext && actorContext->state)
            {
                ActorLocalState &state = *actorContext->state;
                state.move = instruction.name;
                state.motion = instruction.motion;
                state.moveCount = 0;
                state.motion.moveCounter = 0;
                state.randomAnglePending = state.motion.randomAngle;
            }
            break;
        case Operation::SetActorStrength:
            if (actors_ && actorContext)
            {
                actors_->SetActorHealth(actorContext->spriteIndex, instruction.value);
                if (actorContext->state &&
                    actors_->GetHealth(actorContext->spriteIndex) <= 0)
                    actorContext->state->terminated = true;
            }
            break;
        case Operation::AddActorStrength:
            if (actors_ && actorContext)
            {
                actors_->AddActorHealth(actorContext->spriteIndex, instruction.value);
                if (actorContext->state &&
                    actors_->GetHealth(actorContext->spriteIndex) <= 0)
                    actorContext->state->terminated = true;
            }
            break;
        case Operation::AddEpisodeKillCredit:
            if (actors_ && episode_ && actorContext &&
                actors_->ClearActorStayPutMarker(actorContext->spriteIndex))
                episode_->AddKills(instruction.value);
            break;
        case Operation::KillActor:
            if (actors_ && actorContext)
            {
                actors_->KillActor(actorContext->spriteIndex);
                if (actorContext->state)
                    actorContext->state->terminated = true;
            }
            break;
        case Operation::Message:
            SetMessage(instruction.text);
            break;
        case Operation::CallState:
        {
            const auto state = states_.find(instruction.name);
            if (state != states_.end() &&
                !Run(state->second, depth + 1, executionSteps, actorContext))
                return false;
            break;
        }
        }
    }
    return true;
}

void Duke3DConRuntime::RunEvent(Event event)
{
    for (const Handler &handler : handlers_)
        if (handler.event == event) Run(handler.instructions);
}

void Duke3DConRuntime::SetMessage(std::string message)
{
    if (message.size() > MaximumMessageLength) message.resize(MaximumMessageLength);
    message_ = std::move(message);
    ++messageSerial_;
}
