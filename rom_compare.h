#ifndef ROM_COMPARE_H
#define ROM_COMPARE_H

#include "rom_checksum_profile.h"
#include <openssl/sha.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace rom_compare {
using Bytes = std::vector<std::uint8_t>;

struct ImageInfo
{
    std::string sha256;
    bool checksumKnown = false;
    std::uint16_t checksum = 0;
};

inline ImageInfo describe(const Bytes &data)
{
    ImageInfo info;
    unsigned char digest[SHA256_DIGEST_LENGTH];
    const unsigned char empty = 0;
    if (!SHA256(data.empty() ? &empty : data.data(), data.size(), digest))
        throw std::runtime_error("SHA-256 calculation failed");
    const char hex[] = "0123456789abcdef";
    info.sha256.reserve(SHA256_DIGEST_LENGTH * 2);
    for (unsigned char byte : digest)
    {
        info.sha256 += hex[byte >> 4];
        info.sha256 += hex[byte & 15];
    }
    // Recognize the verified 1.5 MiB layout by its structural fields,
    // not a hard-coded calibration identifier. This is not a write authorization.
    const auto checked = rom_checksum_profile::inspect(rom_checksum_profile::profiles[0],
        reinterpret_cast<const char*>(data.data()), data.size());
    info.checksumKnown = checked.state != rom_checksum_profile::State::InvalidLayout;
    if (info.checksumKnown) info.checksum = checked.sum;
    return info;
}

// Count raw differences without allocating an offset for every differing byte.
inline std::size_t differentByteCount(const Bytes &first, const Bytes &second)
{
    const std::size_t shared = std::min(first.size(), second.size());
    std::size_t count = std::max(first.size(), second.size()) - shared;
    for (std::size_t i = 0; i < shared; ++i)
        if (first[i] != second[i])
            ++count;
    return count;
}

inline std::vector<std::size_t> differingOffsets(const Bytes &first, const Bytes &second)
{
    std::vector<std::size_t> offsets;
    const std::size_t shared = std::min(first.size(), second.size());
    for (std::size_t i = 0; i < shared; ++i)
        if (first[i] != second[i])
            offsets.push_back(i);
    for (std::size_t i = shared; i < std::max(first.size(), second.size()); ++i)
        offsets.push_back(i);
    return offsets;
}
} // namespace rom_compare
#endif
