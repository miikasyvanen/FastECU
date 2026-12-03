#ifndef FASTECU_WINDOW_GEOMETRY_CORE_H
#define FASTECU_WINDOW_GEOMETRY_CORE_H
#include <algorithm>
namespace window_geometry {
struct Rect { int x,y,w,h; };
inline Rect fitFrame(Rect frame, Rect available)
{
    if (available.w <= 0 || available.h <= 0) return frame;
    frame.w = std::max(1, std::min(frame.w, available.w));
    frame.h = std::max(1, std::min(frame.h, available.h));
    frame.x = std::max(available.x, std::min(frame.x, available.x + available.w - frame.w));
    frame.y = std::max(available.y, std::min(frame.y, available.y + available.h - frame.h));
    return frame;
}
inline int contentLimit(int available, int decorations, int originalMax)
{
    return std::max(1, std::min(originalMax, available - std::max(0, decorations)));
}
}
#endif
