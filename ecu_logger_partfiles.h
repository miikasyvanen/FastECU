#ifndef ECU_LOGGER_PARTFILES_H
#define ECU_LOGGER_PARTFILES_H

// Naming helper for recovering interrupted auto-record files (Options >
// Auto record on start writes *.csv.part and finalizes them on a clean
// stop). Qt-free and deterministic so the offline core tests can exercise
// it: the caller injects the timestamp and the target-exists predicate.
#include <cctype>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace ecu_logger {

// Number of CSV fields in one line, honouring double-quoted fields (a ""
// inside quotes is an escaped quote, not a separator). The logger quotes
// header names that may contain commas; data cells are plain numbers.
inline int csvFieldCount(const std::string &line) {
    int fields = 1;
    bool inQuotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') ++i;
                else inQuotes = false;
            }
        } else if (c == '"') inQuotes = true;
        else if (c == ',') ++fields;
    }
    return fields;
}

// True when every double quote in the line is closed (a field left
// unterminated means an interrupted write cut the line mid-field).
inline bool csvQuotesBalanced(const std::string &line) {
    bool inQuotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') ++i;
                else inQuotes = false;
            }
        } else if (c == '"') inQuotes = true;
    }
    return !inQuotes;
}

inline std::string lowerAscii(std::string value) {
    for (auto &c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

// Clean a partially written CSV left by a crashed process. The first line is
// the header and defines the expected field count; a header whose quoting is
// broken (a field left unterminated) makes the file unrecoverable. A final
// line that was not newline-terminated, plus any trailing lines whose field
// count differs from the header, are treated as corruption from the
// interrupted write and are dropped; interior lines are kept verbatim so the
// time sequence survives, but interior lines whose field count differs from
// the header or whose quoting is broken are reported as malformed rows so the
// caller can say so explicitly.
// Returns false when there is no usable (non-blank) or unbalanced header.
// Reports how many trailing lines were dropped, how many data rows were kept
// and how many kept interior rows are malformed.
inline bool sanitizePartialCsv(const std::string &raw, std::string &cleaned,
                               int &droppedTail, int &dataRows, int &malformedRows) {
    cleaned.clear();
    droppedTail = 0;
    dataRows = 0;
    malformedRows = 0;
    if (raw.empty()) return false;
    std::vector<std::string> lines;
    std::string cur;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const char c = raw[i];
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur.push_back(c);
    }
    const bool incompleteTail = !cur.empty();  // the file did not end in a newline
    if (incompleteTail) lines.push_back(cur);
    if (lines.empty() || lines[0].empty()) return false;
    if (!csvQuotesBalanced(lines[0])) return false;
    const int cols = csvFieldCount(lines[0]);
    if (cols <= 0) return false;
    std::size_t keep = lines.size();
    if (incompleteTail && keep > 1) { --keep; ++droppedTail; }
    while (keep > 1 && csvFieldCount(lines[keep - 1]) != cols) { --keep; ++droppedTail; }
    if (keep == 0) return false;
    for (std::size_t i = 1; i < keep; ++i)
        if (csvFieldCount(lines[i]) != cols || !csvQuotesBalanced(lines[i])) ++malformedRows;
    for (std::size_t i = 0; i < keep; ++i) { cleaned += lines[i]; cleaned += '\n'; }
    dataRows = static_cast<int>(keep) - 1;
    return true;
}

// "dir/X.csv.part" -> "dir/X.csv"; "X.part" -> "X.csv"; case-insensitive.
// An existing target never gets overwritten: the name becomes
// "dir/X.recovered_<stamp>.csv" and, when that is taken too (repeated
// recovery within the same second), "dir/X.recovered_<stamp>.1.csv", ".2.csv",
// ... (review R15). Returns an empty string when the path is not a .csv.part
// file or carries no usable stem.
inline std::string partialRecoveryName(const std::string &path, const std::string &stamp,
                                       const std::function<bool(const std::string &)> &exists) {
    const auto slash = path.find_last_of("/\\");
    const std::string dir = (slash == std::string::npos) ? std::string() : path.substr(0, slash + 1);
    std::string name = (slash == std::string::npos) ? path : path.substr(slash + 1);
    auto lower = [](std::string value) {
        for (auto &c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return value;
    };
    const std::string low = lower(name);
    if (low.size() < 6 || low.compare(low.size() - 5, 5, ".part") != 0) return {};
    name = name.substr(0, name.size() - 5);
    if (name.empty()) return {};
    std::string stem = name;
    const std::string lowName = lower(name);
    if (lowName.size() > 4 && lowName.compare(lowName.size() - 4, 4, ".csv") == 0)
        stem = name.substr(0, name.size() - 4);
    std::string target = dir + stem + ".csv";
    if (exists(target)) {
        target = dir + stem + ".recovered_" + stamp + ".csv";
        for (int i = 1; exists(target); ++i)
            target = dir + stem + ".recovered_" + stamp + "." + std::to_string(i) + ".csv";
    }
    return target;
}

// Backup name for the raw original of a recovered .csv.part file. The first
// free name wins: "<source>.recovered", then "<source>.recovered.1",
// "<source>.recovered.2", ... An existing backup is never overwritten or
// removed (review H10). Returns an empty string when the path is not a
// .part file or carries no usable stem.
inline std::string uniqueBackupName(const std::string &path,
                                    const std::function<bool(const std::string &)> &exists) {
    const std::string low = lowerAscii(path);
    if (low.size() < 6 || low.compare(low.size() - 5, 5, ".part") != 0) return {};
    std::string candidate = path + ".recovered";
    for (int i = 1; exists(candidate); ++i) candidate = path + ".recovered." + std::to_string(i);
    return candidate;
}

} // namespace ecu_logger
#endif // ECU_LOGGER_PARTFILES_H