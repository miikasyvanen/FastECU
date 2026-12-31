#ifndef ECU_LOGGER_DEBUGLOG_H
#define ECU_LOGGER_DEBUGLOG_H

// Basic diagnostics sink for the ECU Logger "Debug log" option (Connect >
// Options). Qt-free by design so the offline core tests exercise it without
// a Qt SDK; the window formats timestamps and event text. This class only
// appends single lines and never blocks acquisition.
//
// When the size cap is reached the file is rotated to a bounded set of
// backups (current -> .1, .1 -> .2, ... up to maxBackups) and a fresh file is
// opened, so a long session keeps its most recent records instead of silently
// dropping them. Records are only dropped when rotation is disabled
// (maxBackups == 0) or cannot be performed; write errors are latched in
// failed() rather than going unnoticed.
//
// Note on Windows: the file name and the datalog directory are passed as a
// narrow (UTF-8) string. Qt's QFile, used for the CSV recordings, is
// Unicode-safe, but this narrow-character sink relies on the platform runtime
// and may fail to open a datalog directory whose path contains non-ASCII
// (e.g. Cyrillic) characters on Windows. That path needs a dedicated,
// Windows-tested follow-up (wide-character open/rename/remove); it cannot be
// verified from this environment.
#include <cstdio>
#include <fstream>
#include <string>

namespace ecu_logger {

class DebugLog {
public:
    static constexpr std::size_t defaultMaxBytes = 8u * 1024u * 1024u;
    static constexpr int defaultMaxBackups = 3;

    bool open(const std::string &path, std::size_t maxBytes = defaultMaxBytes,
              int maxBackups = defaultMaxBackups) {
        close();
        if (maxBytes == 0 || maxBackups < 0) return false;
        path_ = path;
        maxBytes_ = maxBytes;
        maxBackups_ = maxBackups;
        bytes_ = 0;
        dropped_ = 0;
        rotations_ = 0;
        failed_ = false;
        stream_.open(path, std::ios::out | std::ios::trunc | std::ios::binary);
        opened_ = stream_.is_open();
        return opened_;
    }
    void write(const std::string &line) {
        if (!opened_) return;
        std::string flat;
        if (line.find('\n') != std::string::npos) {
            // One line per record; embedded newlines would corrupt the layout.
            flat.reserve(line.size());
            for (char c : line) flat.push_back(c == '\n' || c == '\r' ? ' ' : c);
        } else {
            flat = line;
        }
        if (bytes_ + flat.size() + 1 > maxBytes_) {
            if (!rotate()) { ++dropped_; return; }
        }
        stream_ << flat << '\n';
        bytes_ += flat.size() + 1;
        if (!stream_) failed_ = true;
    }
    void close() {
        if (stream_.is_open()) stream_.flush();
        stream_.close();
        opened_ = false;
    }
    bool isOpen() const { return opened_; }
    bool failed() const { return failed_; }
    std::size_t dropped() const { return dropped_; }
    std::size_t bytes() const { return bytes_; }
    int rotations() const { return rotations_; }
    const std::string &path() const { return path_; }

private:
    // Shift the existing backups up one slot (the oldest falls off the end),
    // move the full file to .1 and start a fresh one. Returns false when no
    // rotation is possible, so the caller can count a dropped record.
    bool rotate() {
        if (maxBackups_ < 1) return false;
        stream_.close();
        for (int i = maxBackups_; i >= 2; --i) {
            const std::string from = path_ + "." + std::to_string(i - 1);
            const std::string to = path_ + "." + std::to_string(i);
            std::remove(to.c_str());
            std::rename(from.c_str(), to.c_str());
        }
        const std::string first = path_ + ".1";
        std::remove(first.c_str());
        const bool moved = std::rename(path_.c_str(), first.c_str()) == 0;
        if (moved) ++rotations_;
        stream_.open(path_, std::ios::out | std::ios::trunc | std::ios::binary);
        opened_ = stream_.is_open();
        if (opened_) bytes_ = 0;
        else failed_ = true;
        return opened_;
    }
    std::ofstream stream_;
    bool opened_ = false;
    bool failed_ = false;
    std::size_t bytes_ = 0;
    std::size_t dropped_ = 0;
    std::size_t maxBytes_ = defaultMaxBytes;
    int maxBackups_ = defaultMaxBackups;
    int rotations_ = 0;
    std::string path_;
};

} // namespace ecu_logger
#endif // ECU_LOGGER_DEBUGLOG_H