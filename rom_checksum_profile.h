#ifndef FASTECU_ROM_CHECKSUM_PROFILE_H
#define FASTECU_ROM_CHECKSUM_PROFILE_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace rom_checksum_profile {

// Offline checksum geometry. These profiles must not authorize an ECU operation.
// SH7254x uses the same range and target as the existing checksum module.
// Upstream supplies the SH7059 transport; these checks remain document-only.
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
    {"SH7059", "sub_ecu_hitachi_sh7059_can", "SH7059", 0x180000, 0x8000, Algorithm::Hitachi7059},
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
        // Accept the former experimental XML name, not a different catalog MCU.
        if (memmodel != p.memmodel && memmodel != p.mcu &&
            !(p.algorithm == Algorithm::Hitachi7059 && memmodel == "SH7059_HITACHI"))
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

// Shared arithmetic, called only after the caller validates the range.
inline std::uint16_t sumWords(const char *data, std::size_t start, std::size_t end)
{
    std::uint16_t sum = 0;
    for (std::size_t i = start; i < end; i += 2)
        sum = std::uint16_t(sum + word(data, i));
    return sum;
}

inline std::uint16_t balancedWord(std::uint16_t old, std::uint16_t sum)
{
    return std::uint16_t(old + checksumTarget - sum);
}

enum class State { Pass, Fail, InvalidLayout };
struct Result {
    State state;
    std::uint16_t sum;
};

inline bool validLayout(const Profile &p, const char *data, std::size_t size)
{
    // Reject malformed/foreign geometry before accessing any fixed offsets.
    if (!data || size != p.size ||
        (p.algorithm != Algorithm::Hitachi7059 && p.algorithm != Algorithm::Hitachi7254) ||
        (p.algorithm == Algorithm::Hitachi7059 && (size != 0x180000 || p.start != 0x8000)) ||
        (p.algorithm == Algorithm::Hitachi7254 && ((size != 0x200000 && size != 0x280000) || p.start != 0x6000)))
        return false;
    if (word(data, p.start) != 0x5555 || word(data, size - 0xE) != 0xAAAA)
        return false;
    if (p.algorithm == Algorithm::Hitachi7059) {
        // The LF6A200A ROM and the upstream AF5G family catalog use different CAL ID offsets.
        if ((!asciiCalId(data + 0x19040) && !asciiCalId(data + 0x18FC4)) ||
            word(data, 0x400) != word(data, 0x8010) ||
            std::memcmp(data + 0x404, data + 0x8014, 11) != 0)
            return false;
    } else if (word(data, 0x6C) != word(data, 0x6010)) {
        return false;
    }
    return true;
}

inline Result inspect(const Profile &p, const char *data, std::size_t size)
{
    if (!validLayout(p, data, size))
        return {State::InvalidLayout, 0};
    const auto sum = sumWords(data, p.start, size);
    return {sum == checksumTarget ? State::Pass : State::Fail, sum};
}

// Only for readback at a confirmed smaller flash boundary. Do not use this
// offline check as permission to erase/program an ECU.
inline const Profile *verifiedSmallerReadback(const char *data, std::size_t size,
                                               const char *calId, std::size_t calIdSize)
{
    if (!calId || calIdSize != 8 || !asciiCalId(calId)) return nullptr;
    for (const auto &p : profiles) {
        if (p.size != size || size == 0x280000 || inspect(p, data, size).state != State::Pass)
            continue;
        const bool sameCal = p.algorithm == Algorithm::Hitachi7059
            ? std::memcmp(data + 0x19040, calId, 8) == 0 || std::memcmp(data + 0x18FC4, calId, 8) == 0
            : std::memcmp(data + 0x802a, calId, 8) == 0;
        if (sameCal) return &p;
    }
    return nullptr;
}

enum class Correction { Unchanged, Corrected, InvalidLayout, Unsupported, VerificationFailed };

// Upstream uses the same final balance word for all three Hitachi sizes.
// A failed correction must leave the buffer unchanged.
inline Correction correct(const Profile &p, char *data, std::size_t size)
{
    const auto before = inspect(p, data, size);
    if (before.state == State::InvalidLayout)
        return Correction::InvalidLayout;
    if (before.state == State::Pass)
        return Correction::Unchanged;
    const auto pos = size - 2;
    const auto old = word(data, pos);
    const auto balance = balancedWord(old, before.sum);
    const char high = data[pos], low = data[pos + 1];
    data[pos] = char(balance >> 8);
    data[pos + 1] = char(balance & 0xFF);
    if (inspect(p, data, size).state == State::Pass)
        return Correction::Corrected;
    data[pos] = high;
    data[pos + 1] = low;
    return Correction::VerificationFailed;
}

struct ProtocolEntry {
    std::string protocol, make, mcu, policy;
};
enum class Registration { Available, Missing, Conflict, OfflineOnly };

inline Registration registration(const Profile &p, const std::vector<ProtocolEntry> &entries)
{
    // Match the exact upstream protocol and memory model, never a Denso alias.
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
