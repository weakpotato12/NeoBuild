#include "Duke3DConRuntime.h"

#include "Duke3DActorSystem.h"
#include "Duke3DDataFile.h"
#include "Duke3DPlayerController.h"
#include "Duke3DWorldInteraction.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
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
constexpr std::size_t MaximumNesting = 8;
constexpr std::size_t MaximumExecutionSteps = 2048;
constexpr std::size_t MaximumMessageLength = 160;

struct Token
{
    std::string value;
    std::size_t line = 0;
    bool quoted = false;
};

using TokenLines = std::vector<std::vector<Token>>;

std::string Lowercase(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character)
    {
        return static_cast<char>(std::tolower(character));
    });
    return value;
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
        "lotsofcolour", "spawn", "debris", "guts", "shoot", "sound",
        "soundonce", "pkick", "getlastpal", "operate", "randomangle",
        "getv", "geth", "setactor", "setvarvar", "addvarvar",
        "ifaction", "ifactioncount", "ifactor", "ifai", "ifangdif",
        "ifcansee", "ifcanseetarget", "ifcount", "ifgapzl", "ifhitweapon",
        "ifinouterspace", "ifinwater", "ifmove", "ifnotmoving", "ifp",
        "ifpdistl", "ifpdistg", "ifpinventory", "ifphealthl",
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
        "nullop", "sizeto", "ifspawnedby", "ifgotweaponce", "ifhitspace",
        "ifactornotstayput", "ifcanshoottarget", "ifspritepal", "ifnosounds",
        "ifmultiplayer", "ifonwater", "ifdead", "ifceilingdistl",
        "ifawayfromwall", "ifinrange", "ifpdistg", "ifpdistl", "ifpinventory",
        "addphealth", "addweapon", "addkills", "addstrength", "tossweapon",
        "money", "endofgame", "respawnhitag", "count", "palfrom", "stopsound",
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
    if (depth > MaximumNesting || fileCount >= 32)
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
    variables_.clear();
    constants_.clear();
    states_.clear();
    handlers_.clear();
    startup_.clear();
    actorStrengths_.clear();
    quotes_.clear();
    message_.clear();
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
    constants_["no"] = 0;
    constants_["yes"] = 1;

    TokenLines lines;
    if (!Lex(source, lines, error)) return false;
    std::size_t instructionCount = 0;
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
        return operation == "ifvare" || operation == "ifvarn" ||
               operation == "ifvarl" || operation == "ifvarg" ||
               operation == "ifvarvare" || operation == "ifvarvarn" ||
               operation == "ifvarvarl" || operation == "ifvarvarg";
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
    std::function<bool(const std::vector<Token> &, std::size_t, std::size_t &,
                       std::vector<Instruction> &, std::size_t)> parseStatement;

    parseBody = [&](std::size_t &lineIndex,
                    std::vector<Instruction> &destination,
                    const std::string &terminator,
                    std::size_t depth)
    {
        while (lineIndex < lines.size())
        {
            const std::vector<Token> &tokens = lines[lineIndex];
            const std::string operation = Lowercase(tokens.front().value);
            if (operation == terminator)
            {
                if (tokens.size() != 1)
                    return fail(tokens.front(), terminator + " takes no arguments");
                if (terminator == "}")
                    ++lineIndex;
                return true;
            }
            if (operation == "}" || operation == "ends" || operation == "enda")
                return fail(tokens.front(), "unexpected block terminator");
            if (operation == "else" || operation == "{")
                return fail(tokens.front(), "unexpected " + operation);

            if (!parseStatement(tokens, 0, lineIndex, destination, depth))
                return false;
        }

        if (terminator == "}")
        {
            if (error)
            {
                const std::size_t lastLine = lines.empty() ? 1 : lines.back().front().line;
                *error = "line " + std::to_string(lastLine) +
                         ": unterminated CON conditional block";
            }
            return false;
        }
        return true;
    };

    parseBranch = [&](std::size_t &lineIndex,
                      std::vector<Instruction> &destination,
                      std::size_t depth)
    {
        if (lineIndex >= lines.size())
        {
            if (error) *error = "CON conditional has no following statement";
            return false;
        }

        const std::vector<Token> &tokens = lines[lineIndex];
        const std::string operation = Lowercase(tokens.front().value);
        if (operation == "else")
            return true;
        if (operation == "{")
        {
            if (tokens.size() != 1)
                return fail(tokens.front(), "opening brace must be a separate token");
            if (depth >= MaximumNesting)
                return fail(tokens.front(), "conditional nesting limit exceeded");
            ++lineIndex;
            return parseBody(lineIndex, destination, "}", depth + 1);
        }
        if (operation == "}" || operation == "ends" || operation == "enda")
            return fail(tokens.front(), "conditional has no following statement");

        return parseStatement(tokens, 0, lineIndex, destination, depth);
    };

    parseStatement = [&](const std::vector<Token> &tokens,
                         std::size_t commandIndex,
                         std::size_t &lineIndex,
                         std::vector<Instruction> &destination,
                         std::size_t depth)
    {
        if (commandIndex >= tokens.size())
            return fail(tokens.front(), "missing CON command");
        if (depth >= MaximumNesting)
            return fail(tokens[commandIndex], "conditional nesting limit exceeded");

        const Token &commandToken = tokens[commandIndex];
        const std::string operation = Lowercase(commandToken.value);
        const std::size_t remaining = tokens.size() - commandIndex;

        if (operation == "else")
        {
            if (remaining > 1)
            {
                if (tokens[commandIndex + 1].value == "{")
                {
                    if (remaining != 2)
                        return fail(commandToken, "unexpected tokens after else brace");
                    ++lineIndex;
                    if (depth + 1 >= MaximumNesting)
                        return fail(commandToken, "conditional nesting limit exceeded");
                    return parseBody(lineIndex, destination, "}", depth + 1);
                }
                return parseStatement(tokens, commandIndex + 1, lineIndex,
                                      destination, depth + 1);
            }

            ++lineIndex;
            return parseBranch(lineIndex, destination, depth + 1);
        }

        if (operation == "{" || operation == "}" ||
            operation == "ends" || operation == "enda")
            return fail(commandToken, "unexpected " + operation);

        if (operation.size() > 2 && operation.compare(0, 2, "if") == 0)
        {
            Instruction conditional;
            conditional.operation = Operation::Conditional;
            conditional.conditionSupported = isVariableCondition(operation);
            const bool opensBlock = tokens.back().value == "{";

            if (conditional.conditionSupported)
            {
                const std::size_t expected = commandIndex + 3 + (opensBlock ? 1 : 0);
                if (tokens.size() != expected ||
                    !IsName(tokens[commandIndex + 1].value))
                    return fail(commandToken, "invalid variable condition");

                conditional.conditionName = Lowercase(tokens[commandIndex + 1].value);
                const std::string compareOperation = operation;
                const bool comparesVariables =
                    compareOperation == "ifvarvare" ||
                    compareOperation == "ifvarvarn" ||
                    compareOperation == "ifvarvarl" ||
                    compareOperation == "ifvarvarg";

                conditional.comparison =
                    compareOperation == "ifvare" || compareOperation == "ifvarvare"
                        ? Comparison::Equal
                        : compareOperation == "ifvarn" || compareOperation == "ifvarvarn"
                            ? Comparison::NotEqual
                            : compareOperation == "ifvarl" || compareOperation == "ifvarvarl"
                                ? Comparison::Less : Comparison::Greater;

                if (comparesVariables)
                {
                    if (!IsName(tokens[commandIndex + 2].value))
                        return fail(commandToken, "invalid comparison gamevar");
                    conditional.compareVariable = true;
                    conditional.compareVariableName =
                        Lowercase(tokens[commandIndex + 2].value);
                } else if (!parseValue(tokens[commandIndex + 2],
                                       conditional.compareValue))
                {
                    return fail(commandToken, "invalid comparison value");
                }
            } else
            {
                ++unsupportedCommandCount_;
                if (opensBlock && remaining < 2)
                    return fail(commandToken, "unsupported condition is missing its operands");
            }

            ++lineIndex;
            if (opensBlock)
            {
                if (depth + 1 >= MaximumNesting)
                    return fail(commandToken, "conditional nesting limit exceeded");
                if (!parseBody(lineIndex, conditional.body, "}", depth + 1))
                    return false;
            } else if (!parseBranch(lineIndex, conditional.body, depth + 1))
            {
                return false;
            }

            if (lineIndex < lines.size() &&
                Lowercase(lines[lineIndex].front().value) == "else")
            {
                const std::vector<Token> &elseTokens = lines[lineIndex];
                if (elseTokens.size() > 1)
                {
                    if (elseTokens[1].value == "{")
                    {
                        if (elseTokens.size() != 2)
                            return fail(elseTokens.front(), "unexpected tokens after else brace");
                        ++lineIndex;
                        if (depth + 1 >= MaximumNesting)
                            return fail(elseTokens.front(), "conditional nesting limit exceeded");
                        if (!parseBody(lineIndex, conditional.alternative, "}", depth + 1))
                            return false;
                    } else if (!parseStatement(elseTokens, 1, lineIndex,
                                               conditional.alternative, depth + 1))
                    {
                        return false;
                    }
                } else
                {
                    ++lineIndex;
                    if (!parseBranch(lineIndex, conditional.alternative, depth + 1))
                        return false;
                }
            }

            return appendInstruction(commandToken, destination,
                                     std::move(conditional));
        }

        Instruction instruction;
        if ((operation == "setvarvar" || operation == "addvarvar") &&
            remaining == 3 && IsName(tokens[commandIndex + 1].value) &&
            IsName(tokens[commandIndex + 2].value))
        {
            instruction.operation = operation == "setvarvar"
                ? Operation::SetVariableFromVariable
                : Operation::AddVariableFromVariable;
            instruction.name = Lowercase(tokens[commandIndex + 1].value);
            instruction.sourceVariable = Lowercase(tokens[commandIndex + 2].value);
        } else if ((operation == "setvar" || operation == "addvar") &&
                   remaining == 3 && IsName(tokens[commandIndex + 1].value) &&
                   parseValue(tokens[commandIndex + 2], instruction.value))
        {
            instruction.operation = operation == "setvar"
                ? Operation::SetVariable : Operation::AddVariable;
            instruction.name = Lowercase(tokens[commandIndex + 1].value);
        } else if (operation == "quote" && remaining == 2)
        {
            instruction.operation = Operation::Message;
            std::int32_t quoteId = 0;
            const auto quote = parseValue(tokens[commandIndex + 1], quoteId)
                ? quotes_.find(quoteId) : quotes_.end();
            instruction.text = quote == quotes_.end()
                ? tokens[commandIndex + 1].value : quote->second;
        } else if (operation == "addhealth" && remaining == 2 &&
                   parseValue(tokens[commandIndex + 1], instruction.value))
        {
            instruction.operation = Operation::AddHealth;
        } else if (operation == "state" && remaining >= 2 &&
                   IsName(tokens[commandIndex + 1].value))
        {
            instruction.operation = Operation::CallState;
            instruction.name = Lowercase(tokens[commandIndex + 1].value);
        } else if (IsRecognizedConControl(operation))
        {
            ++lineIndex;
            return true;
        } else
        {
            ++unsupportedCommandCount_;
            instruction.operation = Operation::NoOp;
        }

        ++lineIndex;
        return appendInstruction(commandToken, destination, std::move(instruction));
    };

    std::size_t lineIndex = 0;
    while (lineIndex < lines.size())
    {
        const std::vector<Token> &tokens = lines[lineIndex];
        const std::string command = Lowercase(tokens.front().value);

        if (command == "define" && tokens.size() == 3)
        {
            std::int32_t value = 0;
            if (!parseValue(tokens[2], value) || !IsName(tokens[1].value) ||
                (constants_.find(Lowercase(tokens[1].value)) == constants_.end() &&
                 constants_.size() >= MaximumDefinitions))
                return fail(tokens.front(), "invalid or excessive define declaration");
            constants_[Lowercase(tokens[1].value)] = value;
        } else if (command == "gamevar" && (tokens.size() == 3 || tokens.size() == 4))
        {
            std::int32_t value = 0;
            std::int32_t flags = 0;
            if (!IsName(tokens[1].value) || !parseValue(tokens[2], value) ||
                (tokens.size() == 4 && !parseValue(tokens[3], flags)) ||
                (variables_.find(Lowercase(tokens[1].value)) == variables_.end() &&
                 variables_.size() >= MaximumVariables))
                return fail(tokens.front(), "invalid or excessive gamevar declaration");
            variables_[Lowercase(tokens[1].value)] = value;
        } else if (command == "definequote" && tokens.size() >= 3)
        {
            std::int32_t id = 0;
            if (!parseValue(tokens[1], id) || quotes_.size() >= MaximumDefinitions)
                return fail(tokens.front(), "invalid or excessive definequote declaration");
            std::string quote;
            for (std::size_t tokenIndex = 2; tokenIndex < tokens.size(); ++tokenIndex)
            {
                if (!quote.empty()) quote.push_back(' ');
                quote += tokens[tokenIndex].value;
            }
            if (quote.size() > MaximumMessageLength)
                return fail(tokens.front(), "quote exceeds the message limit");
            quotes_[id] = std::move(quote);
        } else if (command == "actor" && tokens.size() >= 2)
        {
            std::int32_t tile = 0;
            std::int32_t strength = 0;
            if (!parseValue(tokens[1], tile) || tile < 0 || tile > INT16_MAX ||
                (tokens.size() >= 3 && (!parseValue(tokens[2], strength) ||
                                        strength < -1000000 || strength > 1000000)))
                return fail(tokens.front(), "actor tile or strength is invalid");
            bool ended = false;
            for (++lineIndex; lineIndex < lines.size(); ++lineIndex)
            {
                const auto &actorLine = lines[lineIndex];
                const std::string actorCommand = Lowercase(actorLine.front().value);
                if (actorCommand == "enda")
                {
                    if (actorLine.size() != 1)
                        return fail(actorLine.front(), "enda takes no arguments");
                    ended = true;
                    break;
                }
                if (actorCommand == "strength")
                {
                    if (actorLine.size() != 2 || !parseValue(actorLine[1], strength) ||
                            strength < -1000000 || strength > 1000000)
                        return fail(actorLine.front(), "actor strength is invalid");
                }
            }
            if (!ended) return fail(tokens.front(), "actor block is missing enda");
            if (strength > 0) actorStrengths_[tile] = strength;
        } else if (command == "useractor")
        {
            if (std::find_if(tokens.begin(), tokens.end(), [](const Token &token)
                             {
                                 return Lowercase(token.value) == "enda";
                             }) == tokens.end())
            {
                bool ended = false;
                for (++lineIndex; lineIndex < lines.size(); ++lineIndex)
                {
                    const std::string &bodyCommand =
                        Lowercase(lines[lineIndex].front().value);
                    if (bodyCommand == "enda")
                    {
                        if (lines[lineIndex].size() != 1)
                            return fail(lines[lineIndex].front(), "enda takes no arguments");
                        ended = true;
                        break;
                    }
                }
                if (!ended) return fail(tokens.front(), "useractor block is missing enda");
            }
        } else if (command == "state" && tokens.size() >= 2 && IsName(tokens[1].value))
        {
            const std::string name = Lowercase(tokens[1].value);
            std::vector<Instruction> body;
            ++lineIndex;
            if (!parseBody(lineIndex, body, "ends", 0))
                return fail(tokens.front(), "state block is missing ends");
            if (lineIndex >= lines.size())
                return fail(tokens.front(), "state block is missing ends");
            states_[name] = std::move(body);
        } else if ((command == "gamestartup" && tokens.size() == 1) ||
                   (command == "onevent" && tokens.size() == 2))
        {
            Event event = Event::Startup;
            if (command == "onevent")
            {
                const std::string eventName = Lowercase(tokens[1].value);
                if (eventName == "event_init" || eventName == "0") event = Event::MapStart;
                else if (eventName == "event_game" || eventName == "1") event = Event::Tick;
                else if (eventName == "event_kill" || eventName == "2") event = Event::ActorKilled;
                else if (eventName == "event_pickup" || eventName == "3") event = Event::PickupCollected;
                else
                {
                    ++unsupportedCommandCount_;
                    bool ended = false;
                    for (++lineIndex; lineIndex < lines.size(); ++lineIndex)
                        if (Lowercase(lines[lineIndex].front().value) == "enda")
                        {
                            ended = true;
                            break;
                        }
                    if (!ended) return fail(tokens.front(), "event block is missing enda");
                    ++lineIndex;
                    continue;
                }
            }

            std::vector<Instruction> body;
            ++lineIndex;
            if (!parseBody(lineIndex, body, "enda", 0))
                return fail(tokens.front(), "event block is missing enda");
            if (lineIndex >= lines.size())
                return fail(tokens.front(), "event block is missing enda");
            if (event == Event::Startup)
            {
                if (!startup_.empty())
                    return fail(tokens.front(), "only one gamestartup block is supported");
                startup_ = std::move(body);
            } else
            {
                if (handlers_.size() >= MaximumHandlers)
                    return fail(tokens.front(), "too many event handlers");
                handlers_.push_back({ event, std::move(body) });
            }
        } else
        {
            ++unsupportedCommandCount_;
        }
        ++lineIndex;
    }

    if (variables_.size() > MaximumVariables || actorStrengths_.size() > MaximumDefinitions)
    {
        if (error) *error = "CON definition table limit exceeded";
        return false;
    }
    if (actors_)
    {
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
    return Run(instructions, depth, executionSteps);
}

bool Duke3DConRuntime::Run(const std::vector<Instruction> &instructions,
                           std::size_t depth,
                           std::size_t &executionSteps)
{
    if (depth >= MaximumNesting) return false;
    for (const Instruction &instruction : instructions)
    {
        if (++executionSteps > MaximumExecutionSteps) return false;

        if (instruction.operation == Operation::Conditional)
        {
            if (!instruction.conditionSupported)
                continue;

            bool condition = false;
            {
                const auto variable = variables_.find(instruction.conditionName);
                const std::int32_t value =
                    variable == variables_.end() ? 0 : variable->second;
                std::int32_t compareValue = instruction.compareValue;
                if (instruction.compareVariable)
                {
                    const auto compareVariable =
                        variables_.find(instruction.compareVariableName);
                    compareValue = compareVariable == variables_.end()
                        ? 0 : compareVariable->second;
                }

                switch (instruction.comparison)
                {
                case Comparison::Equal: condition = value == compareValue; break;
                case Comparison::NotEqual: condition = value != compareValue; break;
                case Comparison::Less: condition = value < compareValue; break;
                case Comparison::Greater: condition = value > compareValue; break;
                case Comparison::Always: condition = false; break;
                }
            }

            const std::vector<Instruction> &branch =
                condition ? instruction.body : instruction.alternative;
            if (!Run(branch, depth + 1, executionSteps)) return false;
            continue;
        }

        switch (instruction.operation)
        {
        case Operation::NoOp:
            break;
        case Operation::Conditional:
            break;
        case Operation::SetVariable:
            if (variables_.find(instruction.name) == variables_.end() &&
                variables_.size() >= MaximumVariables)
                return false;
            variables_[instruction.name] = instruction.value;
            break;
        case Operation::AddVariable:
        {
            if (variables_.find(instruction.name) == variables_.end() &&
                variables_.size() >= MaximumVariables)
                return false;
            std::int32_t &value = variables_[instruction.name];
            const std::int64_t sum = static_cast<std::int64_t>(value) + instruction.value;
            value = static_cast<std::int32_t>(std::clamp<std::int64_t>(
                sum, INT32_MIN, INT32_MAX));
            break;
        }
        case Operation::SetVariableFromVariable:
        {
            const auto source = variables_.find(instruction.sourceVariable);
            const std::int32_t sourceValue =
                source == variables_.end() ? 0 : source->second;
            if (variables_.find(instruction.name) == variables_.end() &&
                variables_.size() >= MaximumVariables)
                return false;
            variables_[instruction.name] = sourceValue;
            break;
        }
        case Operation::AddVariableFromVariable:
        {
            const auto source = variables_.find(instruction.sourceVariable);
            const std::int32_t sourceValue =
                source == variables_.end() ? 0 : source->second;
            if (variables_.find(instruction.name) == variables_.end() &&
                variables_.size() >= MaximumVariables)
                return false;
            std::int32_t &value = variables_[instruction.name];
            const std::int64_t sum =
                static_cast<std::int64_t>(value) + sourceValue;
            value = static_cast<std::int32_t>(std::clamp<std::int64_t>(
                sum, INT32_MIN, INT32_MAX));
            break;
        }
        case Operation::AddHealth:
            if (player_) player_->Heal(std::max(0, instruction.value));
            break;
        case Operation::Message:
            SetMessage(instruction.text);
            break;
        case Operation::CallState:
        {
            const auto state = states_.find(instruction.name);
            if (state != states_.end() &&
                !Run(state->second, depth + 1, executionSteps))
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
