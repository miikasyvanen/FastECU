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
// Each page uses the same temporary DID namespace. Install only the active
// page, keep channel order stable and advance after a validated response.
class SubudsPages {
    using Channels=std::vector<std::vector<std::uint32_t>>;
    struct Page {
        Channels channels;
        SubudsPlan plan;
    };
    std::vector<Page> pages_;
    std::size_t active_=0;
    bool mpc_=false;
    unsigned splits_=0;

    bool append(const Channels &channels) {
        Page page;
        if(page.plan.build(channels,mpc_)){
            page.channels=channels;
            pages_.push_back(std::move(page));
            return true;
        }
        if(channels.size()<2)return false;
        const auto mid=channels.begin()+channels.size()/2;
        return append(Channels(channels.begin(),mid))&&append(Channels(mid,channels.end()));
    }
public:
    bool installed=false;
    bool build(const Channels &channels,bool mpc) {
        *this=SubudsPages();
        mpc_=mpc;
        if(append(channels))return true;
        pages_.clear();
        return false;
    }
    const SubudsPlan &plan() const {return pages_.at(active_).plan;}
    int count() const {return int(pages_.at(active_).channels.size());}
    int size() const {return int(pages_.size());}
    void advance() {
        if(size()>1){active_=(active_+1)%pages_.size();installed=false;}
    }
    // Bound attempts even when an ECU rejects all group reads. Never probe
    // addresses outside the operator's selected, ROM-matched channel list.
    bool split() {
        if(count()<2||splits_>=32)return false;
        const auto &channels=pages_[active_].channels;
        const auto mid=channels.begin()+channels.size()/2;
        Page left,right;
        left.channels.assign(channels.begin(),mid);
        right.channels.assign(mid,channels.end());
        if(!left.plan.build(left.channels,mpc_)||!right.plan.build(right.channels,mpc_))return false;
        pages_[active_]=std::move(left);
        pages_.insert(pages_.begin()+active_+1,std::move(right));
        ++splits_;
        installed=false;
        return true;
    }
    bool excludeSingle() {
        if(count()!=1||size()<2)return false;
        pages_.erase(pages_.begin()+active_);
        if(active_==pages_.size())active_=0;
        installed=false;
        return true;
    }
};

}
#endif
