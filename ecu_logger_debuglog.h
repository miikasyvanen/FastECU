#ifndef ECU_LOGGER_DEBUGLOG_H
#define ECU_LOGGER_DEBUGLOG_H

// Basic diagnostics sink for the ECU Logger "Debug log" option (Connect >
// Options). Qt-free by design so the offline core tests exercise it without
// a Qt SDK; the window formats timestamps and event text. This class only
// appends size-capped single lines and never blocks acquisition: on overflow
// it counts dropped lines and stops writing.
#include <cstddef>
#include <fstream>
#include <string>

namespace ecu_logger {

class DebugLog {
public:
    static constexpr std::size_t defaultMaxBytes = 8u * 1024u * 1024u;

    bool open(const std::string &path, std::size_t maxBytes = defaultMaxBytes) {
        close();
        if (maxBytes == 0) return false;
        path_ = path;
        maxBytes_ = maxBytes;
        bytes_ = 0;
        dropped_ = 0;
        stream_.open(path, std::ios::out | std::ios::trunc | std::ios::binary);
        opened_ = stream_.is_open();
        return opened_;
    }
    void write(const std::string &line) {
        if (!opened_) return;
        if (line.find('\n') != std::string::npos) {
            // One line per record; embedded newlines would corrupt the layout.
            std::string flat;
            flat.reserve(line.size());
            for (char c : line) flat.push_back(c == '\n' || c == '\r' ? ' ' : c);
            writeFlat(flat);
            return;
        }
        writeFlat(line);
    }
    void close() {
        if (stream_.is_open()) stream_.flush();
        stream_.close();
        opened_ = false;
    }
    bool isOpen() const { return opened_; }
    std::size_t dropped() const { return dropped_; }
    std::size_t bytes() const { return bytes_; }
    const std::string &path() const { return path_; }

private:
    void writeFlat(const std::string &line) {
        if (bytes_ + line.size() + 1 > maxBytes_) { ++dropped_; return; }
        stream_ << line << '\n';
        bytes_ += line.size() + 1;
    }
    std::ofstream stream_;
    bool opened_ = false;
    std::size_t bytes_ = 0, dropped_ = 0, maxBytes_ = defaultMaxBytes;
    std::string path_;
};

} // namespace ecu_logger
#endif // ECU_LOGGER_DEBUGLOG_H