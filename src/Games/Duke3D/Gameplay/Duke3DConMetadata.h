#pragma once

#include "Duke3DDataFile.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <set>
#include <sstream>
#include <string>
#include <vector>

class Duke3DConMetadata final
{
public:
    struct Level
    {
        std::int32_t volumeIndex = -1;
        std::int32_t levelIndex = -1;
        std::string mapName;
        std::string title;
        std::uint32_t parSeconds = 0;
        std::uint32_t designerSeconds = 0;
    };

    bool Load(const BuildGameImports &imports, std::string *error = nullptr)
    {
        Reset();
        imports_ = &imports;
        std::set<std::string> active;
        std::set<std::string> loaded;
        std::size_t totalBytes = 0;
        std::size_t fileCount = 0;
        const bool success =
            LoadFile("GAME.CON", active, loaded, totalBytes, fileCount, 0, error) &&
            LoadFile("DEFS.CON", active, loaded, totalBytes, fileCount, 0, error) &&
            LoadFile("USER.CON", active, loaded, totalBytes, fileCount, 0, error);
        imports_ = nullptr;
        if (success && error) error->clear();
        return success;
    }

    bool LoadFromText(const std::string &source, std::string *error = nullptr)
    {
        Reset();
        if (source.size() > MaximumSourceSize)
        {
            if (error) *error = "CON metadata exceeds the 2 MiB source limit";
            return false;
        }
        const bool success = ParseText(source, nullptr, nullptr, nullptr, nullptr, 0, error);
        if (success && error) error->clear();
        return success;
    }

    const std::array<std::string, 4> &GetVolumeNames() const noexcept
    {
        return volumeNames_;
    }

    const std::array<std::string, 4> &GetSkillNames() const noexcept
    {
        return skillNames_;
    }

    const std::vector<Level> &GetLevels() const noexcept
    {
        return levels_;
    }

    const std::string &GetTitleMusicTrack() const noexcept
    {
        return environmentTracks_[0];
    }

    const std::string &GetEndMusicTrack() const noexcept
    {
        return environmentTracks_[1];
    }

    bool GetMusicTrack(std::int32_t volumeIndex, std::int32_t levelIndex,
                       std::string &track) const
    {
        track.clear();
        if (volumeIndex < 0 || volumeIndex >= static_cast<std::int32_t>(musicTracks_.size()) ||
            levelIndex < 0 || levelIndex >= static_cast<std::int32_t>(MaximumMusicSlots))
            return false;
        track = musicTracks_[static_cast<std::size_t>(volumeIndex)]
                             [static_cast<std::size_t>(levelIndex)];
        return !track.empty();
    }

private:
    static constexpr std::size_t MaximumSourceSize = 2u * 1024u * 1024u;
    static constexpr std::size_t MaximumFileSize = 512u * 1024u;
    static constexpr std::size_t MaximumFiles = 64;
    static constexpr std::size_t MaximumIncludeDepth = 16;
    static constexpr std::size_t MaximumLevels = 128;
    static constexpr std::size_t MaximumMusicSlots = 11;

    static std::string Uppercase(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
        return value;
    }

    static std::string Trim(std::string value)
    {
        const auto first = std::find_if_not(value.begin(), value.end(),
            [](unsigned char ch) { return std::isspace(ch) != 0; });
        const auto last = std::find_if_not(value.rbegin(), value.rend(),
            [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
        if (first >= last) return {};
        value = std::string(first, last);
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
            value = value.substr(1, value.size() - 2);
        return value;
    }

    static bool IsSafeBasename(const std::string &name)
    {
        if (name.empty() || name.size() > 64 ||
            name.find('/') != std::string::npos ||
            name.find('\\') != std::string::npos ||
            name == "." || name == "..")
            return false;
        for (unsigned char ch : name)
            if (!std::isalnum(ch) && ch != '_' && ch != '-' && ch != '.')
                return false;
        return true;
    }

    static bool IsSafeMusicFilename(const std::string &name)
    {
        return IsSafeBasename(name) &&
            Uppercase(std::filesystem::path(name).extension().string()) == ".MID";
    }

    static std::uint32_t ParseClock(const std::string &value)
    {
        const std::size_t separator = value.find(':');
        if (separator == std::string::npos ||
            value.find(':', separator + 1) != std::string::npos)
            return 0;
        const std::string minutesText = value.substr(0, separator);
        const std::string secondsText = value.substr(separator + 1);
        const auto isDigits = [](const std::string &text)
        {
            return std::all_of(text.begin(), text.end(),
                [](unsigned char ch) { return std::isdigit(ch) != 0; });
        };
        if (minutesText.empty() || minutesText.size() > 2 ||
            secondsText.size() != 2 || !isDigits(minutesText) || !isDigits(secondsText))
            return 0;
        try
        {
            const unsigned long minutes = std::stoul(minutesText);
            const unsigned long seconds = std::stoul(secondsText);
            if (minutes > 99 || seconds >= 60)
                return 0;
            return static_cast<std::uint32_t>(minutes * 60u + seconds);
        } catch (...)
        {
            return 0;
        }
    }

    static std::string StripComments(const std::string &line, bool &inBlockComment)
    {
        std::string result;
        result.reserve(line.size());
        for (std::size_t index = 0; index < line.size();)
        {
            if (inBlockComment)
            {
                const std::size_t end = line.find("*/", index);
                if (end == std::string::npos)
                    return result;
                index = end + 2;
                inBlockComment = false;
                continue;
            }
            if (line.compare(index, 2, "/*") == 0)
            {
                inBlockComment = true;
                index += 2;
                continue;
            }
            if (line.compare(index, 2, "//") == 0 || line[index] == '#')
                break;
            result.push_back(line[index++]);
        }
        return result;
    }

    void Reset()
    {
        imports_ = nullptr;
        volumeNames_.fill({});
        skillNames_.fill({});
        environmentTracks_.fill({});
        for (auto &volume : musicTracks_)
            volume.fill({});
        levels_.clear();
    }

    void AddMusicTrack(std::int32_t volume, const std::string &track,
                       std::size_t &slot)
    {
        if (volume == 0)
        {
            if (slot < environmentTracks_.size() && IsSafeMusicFilename(track))
                environmentTracks_[slot] = track;
        } else if (volume >= 1 && volume <= 4)
        {
            const std::size_t index = static_cast<std::size_t>(volume - 1);
            if (slot < MaximumMusicSlots && IsSafeMusicFilename(track))
                musicTracks_[index][slot] = track;
        }
        ++slot;
    }

    bool ParseText(const std::string &source,
                   std::set<std::string> *active,
                   std::set<std::string> *loaded,
                   std::size_t *totalBytes,
                   std::size_t *fileCount,
                   std::size_t depth,
                   std::string *error)
    {
        if (source.size() > MaximumFileSize)
        {
            if (error) *error = "a CON metadata file exceeds 512 KiB";
            return false;
        }
        std::istringstream input(source);
        std::string originalLine;
        bool inBlockComment = false;
        std::int32_t continuingMusicVolume = -1;
        std::size_t continuingMusicSlot = 0;

        while (std::getline(input, originalLine))
        {
            const bool indented = !originalLine.empty() &&
                std::isspace(static_cast<unsigned char>(originalLine.front())) != 0;
            const std::string line = StripComments(originalLine, inBlockComment);
            const std::string trimmed = Trim(line);
            if (trimmed.empty())
                continue;

            if (continuingMusicVolume >= 0 && indented)
            {
                std::istringstream continuation(trimmed);
                std::vector<std::string> tracks;
                std::string track;
                bool validContinuation = true;
                while (continuation >> track)
                {
                    if (!IsSafeMusicFilename(track))
                    {
                        validContinuation = false;
                        break;
                    }
                    tracks.push_back(track);
                }
                if (validContinuation && !tracks.empty())
                {
                    for (const std::string &entry : tracks)
                        AddMusicTrack(continuingMusicVolume, entry, continuingMusicSlot);
                    continue;
                }
            }
            continuingMusicVolume = -1;

            std::istringstream row(trimmed);
            std::string command;
            if (!(row >> command))
                continue;
            command = Uppercase(command);

            if (command == "INCLUDE")
            {
                std::string includeName;
                if (row >> includeName && active && loaded && totalBytes && fileCount)
                {
                    includeName = Trim(std::move(includeName));
                    if (IsSafeBasename(includeName) &&
                        !LoadFile(includeName, *active, *loaded, *totalBytes,
                                  *fileCount, depth + 1, error))
                        return false;
                }
                continue;
            }

            if (command == "DEFINEVOLUMENAME" || command == "DEFINESKILLNAME")
            {
                std::int32_t index = -1;
                if (!(row >> index) || index < 0 || index >= 4)
                    continue;
                std::string label;
                std::getline(row, label);
                label = Trim(std::move(label));
                if (label.empty() || label.size() > 64)
                    continue;
                auto &names = command == "DEFINEVOLUMENAME" ? volumeNames_ : skillNames_;
                names[static_cast<std::size_t>(index)] = std::move(label);
                continue;
            }

            if (command == "DEFINELEVELNAME")
            {
                Level level;
                std::string parTime;
                std::string designerTime;
                if (!(row >> level.volumeIndex >> level.levelIndex >> level.mapName >>
                      parTime >> designerTime))
                    continue;
                if (level.volumeIndex < 0 || level.volumeIndex >= 4 ||
                    level.levelIndex < 0 ||
                    level.levelIndex >= static_cast<std::int32_t>(MaximumMusicSlots) ||
                    !IsSafeBasename(level.mapName) || level.mapName.size() > 13)
                    continue;
                level.mapName = Uppercase(std::move(level.mapName));
                level.parSeconds = ParseClock(parTime);
                level.designerSeconds = ParseClock(designerTime);
                std::string title;
                std::getline(row, title);
                level.title = Trim(std::move(title));
                if (level.title.empty() || level.title.size() > 64)
                    continue;
                const auto existing = std::find_if(levels_.begin(), levels_.end(),
                    [&level](const Level &entry) { return entry.mapName == level.mapName; });
                if (existing != levels_.end())
                    *existing = std::move(level);
                else if (levels_.size() < MaximumLevels)
                    levels_.push_back(std::move(level));
                continue;
            }

            if (command == "MUSIC")
            {
                std::int32_t volume = -1;
                if (!(row >> volume) || volume < 0 || volume > 4)
                    continue;
                std::size_t slot = 0;
                std::string track;
                while (row >> track)
                    AddMusicTrack(volume, track, slot);
                continuingMusicVolume = volume;
                continuingMusicSlot = slot;
            }
        }
        return true;
    }

    bool LoadFile(const std::string &name, std::set<std::string> &active,
                  std::set<std::string> &loaded, std::size_t &totalBytes,
                  std::size_t &fileCount, std::size_t depth, std::string *error)
    {
        const std::string key = Uppercase(name);
        if (loaded.find(key) != loaded.end() || active.find(key) != active.end())
            return true;
        if (depth > MaximumIncludeDepth || fileCount >= MaximumFiles)
        {
            if (error) *error = "CON metadata include depth or file-count limit exceeded";
            return false;
        }

        std::string source;
        if (!imports_ || !Duke3DReadTextFile(*imports_, name.c_str(), source))
        {
            const std::string uppercaseName = Uppercase(name);
            if (!imports_ || uppercaseName == name ||
                !Duke3DReadTextFile(*imports_, uppercaseName.c_str(), source))
                return true;
        }
        if (source.size() > MaximumFileSize ||
            totalBytes > MaximumSourceSize - source.size())
        {
            if (error) *error = "CON metadata total source-size limit exceeded";
            return false;
        }

        totalBytes += source.size();
        ++fileCount;
        active.insert(key);
        const bool success = ParseText(source, &active, &loaded,
                                        &totalBytes, &fileCount, depth, error);
        active.erase(key);
        if (success) loaded.insert(key);
        return success;
    }

    const BuildGameImports *imports_ = nullptr;
    std::array<std::string, 4> volumeNames_{};
    std::array<std::string, 4> skillNames_{};
    std::array<std::string, 2> environmentTracks_{};
    std::array<std::array<std::string, MaximumMusicSlots>, 4> musicTracks_{};
    std::vector<Level> levels_;
};
