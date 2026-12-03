#ifndef TERMINAL_WAIT_H
#define TERMINAL_WAIT_H

#include <string>

namespace terminal_wait {
constexpr int initialTimeoutMs = 10000;
constexpr int pendingTimeoutMs = 10000;

// A monotonic interval, renewed only by a matching Response Pending.
struct Deadline
{
    explicit Deadline(int initial = initialTimeoutMs) : expires(initial) {}
    long long expires;
    long long pendingSince = 0;
    bool pending = false;
    void renew(long long elapsed)
    {
        pending = true;
        pendingSince = elapsed;
        expires = elapsed + pendingTimeoutMs;
    }
};

// Payloads are already separated from their transport headers.
inline bool negative(const std::string &request, const std::string &reply)
{
    return !request.empty() && reply.size() == 3 &&
           static_cast<unsigned char>(reply[0]) == 0x7f && reply[1] == request[0];
}
inline bool keySubmission(const std::string &request)
{
    // SecurityAccess subfunction 02, irrespective of the number of key bytes.
    return request.size() >= 2 && static_cast<unsigned char>(request[0]) == 0x27 &&
           static_cast<unsigned char>(request[1]) == 0x02;
}
inline bool keyRejected(const std::string &request, const std::string &reply)
{
    return keySubmission(request) && negative(request, reply) &&
           static_cast<unsigned char>(reply[2]) != 0x78;
}
} // namespace terminal_wait
#endif
