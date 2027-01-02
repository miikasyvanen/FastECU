#ifndef ECU_LOGGER_CORE_H
#define ECU_LOGGER_CORE_H

// Read-only logger protocol and conversion helpers. No transport ownership here.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace ecu_logger {
using Bytes = std::vector<std::uint8_t>;

// Deliberately small expression language: arithmetic, parentheses and integer
// masks/shifts used by logger definitions. Never execute arbitrary XML text.
class Expression {
public:
    Expression(const std::string &text, double x) : text_(text), x_(x) {}
    bool evaluate(double &out) {
        if (text_.empty() || text_.size() > 256 || !std::isfinite(x_)) return false;
        out = bitOr(0);
        space();
        return ok_ && pos_ == text_.size() && std::isfinite(out);
    }
private:
    const std::string &text_; double x_; std::size_t pos_ = 0; bool ok_ = true;
    void space() { while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t')) ++pos_; }
    bool take(const char *token) {
        space(); const auto len = std::strlen(token);
        if (text_.compare(pos_, len, token) != 0) return false;
        pos_ += len; return true;
    }
    double fail() { ok_ = false; return 0; }
    bool integer(double n, std::uint32_t &out) {
        if (!std::isfinite(n) || n < 0 || n > 4294967295.0 || std::floor(n) != n) { ok_=false; return false; }
        out=static_cast<std::uint32_t>(n); return true;
    }
    double binary(double a, double b, char op) {
        std::uint32_t u=0,v=0;
        if (!integer(a,u) || !integer(b,v)) return fail();
        switch(op) {
        case '&': return u & v; case '|': return u | v; case '^': return u ^ v;
        case '<': return v < 32 ? double(std::uint32_t(u << v)) : fail();
        case '>': return v < 32 ? double(u >> v) : fail();
        default: return fail();
        }
    }
    double bitOr(int d) { double a=bitXor(d); while(ok_ && take("|")) a=binary(a,bitXor(d),'|'); return a; }
    double bitXor(int d) { double a=bitAnd(d); while(ok_ && take("^")) a=binary(a,bitAnd(d),'^'); return a; }
    double bitAnd(int d) { double a=shift(d); while(ok_ && take("&")) a=binary(a,shift(d),'&'); return a; }
    double shift(int d) { double a=add(d); while(ok_) { if(take("<<")) a=binary(a,add(d),'<'); else if(take(">>")) a=binary(a,add(d),'>'); else break; } return a; }
    double add(int d) { double a=mul(d); while(ok_) { if(take("+")) a+=mul(d); else if(take("-")) a-=mul(d); else break; } return a; }
    double mul(int d) { double a=unary(d); while(ok_) { if(take("*")) a*=unary(d); else if(take("/")) { const double b=unary(d); if(b==0) return fail(); a/=b; } else if(take("%")) { const double b=unary(d); if(b==0) return fail(); a=std::fmod(a,b); } else break; } return a; }
    double unary(int d) {
        if(d>32) return fail();
        if(take("+")) return unary(d+1);
        if(take("-")) return -unary(d+1);
        if(take("(")) { const double a=bitOr(d+1); if(!take(")")) return fail(); return a; }
        if(take("if(")){
            const double lhs=bitOr(d+1);
            bool match=false;
            if(take("=="))match=lhs==bitOr(d+1);
            else if(take(">"))match=lhs>bitOr(d+1);
            else if(take("<"))match=lhs<bitOr(d+1);
            else return fail();
            if(!take(","))return fail();
            const double yes=bitOr(d+1);
            if(!take(","))return fail();
            const double no=bitOr(d+1);
            if(!take(")"))return fail();
            return match?yes:no;
        }
        if(take("x")) return x_;
        space();
        if(pos_>=text_.size()) return fail();
        if(text_.compare(pos_,2,"0x")==0 || text_.compare(pos_,2,"0X")==0) {
            pos_+=2; const auto begin=pos_; std::uint64_t value=0;
            while(pos_<text_.size()) { const char c=text_[pos_]; const int n=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1; if(n<0)break; value=value*16+unsigned(n); if(value>0xffffffffULL)return fail(); ++pos_; }
            return pos_==begin?fail():double(value);
        }
        const auto begin=pos_;
        while(pos_<text_.size() && ((text_[pos_]>='0'&&text_[pos_]<='9')||text_[pos_]=='.')) ++pos_;
        if(begin==pos_)return fail();
        if(pos_<text_.size()&&(text_[pos_]=='e'||text_[pos_]=='E')) { ++pos_; if(pos_<text_.size()&&(text_[pos_]=='+'||text_[pos_]=='-'))++pos_; while(pos_<text_.size()&&text_[pos_]>='0'&&text_[pos_]<='9')++pos_; }
        std::istringstream input(text_.substr(begin,pos_-begin)); input.imbue(std::locale::classic()); double n=0;
        if(!(input>>n)||!input.eof()||!std::isfinite(n))return fail();
        return n;
    }
};
inline bool evaluate(const std::string &expr, double x, double &out) { return Expression(expr,x).evaluate(out); }
// <address bit="N"> (logger.dtd, RomRaider EcuParameterConvertorImpl.convert):
// the value is a single-bit test on the raw bytes read big-endian unsigned,
// ignoring the conversion formula and the storage type. Applies only for
// 0 <= bit <= 31; returns false otherwise so the caller falls back to the
// normal decode/evaluate path.
inline bool bitTest(const Bytes &bytes, int bit, double &out) {
    if (bit < 0 || bit > 31) return false;
    std::uint32_t u = 0;
    for (std::uint8_t b : bytes) u = (u << 8) | b;
    out = (u & (1u << bit)) ? 1.0 : 0.0;
    return true;
}

struct Storage { int width=0; bool signedValue=false; bool floatValue=false; bool littleEndian=false; };
inline Storage storage(const std::string &s, int fallback) {
    Storage t;
    if(s.empty()) { t.width=fallback; return t; }
    if(s=="float"||s=="float32") {t.width=4;t.floatValue=true;return t;}
    std::string bits;
    if(s.compare(0,4,"uint")==0)bits=s.substr(4);
    else if(s.compare(0,3,"int")==0){bits=s.substr(3);t.signedValue=true;}
    else return t;
    if(bits=="8")t.width=1;else if(bits=="16")t.width=2;else if(bits=="24")t.width=3;else if(bits=="32")t.width=4;
    return t;
}
inline bool decode(const Bytes &bytes, Storage type, double &value) {
    if(type.width<1||type.width>4||bytes.size()!=static_cast<std::size_t>(type.width))return false;
    std::uint32_t raw=0; for(std::size_t i=0;i<bytes.size();++i)
        raw=(raw<<8)|bytes[type.littleEndian?bytes.size()-1-i:i];
    if(type.floatValue) { if(type.width!=4||sizeof(float)!=4||!std::numeric_limits<float>::is_iec559)return false; float f;std::memcpy(&f,&raw,4);value=f; }
    else {value=raw;if(type.signedValue&&(raw&(std::uint32_t(1)<<(type.width*8-1))))value-=double(std::uint64_t(1)<<(type.width*8));}
    return std::isfinite(value);
}
inline Bytes canFrame(std::uint32_t id, const Bytes &payload) {
    Bytes out{std::uint8_t(id>>24),std::uint8_t(id>>16),std::uint8_t(id>>8),std::uint8_t(id)};
    out.insert(out.end(),payload.begin(),payload.end()); return out;
}
inline Bytes ssmFrame(std::uint8_t target, std::uint8_t tester,const Bytes &payload) {
    if(payload.empty()||payload.size()>255)return {};
    Bytes out{0x80,target,tester,static_cast<std::uint8_t>(payload.size())};out.insert(out.end(),payload.begin(),payload.end());
    unsigned sum=0;for(auto b:out)sum+=b;out.push_back(std::uint8_t(sum));return out;
}
inline Bytes ssmRequest(const std::vector<std::uint32_t> &addresses) {
    if(addresses.empty()||addresses.size()>4)return {};
    Bytes p{0xa8,0x00};for(auto a:addresses) {if(a>0xffffff)return {};p.push_back(std::uint8_t(a>>16));p.push_back(std::uint8_t(a>>8));p.push_back(std::uint8_t(a));} return p;
}
// Returns an addressed, checksum-verified SSM2 payload from fragmented input.
// Echoes and foreign frames are discarded, not mistaken for ECU data.
inline bool ssmPayload(Bytes &buffer, std::uint8_t target,std::uint8_t tester,Bytes &payload) {
    payload.clear();
    while(!buffer.empty()) {
        if(buffer.front()!=0x80){buffer.erase(buffer.begin());continue;}
        // An adapter can echo just a prefix of the transmitted frame. Do
        // not wait for its length or consume the following reply as echo.
        if(buffer.size()<2)return false;
        if(buffer[1]!=tester){buffer.erase(buffer.begin());continue;}
        if(buffer.size()<3)return false;
        if(buffer[2]!=target){buffer.erase(buffer.begin());continue;}
        if(buffer.size()<4)return false;
        const std::size_t length=std::size_t(buffer[3])+5;
        if(buffer.size()<length)return false;
        unsigned sum=0;for(std::size_t i=0;i<length-1;++i)sum+=buffer[i];
        const bool valid=buffer[1]==tester&&buffer[2]==target&&std::uint8_t(sum)==buffer[length-1]&&length>5;
        if(valid)payload.assign(buffer.begin()+4,buffer.begin()+length-1);
        buffer.erase(buffer.begin(),buffer.begin()+(valid?length:1));
        if(valid)return true;
    }return false;
}
inline bool canPayload(const Bytes &frame,std::uint32_t id,Bytes &payload) {
    payload.clear();if(frame.size()<5)return false;
    const std::uint32_t actual=(std::uint32_t(frame[0])<<24)|(std::uint32_t(frame[1])<<16)|(std::uint32_t(frame[2])<<8)|frame[3];
    if(actual!=id)return false;
    payload.assign(frame.begin()+4,frame.end());return true;
}
// SSM initialization payload is identical after stripping the four-byte CAN
// identifier or SSM2 header: service, three metadata bytes, five ECU ID bytes,
// followed by the supported-parameter bitmap. Never infer identity from ROM UI.
inline std::string ssmEcuId(const Bytes &payload,bool can) {
    if(payload.size()<9||payload[0]!=(can?0xea:0xff))return {};
    if(std::all_of(payload.begin()+4,payload.begin()+9,[](uint8_t v){return v==0;})||
       std::all_of(payload.begin()+4,payload.begin()+9,[](uint8_t v){return v==0xff;}))return {};
    static const char digits[]="0123456789ABCDEF";
    std::string id;for(std::size_t i=4;i<9;++i){id+=digits[payload[i]>>4];id+=digits[payload[i]&15];}return id;
}
inline bool validEcuId(const std::string &id) {
    return id.size()==10&&std::all_of(id.begin(),id.end(),[](char c){return (c>='0'&&c<='9')||(c>='A'&&c<='F');})&&id!="0000000000"&&id!="FFFFFFFFFF";
}
enum class LoggerRoute { Primary, Engine, Transmission, VehicleInfo };

inline bool loggerEndpoint(bool can,bool tcu,std::uint32_t tester,std::uint32_t module) {
    if(!can)return tester==0xf0&&module==(tcu?0x18u:0x10u);
    if(tcu)return tester==0x7e1&&module==0x7e9;
    return (tester==0x7e0&&module==0x7e8)||(tester==0x7a2&&module==0x7aa);
}

struct MaskedAddress {
    std::uint64_t pattern,mask;
    std::vector<std::uint32_t> addresses;
};

// The caller validates the five-byte hex strings. Never use a partial ID
// for identity checks, saved profiles or reconnect.
template<class P>
inline const std::vector<std::uint32_t> *addressFor(const P &p,const std::string &id,
                                                    const MaskedAddress **matched=nullptr) {
    if(matched)*matched=nullptr;
    if(!validEcuId(id))return nullptr;
    const auto exact=p.byEcu.find(id);
    if(exact!=p.byEcu.end())return &exact->second;
    if(p.masked.empty())return nullptr;
    const auto value=std::strtoull(id.c_str(),nullptr,16);
    const MaskedAddress *best=nullptr;
    unsigned specificity=0;
    bool conflict=false;
    for(const auto &rule:p.masked){
        if(((value^rule.pattern)&rule.mask)!=0)continue;
        unsigned bits=0;
        for(auto mask=rule.mask;mask;mask&=mask-1)++bits;
        if(bits>specificity){
            best=&rule;specificity=bits;conflict=false;
        }else if(bits==specificity&&best&&best->addresses!=rule.addresses)conflict=true;
    }
    if(conflict||!best)return nullptr;
    if(matched)*matched=best;
    return &best->addresses;
}

// ISO15765 supplies an assembled reply, without the four-byte CAN ID here.
inline std::string vehicleVin(const Bytes &payload,bool uds=false) {
    if(payload.size()!=20)return {};
    if(uds){
        if(payload[0]!=0x62||payload[1]!=0xf1||payload[2]!=0x90)return {};
    }else if(payload[0]!=0x49||payload[1]!=2||payload[2]!=1)return {};
    std::string vin;
    for(std::size_t i=3;i<payload.size();++i){
        const auto c=payload[i];
        if(!((c>='0'&&c<='9')||(c>='A'&&c<='Z'&&c!='I'&&c!='O'&&c!='Q')))return {};
        vin+=static_cast<char>(c);
    }
    return vin=="00000000000000000"?std::string():vin;
}

// Mode 09: each additional CAL ID occupies a complete 16-byte record.
inline std::string obdCalId(const Bytes &payload) {
    if(payload.size()>=3&&payload[0]==0x49&&payload[1]==4&&payload[2]>1){
        if(payload.size()!=3u+16u*payload[2])return {};
        std::string result;
        for(std::size_t offset=3;offset<payload.size();offset+=16){
            Bytes record{0x49,4,1};
            record.insert(record.end(),payload.begin()+offset,payload.begin()+offset+16);
            const auto id=obdCalId(record);
            if(id.empty())return {};
            if(!result.empty())result+=", ";
            result+=id;
        }
        return result;
    }
    if(payload.size()<4||payload.size()>19||payload[0]!=0x49||payload[1]!=4||payload[2]!=1)return {};
    std::size_t end=payload.size();while(end>3&&(payload[end-1]==0||payload[end-1]==' '||payload[end-1]==0xff))--end;
    std::string id;for(std::size_t i=3;i<end;++i){const auto c=payload[i];if(c<0x21||c>0x7e)return {};id+=static_cast<char>(c);}return id;
}
// Mode 09 PID 06: record count followed by four binary bytes per CVN.
inline std::string obdCvn(const Bytes &payload) {
    if(payload.size()<7||payload[0]!=0x49||payload[1]!=6||payload.size()!=3u+4u*payload[2])return {};
    static const char digits[]="0123456789ABCDEF";
    std::string result;
    for(std::size_t i=3;i<payload.size();++i){
        if(i>3&&(i-3)%4==0)result+=", ";
        result+=digits[payload[i]>>4];result+=digits[payload[i]&15];
    }
    return result;
}
inline bool ssmAdvertised(const Bytes &init,int byte,int bit) {
    // XML index is relative to the byte after the response service (legacy
    // parse_log_value_list removes the 4-byte header and the response SID).
    if(byte<8||bit<0||bit>7)return false;
    const auto at=static_cast<std::size_t>(byte)+1;
    return at<init.size()&&(init[at]&(1u<<bit));
}
inline bool ssmAvailable(const Bytes &init,const std::string &id,const std::vector<std::string> &ids,int byte,int bit) {
    if(!validEcuId(id)||(!ids.empty()&&std::find(ids.begin(),ids.end(),id)==ids.end()))return false;
    return (byte==-1&&bit==-1)||ssmAdvertised(init,byte,bit);
}
// OBD supported-PID responses use a 32-bit bitmap, MSB = base+1.
inline bool obdSupported(const Bytes &payload,unsigned base,unsigned pid) {
    if(base>224||pid<=base||pid>base+32||payload.size()!=6||payload[0]!=0x41||payload[1]!=base)return false;
    const unsigned bit=pid-base-1;return (payload[2+bit/8]&(0x80>>(bit%8)))!=0;
}
// Some standard OBD PIDs contain two quantities; a definition may describe
// only the first one (e.g. a wideband oxygen sensor). Do not accept arbitrary lengths.
inline int obdWireWidth(unsigned pid,int valueWidth) {
    if(pid==0x44)return 2; // Commanded equivalence ratio, one uint16.
    if((pid>=0x14&&pid<=0x1b))return 2;
    if((pid>=0x24&&pid<=0x2b)||(pid>=0x34&&pid<=0x3b))return 4;
    return valueWidth;
}
inline bool valueBytes(const Bytes &reply,bool obd,unsigned pid,int width,Bytes &out) {
    out.clear();if(width<1||width>4)return false;
    const int prefix=obd?2:1,wire=obd?obdWireWidth(pid,width):width;
    if(wire<width||reply.size()!=static_cast<std::size_t>(prefix+wire)||reply[0]!=(obd?0x41:0xe8)||(obd&&reply[1]!=pid))return false;
    out.assign(reply.begin()+prefix,reply.begin()+prefix+width);return true;
}
inline std::string csvCell(const std::string &value) {
    std::string out="\"";for(char c:value){if(c=='"')out+='"';out+=c;}out+='"';return out;
}
} // namespace ecu_logger
#endif
