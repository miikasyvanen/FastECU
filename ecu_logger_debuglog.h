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
// A single record larger than the whole cap is never dropped for its size:
// the file is rotated first and the record is written to the fresh file, so
// the cap may be exceeded by exactly that one record (rotation review tail:
// losing diagnostics is worse than a bounded overshoot). With rotation
// disabled such a record is dropped and counted like any other record that
// cannot fit.
//
// Rotation checks every filesystem result (review P0-1): the current file is
// truncated only after it has actually been moved to .1. If the move or a
// backup shift fails, the original stays intact on disk, failed() latches the
// error and the triggering record is dropped - a failed rotation never
// destroys diagnostic data.
//
// File access goes through Ops/Sink so the caller controls the platform
// behaviour (review P1-7, CONTRIBUTION.md 9: paths with spaces and Cyrillic).
// The defaults use the narrow C++ runtime; the window injects QFile-backed
// operations - existing cross-platform Qt facilities - because on Windows a
// narrow path is encoded with the ANSI code page and non-ASCII (e.g.
// Cyrillic) datalog directories would fail. Real Windows verification still
// requires a run on Windows and is not claimed from this environment.
#include <cerrno>
#include <cstdio>
#include <fstream>
#include <functional>
#include <memory>
#include <string>

namespace ecu_logger {

// One writable log file. The sink owns the file handle; DebugLog deletes the
// sink it created through Ops::createSink.
class DebugLogSink {
public:
    virtual ~DebugLogSink() = default;
    virtual bool open(const std::string &path, bool append) = 0;
    // Writes exactly one line; the sink adds the terminating '\n'.
    virtual bool write(const std::string &line) = 0;
    // Closes the file and reports whether the final flush succeeded; the
    // caller latches the failure instead of losing buffered records
    // silently (review S04).
    virtual bool close() = 0;
};

// Default sink: buffered std::ofstream (Qt-free, narrow paths).
class StdFileSink : public DebugLogSink {
public:
    bool open(const std::string &path, bool append) override {
        file_.open(path,std::ios::out|std::ios::binary|(append?std::ios::app:std::ios::trunc));
        return file_.is_open();
    }
    bool write(const std::string &line) override {
        file_<<line<<'\n';
        return static_cast<bool>(file_);
    }
    bool close() override {
        if(!file_.is_open())return true;
        file_.flush();
        const bool ok=static_cast<bool>(file_);
        file_.close();
        return ok;
    }
private:
    std::ofstream file_;
};

class DebugLog {
public:
    static constexpr std::size_t defaultMaxBytes = 8u*1024u*1024u;
    static constexpr int defaultMaxBackups = 3;

    // The sink is owned exclusively (review S04): no copies, and the
    // destructor flushes and releases whatever close() was not asked for.
    DebugLog() = default;
    ~DebugLog() { close(); }
    DebugLog(const DebugLog &) = delete;
    DebugLog &operator=(const DebugLog &) = delete;

    // Filesystem operations. rename returns 0 on success, 1 when the source
    // is missing (normal while shifting backups, fewer files than slots) and
    // -1 on any other error. remove is best effort: its failure only matters
    // when a following rename reports it, and that rename result is
    // authoritative (POSIX rename replaces the target, Windows fails on it -
    // both are covered by checking the rename result).
    struct Ops {
        std::function<DebugLogSink*()> createSink;
        std::function<int(const std::string &from,const std::string &to)> rename;
        std::function<bool(const std::string &path)> remove;
        Ops() {
            createSink=[] { return static_cast<DebugLogSink*>(new StdFileSink()); };
            rename=[](const std::string &from,const std::string &to) {
                if(std::rename(from.c_str(),to.c_str())==0)return 0;
                return errno==ENOENT?1:-1;
            };
            remove=[](const std::string &path) { return std::remove(path.c_str())==0; };
        }
    };

    bool open(const std::string &path,std::size_t maxBytes=defaultMaxBytes,
              int maxBackups=defaultMaxBackups,const Ops &ops=Ops()) {
        close();
        if(maxBytes==0||maxBackups<0)return false;
        ops_=ops;
        path_=path;
        maxBytes_=maxBytes;
        maxBackups_=maxBackups;
        bytes_=0;
        dropped_=0;
        rotations_=0;
        failed_=false;
        sink_.reset(ops_.createSink?ops_.createSink():nullptr);
        opened_=sink_&&sink_->open(path_,false);
        return opened_;
    }
    void write(const std::string &line) {
        if(!opened_)return;
        std::string flat;
        if(line.find('\n')!=std::string::npos) {
            // One line per record; embedded newlines would corrupt the layout.
            flat.reserve(line.size());
            for(char c:line)flat.push_back(c=='\n'||c=='\r'?' ':c);
        } else {
            flat=line;
        }
        if(bytes_+flat.size()+1>maxBytes_) {
            if(!rotate()){++dropped_;return;}
        }
        if(!sink_->write(flat))failed_=true;
        bytes_+=flat.size()+1;
    }
    // Returns false when the sink could not flush its buffered records;
    // failed() latches the error either way so the caller can report it.
    bool close() {
        bool ok=true;
        if(sink_) {
            ok=sink_->close();
            sink_.reset();
        }
        opened_=false;
        if(!ok)failed_=true;
        return ok;
    }
    bool isOpen()const{return opened_;}
    bool failed()const{return failed_;}
    std::size_t dropped()const{return dropped_;}
    std::size_t bytes()const{return bytes_;}
    int rotations()const{return rotations_;}
    const std::string &path()const{return path_;}

private:
    // Shift the existing backups up one slot (the oldest falls off the end),
    // move the full file to .1 and start a fresh one. On any checked failure
    // the current file is NOT reopened for truncating: the original stays
    // intact, failed() latches the error and false is returned so write()
    // drops the triggering record.
    bool rotate() {
        if(maxBackups_<1)return false;
        close();
        for(int i=maxBackups_;i>=2;--i) {
            const std::string from=path_+"."+std::to_string(i-1);
            const std::string to=path_+"."+std::to_string(i);
            ops_.remove(to);
            const int r=ops_.rename(from,to);
            if(r!=0&&r!=1)return abortRotation();
        }
        const std::string first=path_+".1";
        ops_.remove(first);
        if(ops_.rename(path_,first)!=0)return abortRotation();
        ++rotations_;
        sink_.reset(ops_.createSink?ops_.createSink():nullptr);
        opened_=sink_&&sink_->open(path_,false);
        if(opened_)bytes_=0;
        else failed_=true;
        return opened_;
    }
    bool abortRotation() {
        failed_=true;
        opened_=false;
        return false;
    }
    Ops ops_;
    std::unique_ptr<DebugLogSink> sink_;
    bool opened_=false;
    bool failed_=false;
    std::size_t bytes_=0;
    std::size_t dropped_=0;
    std::size_t maxBytes_=defaultMaxBytes;
    int maxBackups_=defaultMaxBackups;
    int rotations_=0;
    std::string path_;
};

} // namespace ecu_logger
#endif // ECU_LOGGER_DEBUGLOG_H
