#ifndef FASTECU_DEFINITION_NORMALIZED_H
#define FASTECU_DEFINITION_NORMALIZED_H
#include "definition_resolver.h"
#include <cstdint>
#include <limits>
#include <cctype>
#include <cstdlib>
#include <cerrno>

namespace definition_resolver {
using Offset=std::int64_t;
// The existing editor uses linear cells and a uint16_t cell index. Validate
// the complete footprint, not just the first byte, before exposing a table.
struct Span { Offset first=0, step=0, width=0, count=0; };
inline bool span(Offset base, Offset width, Offset start, Offset interval, Offset count, Offset size, Span &out) {
    if (size<0 || size>std::numeric_limits<std::uint32_t>::max() || base<0 || base>size || width<=0 || start<1 || interval<1 || count<1 || count>65536 ||
        start-1>(size-base)/width || interval>std::numeric_limits<Offset>::max()/width ||
        start>std::numeric_limits<std::uint32_t>::max() || interval>std::numeric_limits<std::uint32_t>::max()) return false;
    const Offset first=base+(start-1)*width, step=width*interval;
    if (width>size-first || count-1>(size-first-width)/step || first>std::numeric_limits<std::uint32_t>::max()) return false;
    out.first=first; out.step=step; out.width=width; out.count=count;
    return true;
}
inline std::string fallback(const std::string &value,const std::string &otherwise){return value.empty()?otherwise:value;}
inline Offset integer(const std::string &s,int base){
    if(s.empty()||s[0]=='-'||std::isspace(static_cast<unsigned char>(s[0])))return -1;
    char *end=nullptr;errno=0;const auto n=std::strtoll(s.c_str(),&end,base);
    return errno||end!=s.c_str()+s.size()||n<0?-1:n;
}
inline int width(const std::string &s){
    if(s=="uint8"||s=="int8")return 1;
    if(s=="uint16"||s=="int16")return 2;
    if(s=="uint24"||s=="int24")return 3;
    if(s=="uint32"||s=="int32"||s=="float"||s=="float32")return 4;
    return 0;
}
inline bool boolean(const std::string &text,bool &value){
    std::string s=text;for(auto &c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if(s.empty()||s=="false"||s=="0"){value=false;return true;}
    if(s=="true"||s=="1"){value=true;return true;}
    return false;
}
inline std::string maskText(const Node &n){return fallback(n.attr("mask"),fallback(n.attr("bitmask"),n.attr("bitMask")));}
inline bool linearGeometry(const Node &n,std::string &reason) {
    const auto skip=fallback(n.attr("skipCells"),n.attr("skipcells"));
    bool swap=false,flipX=false,flipY=false;
    if ((!skip.empty() && integer(skip,10)!=0) ||
        !boolean(n.attr("swapxy"),swap) || !boolean(n.attr("flipx"),flipX) || !boolean(n.attr("flipy"),flipY) ||
        swap || flipX || flipY || !maskText(n).empty()) {
        reason="layout requires a mask, padding or axis transform unsupported by the legacy editor";
        return false;
    }
    return true;
}
struct Scale {
    std::string label,unit,storage,endian,from,to,format,minimum,maximum,fine,coarse;
    std::vector<std::string> choices,labels;
};
struct Series {
    std::string type,name,address,logparam,start="1",interval="1";
    Offset count=1;
    bool present=false;
    std::vector<Scale> scales;
    std::vector<std::string> fixed;
    Span layout;
};
struct Table {std::string name,category,type,description;Series data,x,y;Offset columns=1,rows=1;};
inline std::string cleanHex(std::string s){s.erase(std::remove_if(s.begin(),s.end(),[](unsigned char c){return std::isspace(c);}),s.end());return s;}
inline bool validHex(const std::string &s){return !s.empty()&&s.size()%2==0&&std::all_of(s.begin(),s.end(),[](unsigned char c){return std::isxdigit(c)!=0;});}
// XML ID is a lookup key; identify the ROM using its actual internal ID.
inline bool matchesIdentity(const std::string &bytes,const std::string &address,const std::string &identity) {
    const auto pos=integer(address,16);
    if (pos<0 || std::uint64_t(pos)>bytes.size() || identity.empty()) return false;
    const auto offset=std::size_t(pos);
    if (identity.size()<=bytes.size()-offset && bytes.compare(offset,identity.size(),identity)==0) return true;
    if (!validHex(identity) || identity.size()/2>bytes.size()-offset) return false;
    for (std::size_t i=0;i<identity.size()/2;++i)
        if (static_cast<unsigned char>(bytes[offset+i])!=integer(identity.substr(i*2,2),16)) return false;
    return true;
}
inline Scale scaling(const Node &series,const Node &n,bool rr){
    Scale s;s.label=fallback(n.attr("category"),fallback(n.attr("name"),"Default"));
    s.storage=fallback(n.attr("storagetype"),series.attr("storagetype"));if(s.storage=="float32")s.storage="float";
    s.endian=fallback(n.attr("endian"),fallback(series.attr("endian"),"big"));
    s.unit=n.attr("units");s.from=fallback(n.attr(rr?"expression":"toexpr"),"x");s.to=n.attr(rr?"to_byte":"frexpr");if(s.to.empty()&&s.from=="x")s.to="x";
    s.format=n.attr("format");s.minimum=fallback(n.attr("min"),series.attr("minvalue"));s.maximum=fallback(n.attr("max"),series.attr("maxvalue"));
    s.fine=n.attr("fineincrement");s.coarse=n.attr(rr?"coarseincrement":"inc");
    for(const auto &v:n.children)if(v.tag=="data"&&s.storage=="bloblist"){
        s.labels.push_back(v.attr("name"));s.choices.push_back(cleanHex(fallback(v.attr("value"),v.attr("data"))));
    }
    if(series.attr("type")=="Switch"){
        s.storage="bloblist";s.labels.clear();s.choices.clear();
        for(const auto &v:series.children)if(v.tag=="state"){
            s.labels.push_back(v.attr("name"));s.choices.push_back(cleanHex(v.attr("data")));
        }
    }
    return s;
}
inline bool series(const Node &n,const Node &rom,bool rr,Offset count,Offset size,Series &out,std::string &reason){
    if(!n.conflict.empty()){reason=n.conflict;return false;}
    out.present=true;out.type=n.attr("type");out.name=n.attr("name");out.count=count;out.logparam=n.attr("logparam");
    if(count<1||count>65536){reason="invalid dimensions";return false;}
    if(!linearGeometry(n,reason))return false;
    if(out.type.find("Static")==0){
        for(const auto &v:n.children)if(v.tag=="data")out.fixed.push_back(v.text);
        if(Offset(out.fixed.size())!=count || std::any_of(out.fixed.begin(),out.fixed.end(),[](const std::string &v){return v.empty()||v.find(',')!=std::string::npos;})) {reason="invalid static axis";return false;}
        if(!n.attr("scaling").empty()&&!rr){
            for(const auto &s:rom.children)if(s.tag=="scaling"&&s.attr("name")==n.attr("scaling")){if(!s.conflict.empty()){reason=s.conflict;return false;}out.scales.push_back(scaling(n,s,rr));break;}
            if(out.scales.empty()){reason="missing static axis scaling";return false;}
        }else if(const auto *s=n.child("scaling"))out.scales.push_back(scaling(n,*s,rr));
        else if(!n.attr("units").empty())out.scales.push_back(scaling(n,n,rr));
        return true;
    }
    out.address=n.attr(rr?"storageaddress":"address");out.start=fallback(n.attr("startpos"),"1");out.interval=fallback(n.attr("interval"),"1");
    if(!rr&&!n.attr("scaling").empty()){
        const Node *found=nullptr;
        for(const auto &s:rom.children)if(s.tag=="scaling"&&s.attr("name")==n.attr("scaling")){found=&s;break;}
        if(!found){reason="missing scaling "+n.attr("scaling");return false;}
        if(!found->conflict.empty()){reason=found->conflict;return false;}
        Node sc=*found;
        if(const auto *inlineScale=n.child("scaling"))sc=merge(sc,*inlineScale);
        if(!sc.conflict.empty()){reason=sc.conflict;return false;}
        if(!linearGeometry(sc,reason))return false;
        out.scales.push_back(scaling(n,sc,rr));
    }else{
        for(const auto &s:n.children)if(s.tag=="scaling"){
            if(!s.conflict.empty()){reason=s.conflict;return false;}
            if(!linearGeometry(s,reason))return false;
            out.scales.push_back(scaling(n,s,rr));
        }
        if(out.scales.empty()&&n.attr("type")=="Switch")out.scales.push_back(scaling(n,n,rr));
    }
    if(out.scales.empty()){reason="missing scaling";return false;}
    const auto start=integer(out.start,16),interval=integer(out.interval,16);
    if(start<1||interval<1){reason="invalid geometry";return false;}
    // Canonicalize hexadecimal geometry (1 and 0x01 are equivalent).
    auto canonicalHex=[](Offset value){std::string text;do{text.insert(text.begin(),"0123456789abcdef"[value%16]);value/=16;}while(value);return text;};
    out.start=canonicalHex(start);out.interval=canonicalHex(interval);
    // Select the explicit default; otherwise the first declared alternative.
    const auto preferred=std::find_if(out.scales.begin(),out.scales.end(),[](const Scale &s){return s.label=="Default";});
    if(preferred!=out.scales.end())std::rotate(out.scales.begin(),preferred,preferred+1);
    // Only the preferred scaling is exposed through the existing QStringLists.
    // Alternative scaling selection is a separate editor feature.
    auto &s=out.scales.front();
    int w=width(s.storage);
    if(s.storage=="bloblist"){
        if(count!=1||start!=1||interval!=1||s.choices.empty()||s.choices.size()!=s.labels.size()||s.choices.front().size()>510){reason="invalid selectable";return false;}
        w=int(s.choices.front().size()/2);
        std::set<std::string> labels;
        for(std::size_t i=0;i<s.choices.size();++i){
            auto &label=s.labels[i];std::replace(label.begin(),label.end(),',',':');
            if(label.empty()||!labels.insert(label).second||!validHex(s.choices[i])||int(s.choices[i].size())!=w*2){reason="invalid selectable label/value";return false;}
        }
    }else if(!w||(s.endian!="big"&&s.endian!="little")||(s.storage=="float"&&s.endian!="big")||s.to.empty()){
        reason="unsupported storage, endian or missing inverse scaling";return false;
    }
    if(!span(integer(out.address,16),w,start,interval,count,size,out.layout)){
        reason="address outside ROM or invalid geometry";return false;
    }
    return true;
}
inline bool normalizeTableLogical(const Node &n,const Node &rom,bool rr,Offset size,Table &t,std::string &reason){
    t.name=n.attr("name");t.type=n.attr("type");t.category=n.attr("category");t.description=n.childText("description");
    if(!n.conflict.empty()){reason=n.conflict;return false;}
    if(n.attr(rr?"storageaddress":"address").empty()){reason="template without ROM address";return false;}
    const Node *x=nullptr,*y=nullptr;
    for(const auto &a:n.children)if(a.tag=="table"){
        if(role(a)=="X"){if(x){reason="ambiguous X axis";return false;}x=&a;}
        else if(role(a)=="Y"){if(y){reason="ambiguous Y axis";return false;}y=&a;}
        else {reason="unknown axis type";return false;}
    }
    auto axisCount=[&](const Node *a,const std::string &dim)->Offset{
        if(!a)return 1;
        const auto count=rr?fallback(n.attr(dim),fallback(a->attr(dim),a->attr("elements"))):a->attr("elements");
        return integer(count,10);
    };
    if(t.type=="3D"){
        t.columns=axisCount(x,"sizex");t.rows=axisCount(y,"sizey");
        // The current Y-axis reader always reads ROM bytes, not static labels.
        if(!x||!y||y->attr("type").find("Static")==0||t.columns<2||t.rows<2){reason="missing or unsupported 3D axis";return false;}
        if(!series(*x,rom,rr,t.columns,size,t.x,reason)||!series(*y,rom,rr,t.rows,size,t.y,reason))return false;
    }else if(t.type=="2D"){
        if((!x&&!y)||(x&&y)){reason="ambiguous 2D axis";return false;}
        const auto *a=x?x:y;t.columns=axisCount(a,x?"sizex":"sizey");
        if(!series(*a,rom,rr,t.columns,size,t.x,reason))return false;
        if(t.columns==1){reason="single-element 2D axis unsupported by the legacy editor";return false;}
    }else if(t.type=="1D"||t.type=="Switch"||t.type=="Selectable"){
        if(x||y){reason="unexpected scalar axis";return false;}
    }else{reason="unsupported table type: "+t.type;return false;}
    if(t.columns<1||t.rows<1||t.columns>16384||t.rows>16384||t.columns*t.rows>65536||t.columns*t.rows>size){reason="invalid dimensions";return false;}
    if(!series(n,rom,rr,t.columns*t.rows,size,t.data,reason))return false;
    // Axes use the scalar numeric reader, not the bloblist decoder.
    for(const auto *axis : {&t.x,&t.y})
        if(axis->present&&axis->fixed.empty()&&(axis->scales.empty()||axis->scales.front().storage=="bloblist")){reason="unsupported axis storage";return false;}
    if(t.data.scales.front().storage=="bloblist")t.type="Selectable";
    else if(t.type=="Selectable"||t.type=="Switch"){reason="missing selectable values";return false;}
    return true;
}
// Keep the existing padded legacy representation for the 160 KiB WRX02
// ROM. The loader supplies the logical size only when the old open path
// actually inserts that padding. Do not introduce a new programming layout.
inline bool normalizeTable(const Node &n,const Node &rom,bool rr,Offset size,Table &t,std::string &reason) {
    Table parsed;
    if(!normalizeTableLogical(n,rom,rr,size,parsed,reason))return false;
    t=std::move(parsed);return true;
}
} // namespace definition_resolver
#endif
