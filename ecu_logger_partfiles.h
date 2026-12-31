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

namespace ecu_logger {

// "dir/X.csv.part" -> "dir/X.csv"; "X.part" -> "X.csv"; case-insensitive.
// An existing target never gets overwritten: the name becomes
// "dir/X.recovered_<stamp>.csv". Returns an empty string when the path is
// not a .csv.part file or carries no usable stem.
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
    if (exists(target)) target = dir + stem + ".recovered_" + stamp + ".csv";
    return target;
}

} // namespace ecu_logger
#endif // ECU_LOGGER_PARTFILES_H