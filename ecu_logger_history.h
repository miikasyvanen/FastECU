#ifndef ECU_LOGGER_HISTORY_H
#define ECU_LOGGER_HISTORY_H
#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

namespace ecu_logger {
struct LogPoint {
    double seconds;
    std::vector<double> values;
};
using History=std::deque<LogPoint>;

inline void appendLive(History &data,LogPoint point)
{
    if(!data.empty()&&point.seconds<data.back().seconds)data.clear();
    const auto limit=std::min<std::size_t>(3000,500000/(1+point.values.size()));
    data.push_back(std::move(point));
    while(data.size()>1&&(data.size()>limit||data.back().seconds-data.front().seconds>120))
        data.pop_front();
}

inline std::size_t nearest(const History &data,double time)
{
    auto it=std::lower_bound(data.begin(),data.end(),time,
        [](const LogPoint &p,double t){return p.seconds<t;});
    if(it==data.begin())return 0;
    if(it==data.end()||time-(it-1)->seconds<=it->seconds-time)--it;
    return std::size_t(it-data.begin());
}

struct ChannelStats {
    double low=0,high=0,mean=0;
    std::size_t count=0;
    void add(double value){
        if(!std::isfinite(value))return;
        if(!count)low=high=value;
        low=std::min(low,value);high=std::max(high,value);
        mean+=(value-mean)/double(++count);
    }
};
}
#endif
