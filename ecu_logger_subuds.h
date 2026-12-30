#ifndef ECU_LOGGER_SUBUDS_H
#define ECU_LOGGER_SUBUDS_H

#include "ecu_logger_core.h"
#include <map>

namespace ecu_logger {
inline std::string subudsEcuId(const Bytes &reply)
{
    if(reply.size()<8 || reply[0]!=0x62 || reply[1]!=0xf1 || reply[2]!=0x82)return {};
    static const char digits[]="0123456789ABCDEF";
    std::string id;
    for(unsigned i=3;i<8;++i){
        id+=digits[reply[i]>>4];
        id+=digits[reply[i]&15];
    }
    return validEcuId(id)?id:std::string();
}

// Map just the selected bytes to temporary DIDs. Each response offset refers
// to the complete ISO15765 payload, including the SID and all DID echoes.
class SubudsPlan {
    std::vector<std::size_t> echoes_;
    std::vector<std::vector<std::size_t>> offsets_;
    std::size_t size_=0;
public:
    std::vector<Bytes> definitions;
    Bytes request;
    bool build(const std::vector<std::vector<std::uint32_t>> &channels,bool mpc)
    {
        *this=SubudsPlan();
        if(channels.empty())return false;
        std::map<std::uint32_t,std::size_t> bytes;
        for(const auto &channel:channels){
            if(channel.empty()||channel.size()>4)return false;
            for(auto address:channel)bytes.emplace(address,0);
        }
        SubudsPlan plan;
        plan.request={0x22};
        plan.size_=1;
        unsigned ranges=0;
        for(auto it=bytes.begin();it!=bytes.end();){
            if(ranges%10==0){
                if(plan.definitions.size()>=(mpc?11u:20u))return false;
                const auto index=std::uint8_t(plan.definitions.size());
                plan.definitions.push_back({0x2c,0x02,0xf3,index,0x14});
                plan.request.insert(plan.request.end(),{0xf3,index});
                plan.echoes_.push_back(plan.size_);
                plan.size_+=2;
            }
            const auto start=it->first;
            std::uint8_t length=0;
            do {
                it->second=plan.size_++;
                ++it;
                ++length;
            } while(it!=bytes.end() && length<100 && it->first-start==length);
            if(plan.size_>4095)return false;
            auto &frame=plan.definitions.back();
            for(int shift=24;shift>=0;shift-=8)frame.push_back(std::uint8_t(start>>shift));
            frame.push_back(length);
            ++ranges;
        }
        for(const auto &channel:channels){
            plan.offsets_.emplace_back();
            for(auto address:channel)plan.offsets_.back().push_back(bytes.at(address));
        }
        *this=std::move(plan);
        return true;
    }

    bool unpack(const Bytes &reply,std::vector<Bytes> &values) const
    {
        values.clear();
        if(reply.empty()||reply.size()!=size_||reply[0]!=0x62)return false;
        for(std::size_t i=0;i<echoes_.size();++i){
            const auto p=echoes_[i];
            if(reply[p]!=0xf3||reply[p+1]!=i)return false;
        }
        for(const auto &offsets:offsets_){
            values.emplace_back();
            for(auto p:offsets)values.back().push_back(reply[p]);
        }
        return true;
    }
};
}
#endif
