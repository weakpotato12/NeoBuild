#pragma once

#include <Resources/BuildFileSystem.h>
#include <SDK/BuildGame.h>

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

// Game definitions are optional text files. They may be loose files beside the
// game data or entries inside the mounted group archive.
inline bool Duke3DReadTextFile(const BuildGameImports &imports,
                               const char *fileName,
                               std::string &contents)
{
    if (!imports.fileSystem || !fileName) return false;

    std::vector<std::uint8_t> bytes;
    if (!imports.fileSystem->ReadFile(fileName, bytes) &&
        !imports.fileSystem->ReadGroupEntry(fileName, bytes))
        return false;

    contents.assign(bytes.begin(), bytes.end());
    return true;
}

inline bool Duke3DParseInteger(const std::string &text, std::int32_t &value)
{
    if (text.empty()) return false;

    std::size_t position = 0;
    bool negative = false;
    if (text[position] == '+' || text[position] == '-')
    {
        negative = text[position] == '-';
        if (++position == text.size()) return false;
    }

    unsigned int base = 10;
    if (position + 1 < text.size() && text[position] == '0')
    {
        const char prefix = text[position + 1];
        if (prefix == 'x' || prefix == 'X')
        {
            base = 16;
            position += 2;
        } else
            base = 8;
    }

    if (position == text.size()) return false;
    std::uint64_t magnitude = 0;
    const std::uint64_t limit = negative
        ? static_cast<std::uint64_t>(INT32_MAX) + 1u
        : static_cast<std::uint64_t>(INT32_MAX);
    for (; position < text.size(); ++position)
    {
        const unsigned char character =
            static_cast<unsigned char>(text[position]);
        unsigned int digit = 0;
        if (character >= '0' && character <= '9')
            digit = character - '0';
        else if (base == 16 && character >= 'a' && character <= 'f')
            digit = 10u + character - 'a';
        else if (base == 16 && character >= 'A' && character <= 'F')
            digit = 10u + character - 'A';
        else
            return false;
        if (digit >= base || magnitude > (limit - digit) / base)
            return false;
        magnitude = magnitude * base + digit;
    }

    if (negative)
    {
        if (magnitude == static_cast<std::uint64_t>(INT32_MAX) + 1u)
            value = INT32_MIN;
        else
            value = static_cast<std::int32_t>(-static_cast<std::int64_t>(magnitude));
    } else
        value = static_cast<std::int32_t>(magnitude);
    return true;
}
