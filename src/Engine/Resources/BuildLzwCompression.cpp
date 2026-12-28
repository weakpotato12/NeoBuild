#include "BuildLzwCompression.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

static constexpr std::size_t BuildLzwHeaderSize = 4;
static constexpr std::size_t BuildLzwDictionaryCapacity = BuildLzwCompression::MaximumEncodedBlockSize;
static constexpr std::size_t BuildLzwHashCapacity = 1u << 15u;
static constexpr std::size_t BuildLzwMaximumCode = 1u << 15u;

static std::uint16_t BuildLzwReadU16(const std::uint8_t *data) noexcept
{
    return static_cast<std::uint16_t>(data[0]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[1]) << 8);
}

static void BuildLzwAppendU16(std::vector<std::uint8_t> &data, std::uint16_t value)
{
    data.push_back(static_cast<std::uint8_t>(value & 0xffu));
    data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xffu));
}

bool BuildLzwCompression::Compress(const std::vector<std::uint8_t> &source,
                                   std::vector<std::uint8_t> &destination)
{
    return EncodeBlock(source, destination, Format::Standard);
}

bool BuildLzwCompression::Compress(const std::vector<std::uint8_t> &source,
                                   std::vector<std::uint8_t> &destination,
                                   Format format)
{
    return EncodeBlock(source, destination, format);
}

bool BuildLzwCompression::EncodeBlock(const std::vector<std::uint8_t> &source,
                                      std::vector<std::uint8_t> &destination,
                                      Format format) const
{
    if (source.size() > BlockSize || source.size() > std::numeric_limits<std::uint16_t>::max())
        return false;
    if (format != Format::Standard && format != Format::Early)
        return false;

    struct DictionaryEntry
    {
        std::uint32_t key = 0;
        std::uint16_t code = 0;
    };
    std::array<DictionaryEntry, BuildLzwHashCapacity> dictionary{};
    std::vector<std::uint16_t> codes;
    codes.reserve(source.size());

    if (!source.empty())
    {
        std::size_t nextCode = 256;
        std::uint16_t prefix = source[0];
        for (std::size_t index = 1; index < source.size(); ++index)
        {
            const std::uint32_t key =
                (static_cast<std::uint32_t>(prefix) << 8u) | source[index];
            std::size_t slot = (key * 2654435761u) >> 17u;
            while (dictionary[slot].code != 0 && dictionary[slot].key != key)
                slot = (slot + 1u) & (BuildLzwHashCapacity - 1u);

            if (dictionary[slot].code != 0)
            {
                prefix = dictionary[slot].code;
                continue;
            }

            codes.push_back(prefix);
            if (nextCode < BuildLzwMaximumCode)
            {
                dictionary[slot].key = key;
                dictionary[slot].code = static_cast<std::uint16_t>(nextCode++);
            }
            prefix = source[index];
        }
        codes.push_back(prefix);
    }

    std::vector<std::uint8_t> compressed(BuildLzwHeaderSize, 0);
    std::size_t bitPosition = BuildLzwHeaderSize * 8u;
    std::size_t currentString = 256;
    unsigned int bitWidth = format == Format::Early ? 9u : 8u;
    std::size_t nextWidthAt = format == Format::Early ? 512u : 256u;
    for (std::uint16_t code : codes)
    {
        unsigned int codeWidth = bitWidth;
        if (format == Format::Standard)
        {
            const std::size_t lowerMask = (nextWidthAt >> 1u) - 1u;
            if ((code & lowerMask) > ((currentString - 1u) & lowerMask))
                --codeWidth;
        }

        for (unsigned int bit = 0; bit < codeWidth; ++bit)
        {
            const std::size_t byteIndex = bitPosition >> 3u;
            if (byteIndex == compressed.size())
                compressed.push_back(0);
            if ((code & (1u << bit)) != 0)
                compressed[byteIndex] |= static_cast<std::uint8_t>(1u << (bitPosition & 7u));
            ++bitPosition;
        }

        ++currentString;
        if (format == Format::Early ? currentString >= nextWidthAt : currentString > nextWidthAt)
        {
            if (bitWidth < 15u)
            {
                ++bitWidth;
                nextWidthAt <<= 1u;
            }
        }
    }

    if (!codes.empty())
        compressed.push_back(0);

    if (compressed.size() - BuildLzwHeaderSize >= source.size())
    {
        destination.clear();
        destination.reserve(BuildLzwHeaderSize + source.size());
        BuildLzwAppendU16(destination, static_cast<std::uint16_t>(source.size()));
        BuildLzwAppendU16(destination, 0);
        destination.insert(destination.end(), source.begin(), source.end());
        return true;
    }

    destination.clear();
    destination.reserve(compressed.size());
    BuildLzwAppendU16(destination, static_cast<std::uint16_t>(source.size()));
    BuildLzwAppendU16(destination, static_cast<std::uint16_t>(codes.size() + 256u));
    destination.insert(destination.end(),
                       compressed.begin() + static_cast<std::ptrdiff_t>(BuildLzwHeaderSize),
                       compressed.end());
    return true;
}

bool BuildLzwCompression::Decompress(const std::vector<std::uint8_t> &source,
                                     std::vector<std::uint8_t> &destination)
{
    return Decompress(source, destination, Format::Standard);
}

bool BuildLzwCompression::Decompress(const std::vector<std::uint8_t> &source,
                                     std::vector<std::uint8_t> &destination,
                                     Format format)
{
    destination.clear();
    return DecodeBlock(source.data(), source.size(), destination, format);
}

bool BuildLzwCompression::DecodeBlock(const std::uint8_t *source, std::size_t sourceSize,
                                      std::vector<std::uint8_t> &destination,
                                      Format format) const
{
    if (!source || sourceSize < BuildLzwHeaderSize)
        return false;
    if (format != Format::Standard && format != Format::Early)
        return false;

    const std::size_t uncompressedSize = BuildLzwReadU16(source);
    std::size_t stringCount = BuildLzwReadU16(source + 2);
    if (uncompressedSize > BlockSize)
        return false;

    destination.assign(uncompressedSize, 0);
    if (stringCount == 0)
    {
        const std::size_t copySize = std::min(uncompressedSize, sourceSize - BuildLzwHeaderSize);
        if (copySize != uncompressedSize) return false;
        if (copySize != 0)
            std::memcpy(destination.data(), source + BuildLzwHeaderSize, copySize);
        return true;
    }

    std::array<std::int16_t, BuildLzwDictionaryCapacity> firstCharacter{};
    std::array<std::int16_t, BuildLzwDictionaryCapacity> parentCode{};
    std::array<std::uint8_t, BuildLzwDictionaryCapacity> reverseStack{};
    for (std::size_t index = 0; index < 256; ++index)
    {
        firstCharacter[index] = static_cast<std::int16_t>(index);
        parentCode[index] = static_cast<std::int16_t>(index);
    }

    std::size_t currentString = 256;
    std::size_t bitPosition = 32;
    std::size_t outputPosition = 0;
    const bool early = format == Format::Early;
    unsigned int bitWidth = early ? 9 : 8;
    std::size_t nextWidthAt = early ? 512 : 256;
    stringCount = std::min(stringCount, BuildLzwDictionaryCapacity);

    const auto getBits = [source, sourceSize](std::size_t offset, unsigned int count,
                                               std::uint32_t &value) noexcept
    {
        if (sourceSize > std::numeric_limits<std::size_t>::max() / 8u)
            return false;
        const std::size_t totalBits = sourceSize * 8u;
        if (offset > totalBits || count > totalBits - offset)
            return false;

        value = 0;
        for (unsigned int bit = 0; bit < count; ++bit)
        {
            const std::size_t absoluteBit = offset + bit;
            const std::size_t byteIndex = absoluteBit >> 3u;
            if ((source[byteIndex] & (1u << (absoluteBit & 7u))) != 0)
                value |= (1u << bit);
        }
        return true;
    };

    while (currentString < stringCount && outputPosition < uncompressedSize)
    {
        std::uint32_t code = 0;
        if (!early)
        {
            const unsigned int narrowWidth = bitWidth - 1u;
            const std::uint32_t lowerMask =
                static_cast<std::uint32_t>((nextWidthAt >> 1u) - 1u);
            std::uint32_t narrowCode = 0;
            if (!getBits(bitPosition, narrowWidth, narrowCode))
                return false;
            if ((narrowCode & lowerMask) > ((currentString - 1u) & lowerMask))
            {
                code = narrowCode & lowerMask;
                bitPosition += narrowWidth;
            }
            else
            {
                if (!getBits(bitPosition, bitWidth, code))
                    return false;
                bitPosition += bitWidth;
                code &= static_cast<std::uint32_t>(nextWidthAt - 1u);
            }
        }
        else
        {
            if (!getBits(bitPosition, bitWidth, code))
                return false;
            bitPosition += bitWidth;
            code &= static_cast<std::uint32_t>(nextWidthAt - 1u);
        }

        parentCode[currentString] = static_cast<std::int16_t>(code);
        std::size_t stackSize = 0;
        std::size_t walk = static_cast<std::size_t>(code);
        std::size_t safety = 0;
        while (walk >= 256u && walk < currentString &&
               stackSize < reverseStack.size() && safety++ < BuildLzwDictionaryCapacity)
        {
            reverseStack[stackSize++] = static_cast<std::uint8_t>(firstCharacter[walk] & 0xff);
            const std::int16_t parent = parentCode[walk];
            if (parent < 0) return false;
            walk = static_cast<std::size_t>(parent);
        }

        // The original BUILD decoder substitutes zero for an invalid root code
        // and zero-fills any short output. Keep that on-disk behavior, while the
        // bounds above prevent malformed dictionary chains from reading memory.
        const std::uint8_t first = walk <= 255u ? static_cast<std::uint8_t>(walk) : 0;
        destination[outputPosition++] = first;
        while (stackSize != 0 && outputPosition < uncompressedSize)
            destination[outputPosition++] = reverseStack[--stackSize];

        firstCharacter[currentString - 1u] = static_cast<std::int16_t>(first);
        firstCharacter[currentString] = static_cast<std::int16_t>(first);
        ++currentString;
        if (early ? currentString >= nextWidthAt : currentString > nextWidthAt)
        {
            ++bitWidth;
            nextWidthAt <<= 1u;
            if (bitWidth > 15u) bitWidth = 15u;
        }
    }

    return true;
}

bool BuildLzwCompression::CompressRecords(const std::vector<std::uint8_t> &records,
                                          std::size_t recordSize,
                                          std::size_t recordCount,
                                          std::vector<std::uint8_t> &destination,
                                          Format format)
{
    destination.clear();
    if (recordSize == 0 || recordCount == 0)
        return records.empty();
    if (recordCount > std::numeric_limits<std::size_t>::max() / recordSize ||
        records.size() != recordSize * recordCount)
        return false;

    const std::size_t totalSize = records.size();
    if (recordSize > BlockSize)
    {
        recordSize = 1;
        recordCount = totalSize;
    }

    std::vector<std::uint8_t> delta(totalSize);
    std::copy_n(records.begin(), recordSize, delta.begin());
    for (std::size_t record = 1; record < recordCount; ++record)
    {
        const std::size_t offset = record * recordSize;
        const std::size_t previous = offset - recordSize;
        for (std::size_t byte = 0; byte < recordSize; ++byte)
            delta[offset + byte] = static_cast<std::uint8_t>(records[offset + byte] - records[previous + byte]);
    }

    const std::size_t recordsPerBlock = std::max<std::size_t>(1, BlockSize / recordSize);
    std::vector<std::uint8_t> encodedBlock;
    std::size_t firstRecord = 0;
    while (firstRecord < recordCount)
    {
        const std::size_t blockRecords = std::min(recordsPerBlock, recordCount - firstRecord);
        const std::size_t firstByte = firstRecord * recordSize;
        const std::size_t blockSize = blockRecords * recordSize;
        std::vector<std::uint8_t> block(
            delta.begin() + static_cast<std::ptrdiff_t>(firstByte),
            delta.begin() + static_cast<std::ptrdiff_t>(firstByte + blockSize));
        if (!Compress(block, encodedBlock, format) ||
            encodedBlock.size() > std::numeric_limits<std::uint16_t>::max())
        {
            destination.clear();
            return false;
        }
        BuildLzwAppendU16(destination, static_cast<std::uint16_t>(encodedBlock.size()));
        destination.insert(destination.end(), encodedBlock.begin(), encodedBlock.end());
        firstRecord += blockRecords;
    }
    return true;
}

bool BuildLzwCompression::DecompressRecords(const std::vector<std::uint8_t> &source,
                                            std::size_t recordSize,
                                            std::size_t recordCount,
                                            std::vector<std::uint8_t> &records,
                                            Format format) const
{
    records.clear();
    if (recordSize == 0 || recordCount == 0)
        return source.empty();
    if (recordCount > std::numeric_limits<std::size_t>::max() / recordSize)
        return false;

    const std::size_t totalSize = recordSize * recordCount;
    if (recordSize > BlockSize)
    {
        recordSize = 1;
        recordCount = totalSize;
    }

    std::vector<std::uint8_t> delta;
    delta.reserve(totalSize);
    std::size_t cursor = 0;
    while (delta.size() < totalSize)
    {
        if (source.size() - cursor < 2) return false;
        const std::size_t encodedSize = BuildLzwReadU16(source.data() + cursor);
        cursor += 2;
        if (encodedSize < BuildLzwHeaderSize || encodedSize > MaximumEncodedBlockSize ||
            encodedSize > source.size() - cursor)
            return false;

        std::vector<std::uint8_t> block;
        if (!DecodeBlock(source.data() + cursor, encodedSize, block, format)) return false;
        cursor += encodedSize;
        if (block.empty() || block.size() > totalSize - delta.size() ||
            block.size() % recordSize != 0)
            return false;
        delta.insert(delta.end(), block.begin(), block.end());
    }
    if (cursor != source.size()) return false;

    records.resize(totalSize);
    std::copy_n(delta.begin(), recordSize, records.begin());
    for (std::size_t record = 1; record < recordCount; ++record)
    {
        const std::size_t offset = record * recordSize;
        const std::size_t previous = offset - recordSize;
        for (std::size_t byte = 0; byte < recordSize; ++byte)
            records[offset + byte] = static_cast<std::uint8_t>(records[previous + byte] + delta[offset + byte]);
    }
    return true;
}
