#ifndef FASTECU_ROM_CHECKSUM_PROFILE_H
#define FASTECU_ROM_CHECKSUM_PROFILE_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace rom_checksum_profile {

// Read-only geometry. These profiles must not authorize an ECU operation.
// SH7254x uses the same range and target as the existing checksum module.
// SH7059 is an offline profile until its factory transport is contributed.
enum class Algorithm { Hitachi7059, Hitachi7254 };
struct Profile {
    const char *memmodel;
    const char *protocol;
    const char *mcu;
    std::size_t size;
    std::size_t start;
    Algorithm algorithm;
};
constexpr Profile profiles[] = {
    {"SH7059", "sub_ecu_hitachi_sh7059_can", "SH7059_HITACHI", 0x180000, 0x8000, Algorithm::Hitachi7059},
    {"SH72543R", "sub_ecu_hitachi_sh72543r_can", "SH72543R", 0x200000, 0x6000, Algorithm::Hitachi7254},
    {"SH72544R", "sub_ecu_hitachi_sh72544r_can_2_5mb", "SH72544R", 0x280000, 0x6000, Algorithm::Hitachi7254},
};
constexpr std::uint16_t checksumTarget = 0x5AA5;

inline bool knownMethod(const std::string &method)
{
    if (method == "subaruhitachi")
        return true;
    for (const auto &p : profiles)
        if (method == p.protocol)
            return true;
    return false;
}

// Leave these family/explicit names for the common post-definition resolver.
// Preserve all other comma-separated aliases, including their order.
inline std::string definitionAliases(const std::string &aliases)
{
    std::string result;
    bool first = true;
    std::size_t start = 0;
    for (;;) {
        const auto end = aliases.find(',', start);
        const auto token = aliases.substr(start, end == std::string::npos ? end : end - start);
        if (!knownMethod(token)) {
            if (!first)
                result += ',';
            result += token;
            first = false;
        }
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    // XML 1.0 cannot contain this sentinel. An empty string would match
    // an absent flashmethod in the legacy comma-split lookup.
    return first ? std::string(1, '\x01') : result;
}

inline const Profile *resolve(const std::string &make, const std::string &method,
                              const std::string &memmodel, const std::string &module,
                              std::size_t size)
{
    if (!make.empty() && make != "subaru")
        return nullptr;
    for (const auto &p : profiles) {
        if (method != "subaruhitachi" && method != p.protocol)
            continue;
        if (memmodel != p.memmodel && memmodel != p.mcu)
            continue;
        if (!module.empty() && module != "subaruhitachi" && module != p.protocol)
            continue;
        if (size == p.size)
            return &p;
    }
    return nullptr;
}

inline bool asciiCalId(const char *id)
{
    for (std::size_t i = 0; i < 8; ++i) {
        const auto c = static_cast<unsigned char>(id[i]);
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
            return false;
    }
    return true;
}

inline bool matchesIdentity(const char *data, std::size_t size,
                            const std::string &address, const std::string &id)
{
    if (!data || id.size() != 8 || !asciiCalId(id.data()))
        return false;
    std::size_t pos = 0;
    std::size_t i = address.compare(0, 2, "0x") == 0 || address.compare(0, 2, "0X") == 0 ? 2 : 0;
    if (i == address.size())
        return false;
    for (; i < address.size(); ++i) {
        const auto c = address[i];
        unsigned digit;
        if (c >= '0' && c <= '9') digit = unsigned(c - '0');
        else if (c >= 'a' && c <= 'f') digit = unsigned(c - 'a') + 10;
        else if (c >= 'A' && c <= 'F') digit = unsigned(c - 'A') + 10;
        else return false;
        if (pos > (std::numeric_limits<std::size_t>::max() - digit) / 16)
            return false;
        pos = pos * 16 + digit;
    }
    return pos <= size && id.size() <= size - pos && id.compare(0, id.size(), data + pos, id.size()) == 0;
}

inline std::uint16_t word(const char *data, std::size_t pos)
{
    return std::uint16_t((std::uint16_t(static_cast<unsigned char>(data[pos])) << 8) |
                         static_cast<unsigned char>(data[pos + 1]));
}

enum class State { Pass, Fail, InvalidLayout };
struct Result {
    State state;
    std::uint16_t sum;
};

inline Result inspect(const Profile &p, const char *data, std::size_t size)
{
    // Reject malformed/foreign geometry before accessing any fixed offsets.
    if (!data || size != p.size ||
        (p.algorithm == Algorithm::Hitachi7059 && (size != 0x180000 || p.start != 0x8000)) ||
        (p.algorithm == Algorithm::Hitachi7254 && ((size != 0x200000 && size != 0x280000) || p.start != 0x6000)))
        return {State::InvalidLayout, 0};
    if (word(data, p.start) != 0x5555 || word(data, size - 0xE) != 0xAAAA)
        return {State::InvalidLayout, 0};
    if (p.algorithm == Algorithm::Hitachi7059) {
        if (!asciiCalId(data + 0x19040) || word(data, 0x400) != word(data, 0x8010) ||
            std::memcmp(data + 0x404, data + 0x8014, 11) != 0)
            return {State::InvalidLayout, 0};
    } else if (word(data, 0x6C) != word(data, 0x6010)) {
        return {State::InvalidLayout, 0};
    }
    std::uint16_t sum = 0;
    for (std::size_t i = p.start; i < size; i += 2)
        sum = std::uint16_t(sum + word(data, i));
    return {sum == checksumTarget ? State::Pass : State::Fail, sum};
}

struct ProtocolEntry {
    std::string protocol, make, mcu, policy;
};
enum class Registration { Available, Missing, Conflict, OfflineOnly };

inline Registration registration(const Profile &p, const std::vector<ProtocolEntry> &entries)
{
    // The current upstream does not contain a Hitachi SH7059 dispatcher.
    // A user-added config row alone cannot enable that transport.
    if (p.algorithm == Algorithm::Hitachi7059)
        return Registration::OfflineOnly;
    bool found = false;
    for (const auto &e : entries) {
        if (e.protocol != p.protocol)
            continue;
        if (e.make != "subaru" || e.mcu != p.mcu || (e.policy != "yes" && e.policy != "prewrite"))
            return Registration::Conflict;
        found = true;
    }
    return found ? Registration::Available : Registration::Missing;
}

} // namespace rom_checksum_profile
#endif
