#pragma once

#include <SDK/BuildGame.h>

#include <array>

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

class Duke3DActorSystem;
class Duke3DEpisodeSystem;
class Duke3DPickupSystem;
class Duke3DPlayerController;
class Duke3DWorldInteraction;

struct Duke3DConStartupSettings
{
    static constexpr std::size_t AmmoCount = 9;
    static constexpr std::size_t BlastRadiusCount = 7;

    bool configured = false;
    bool atomicLayout = false;
    std::int32_t defaultVisibility = 512;
    std::int32_t genericImpactDamage = 10;
    std::int32_t maximumPlayerHealth = 100;
    std::int32_t maximumArmor = 100;
    std::int32_t startingArmor = 0;
    std::int32_t respawnActorTime = 768;
    std::int32_t respawnItemTime = 768;
    std::int32_t runningFriction = 53200;
    std::int32_t gravity = 176;
    bool cameraShitable = false;
    std::int32_t numFreezeBounces = 3;
    bool freezerHurtsOwner = false;
    std::int32_t spriteQueueAmount = 64;
    std::int32_t laserMode = 0;
    std::array<std::int32_t, BlastRadiusCount> blastRadii = {
        1780, 2500, 2048, 3880, 2500, 2500, 2048
    };
    std::array<std::int32_t, AmmoCount> maximumAmmo = {
        999, 999, 999, 999, 999, 999, 999, 999, 999
    };
};

struct Duke3DActorMotion
{
    std::int32_t horizontalSpeed = 0;
    std::int32_t verticalSpeed = 0;
    std::int32_t moveCounter = 0;
    bool accelerateHorizontal = false;
    bool accelerateVertical = false;
    bool facePlayer = false;
    bool facePlayerSlow = false;
    bool facePlayerSmart = false;
    bool jumpToPlayer = false;
    bool spin = false;
    bool seekPlayer = false;
    bool fleeEnemy = false;
    bool furthestDirection = false;
    bool randomAngle = false;
    bool dodgeBullet = false;
    bool supported = true;
};

struct Duke3DConActorSaveState
{
    std::uint32_t spriteIndex = 0;
    std::int32_t scriptTile = -1;
    std::string action;
    std::string ai;
    std::string move;
    Duke3DActorMotion motion;
    // Retained for decoding save formats 17–19; version 20 writes zero here.
    std::int32_t count = 0;
    std::int32_t actionFrameOffset = 0;
    std::int32_t actionCount = 0;
    std::int32_t moveCount = 0;
    std::uint32_t randomSeed = 1;
    bool randomAnglePending = false;
    bool terminated = false;
    std::map<std::string, std::int32_t> variables;
};

struct Duke3DConRuntimeSaveState
{
    std::map<std::string, std::int32_t> globalVariables;
    std::map<std::string, std::int32_t> playerVariables;
    std::vector<Duke3DConActorSaveState> actors;
    std::uint32_t randomSeed = 0x6d2b79f5u;
    bool startupRun = false;
};

class Duke3DConRuntime final
{
public:
    bool Initialize(const BuildGameImports &imports,
                    Duke3DPlayerController &player,
                    Duke3DWorldInteraction &interactions,
                    Duke3DActorSystem &actors,
                    std::string *error = nullptr);
    bool LoadFromText(const BuildGameImports &imports,
                      Duke3DPlayerController &player,
                      Duke3DWorldInteraction &interactions,
                      Duke3DActorSystem &actors,
                      const std::string &source,
                      std::string *error = nullptr);
    void Shutdown() noexcept;

    void TriggerMapStart();
    // Execute the script declared for an actor tile in that sprite's current
    // gameplay context. Returns false when the tile has no actor script.
    bool RunActor(std::size_t spriteIndex, std::int32_t tile,
                  double playerDistance, bool canSeePlayer = false,
                  bool hitByWeapon = false, std::int32_t actorHealth = 0,
                  bool *ownsActorUpdate = nullptr,
                  std::int32_t damageSourceTile = -1);
    bool GetActorActionTile(std::size_t spriteIndex, std::int32_t baseTile,
                            std::int32_t *tile,
                            bool *mirrorView = nullptr) const noexcept;
    bool GetActorMotion(std::size_t spriteIndex,
                        Duke3DActorMotion *motion) const noexcept;
    bool ConsumeActorRandomAngle(std::size_t spriteIndex,
                                 std::int32_t *angle) noexcept;
    std::uint32_t ConsumeActorRandomValue(std::size_t spriteIndex) noexcept;
    std::int32_t GetActorVariable(std::size_t spriteIndex,
                                  const std::string &name) const;
    std::int32_t GetPlayerVariable(const std::string &name) const;
    Duke3DConRuntimeSaveState CaptureSaveState() const;
    bool CanRestoreSaveState(const Duke3DConRuntimeSaveState &state,
                             std::size_t spriteCount,
                             std::string *error = nullptr) const;
    void ResetSaveState(bool startupAlreadyRun = false);
    void RestoreSaveState(const Duke3DConRuntimeSaveState &state);
    void ForgetActorState(std::size_t spriteIndex) noexcept;
    void TriggerActorKilled();
    void TriggerPickupCollected();
    void FixedUpdate();
    void SetPickupSystem(Duke3DPickupSystem *pickups) noexcept { pickups_ = pickups; }
    void SetEpisodeSystem(Duke3DEpisodeSystem *episode) noexcept { episode_ = episode; }
    void SetRespawnOptions(bool monsters, bool items, bool inventory) noexcept
    {
        respawnMonsters_ = monsters;
        respawnItems_ = items;
        respawnInventory_ = inventory;
    }
    const std::map<std::string, std::int32_t> &GetVariables() const noexcept;
    std::size_t GetUnsupportedCommandCount() const noexcept;
    const std::string &GetMessage() const noexcept;
    const std::string &GetBetaName() const noexcept { return betaName_; }
    std::uint32_t GetMessageSerial() const noexcept { return messageSerial_; }
    std::int32_t GetGravity() const noexcept { return gravity_; }
    const Duke3DConStartupSettings &GetStartupSettings() const noexcept
    {
        return startupSettings_;
    }

private:
    enum class Event : std::uint8_t
    {
        Startup,
        MapStart,
        ActorKilled,
        PickupCollected,
        Tick
    };

    enum class Operation : std::uint8_t
    {
        NoOp,
        NullOperation,
        Conditional,
        BreakActorScript,
        OperateFromActor,
        RespawnTaggedActors,
        TossCurrentWeapon,
        ApplyActorFall,
        ApplyActorHitRadius,
        SetVariable,
        AddVariable,
        SetVariableFromVariable,
        AddVariableFromVariable,
        ModifyVariable,
        RandomVariable,
        AddHealth,
        AddPlayerHealth,
        AddPlayerAmmo,
        AddPlayerWeapon,
        AddPlayerInventory,
        EndEpisode,
        EndLevel,
        DebugConsoleOutput,
        RestartPlayer,
        WackPlayer,
        SetPlayerPaletteFlash,
        SetActorTile,
        SpawnConSprite,
        SpawnConScatter,
        SetActorSleepTime,
        StartPlayerTip,
        StartPlayerQuickKick,
        StartPlayerStomp,
        SpawnConDebris,
        SpawnConGuts,
        SpawnConGlass,
        ShootConProjectile,
        PlayActorSound,
        PlayActorSoundOnce,
        PlayActorSoundFromYVelocity,
        StopNumberedSound,
        PlayGlobalSound,
        SetActorSizeTo,
        SetActorSizeAt,
        SetActorCstat,
        AddActorCstat,
        SetActorPalette,
        RestoreActorPalette,
        SetActorClipDistance,
        SetActorCount,
        ResetActorCount,
        ResetActorActionCount,
        SetActorAction,
        SetActorAI,
        SetActorMove,
        SetActorStrength,
        AddActorStrength,
        AddEpisodeKillCredit,
        KillActor,
        Message,
        CallState
    };

    enum class Comparison : std::uint8_t
    {
        Always,
        Equal,
        NotEqual,
        Less,
        LessEqual,
        Greater,
        GreaterEqual,
        Above,
        AboveEqual,
        Below,
        BelowEqual,
        BitAnd,
        BitOr,
        BitXor,
        LogicalBoth,
        LogicalEither
    };

    enum class VariableOperator : std::uint8_t
    {
        Add,
        Subtract,
        Multiply,
        Divide,
        Modulo,
        BitAnd,
        BitOr,
        BitXor
    };

    enum class NativeCondition : std::uint8_t
    {
        None,
        PlayerDistanceLess,
        PlayerDistanceGreater,
        CanSeePlayer,
        CanSeeTarget,
        CanShootTarget,
        PlayerFlag,
        PlayerInventory,
        HolodukeDeployed,
        PlayerHitSpace,
        Multiplayer,
        InSpace,
        InOuterSpace,
        ActorNotStayPut,
        SpritePaletteEquals,
        AngleDifferenceLessOrEqual,
        BulletNear,
        NoSounds,
        Respawn,
        IsSquished,
        HitByWeapon,
        DamageSourceTileEquals,
        AIEquals,
        ActionEquals,
        MoveEquals,
        ActionCountGreater,
        CountGreater,
        StrengthLessOrEqual,
        PlayerHealthLess,
        PlayerHealthGreater,
        PlayerCountLess,
        PlayerCountGreater,
        RandomThreshold,
        IsDead,
        ActorTileEquals,
        OnWater,
        InWater,
        Outside,
        GapZLess,
        FloorDistanceLessOrEqual,
        CeilingDistanceLessOrEqual,
        LastMoveHitWall,
        AwayFromWall,
        SpawnedByTile
    };

    struct ActorLocalState
    {
        std::map<std::string, std::int32_t> variables;
        std::string action;
        std::string ai;
        std::string move;
        Duke3DActorMotion motion;
        std::int32_t actionFrameOffset = 0;
        std::int32_t actionCount = 0;
        std::int32_t moveCount = 0;
        std::int32_t scriptTile = -1;
        std::uint32_t randomSeed = 1;
        bool randomAnglePending = false;
        bool terminated = false;
    };

    struct ActorContext
    {
        std::size_t spriteIndex = 0;
        std::int32_t tile = -1;
        std::int32_t spawnedByTile = -1;
        double playerDistance = 0.0;
        bool canSeePlayer = false;
        bool canSeeTarget = false;
        bool canShootTarget = false;
        bool hitByWeapon = false;
        std::int32_t damageSourceTile = -1;
        std::int32_t actorHealth = 0;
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
        ActorLocalState *state = nullptr;
    };

    struct Instruction
    {
        Operation operation = Operation::NoOp;
        Comparison comparison = Comparison::Always;
        VariableOperator variableOperator = VariableOperator::Add;
        NativeCondition nativeCondition = NativeCondition::None;
        std::string name;
        std::string conditionName;
        std::string sourceVariable;
        std::string compareVariableName;
        std::string text;
        std::int32_t value = 0;
        std::int32_t value2 = 0;
        std::int32_t compareValue = 0;
        std::array<std::int32_t, 5> arguments{};
        Duke3DActorMotion motion;
        bool compareVariable = false;
        bool variableOperand = false;
        bool conditionSupported = false;
        std::vector<Instruction> body;
        std::vector<Instruction> alternative;
    };

    struct ActionDefinition
    {
        std::int32_t startFrame = 0;
        std::int32_t frameCount = 1;
        std::int32_t viewType = 0;
        std::int32_t frameIncrement = 1;
        std::int32_t delay = 0;
    };

    struct MoveDefinition
    {
        std::int32_t horizontalSpeed = 0;
        std::int32_t verticalSpeed = 0;
    };

    struct ActorDefaults
    {
        std::string action = "0";
        std::string move = "0";
        Duke3DActorMotion motion;
    };

    struct AIDefinition
    {
        std::string action;
        std::string move;
        Duke3DActorMotion motion;
    };

    struct Handler
    {
        Event event = Event::MapStart;
        std::vector<Instruction> instructions;
    };

    bool Parse(const std::string &source, std::string *error);
    bool Run(const std::vector<Instruction> &instructions, std::size_t depth = 0);
    bool Run(const std::vector<Instruction> &instructions,
             std::size_t depth, std::size_t &executionSteps,
             const ActorContext *actorContext = nullptr);
    void RunEvent(Event event);
    void SetMessage(std::string message);

    const BuildGameImports *imports_ = nullptr;
    Duke3DPlayerController *player_ = nullptr;
    Duke3DWorldInteraction *interactions_ = nullptr;
    Duke3DActorSystem *actors_ = nullptr;
    Duke3DPickupSystem *pickups_ = nullptr;
    Duke3DEpisodeSystem *episode_ = nullptr;
    bool respawnMonsters_ = false;
    bool respawnItems_ = false;
    bool respawnInventory_ = false;
    std::map<std::string, std::int32_t> variables_;
    std::map<std::string, std::int32_t> globalVariableDefaults_;
    std::map<std::string, std::int32_t> playerVariables_;
    std::map<std::string, std::int32_t> playerVariableDefaults_;
    std::map<std::string, std::int32_t> constants_;
    std::map<std::string, std::vector<Instruction>> states_;
    std::map<std::string, ActionDefinition> actions_;
    std::map<std::string, MoveDefinition> moves_;
    std::map<std::string, AIDefinition> aiDefinitions_;
    std::map<std::int32_t, std::vector<Instruction>> actorScripts_;
    std::map<std::int32_t, ActorDefaults> actorDefaults_;
    std::map<std::size_t, ActorLocalState> actorStates_;
    std::map<std::string, std::int32_t> actorVariableDefaults_;
    std::set<std::string> actorScopedVariables_;
    std::set<std::string> playerScopedVariables_;
    std::set<std::string> readOnlyVariables_;
    std::size_t activeActorSpriteIndex_ = static_cast<std::size_t>(-1);
    bool actorScriptRunning_ = false;
    bool activeActorStateErasePending_ = false;
    std::uint32_t randomSeed_ = 0x6d2b79f5u;
    std::vector<Handler> handlers_;
    std::vector<Instruction> startup_;
    std::map<std::int32_t, std::int32_t> actorStrengths_;
    std::map<std::int32_t, std::string> quotes_;
    std::string message_;
    std::string betaName_;
    std::size_t unsupportedCommandCount_ = 0;
    bool startupRun_ = false;
    std::uint32_t messageSerial_ = 0;
    Duke3DConStartupSettings startupSettings_{};
    std::int32_t gravity_ = 176;
};
