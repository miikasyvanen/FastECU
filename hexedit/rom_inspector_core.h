#ifndef ROM_INSPECTOR_CORE_H
#define ROM_INSPECTOR_CORE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <locale>
#include <sstream>
#include <vector>
#include <utility>
#include <tuple>

namespace rom_inspector {
using Offset = std::int64_t;
constexpr Offset blockSize = 64 * 1024;
template<class T> class Result {
    T data{}; bool valid=false;
public:
    Result()=default;
    Result(const T &value):data(value),valid(true){}
    explicit operator bool() const {return valid;}
    const T &operator*() const {return data;}
};

// An element occupies width bytes; holes between elements are not part of a map.
// Logical cells may be transposed, reversed, separated by row padding,
// or be independent bit fields of the same physical byte. Geometry is
// validated once when definitions are normalized.
struct Span {
    Offset first = 0, step = 0, width = 0, count = 0;
    Offset columns = 0, rows = 0, padding = 0; // padding in storage elements
    bool swapXY = false, flipX = false, flipY = false, little = false;
    std::uint32_t mask = 0; // zero denotes the entire storage element
    std::vector<std::uint32_t> bits; // independent one-bit fields, shared byte
    Span()=default;
    Span(Offset f,Offset s,Offset w,Offset n):first(f),step(s),width(w),count(n){}
    Offset physicalColumns() const { return columns ? (swapXY ? rows : columns) : physicalCount(); }
    Offset physicalCount() const { return bits.empty() ? count : 1; }
    Offset physicalAddress(Offset index) const {
        return first + (index + (columns ? index / physicalColumns() * padding : 0)) * step;
    }
    Offset end() const {return count ? physicalAddress(physicalCount()-1)+width : first;}
    Offset logicalIndex(Offset physical) const {
        if(!columns)return physical;
        const auto cols=physicalColumns(), rs=swapXY?columns:rows;
        Offset x=physical%cols,y=physical/cols;
        if(flipY)x=cols-x-1;
        if(flipX)y=rs-y-1;
        if(swapXY)std::swap(x,y);
        return y*columns+x;
    }
    Offset address(Offset index) const {
        if(!bits.empty())return first;
        if(!columns)return physicalAddress(index);
        Offset x=index%columns,y=index/columns;
        if(swapXY)std::swap(x,y);
        const auto cols=physicalColumns(),rs=swapXY?columns:rows;
        if(flipY)x=cols-x-1;
        if(flipX)y=rs-y-1;
        return physicalAddress(y*cols+x);
    }
    Result<Offset> physicalElement(Offset pos) const {
        if(!count||step<=0||pos<first||pos>=end())return {};
        const auto delta=pos-first;
        if(delta%step>=width)return {};
        auto index=delta/step;
        if(columns){const auto cols=physicalColumns(),stride=cols+padding;
            if(index%stride>=cols)return {};
            index=index/stride*cols+index%stride;
        }
        if(index>=physicalCount())return {};
        return index;
    }
    Result<Offset> element(Offset pos) const {
        const auto i=physicalElement(pos);
        return i?Result<Offset>(logicalIndex(*i)):Result<Offset>();
    }
    std::uint32_t cellMask(Offset index) const {return bits.empty()?mask:bits.at(static_cast<std::size_t>(index));}
    std::uint32_t occupiedMask() const {
        if(bits.empty())return mask;
        std::uint32_t result=0;for(auto bit:bits)result|=bit;return result;
    }
    unsigned char maskByte(std::uint32_t m,Offset byte) const {
        if(byte<0||byte>=width||(m&&width>4))return 0;
        return m?static_cast<unsigned char>(m>>(8*(little?byte:width-byte-1))):0xff;
    }
    unsigned char byteMask(Offset pos) const {
        if(!physicalElement(pos))return 0;
        return maskByte(occupiedMask(),(pos-first)%step);
    }
};

// Both snapshots belong to the same validated definition. Ignore gaps and
// unrelated bits in strided/masked layouts, including shared axis storage.
inline bool spanModified(const Span &s,const unsigned char *current,const unsigned char *saved,Offset size){
    if(!current||!saved||s.count<=0||s.width<=0||s.step<s.width||s.first<0||s.first>=size)return false;
    const Offset end=s.end(); // normalized and bounded geometry
    if(end<=s.first||end>size)return false;
    if(std::memcmp(current+s.first,saved+s.first,static_cast<std::size_t>(end-s.first))==0)return false;
    if(!s.occupiedMask()&&s.step==s.width&&!s.padding)return true;
    const auto mask=s.occupiedMask();
    for(Offset i=0;i<s.physicalCount();++i){
        const Offset address=s.physicalAddress(i);
        for(Offset j=0;j<s.width;++j)
            if((current[address+j]^saved[address+j])&s.maskByte(mask,j))return true;
    }
    return false;
}

inline Result<Span> span(Offset base, Offset width, Offset start, Offset interval,
                                Offset count, Offset size) {
    if (base < 0 || base > size || width <= 0 || start <= 0 || interval <= 0 || count <= 0 ||
        start - 1 > (size - base) / width || interval > std::numeric_limits<Offset>::max() / width)
        return {};
    const Offset first = base + (start - 1) * width, step = width * interval;
    if (width > size - first || count - 1 > (size - first - width) / step) return {};
    return Span{first, step, width, count};
}
inline unsigned maskShift(std::uint32_t m){unsigned shift=0;if(m)while(!(m&1u)){m>>=1;++shift;}return shift;}
inline bool validMask(std::uint32_t m,Offset width){
    if(!m||width<1||width>4||std::uint64_t(m)>((std::uint64_t(1)<<(width*8))-1))return false;
    const auto shifted=std::uint64_t(m)>>maskShift(m);
    return (shifted&(shifted+1))==0;
}
inline Result<Span> layoutSpan(Offset base,Offset width,Offset start,Offset interval,
        Offset columns,Offset rows,Offset padding,bool swapXY,bool flipX,bool flipY,
        std::uint32_t mask,bool little,const std::vector<std::uint32_t> &bits,Offset size){
    if(columns<1||rows<1||columns>16384||rows>16384||padding<0||padding>size||
       (mask&&!validMask(mask,width)))return {};
    const Offset count=columns*rows;
    if(!bits.empty()){
        if(mask||width!=1||rows!=1||count!=Offset(bits.size())||bits.size()>8||padding||swapXY||flipX||flipY)return {};
        std::uint32_t seen=0;for(auto bit:bits){if(!validMask(bit,1)||(bit&(bit-1))||(seen&bit))return {};seen|=bit;}
        const auto single=span(base,width,start,interval,1,size);if(!single)return {};
        Span s=*single;s.count=count;s.bits=bits;return s;
    }
    const auto plain=span(base,width,start,interval,count,size);if(!plain)return {};
    Span s=*plain;s.mask=mask;s.little=mask&&little;
    if(padding||swapXY||flipX||flipY){
        const Offset physicalRows=swapXY?columns:rows,physicalCols=swapXY?rows:columns;
        if(padding>std::numeric_limits<Offset>::max()-physicalCols)return {};
        const Offset maxIndex=(size-s.first-width)/s.step;
        if(physicalRows>1&&padding>(maxIndex-(count-1))/(physicalRows-1))return {};
        s.columns=columns;s.rows=rows;s.padding=padding;s.swapXY=swapXY;s.flipX=flipX;s.flipY=flipY;
    }
    return s;
}
inline bool sameLayout(const Span &a,const Span &b) {
    return a.width==b.width&&a.step==b.step&&a.count==b.count&&a.columns==b.columns&&a.rows==b.rows&&
        a.padding==b.padding&&a.swapXY==b.swapXY&&a.flipX==b.flipX&&a.flipY==b.flipY&&a.mask==b.mask&&a.little==b.little&&a.bits==b.bits;
}

// Visible differences for the selected map, not matching physical file offsets.
// Compare only verified corresponding storage layouts; ignore padding and bits
// outside a field's mask. The caller supplies one pair for each stored series.
using SeriesPair = std::pair<Span,Span>;
template<class Bytes,class Read>
std::vector<unsigned char> visibleTableDifferences(const Bytes &visible,Offset start,
        const std::vector<SeriesPair> &pairs,Read readPeer) {
    std::vector<unsigned char> result(static_cast<std::size_t>(visible.size()),0);
    if(start<0||Offset(visible.size())>std::numeric_limits<Offset>::max()-start)return result;
    const Offset end=start+Offset(visible.size());
    for(const auto &pair:pairs){
        const auto &a=pair.first,&b=pair.second;
        if(a.count<=0||a.width<=0||a.step<a.width||!sameLayout(a,b))continue;
        const Offset lo=std::max(start,a.first),hi=std::min(end,a.end());
        if(lo>=hi)continue;
        const auto peer=readPeer(b.first+(lo-a.first),hi-lo);
        if(Offset(peer.size())!=hi-lo)continue;
        for(Offset p=lo;p<hi;++p)
            if((static_cast<unsigned char>(visible.at(p-start))^static_cast<unsigned char>(peer.at(p-lo)))&a.byteMask(p))
                result[static_cast<std::size_t>(p-start)]=1;
    }
    return result;
}

// Sorted intervals with a prefix maximum allow overlapping maps/axes and holes.
struct Match {int map, part; Offset element; Match(int m,int p,Offset e):map(m),part(p),element(e){}};
class AddressIndex {
    struct Entry { Span bytes; int map,part; Offset maxEnd; Entry(Span b,int m,int p):bytes(b),map(m),part(p),maxEnd(0){} };
    std::vector<Entry> entries;
public:
    void clear(){entries.clear();}
    void add(const Span &b,int map,int part){if(b.count>0)entries.emplace_back(b,map,part);}
    void finish(){std::sort(entries.begin(),entries.end(),[](const Entry&a,const Entry&b){return a.bytes.first<b.bytes.first;});Offset end=0;for(auto &e:entries){end=std::max(end,e.bytes.end());e.maxEnd=end;}}
    std::vector<Match> find(Offset pos) const {
        std::vector<Match> hits;
        auto i=std::upper_bound(entries.begin(),entries.end(),pos,[](Offset p,const Entry&e){return p<e.bytes.first;});
        while(i!=entries.begin()){--i;if(i->maxEnd<=pos)break;const auto element=i->bytes.element(pos);if(element&&i->bytes.byteMask(pos))hits.emplace_back(i->map,i->part,*element);}
        std::sort(hits.begin(),hits.end(),[](const Match&a,const Match&b){return a.map<b.map||(a.map==b.map&&a.part<b.part);});
        return hits;
    }
};

// Reads are bounded and must be exact, including the shorter image's tail.
struct BlockResult { bool ok = false; Offset count = 0, first = -1, last = -1; };
template<class Read>
BlockResult block(Read read, Offset aSize, Offset bSize, Offset pos, Offset length) {
    BlockResult r;
    if (aSize < 0 || bSize < 0 || pos < 0 || length < 0 || length > blockSize ||
        pos > std::max(aSize,bSize) || length > std::max(aSize,bSize)-pos) return r;
    const Offset an = std::min(length, std::max<Offset>(0, aSize-pos));
    const Offset bn = std::min(length, std::max<Offset>(0, bSize-pos));
    const auto a = read(0,pos,an), b = read(1,pos,bn);
    if (Offset(a.size()) != an || Offset(b.size()) != bn) return r;
    r.ok = true;
    for (Offset i=0;i<length;++i) {
        if (i >= an || i >= bn || a.at(i) != b.at(i)) {
            if (r.first < 0) r.first = pos+i;
            r.last = pos+i;
            ++r.count;
        }
    }
    return r;
}

// Half-open contiguous runs; adjacent differences across block boundaries merge.
struct DifferenceRange { Offset first, end; };
// Keep byte ranges authoritative for reports. A display row is one aligned
// word with at least one differing byte. Project to word indices, merging
// overlapping runs, so sparse changes inside one word never duplicate a row.
class DifferenceIndex {
    std::vector<DifferenceRange> ranges, wordRanges;
    std::vector<Offset> rowEnds;
    int wordWidth=1;
    const std::vector<DifferenceRange> &displayRanges() const {return wordWidth==1?ranges:wordRanges;}
    void rebuildRows(){
        wordRanges.clear();rowEnds.clear();
        if(wordWidth!=1)for(const auto &range:ranges){
            // Divide before rounding the end to avoid overflow at INT64_MAX.
            const Offset first=range.first/wordWidth,end=(range.end-1)/wordWidth+1;
            if(!wordRanges.empty()&&wordRanges.back().end>=first)
                wordRanges.back().end=std::max(wordRanges.back().end,end);
            else wordRanges.push_back({first,end});
        }
        const auto &rows=displayRanges();rowEnds.reserve(rows.size());
        Offset total=0;
        for(const auto &range:rows){total+=range.end-range.first;rowEnds.push_back(total);}
    }
public:
    void replace(std::vector<DifferenceRange> value={}) {
        ranges.clear();wordRanges.clear();rowEnds.clear();
        Offset total=0,previousEnd=0;
        for(const auto &range:value){
            if(range.first<previousEnd||range.end<=range.first||range.end-range.first>std::numeric_limits<Offset>::max()-total)return;
            total+=range.end-range.first;previousEnd=range.end;
        }
        ranges=std::move(value);rebuildRows();
    }
    void setWordWidth(int width){
        if((width!=1&&width!=2&&width!=4)||wordWidth==width)return;
        wordWidth=width;rebuildRows();
    }
    Offset size() const {return rowEnds.empty()?0:rowEnds.back();}
    std::size_t rangeCount() const {return ranges.size();}
    const DifferenceRange *rangeAt(std::size_t i) const {return i<ranges.size()?&ranges[i]:nullptr;}
    Result<Offset> offsetAt(Offset row) const {
        if(row<0||row>=size())return {};
        const auto i=static_cast<std::size_t>(std::upper_bound(rowEnds.begin(),rowEnds.end(),row)-rowEnds.begin());
        return (displayRanges()[i].first+(row-(i?rowEnds[i-1]:0)))*wordWidth;
    }
};
// Signed delta needs 64 bits for the full unsigned 32-bit range.
inline std::int64_t unsignedDifference(std::uint32_t original,std::uint32_t compared){
    return std::int64_t(compared)-std::int64_t(original);
}
inline Result<int> byteDifference(int original,int compared){
    if(original<0||original>255||compared<0||compared>255)return {};
    return int(unsignedDifference(std::uint32_t(original),std::uint32_t(compared)));
}
inline void appendDifferenceRange(std::vector<DifferenceRange> &ranges,Offset first,Offset end) {
    if(first>=end)return;
    if(!ranges.empty()&&ranges.back().end>=first)ranges.back().end=std::max(ranges.back().end,end);
    else ranges.push_back({first,end});
}

// Mark only occupied bytes, not the holes of a strided table/axis. The mask
// belongs to one bounded raw-scan block, never to the entire image.
inline void markSpan(const Span &s,Offset pos,std::vector<unsigned char> &mask) {
    const Offset end=pos+Offset(mask.size());
    if(!s.count||s.first>=end||s.end()<=pos)return;
    if(!s.columns&&s.bits.empty()&&!s.mask&&s.step==s.width){
        std::fill(mask.begin()+std::max<Offset>(0,s.first-pos),mask.begin()+std::min(end,s.end())-pos,0xff);
        return;
    }
    // Iterate only occupied elements; binary search avoids walking huge row gaps.
    Offset lo=0,hi=s.physicalCount();
    while(lo<hi){const Offset mid=lo+(hi-lo)/2;if(s.physicalAddress(mid)+s.width<=pos)lo=mid+1;else hi=mid;}
    const auto occupied=s.occupiedMask();
    for(Offset i=lo;i<s.physicalCount();++i){
        const Offset addr=s.physicalAddress(i);if(addr>=end)break;
        for(Offset p=std::max(pos,addr);p<std::min(end,addr+s.width);++p)
            mask[static_cast<std::size_t>(p-pos)]|=s.maskByte(occupied,p-addr);
    }
}

// First exact changed byte in corresponding table elements, even when the
// two physical addresses differ. Resume at relative on the next timer slice.
// A gap between elements is never treated as part of the series.
template<class Read>
BlockResult seriesDifferenceBlock(Read read,const Span &a,const Span &b,Offset &relative) {
    BlockResult r;
    if(a.count<=0||a.width<=0||a.step<a.width||!sameLayout(a,b)||relative<0)return r;
    const Offset extent=a.end()-a.first;
    if(relative>=extent){r.ok=true;return r;}
    const Offset within=relative%a.step;
    if(within>=a.width)relative+=a.step-within;
    if(relative>=extent){r.ok=true;return r;}
    const Offset length=std::min(blockSize,extent-relative);
    const auto x=read(0,a.first+relative,length),y=read(1,b.first+relative,length);
    if(Offset(x.size())!=length||Offset(y.size())!=length)return r;
    r.ok=true;
    for(Offset i=0;i<length;++i){
        if((static_cast<unsigned char>(x.at(i))^static_cast<unsigned char>(y.at(i)))&a.byteMask(a.first+relative+i)){
            r.first=r.last=a.first+relative+i;r.count=1;break;
        }
    }
    relative+=length;
    return r;
}

// Fallback for an unmatched or structurally incompatible series. Detect changed
// bytes at its physical offsets; this is NOT a comparison of calibration values.
// Holes between elements are ignored, and the shorter ROM's tail is supported.
template<class Read>
BlockResult mappedRawDifferenceBlock(Read read,const Span &a,Offset peerSize,Offset &relative) {
    BlockResult r;
    if(a.count<=0||a.width<=0||a.step<a.width||peerSize<0||relative<0)return r;
    const Offset extent=a.end()-a.first;
    if(relative>=extent){r.ok=true;return r;}
    const Offset within=relative%a.step;
    if(within>=a.width)relative+=a.step-within;
    if(relative>=extent){r.ok=true;return r;}
    const Offset pos=a.first+relative,length=std::min(blockSize,extent-relative);
    const Offset n=std::min(length,std::max<Offset>(0,peerSize-pos));
    const auto x=read(0,pos,length),y=read(1,pos,n);
    if(Offset(x.size())!=length||Offset(y.size())!=n)return r;
    r.ok=true;
    for(Offset i=0;i<length;++i)if(a.byteMask(pos+i)&&(i>=n||((static_cast<unsigned char>(x.at(i))^static_cast<unsigned char>(y.at(i)))&a.byteMask(pos+i)))){
        r.first=r.last=pos+i;r.count=1;break;
    }
    relative+=length;return r;
}

// All raw differences not already represented by same-offset comparable
// table/axis bytes. Retain relocated, incompatible and unmapped ranges.
template<class Read>
BlockResult uncoveredDifferenceBlock(Read read,Offset aSize,Offset bSize,Offset pos,Offset length,
                                     const std::vector<Span> &covered,std::vector<DifferenceRange> &ranges) {
    BlockResult r;
    if(aSize<0||bSize<0||pos<0||length<0||length>blockSize||
       pos>std::max(aSize,bSize)||length>std::max(aSize,bSize)-pos)return r;
    const Offset an=std::min(length,std::max<Offset>(0,aSize-pos)),bn=std::min(length,std::max<Offset>(0,bSize-pos));
    const auto a=read(0,pos,an),b=read(1,pos,bn);
    if(Offset(a.size())!=an||Offset(b.size())!=bn)return r;
    std::vector<unsigned char> mask(static_cast<std::size_t>(length),0);
    for(const auto &s:covered)markSpan(s,pos,mask);
    r.ok=true;Offset start=-1;
    for(Offset i=0;i<length;++i){
        const bool changed=(i>=an||i>=bn)?mask[static_cast<std::size_t>(i)]!=0xff:((static_cast<unsigned char>(a.at(i))^static_cast<unsigned char>(b.at(i)))&~mask[static_cast<std::size_t>(i)]);
        if(changed){if(start<0)start=pos+i;if(r.first<0)r.first=pos+i;r.last=pos+i;++r.count;}
        else if(start>=0){appendDifferenceRange(ranges,start,pos+i);start=-1;}
    }
    if(start>=0)appendDifferenceRange(ranges,start,pos+length);
    return r;
}

// Export exactly the completed address ranges. Read in bounded blocks, retain
// file offsets for relocated Flash layouts and represent absent tail bytes as --.
inline void appendReportHex(std::string &out,Offset value,int digits,bool prefix) {
    if(value<0){out+="--";return;}
    if(prefix)out+="0x";
    static const char hex[]="0123456789ABCDEF";
    char text[16];int n=0;auto v=static_cast<std::uint64_t>(value);
    do{text[n++]=hex[v&15];v>>=4;}while(v);
    while(n<digits)text[n++]='0';
    while(n)out+=text[--n];
}
template<class Read,class Address,class FileOffset,class Write>
bool writeDifferenceRange(Read read,Offset aSize,Offset bSize,const DifferenceRange &range,
                          Address address,FileOffset fileOffset,Write write) {
    if(aSize<0||bSize<0||range.first<0||range.end<=range.first||range.end>std::max(aSize,bSize))return false;
    for(Offset pos=range.first;pos<range.end;){
        const Offset n=std::min(blockSize,range.end-pos);
        const Offset an=std::min(n,std::max<Offset>(0,aSize-pos)),bn=std::min(n,std::max<Offset>(0,bSize-pos));
        const auto a=read(0,pos,an),b=read(1,pos,bn);
        if(Offset(a.size())!=an||Offset(b.size())!=bn)return false;
        std::string text;text.reserve(static_cast<std::size_t>(n)*48);
        for(Offset i=0;i<n;++i){
            const Offset p=pos+i;
            const int av=i<an?static_cast<unsigned char>(a.at(i)):-1;
            const int bv=i<bn?static_cast<unsigned char>(b.at(i)):-1;
            if(av==bv)return false; // a stale/inconsistent range is never exported
            const Offset addr=address(p),af=av<0?-1:fileOffset(0,p),bf=bv<0?-1:fileOffset(1,p);
            if(addr<0||(av>=0&&af<0)||(bv>=0&&bf<0))return false;
            appendReportHex(text,addr,6,true);text+='\t';
            appendReportHex(text,af,6,true);text+='\t';
            appendReportHex(text,bf,6,true);text+='\t';
            appendReportHex(text,av,2,false);text+='\t';
            appendReportHex(text,bv,2,false);text+='\n';
        }
        if(!write(text))return false;
        pos+=n;
    }
    return true;
}

inline Result<double> decode(const unsigned char *bytes, int width, bool little,
                                    bool sign, bool floating) {
    if (!bytes || width < 1 || width > 4 || (floating && width != 4)) return {};
    std::uint32_t bits = 0;
    for (int i=0;i<width;++i) bits = (bits<<8) | bytes[little ? width-1-i : i];
    double value = bits;
    if (floating) {
        static_assert(sizeof(float)==4,"IEEE float32 required");
        float f;
        std::memcpy(&f,&bits,4);
        value = f;
    } else if (sign && (bits & (std::uint32_t(1) << (width*8-1)))) {
        value = std::int64_t(bits) - (std::int64_t(1) << (width*8));
    }
    if (!std::isfinite(value)) return {};
    return value;
}

inline Result<std::vector<unsigned char>> encode(double value,int width,bool little,bool sign,bool floating) {
    if(!std::isfinite(value)||width<1||width>4||(floating&&width!=4))return {};
    std::uint32_t bits=0;
    if(floating){
        if(std::abs(value)>std::numeric_limits<float>::max())return {};
        const float f=static_cast<float>(value);std::memcpy(&bits,&f,4);
    }else{
        const double rounded=std::round(value);
        const double lo=sign?-std::ldexp(1.0,width*8-1):0.0;
        const double hi=std::ldexp(1.0,width*8-(sign?1:0))-1;
        if(rounded<lo||rounded>hi)return {};
        bits=static_cast<std::uint32_t>(static_cast<std::int64_t>(rounded));
    }
    std::vector<unsigned char> out(static_cast<std::size_t>(width));
    for(int i=0;i<width;++i)out[little?i:width-1-i]=static_cast<unsigned char>(bits>>(8*i));
    return out;
}

// Read-only decimal presentation. Words are anchored to the beginning of
// each displayed row. A short trailing word is not zero padded or decoded.
inline Result<std::uint32_t> displayUnsigned(const unsigned char *bytes,Offset available,int width,bool little){
    if(!bytes||available<width||(width!=1&&width!=2&&width!=4))return {};
    const auto value=decode(bytes,width,little,false,false);
    return value?Result<std::uint32_t>(static_cast<std::uint32_t>(*value)):Result<std::uint32_t>();
}
inline int displayCharsPerByte(int width){return width==1?4:3;}
// Numeric words are always aligned to file offset zero. Round the row size
// down to a whole word; preserve the requested HEX row size separately.
inline int displayBytesPerLine(int requested,int width){
    const int count=std::max(1,std::min(4096,requested));
    return width==2||width==4?std::max(width,count-count%width):count;
}

// Masked storage uses unsigned extracted values (RomRaider's AND/shift).
inline Result<double> decodeCell(const Span &s,Offset index,const unsigned char *bytes,bool little,bool sign,bool floating){
    if(!bytes||index<0||index>=s.count||s.width<1||s.width>4)return {};
    const auto mask=s.cellMask(index);
    if(!mask)return decode(bytes,int(s.width),little,sign,floating);
    if(floating||!validMask(mask,s.width)||(s.width>1&&s.little!=little))return {};
    std::uint32_t word=0;for(int i=0;i<s.width;++i)word=(word<<8)|bytes[little?s.width-1-i:i];
    return double((word&mask)>>maskShift(mask));
}
inline bool mergeCell(const Span &s,Offset index,const unsigned char *source,unsigned char *target){
    if(!source||!target||index<0||index>=s.count||s.width<1)return false;
    const auto mask=s.cellMask(index);
    for(Offset i=0;i<s.width;++i){const auto m=s.maskByte(mask,i);target[i]=static_cast<unsigned char>((target[i]&~m)|(source[i]&m));}
    return true;
}
inline Result<std::vector<unsigned char>> encodeCellRaw(const Span &s,Offset index,double value,bool little,bool sign,bool floating,const unsigned char *before){
    if(index<0||index>=s.count)return {};
    const auto mask=s.cellMask(index);
    if(!mask)return encode(value,int(s.width),little,sign,floating);
    if(!before||floating||!validMask(mask,s.width)||(s.width>1&&s.little!=little)||!std::isfinite(value))return {};
    const auto shift=maskShift(mask);const auto raw=std::round(value);
    if(raw<0||raw>double(mask>>shift))return {};
    auto source=encode(double(std::uint32_t(raw)<<shift),int(s.width),little,false,false);
    if(!source)return {};
    std::vector<unsigned char> out(before,before+s.width);
    if(!mergeCell(s,index,(*source).data(),out.data()))return {};
    return out;
}
// Accumulate independent writes to a shared byte without allowing conflicts.
// A failed assignment leaves the accumulated byte unchanged.
struct MaskedByteEdit {
    unsigned char value=0, mask=0;
    bool assign(unsigned char before,unsigned char data,unsigned char selected){
        if(!selected)return true;
        if((value^data)&mask&selected)return false;
        if(!mask)value=before;
        value=static_cast<unsigned char>((value&~selected)|(data&selected));
        mask|=selected;return true;
    }
};
inline bool cellDiffers(const Span &s,Offset index,const unsigned char *a,const unsigned char *b){
    if(!a||!b||index<0||index>=s.count)return false;
    const auto mask=s.cellMask(index);
    for(Offset i=0;i<s.width;++i)if((a[i]^b[i])&s.maskByte(mask,i))return true;
    return false;
}

// Exact technical metadata from the resolved definition and its XML fragments.
// Field order is fixed; no digest collisions or arithmetic equivalence guesses.
using DefinitionFields = std::vector<std::pair<std::string,std::string>>;
inline std::string definitionMismatch(const DefinitionFields &a,const DefinitionFields &b) {
    if(a.empty() || b.empty()) return "definition metadata unavailable";
    if(a.size()!=b.size()) return "definition structure";
    for(std::size_t i=0;i<a.size();++i) {
        if(a[i].first!=b[i].first) return "definition structure";
        if(a[i].second!=b[i].second) return a[i].first;
    }
    return {};
}

// The sign is always Compared ROM minus Original ROM, regardless of cursor side.
inline Result<double> difference(const Result<double> &first,const Result<double> &second) {
    if(!first||!second)return {};
    const double d=*second-*first;
    if(!std::isfinite(d))return {};
    return d==0?0:d;
}

// Read-only scaling: reject unsupported syntax, instead of silently yielding zero.
// Existing XML parsers supply the expression. No code evaluation or third XML parser.
class Expression {
    const std::string &s; std::size_t p=0; double x; bool ok=true;
    void ws() { while(p<s.size() && (s[p]==' ' || s[p]=='\t' || s[p]=='\n' || s[p]=='\r')) ++p; }
    bool take(char c) { ws(); if(p<s.size()&&s[p]==c){++p;return true;}return false; }
    double atom(int depth) {
        if(depth>64){ok=false;return 0;}
        if(take('+'))return atom(depth+1);
        if(take('-'))return -atom(depth+1);
        if(take('(')){double v=sum(depth+1);if(!take(')'))ok=false;return v;}
        if(take('x'))return x;
        ws(); const auto first=p;
        while(p<s.size()&&s[p]>='0'&&s[p]<='9')++p;
        if(p<s.size()&&s[p]=='.'){++p;while(p<s.size()&&s[p]>='0'&&s[p]<='9')++p;}
        if(p==first){ok=false;return 0;}
        if(p<s.size()&&(s[p]=='e'||s[p]=='E')){++p;if(p<s.size()&&(s[p]=='+'||s[p]=='-'))++p;while(p<s.size()&&s[p]>='0'&&s[p]<='9')++p;}
        std::istringstream in(s.substr(first,p-first)); in.imbue(std::locale::classic()); double v=0; in>>v;
        if(!in||!in.eof())ok=false;
        return v;
    }
    double product(int d){double v=atom(d);while(ok){if(take('*'))v*=atom(d);else if(take('/')){double n=atom(d);if(n==0)ok=false;else v/=n;}else break;}return v;}
    double sum(int d){double v=product(d);while(ok){if(take('+'))v+=product(d);else if(take('-'))v-=product(d);else break;}return v;}
public:
    Expression(const std::string &text,double value):s(text),x(value){}
    Result<double> value(){if(s.size()>4096||!std::isfinite(x))return {};double v=sum(0);ws();if(!ok||p!=s.size()||!std::isfinite(v))return {};return v;}
};
inline Result<double> scaled(const std::string &expression,double raw){return Expression(expression,raw).value();}


// Physical-to-storage conversion shared by single-cell and clipboard edits.
inline Result<std::vector<unsigned char>> encodeScaled(const std::string &forward,const std::string &inverse,
        double physical,int width,bool little,bool sign,bool floating) {
    if(forward.empty()||inverse.empty())return {};
    const auto raw=scaled(inverse,physical);if(!raw)return {};
    const auto bytes=encode(*raw,width,little,sign,floating);if(!bytes)return {};
    const auto roundTrip=decode((*bytes).data(),width,little,sign,floating);
    if(!roundTrip||!scaled(forward,*roundTrip))return {};
    return bytes;
}

struct ByteStatistics { double entropy=0; Offset zeros=0, erased=0; };
inline ByteStatistics byteStatistics(const unsigned char *data,Offset size) {
    ByteStatistics result;if(!data||size<=0)return result;
    Offset histogram[256]={};for(Offset i=0;i<size;++i)++histogram[data[i]];
    result.zeros=histogram[0];result.erased=histogram[255];
    for(Offset n:histogram)if(n){const double p=double(n)/double(size);result.entropy-=p*std::log2(p);}
    return result;
}

// Guided discovery, not proof of a calibration map. Search only a specific
// physical layout: ascending X, ascending Y (if present), then row-major data.
// Alignment, storage type and shape are explicitly chosen by the operator.
struct TableCandidate { Offset x,y,data; };
struct CandidateSearch {
    std::vector<TableCandidate> candidates;
    bool limited=false;
    // Relative byte offset of the next possible X-axis start, not the end
    // of the previous candidate. Overlapping candidates must not be skipped.
    Offset nextStart=-1;
};
inline CandidateSearch findCandidateTables(const unsigned char *data,Offset length,int width,bool little,bool sign,bool floating,
                                            int columns,int rows,std::size_t maxResults=200,
                                            Offset budget=16*1024*1024) {
    CandidateSearch out;
    if(!data||length<=0||width<1||width>4||(floating&&width!=4)||columns<4||columns>128||rows<1||rows>128||!maxResults||budget<=0)return out;
    const Offset points=Offset(columns)*rows,yCount=rows>1?rows:0,extent=(columns+yCount+points)*width;
    Offset run=0;double previous=0;Offset inspected=0;
    for(Offset p=0;p+width<=length;p+=width){
        const auto v=decode(data+p,width,little,sign,floating);
        if(!v){run=0;continue;}
        run=run&&*v>previous?run+1:1;previous=*v;
        if(run<columns)continue;
        const Offset start=p-Offset(columns-1)*width;
        if(extent>length-start)break;
        const Offset yStart=start+Offset(columns)*width,dataStart=yStart+yCount*width;
        bool ok=true;double last=0;
        for(Offset i=0;i<yCount;++i){const auto a=decode(data+yStart+i*width,width,little,sign,floating);++inspected;
            if(!a||(i&&*a<=last)){ok=false;break;}last=*a;}
        bool varied=false;double first=0;
        if(ok)for(Offset i=0;i<points;++i){const auto a=decode(data+dataStart+i*width,width,little,sign,floating);++inspected;
            if(!a){ok=false;break;}if(!i)first=*a;else if(*a!=first)varied=true;}
        if(ok&&varied)out.candidates.push_back({start,yCount?yStart:-1,dataStart});
        if(out.candidates.size()>=maxResults||inspected>=budget){
            // All starts through 'start' have been considered. Restarting
            // at start+width reconstructs the ascending run for the next start.
            if(start+width<=length-extent){out.limited=true;out.nextStart=start+width;}
            break;
        }
    }
    return out;
}

// SH7254R descriptor directories. Pointer/count encoding is independent of
// the unknown storage type, endian and scaling of the referenced tables.
// This is a structural hypothesis only; no ROM bytes are modified.
enum class DescriptorLayout { Leading12, Trailing12, Leading20, Trailing16, DensoCurve, DensoSurface };
inline const char *descriptorLayoutName(DescriptorLayout layout) {
    switch(layout){
    case DescriptorLayout::Leading12:return "LEADING_12";
    case DescriptorLayout::Trailing12:return "TRAILING_12";
    case DescriptorLayout::Leading20:return "LEADING_20";
    case DescriptorLayout::Trailing16:return "TRAILING_16";
    case DescriptorLayout::DensoCurve:return "DENSO_CURVE";
    case DescriptorLayout::DensoSurface:return "DENSO_SURFACE";
    }
    return "UNKNOWN";
}
// Denso records encode data storage and a linear conversion. Hitachi records
// intentionally leave these unknown. Denso axes use big-endian float32.
enum class DescriptorStorage { Unknown, Float32, UInt8, UInt16 };
inline DescriptorStorage descriptorXmlType(const std::string &storage,const std::string &endian){
    if(endian!="big")return DescriptorStorage::Unknown;
    if(storage=="float"||storage=="float32")return DescriptorStorage::Float32;
    if(storage=="uint8")return DescriptorStorage::UInt8;
    if(storage=="uint16")return DescriptorStorage::UInt16;
    return DescriptorStorage::Unknown;
}
struct DescriptorCandidate {
    Offset address=-1,x=-1,y=-1,data=-1;
    int columns=0,rows=0,size=0;
    DescriptorLayout layout=DescriptorLayout::Leading12;
    DescriptorStorage storage=DescriptorStorage::Unknown;
    double multiplier=1,addition=0;
    DescriptorCandidate()=default;
    DescriptorCandidate(Offset a,Offset xa,Offset ya,Offset d,int nx,int ny,int n,DescriptorLayout l,
            DescriptorStorage t=DescriptorStorage::Unknown,double m=1,double b=0):
        address(a),x(xa),y(ya),data(d),columns(nx),rows(ny),size(n),layout(l),storage(t),multiplier(m),addition(b){}
};
struct DescriptorRow {
    DescriptorCandidate candidate;
    std::size_t cluster; // zero based, independent of UI pagination
    unsigned alternates; // bit per competing layout at the same address
};
struct DescriptorSearch {
    std::vector<DescriptorRow> rows;
    std::size_t clusters=0,standalone=0,candidates=0,transitions=0;
};
// A directory record is evidence for a map, not the map itself. Use
// referenced ROM offsets and dimensions as the identity. Several records
// (including different layouts or clusters) can reference the same table.
// Keep all source row indices and never merge distinct geometry at one address.
struct DescriptorMap {
    Offset data,x,y;
    int columns,rows;
    std::vector<std::size_t> references;
};
inline std::vector<DescriptorMap> collectDescriptorMaps(const DescriptorSearch &found){
    using Key=std::tuple<Offset,Offset,Offset,int,int>;
    std::map<Key,std::vector<std::size_t>> groups;
    for(std::size_t i=0;i<found.rows.size();++i){
        const auto &c=found.rows[i].candidate;
        groups[Key(c.data,c.x,c.y,c.columns,c.rows)].push_back(i);
    }
    std::vector<DescriptorMap> maps;maps.reserve(groups.size());
    for(auto &entry:groups){
        const auto &key=entry.first;
        maps.push_back({std::get<0>(key),std::get<1>(key),std::get<2>(key),
                        std::get<3>(key),std::get<4>(key),std::move(entry.second)});
    }
    return maps; // sorted by the actual data target address
}
// XML matching is separate from discovery: removing known records before
// assembling clusters would break real directory chains. Only data storage
// is used for overlap; axes can legitimately be shared by unrelated maps.
enum class DescriptorXmlStatus { Defined, Partial, Overlap, Unknown };
enum class DescriptorXmlFilter { All, HideDefined, UnknownOnly, Conflicts };
inline bool descriptorXmlVisible(DescriptorXmlStatus status,DescriptorXmlFilter filter){
    switch(filter){
    case DescriptorXmlFilter::All:return true;
    case DescriptorXmlFilter::HideDefined:return status!=DescriptorXmlStatus::Defined;
    case DescriptorXmlFilter::UnknownOnly:return status==DescriptorXmlStatus::Unknown;
    case DescriptorXmlFilter::Conflicts:return status==DescriptorXmlStatus::Partial||status==DescriptorXmlStatus::Overlap;
    }
    return false;
}
struct DescriptorXmlMatch {
    DescriptorXmlStatus status=DescriptorXmlStatus::Unknown;
    std::vector<int> maps; // indices of all definitions at the strongest match level
    int uniqueDefinedMap() const {return status==DescriptorXmlStatus::Defined&&maps.size()==1?maps.front():-1;}
};
// Check actual physical elements of a normalized XML span, not its bounding
// box (which may contain holes). The candidate extent is a minimum 1 byte
// per element, as in discovery; the real extent is not known from a pointer.
inline bool descriptorDataOverlap(const Span &s,Offset begin,Offset end){
    if(s.count<=0||s.step<=0||s.width<=0||begin>=end||end<=s.first||begin>=s.end())return false;
    Offset lo=0,hi=s.physicalCount();
    while(lo<hi){const Offset mid=lo+(hi-lo)/2;
        if(s.physicalAddress(mid)+s.width<=begin)lo=mid+1;else hi=mid;
    }
    return lo<s.physicalCount()&&s.physicalAddress(lo)<end;
}
class DescriptorXmlIndex {
    struct Entry {
        int map,columns,rows;
        Span data,x,y;
        Offset xmlDataAddress,first,maxEnd;
        bool hasY;
        DescriptorStorage dataStorage;bool floatAxes;
    };
    std::vector<Entry> entries;
    static bool axisMatches(const Span &axis,Offset address,int count){
        return axis.count==count&&axis.first==address;
    }
public:
    // Addresses in Span refer to actual stored elements (startpos applied).
    // Retain the declared XML data base too: a match only to that base is
    // partial, not proof of the descriptor's physical storage geometry.
    void add(int map,const Span &data,const Span &x,const Span &y,int columns,int rows,
             Offset xmlDataAddress=-1,bool hasY=false,DescriptorStorage dataStorage=DescriptorStorage::Unknown,bool floatAxes=false){
        if(data.count<=0||data.width<=0||data.step<data.width||data.first<0)return;
        const Offset first=xmlDataAddress>=0?std::min(data.first,xmlDataAddress):data.first;
        entries.push_back({map,columns,rows,data,x,y,xmlDataAddress,first,0,hasY||y.count>0,dataStorage,floatAxes});
    }
    void finish(){
        std::sort(entries.begin(),entries.end(),[](const Entry &a,const Entry &b){return a.first<b.first;});
        Offset end=0;for(auto &entry:entries){end=std::max(end,entry.data.end());entry.maxEnd=end;}
    }
    DescriptorXmlMatch find(const DescriptorMap &c,int dataWidth=1,int axisWidth=0,DescriptorStorage storage=DescriptorStorage::Unknown) const {
        DescriptorXmlMatch match;
        if(c.data<0||c.columns<1||c.rows<1)return match;
        const Offset count=Offset(c.columns)*c.rows;
        if(dataWidth<1||dataWidth>4||count>(std::numeric_limits<Offset>::max()-c.data)/dataWidth)return match;
        const Offset end=c.data+count*dataWidth;
        auto it=std::lower_bound(entries.begin(),entries.end(),end,[](const Entry &e,Offset p){return e.first<p;});
        while(it!=entries.begin()){
            --it;if(it->maxEnd<=c.data)break;
            const auto &e=*it;
            const bool sameStart=e.data.first==c.data;
            DescriptorXmlStatus status=DescriptorXmlStatus::Unknown;
            if(sameStart||e.xmlDataAddress==c.data){
                const bool yMatches=c.rows==1?(!e.hasY&&c.y<0):axisMatches(e.y,c.y,c.rows);
                const bool exact=sameStart&&e.columns==c.columns&&e.rows==c.rows&&e.data.count==count&&
                    axisMatches(e.x,c.x,c.columns)&&yMatches&&
                    (!axisWidth||(e.data.width==dataWidth&&e.x.width==axisWidth&&(c.rows==1||e.y.width==axisWidth)))&&
                    (storage==DescriptorStorage::Unknown||(storage==e.dataStorage&&e.floatAxes));
                status=exact?DescriptorXmlStatus::Defined:DescriptorXmlStatus::Partial;
            }else if(descriptorDataOverlap(e.data,c.data,end))status=DescriptorXmlStatus::Overlap;
            if(status==DescriptorXmlStatus::Unknown||status>match.status)continue;
            if(status<match.status){match.status=status;match.maps.clear();}
            match.maps.push_back(e.map);
        }
        std::sort(match.maps.begin(),match.maps.end());
        return match;
    }
};
// A geometry match can still have an XML layout not expressible by the
// simple contiguous numeric research preview. Do not copy its scaling into
// a different layout. Such maps remain accessible in the normal XML viewer.
inline bool descriptorPreviewLayout(const Span &s){
    return s.count>0&&s.width>0&&s.width<=4&&s.step==s.width&&!s.padding&&
        !s.swapXY&&!s.flipX&&!s.flipY&&!s.mask&&s.bits.empty();
}
constexpr Offset descriptorDefaultStart=0x10000,descriptorDefaultEnd=0x80000,descriptorDefaultFloor=0x10000;
constexpr Offset descriptorMaxWindow=8*1024*1024;
constexpr int descriptorMaxPoints=255;
inline Offset descriptorU32(const unsigned char *p) {
    return (Offset(p[0])<<24)|(Offset(p[1])<<16)|(Offset(p[2])<<8)|Offset(p[3]);
}
inline DescriptorSearch findDescriptorClusters(const unsigned char *bytes,Offset length,
        Offset base,Offset imageSize,Offset pointerFloor) {
    DescriptorSearch out;
    if(!bytes||base<0||length<12||length>descriptorMaxWindow||imageSize<base||
       length>imageSize-base||pointerFloor<0||pointerFloor>=imageSize)return out;
    using Layout=DescriptorLayout;
    const Layout order[]={Layout::Leading12,Layout::Trailing12,Layout::Leading20,Layout::Trailing16};
    std::map<Offset,std::vector<DescriptorCandidate>> byAddress;
    // Java's source checks at least one byte per element, not a proven
    // uint16/float extent. The preview separately checks the actual width.
    auto inside=[imageSize,pointerFloor](Offset a,int count){return a>=pointerFloor&&a<=imageSize-count;};
    auto countAt=[](const unsigned char *p){return p[0]>=2&&!p[1]&&!p[2]&&!p[3];};
    for(Offset p=(4-base%4)%4;p<=length-12;p+=4){
        const auto *b=bytes+p;const Offset address=base+p;
        auto add=[&](Layout layout,int size,int xCount,int yCount,Offset x,Offset y,Offset data){
            byAddress[address].push_back({address,x,y,data,xCount,yCount,size,layout});++out.candidates;
        };
        if(countAt(b)){
            const int ny=b[0];const Offset y=descriptorU32(b+4),data=descriptorU32(b+8);
            if(inside(y,ny)&&inside(data,ny))add(Layout::Leading12,12,ny,1,y,-1,data);
            if(length-p>=20&&countAt(b+8)){
                const int nx=b[8];const Offset x=descriptorU32(b+12),v=descriptorU32(b+16);
                if(inside(y,ny)&&inside(x,nx)&&inside(v,nx*ny))add(Layout::Leading20,20,nx,ny,x,y,v);
            }
        }
        if(countAt(b+8)){
            const int n=b[8];const Offset data=descriptorU32(b),axis=descriptorU32(b+4);
            if(inside(data,n)&&inside(axis,n))add(Layout::Trailing12,12,n,1,axis,-1,data);
        }
        if(length-p>=16&&b[12]>=2&&b[13]>=2&&!b[14]&&!b[15]){
            const int nx=b[12],ny=b[13];const Offset data=descriptorU32(b),x=descriptorU32(b+4),y=descriptorU32(b+8);
            if(inside(data,nx*ny)&&inside(x,nx)&&inside(y,ny))add(Layout::Trailing16,16,nx,ny,x,y,data);
        }
    }
    auto sameLayoutRun=[&](const DescriptorCandidate &first){
        std::size_t run=0;
        for(Offset cursor=first.address;;cursor+=first.size){
            const auto next=byAddress.find(cursor);if(next==byAddress.end())break;
            const auto &at=next->second;
            if(std::none_of(at.begin(),at.end(),[&](const DescriptorCandidate &c){return c.layout==first.layout&&c.size==first.size;}))break;
            ++run;
        }
        return run;
    };
    // Source Java chooses the longest same-layout run, then larger record,
    // and continues same-layout before a transition in LAYOUT_ORDER. Since
    // starts are ordered and chains contiguous, a single covered end is
    // equivalent to the original list of covered half-open intervals.
    Offset coveredUntil=base;
    for(const auto &entry:byAddress){
        if(entry.first<coveredUntil)continue;
        const DescriptorCandidate *pick=nullptr;std::size_t bestRun=0;
        for(const auto &c:entry.second){
            const auto run=sameLayoutRun(c);
            if(!pick||run>bestRun||(run==bestRun&&c.size>pick->size)){pick=&c;bestRun=run;}
        }
        const auto firstRow=out.rows.size();
        std::size_t transitions=0;
        while(pick){
            unsigned alternates=0;
            for(const auto &c:byAddress.find(pick->address)->second)
                if(c.layout!=pick->layout)alternates|=1u<<static_cast<unsigned>(c.layout);
            out.rows.push_back({*pick,out.clusters,alternates});
            coveredUntil=pick->address+pick->size;
            const auto previous=pick->layout;
            pick=nullptr;
            const auto next=byAddress.find(coveredUntil);if(next==byAddress.end())break;
            for(const auto &c:next->second)if(c.layout==previous){pick=&c;break;}
            if(!pick)for(auto layout:order){
                for(const auto &c:next->second)if(c.layout==layout){pick=&c;break;}
                if(pick)break;
            }
            if(pick&&pick->layout!=previous)++transitions;
        }
        if(out.rows.size()-firstRow<2){out.rows.resize(firstRow);++out.standalone;}
        else{++out.clusters;out.transitions+=transitions;}
    }
    return out;
}

// Denso SH705x directory layout, independently verified against the supplied
// table-finder MapDefinition factory. Unlike Hitachi it has a type marker
// and, for integer data, an optional curve / mandatory surface float pair.
inline int descriptorStorageWidth(DescriptorStorage storage){
    switch(storage){
    case DescriptorStorage::Float32:return 4;
    case DescriptorStorage::UInt8:return 1;
    case DescriptorStorage::UInt16:return 2;
    default:return 0;
    }
}
inline Result<DescriptorCandidate> densoDescriptor(const unsigned char *b,Offset remaining,
        Offset address,Offset imageSize,Offset floor){
    if(!b||remaining<12||address<0||floor<0||b[0]||b[1]<2)return {};
    const bool surface=b[3]!=0;
    int nx=b[1],ny=1,size=12,marker=b[2];
    Offset x=descriptorU32(b+4),y=-1,data=descriptorU32(b+8);
    if(surface){
        if(remaining<20||b[2]||b[3]<2||b[17]||b[18]||b[19])return {};
        ny=b[3];y=data;data=descriptorU32(b+12);marker=b[16];size=20;
    }
    const auto storage=marker==0?DescriptorStorage::Float32:marker==4?DescriptorStorage::UInt8:
        marker==8?DescriptorStorage::UInt16:DescriptorStorage::Unknown;
    const int width=descriptorStorageWidth(storage);if(!width)return {};
    double multiplier=1,addition=0;
    if(marker&&(surface||(remaining>size&&b[size]))){
        if(remaining<size+8)return {};
        const auto m=decode(b+size,4,false,false,true),a=decode(b+size+4,4,false,false,true);
        if(!m||!a||!*m)return {};
        multiplier=*m;addition=*a;size+=8;
    }else if(marker&&!surface&&remaining==size){
        // No lookahead: ambiguous whether an integer conversion was truncated.
        return {};
    }
    auto inside=[&](Offset p,Offset n,int w){return p>=floor&&bool(span(p,w,1,1,n,imageSize));};
    if(!inside(x,nx,4)||(surface&&!inside(y,ny,4))||!inside(data,Offset(nx)*ny,width))return {};
    return DescriptorCandidate{address,x,y,data,nx,ny,size,surface?DescriptorLayout::DensoSurface:DescriptorLayout::DensoCurve,storage,multiplier,addition};
}
inline DescriptorSearch findDensoDescriptorClusters(const unsigned char *bytes,Offset length,
        Offset base,Offset imageSize,Offset floor){
    DescriptorSearch out;
    if(!bytes||base<0||length<12||length>descriptorMaxWindow||imageSize<base||length>imageSize-base||floor<0||floor>=imageSize)return out;
    Offset p=(4-base%4)%4;
    while(p<=length-12){
        const Offset chainStart=p;const auto first=out.rows.size();
        while(p<=length-12){
            const auto c=densoDescriptor(bytes+p,length-p,base+p,imageSize,floor);
            if(!c)break;
            if(out.rows.size()>first&&out.rows.back().candidate.layout!=(*c).layout)++out.transitions;
            out.rows.push_back({*c,out.clusters,0});++out.candidates;p+=(*c).size;
        }
        if(out.rows.size()-first>=2){++out.clusters;continue;}
        if(out.rows.size()>first){++out.standalone;out.rows.resize(first);}
        p=chainStart+4;
    }
    return out;
}
// Do not silently choose conflicting conversion metadata from duplicate records.
inline Result<DescriptorCandidate> descriptorTypedMetadata(const DescriptorSearch &found,const DescriptorMap &map){
    if(map.references.empty())return {};
    const auto &c=found.rows.at(map.references.front()).candidate;
    if(c.storage==DescriptorStorage::Unknown)return {};
    for(auto ref:map.references){const auto &other=found.rows.at(ref).candidate;
        if(c.storage!=other.storage||c.multiplier!=other.multiplier||c.addition!=other.addition)return {};
    }
    return c;
}

// Preview unverified contiguous data/axes without modifying the ROM. A
// forward formula can be previewed even when its inverse is unknown; export
// requires that the declared inverse round-trips every displayed stored value.
enum class CandidatePreviewError { None, Geometry, Raw, Forward };
struct CandidatePreview {
    CandidatePreviewError error=CandidatePreviewError::Geometry;
    std::vector<double> values;
    bool reversible=false;
};
inline CandidatePreview previewCandidateSeries(const unsigned char *data,Offset size,
        Offset address,Offset count,int width,bool little,bool sign,bool floating,
        const std::string &forward,const std::string &inverse) {
    CandidatePreview out;
    if(!data||size<0||count<1||count>descriptorMaxPoints*descriptorMaxPoints||
       (width<1||width>4)||(floating&&(width!=4||sign))||
       !span(address,width,1,1,count,size))return out;
    out.values.reserve(static_cast<std::size_t>(count));
    out.reversible=!inverse.empty();
    for(Offset i=0;i<count;++i){
        const auto *cell=data+address+i*width;
        const auto raw=decode(cell,width,little,sign,floating);
        if(!raw){out.error=CandidatePreviewError::Raw;out.values.clear();out.reversible=false;return out;}
        const auto value=scaled(forward,*raw);
        if(!value){out.error=CandidatePreviewError::Forward;out.values.clear();out.reversible=false;return out;}
        out.values.push_back(*value);
        if(out.reversible){
            const auto back=scaled(inverse,*value);
            const auto bytes=back?encode(*back,width,little,sign,floating):Result<std::vector<unsigned char>>();
            out.reversible=bytes&&std::equal((*bytes).begin(),(*bytes).end(),cell);
        }
    }
    out.error=CandidatePreviewError::None;
    return out;
}

// 0 = RomRaider, 1 = EcuFlash. Disabled/unconfigured bases never run.
template<class Try>
bool selectDefinition(bool rr, bool ef, bool rrPrimary, Try attempt) {
    const int primary=rrPrimary?0:1, secondary=1-primary;
    return ((primary==0?rr:ef)&&attempt(primary)) || ((secondary==0?rr:ef)&&attempt(secondary));
}
} // namespace rom_inspector
#endif
