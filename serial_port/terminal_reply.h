#ifndef TERMINAL_REPLY_H
#define TERMINAL_REPLY_H

#include <string>

namespace terminal_reply {

// Recognized response formats, solely for correlation and display.
// An empty prefix never prohibits a manual Terminal request.
inline std::string replyPrefix(const std::string &hex)
{
    if (hex.size() > 4095u * 2u || hex.find_first_not_of("0123456789abcdef") != std::string::npos)
        return {};
    if (hex == "aa") return "000007e8ea";
    if (hex.size() == 4 && hex.compare(0, 2, "09") == 0)
        return "000007e849" + hex.substr(2);
    if (hex.size() == 6 && hex.compare(0, 2, "22") == 0)
        return "000007e862" + hex.substr(2);
    // SAE J1979 single-PID/monitor requests and read-only DTC services.
    if (hex.size() == 4 && hex.compare(0, 2, "01") == 0)
        return "000007e841" + hex.substr(2);
    if (hex.size() == 6 && hex.compare(0, 2, "02") == 0)
        return "000007e842" + hex.substr(2);
    if (hex == "03")
        return "000007e843";
    if (hex.size() == 4 && hex.compare(0, 2, "06") == 0)
        return "000007e846" + hex.substr(2);
    if (hex == "07")
        return "000007e847";
    if (hex == "0a")
        return "000007e84a";
    // UDS ReadDTCInformation: count/list, snapshot identification, supported
    // DTCs, snapshot/extended record by DTC. Match the echoed subfunction.
    if ((hex.size() == 6 && (hex.compare(0, 4, "1901") == 0 || hex.compare(0, 4, "1902") == 0)) ||
        hex == "1903" || hex == "190a" ||
        (hex.size() == 12 && (hex.compare(0, 4, "1904") == 0 || hex.compare(0, 4, "1906") == 0)))
        return "000007e859" + hex.substr(2, 2);
    // ReadMemoryByAddress, the same 4-byte address / 2-byte length format
    // used by the ROM reader. Keep replies within the ISO-TP payload limit.
    if (hex.size() == 16 && hex.compare(0, 4, "2324") == 0)
    {
        const auto size = std::stoul(hex.substr(12, 4), nullptr, 16);
        if (size && size <= 4094)
            return "000007e863";
    }
    if (hex == "3e00")
        return "000007e87e00";
    if (hex.size() >= 10 && hex.compare(0, 4, "a800") == 0 && (hex.size() - 4) % 6 == 0)
        return "000007e8e8";
    if (hex == "1001" || hex == "1003" || hex == "1042" || hex == "1043")
        return "000007e850" + hex.substr(2);
    return {};
}


// Console-only interpretation. The original received bytes are always shown
// separately; unknown, malformed and negative replies are never guessed.
inline std::string describeReply(const std::string &request, const std::string &hex)
{
    const auto prefix = replyPrefix(request);
    if (prefix.empty() || hex.compare(0, prefix.size(), prefix) != 0 ||
        hex.size() % 2 || hex.find_first_not_of("0123456789abcdef") != std::string::npos)
        return {};
    std::string data;
    const auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (std::size_t i = 0; i < hex.size(); i += 2)
        data += char((nibble(hex[i]) << 4) | nibble(hex[i + 1]));
    const auto byte = [&](std::size_t offset) { return static_cast<unsigned char>(data[offset]); };
    const auto word = [&](std::size_t offset) { return unsigned(byte(offset)) * 256u + byte(offset + 1); };
    const auto upperHex = [&](std::size_t offset, std::size_t length) {
        auto result = hex.substr(offset * 2, length * 2);
        for (char &c : result)
            if (c >= 'a' && c <= 'f') c = char(c - 'a' + 'A');
        return result;
    };
    const auto textField = [&](std::size_t offset, std::size_t length) {
        auto text = data.substr(offset, length);
        while (!text.empty() && (text.back() == '\0' || text.back() == ' ')) text.pop_back();
        for (const unsigned char c : text)
            if (c < 0x20 || c > 0x7e) return std::string{};
        return text;
    };
    const auto textLabel = [](const std::string &label, const std::string &text) {
        return text.empty() ? std::string{} : label + ": [" + text + "]";
    };
    const auto dtc = [&](std::size_t offset) {
        const auto code = word(offset);
        return std::string(1, "PCBU"[code >> 14]) + char('0' + ((code >> 12) & 3)) +
               upperHex(offset, 2).substr(1);
    };
    if (request == "aa" && data.size() >= 13)
        return "ECU ID: " + upperHex(8, 5);
    if ((request == "0902" && data.size() == 24 && byte(6) == 1) ||
        (request == "22f190" && data.size() == 24))
    {
        const auto vin = textField(7, 17);
        if (vin.size() != 17 || vin.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos)
            return {};
        return textLabel("VIN", vin);
    }
    if ((request == "0904" || request == "0906" || request == "090a") && data.size() >= 7)
    {
        const bool textual = request != "0906";
        const std::size_t width = request == "0904" ? 16 : request == "090a" ? 20 : 4;
        const auto count = byte(6);
        if (!count || data.size() != 7 + std::size_t(count) * width) return {};
        std::string result = request == "0904" ? "CAL ID: " : request == "090a" ? "ECU name: " : "CVN: ";
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto offset = 7 + i * width;
            const auto value = textual ? textField(offset, width) : upperHex(offset, width);
            if (value.empty()) return {};
            if (i) result += ", ";
            result += textual ? "[" + value + "]" : value;
        }
        return result;
    }
    if (request == "22f197" && data.size() > 7 && data.size() <= 7 + 32u)
    {
        const auto length = data.size() - 7;
        const auto label = length == 32u ? std::string("ECU Desc") :
            "ECU Desc (partial, " + std::to_string(length) + "/32 bytes)";
        // F197 can be padded with NULs before the suffix. Normalize only
        // the readable field, as the full raw frame remains in the console.
        auto text = data.substr(7, length);
        for (char &c : text)
        {
            if (c == '\0') c = ' ';
            else if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7e)
                return {};
        }
        while (!text.empty() && text.back() == ' ') text.pop_back();
        return textLabel(label, text);
    }
    if (request == "0142" && data.size() == 8)
    {
        const auto mv = word(6);
        return "ECU voltage: " + std::to_string(mv / 1000) + "." +
               std::to_string(1000 + mv % 1000).substr(1) + " V";
    }
    if (request == "010c" && data.size() == 8)
    {
        const auto value = word(6);
        const char *const fractions[] = {".00", ".25", ".50", ".75"};
        return "Engine speed: " + std::to_string(value / 4) + fractions[value % 4] + " rpm";
    }
    if (request == "0105" && data.size() == 7)
        return "Coolant temperature: " + std::to_string(int(byte(6)) - 40) + " C";
    if (request == "020200" && data.size() == 9)
        return word(7) ? "Freeze-frame DTC: " + dtc(7) : "Freeze-frame DTC: none";
    if ((request == "03" || request == "07" || request == "0a") && data.size() >= 6)
    {
        const auto count = byte(5);
        if (data.size() != 6 + std::size_t(count) * 2) return {};
        std::string result = request == "03" ? "Stored DTCs: " : request == "07" ? "Pending DTCs: " : "Permanent DTCs: ";
        if (!count) return result + "none";
        for (std::size_t i = 0; i < count; ++i)
        {
            if (i) result += ", ";
            result += dtc(6 + i * 2);
        }
        return result;
    }
    if (request.compare(0, 4, "1901") == 0 && data.size() == 10)
        return "UDS DTC count: " + std::to_string(word(8)) +
               "; status availability: 0x" + upperHex(6, 1) + "; format: 0x" + upperHex(7, 1);
    if ((request.compare(0, 4, "1902") == 0 || request == "190a") &&
        data.size() >= 7 && (data.size() - 7) % 4 == 0)
    {
        std::string result = "UDS DTCs: ";
        if (data.size() == 7) return result + "none";
        for (std::size_t offset = 7; offset < data.size(); offset += 4)
        {
            if (offset != 7) result += ", ";
            result += upperHex(offset, 3) + " (status 0x" + upperHex(offset + 3, 1) + ")";
        }
        return result;
    }
    return {};
}

} // namespace terminal_reply

#endif
