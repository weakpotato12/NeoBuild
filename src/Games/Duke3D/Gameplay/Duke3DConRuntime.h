#pragma once

#include <SDK/BuildGame.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

class Duke3DActorSystem;
class Duke3DPlayerController;
class Duke3DWorldInteraction;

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
                  double playerDistance);
    void TriggerActorKilled();
    void TriggerPickupCollected();
    void FixedUpdate();

    const std::map<std::string, std::int32_t> &GetVariables() const noexcept;
    std::size_t GetUnsupportedCommandCount() const noexcept;
    const std::string &GetMessage() const noexcept;
    std::uint32_t GetMessageSerial() const noexcept { return messageSerial_; }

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
        Conditional,
        SetVariable,
        AddVariable,
        SetVariableFromVariable,
        AddVariableFromVariable,
        AddHealth,
        AddPlayerHealth,
        Message,
        CallState
    };

    enum class Comparison : std::uint8_t
    {
        Always,
        Equal,
        NotEqual,
        Less,
        Greater
    };

    enum class NativeCondition : std::uint8_t
    {
        None,
        PlayerDistanceLess,
        PlayerDistanceGreater
    };

    struct ActorContext
    {
        std::size_t spriteIndex = 0;
        std::int32_t tile = -1;
        double playerDistance = 0.0;
    };

    struct Instruction
    {
        Operation operation = Operation::NoOp;
        Comparison comparison = Comparison::Always;
        NativeCondition nativeCondition = NativeCondition::None;
        std::string name;
        std::string conditionName;
        std::string sourceVariable;
        std::string compareVariableName;
        std::string text;
        std::int32_t value = 0;
        std::int32_t compareValue = 0;
        bool compareVariable = false;
        bool conditionSupported = false;
        std::vector<Instruction> body;
        std::vector<Instruction> alternative;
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
    std::map<std::string, std::int32_t> variables_;
    std::map<std::string, std::int32_t> constants_;
    std::map<std::string, std::vector<Instruction>> states_;
    std::map<std::int32_t, std::vector<Instruction>> actorScripts_;
    std::vector<Handler> handlers_;
    std::vector<Instruction> startup_;
    std::map<std::int32_t, std::int32_t> actorStrengths_;
    std::map<std::int32_t, std::string> quotes_;
    std::string message_;
    std::size_t unsupportedCommandCount_ = 0;
    bool startupRun_ = false;
    std::uint32_t messageSerial_ = 0;
};
