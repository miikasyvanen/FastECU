#ifndef FASTECU_WRX02_LAYOUT_H
#define FASTECU_WRX02_LAYOUT_H
#include <cstdint>
#include <algorithm>
#include <vector>

namespace wrx02_layout {
using Offset = std::int64_t;
constexpr Offset compactSize = 0x28000;
constexpr Offset expandedSize = 0x30000;
constexpr Offset ramStart = 0x20000;
constexpr Offset ramEnd = 0x28000;
constexpr Offset gap = ramEnd - ramStart;
inline bool validSize(Offset size) { return size==compactSize || size==expandedSize; }
// Dense comparison space contains only the two flash banks. The file and ECU
// addresses remain distinct. -1 denotes RAM padding or an out-of-range byte.
inline Offset denseOffset(Offset size, Offset file) {
    if (!validSize(size) || file<0 || file>=size) return -1;
    if (size==compactSize || file<ramStart) return file;
    return file>=ramEnd ? file-gap : -1;
}
inline Offset fileOffset(Offset size, Offset dense) {
    if (!validSize(size) || dense<0 || dense>=compactSize) return -1;
    return size==expandedSize && dense>=ramStart ? dense+gap : dense;
}
inline Offset flashAddress(Offset dense) { return fileOffset(expandedSize,dense); }
inline Offset peerOffset(Offset from, Offset to, Offset file) { return fileOffset(to,denseOffset(from,file)); }
// Read at most two contiguous chunks, even when crossing the RAM boundary.
// Works with QByteArray and std::vector; incomplete reads fail atomically.
template<class Read>
auto readDense(Read read, Offset size, Offset pos, Offset length) -> decltype(read(pos,length)) {
    using Bytes = decltype(read(pos,length));
    Bytes out;
    if (!validSize(size) || pos<0 || length<0 || pos>compactSize || length>compactSize-pos) return out;
    if (!length) return out;
    const auto first=std::min(length,pos<ramStart?ramStart-pos:length);
    out=read(fileOffset(size,pos),first);
    if (Offset(out.size())!=first) return Bytes{};
    if (first<length) {
        const auto tail=read(fileOffset(size,pos+first),length-first);
        if (Offset(tail.size())!=length-first) return Bytes{};
        out.resize(length);
        std::copy(tail.begin(),tail.end(),out.begin()+first);
    }
    return out;
}
// Highlight exactly the corresponding logical flash bytes, never padding.
// A failed peer read leaves that section unmarked instead of inventing differences.
template<class Bytes,class Read>
std::vector<unsigned char> visibleDifferences(const Bytes &shown,Offset first,Offset ownSize,Offset peerSize,Read read) {
    std::vector<unsigned char> flags(shown.size(),0);
    if(!validSize(ownSize)||!validSize(peerSize)||first<0||first>ownSize||Offset(shown.size())>ownSize-first)return flags;
    Offset pos=0;
    while(pos<Offset(shown.size())) {
        const auto file=first+pos;
        const auto dense=denseOffset(ownSize,file);
        if(dense<0){++pos;continue;}
        Offset length=1;
        while(pos+length<Offset(shown.size())&&denseOffset(ownSize,file+length)==dense+length)++length;
        const auto bytes=readDense(read,peerSize,dense,length);
        if(Offset(bytes.size())==length)for(Offset i=0;i<length;++i)
            flags[static_cast<std::size_t>(pos+i)]=static_cast<unsigned char>(bytes.at(i)!=shown.at(pos+i));
        pos+=length;
    }
    return flags;
}
// Raw runs are collected in dense space. Do not display a contiguous range
// across two disjoint ECU flash banks.
template<class Ranges>
void splitAtFlashGap(Ranges &ranges) {
    for(auto it=ranges.begin();it!=ranges.end();++it){
        if(it->first<ramStart&&it->end>ramStart){
            const auto end=it->end;it->end=ramStart;
            ranges.insert(it+1,typename Ranges::value_type{ramStart,end});break;
        }
    }
}
// Offline preparation only. The RAM hole is not part of the flash image.
// Accept exactly the two known lengths, preserve all flash bytes, and never
// mutate the caller's document. No checksum or write authorization implied.
template<class Byte>
bool prepareExpanded(const std::vector<Byte> &input,std::vector<Byte> &output) {
    if(!validSize(Offset(input.size())))return false;
    std::vector<Byte> prepared=input;
    if(Offset(input.size())==compactSize)prepared.insert(prepared.begin()+ramStart,gap,static_cast<Byte>(0xff));
    else std::fill(prepared.begin()+ramStart,prepared.begin()+ramEnd,static_cast<Byte>(0xff));
    output.swap(prepared);return true;
}
}
#endif
