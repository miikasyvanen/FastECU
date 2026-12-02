#include "hexedit/rom_inspector_core.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
using namespace rom_inspector;

static std::vector<unsigned char> load(const char *path) {
    std::ifstream in(path,std::ios::binary);
    assert(in);
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
int main(int argc,char **argv) {
    int tests=0;
    const auto a=span(0x10,2,2,3,4,0x100);
    const auto b=span(0x30,2,2,3,4,0x100);
    assert(a&&b&&(*a).first==0x12&&(*a).end()==0x26&&sameLayout(*a,*b));++tests;
    for(auto pos : {0x12,0x13,0x18,0x19,0x1e,0x1f,0x24,0x25}) {assert((*a).element(pos));++tests;}
    for(auto pos : {0x11,0x14,0x17,0x1a,0x20,0x26}) {assert(!(*a).element(pos));++tests;}
    assert(!span(-1,1,1,1,1,8)&&!span(0,0,1,1,1,8)&&!span(0,1,0,1,1,8));++tests;
    assert(!span(7,2,1,1,1,8)&&!span(0,2,1,1,5,8)&&!span(0,2,1,std::numeric_limits<Offset>::max(),1,8));++tests;
    AddressIndex idx;idx.add(*a,0,0);idx.add(*span(0x12,1,1,1,2,0x100),1,1);idx.finish();
    auto hits=idx.find(0x13);assert(hits.size()==2&&hits[0].element==0&&hits[1].element==1&&hits[1].part==1);++tests;
    assert(idx.find(0x14).empty()&&idx.find(0x25).size()==1);++tests;
    for(int mask=0;mask<8;++mask) {
        std::vector<int> attempts;const bool rr=mask&1,ef=mask&2,primary=mask&4;
        assert(selectDefinition(rr,ef,primary,[&](int n){attempts.push_back(n);return true;})==(rr||ef));
        assert(attempts.size()==std::size_t(rr||ef));if(rr&&ef)assert(attempts.front()==(primary?0:1));++tests;
        attempts.clear();assert(!selectDefinition(rr,ef,primary,[&](int n){attempts.push_back(n);return false;}));
        assert(attempts.size()==std::size_t(rr+ef));if(rr&&ef)assert(attempts[0]==(primary?0:1)&&attempts[1]!=attempts[0]);++tests;
    }
    const unsigned char bytes[]={0x80,0x01,0x00,0x00};
    assert(*decode(bytes,2,false,false,false)==32769&&*decode(bytes,2,true,false,false)==384);++tests;
    assert(*decode(bytes,2,false,true,false)==-32767);++tests;
    const unsigned char f[]={0x3f,0x80,0x00,0x00};assert(*decode(f,4,false,false,true)==1);++tests;
    const unsigned char inf[]={0x7f,0x80,0,0};assert(!decode(inf,4,false,false,true));++tests;
    assert(*scaled("(x*0.5+1)/2",6)==2);++tests;
    for(auto s : {"x/0","sqrt(x)","x +","1e","x^2","0/0","1e999","(x","x x"}){assert(!scaled(s,1));++tests;}
    assert(*difference(scaled("x*2",10),scaled("x*2",13))==6);++tests;
    assert(*difference(scaled("x*2",13),scaled("x*2",10))==-6);++tests;
    assert(*difference(0.0,-0.0)==0&&!difference({},3.0));++tests;
    DefinitionFields base={{"StorageType","uint16"},{"FromByte","x*2"},{"Units","kPa"},{"axis technical XML","axis layout"}};
    assert(definitionMismatch(base,base).empty()&&!definitionMismatch({},base).empty());++tests;
    for(std::size_t i=0;i<base.size();++i){auto other=base;other[i].second+=" changed";assert(definitionMismatch(base,other)==base[i].first);++tests;}
    // Large synthetic images, with no allocation proportional to the compared size.
    for(Offset size:{0x180000LL,0x280000LL,0x800000LL,0x1000000LL,0x4000000LL,0x10000000LL}){
        const Offset second=size-3;Offset n=0,first=-1,last=-1,maxRead=0;
        auto read=[&](int side,Offset p,Offset length){maxRead=std::max(maxRead,length);std::vector<unsigned char> v(length,0x55);if(side==1&&p<=123&&123<p+length)v[123-p]=0x56;return v;};
        for(Offset p=0;p<size;p+=blockSize){auto r=block(read,size,second,p,std::min(blockSize,size-p));assert(r.ok);n+=r.count;if(r.count){if(first<0)first=r.first;last=r.last;}}
        assert(n==4&&first==123&&last==size-1&&maxRead<=blockSize);++tests;
    }
    const auto bad=block([](int,Offset,Offset){return std::vector<unsigned char>();},8,8,0,8);assert(!bad.ok);++tests;
    assert(!block([](int,Offset,Offset){return std::vector<unsigned char>();},8,8,0,9).ok);++tests;
    // ECU Differences: exact contiguous raw ranges, including block boundaries,
    // unaligned/strided spans, unequal image lengths and read failures.
    {
        std::vector<unsigned char> left(blockSize+12,0),right(blockSize+15,0);
        for(Offset p:{1LL,2LL,3LL,4LL,5LL,6LL,7LL,8LL,10LL,11LL,12LL,13LL})right[p]=1;
        for(Offset p=blockSize-2;p<blockSize+2;++p)right[p]=1;
        std::vector<Span> covered{*span(2,2,1,2,2,left.size()),*span(11,1,1,1,2,left.size())};
        auto read=[&](int side,Offset p,Offset n){const auto &v=side?right:left;assert(n<=blockSize);if(!n)return std::vector<unsigned char>();return std::vector<unsigned char>(v.begin()+p,v.begin()+p+n);};
        std::vector<DifferenceRange> ranges;
        for(Offset p=0;p<Offset(right.size());p+=blockSize)assert(uncoveredDifferenceBlock(read,left.size(),right.size(),p,std::min(blockSize,Offset(right.size())-p),covered,ranges).ok);
        const std::vector<DifferenceRange> expected={{1,2},{4,6},{8,9},{10,11},{13,14},{blockSize-2,blockSize+2},{blockSize+12,blockSize+15}};
        assert(ranges.size()==expected.size());for(std::size_t i=0;i<ranges.size();++i)assert(ranges[i].first==expected[i].first&&ranges[i].end==expected[i].end);++tests;
        assert(!uncoveredDifferenceBlock([](int,Offset,Offset){return std::vector<unsigned char>();},8,8,0,8,covered,ranges).ok);++tests;
        Offset relative=0;const auto a=*span(2,2,1,2,2,left.size()),b=*span(2,2,1,2,2,right.size());
        const auto hit=seriesDifferenceBlock(read,a,b,relative);assert(hit.ok&&hit.first==2&&hit.count==1);++tests;
    }
    {
        // Relocated maps with identical values must not be reported changed;
        // a changed byte in the second element uses ROM 1's address.
        std::vector<unsigned char> left(100,0),right(100,0);
        const auto a=*span(4,2,1,3,4,left.size()),b=*span(40,2,1,3,4,right.size());
        for(Offset i=0;i<a.count;++i){left[a.address(i)]=right[b.address(i)]=unsigned(i+1);left[a.address(i)+1]=right[b.address(i)+1]=0x55;}
        right[42]=0xff;right[45]=0xff; // ignored holes
        auto read=[&](int side,Offset p,Offset n){const auto &v=side?right:left;return std::vector<unsigned char>(v.begin()+p,v.begin()+p+n);};
        Offset relative=0;auto r=seriesDifferenceBlock(read,a,b,relative);assert(r.ok&&!r.count&&relative==a.end()-a.first);++tests;
        right[b.address(1)+1]=0x56;relative=0;r=seriesDifferenceBlock(read,a,b,relative);assert(r.ok&&r.first==a.address(1)+1);++tests;
        relative=0;assert(!seriesDifferenceBlock(read,a,*span(40,1,1,3,4,right.size()),relative).ok);++tests;
        relative=0;assert(!seriesDifferenceBlock([](int,Offset,Offset){return std::vector<unsigned char>();},a,b,relative).ok);++tests;
    }
    {
        // An element can straddle a read block, and the next occupied byte
        // can be farther away than a full block. No large read or hole match.
        const auto a=*span(0,3,1,blockSize,2,4*blockSize),b=*span(5,3,1,blockSize,2,4*blockSize+5);
        Offset relative=0;int reads=0;auto read=[&](int side,Offset pos,Offset n){++reads;assert(n<=blockSize);std::vector<unsigned char> v(n,0);if(side&&pos<=b.address(1)+2&&b.address(1)+2<pos+n)v[b.address(1)+2-pos]=1;return v;};
        auto r=seriesDifferenceBlock(read,a,b,relative);assert(r.ok&&!r.count);r=seriesDifferenceBlock(read,a,b,relative);assert(r.ok&&r.first==a.address(1)+2&&reads==4);++tests;
        const auto wide=*span(0,blockSize+7,1,1,1,2*blockSize);relative=0;
        auto wideRead=[](int side,Offset pos,Offset n){assert(n<=blockSize);std::vector<unsigned char> v(n,0);if(side&&pos<=blockSize+1&&blockSize+1<pos+n)v[blockSize+1-pos]=1;return v;};
        r=seriesDifferenceBlock(wideRead,wide,wide,relative);assert(r.ok&&!r.count);r=seriesDifferenceBlock(wideRead,wide,wide,relative);assert(r.ok&&r.first==blockSize+1);++tests;
    }
    // Randomized oracle: covered bytes, sparse ranges and arbitrary slice
    // boundaries must produce exactly the uncovered changed bytes.
    std::mt19937 random(0x7254);
    for(int trial=0;trial<300;++trial){
        const Offset as=random()%256,bs=random()%256,total=std::max(as,bs),shared=std::min(as,bs);
        std::vector<unsigned char> left(as),right(bs);for(auto &v:left)v=random()%5;for(auto &v:right)v=random()%5;
        std::vector<Span> covered;
        for(int i=0;i<10;++i){auto s=span(random()%256,1+random()%4,1+random()%3,1+random()%5,1+random()%16,shared);if(s)covered.push_back(*s);}
        auto read=[&](int side,Offset p,Offset n){const auto &v=side?right:left;if(!n)return std::vector<unsigned char>();return std::vector<unsigned char>(v.begin()+p,v.begin()+p+n);};
        std::vector<DifferenceRange> ranges;for(Offset p=0;p<total;){const Offset n=std::min<Offset>(1+random()%31,total-p);assert(uncoveredDifferenceBlock(read,as,bs,p,n,covered,ranges).ok);p+=n;}
        std::vector<Offset> expected,actual;
        for(Offset i=0;i<total;++i){bool occupied=false;for(const auto &s:covered)occupied=occupied||bool(s.element(i));if(!occupied&&(i>=as||i>=bs||left[i]!=right[i]))expected.push_back(i);}
        for(std::size_t i=0;i<ranges.size();++i){assert(ranges[i].first<ranges[i].end);if(i)assert(ranges[i-1].end<ranges[i].first);for(Offset p=ranges[i].first;p<ranges[i].end;++p)actual.push_back(p);}
        assert(actual==expected);++tests;
    }
    // Incompatible/missing metadata must not hide mapped physical changes.
    {
        std::vector<unsigned char> left(24,0),right(20,0);
        const auto a=*span(4,2,1,3,3,left.size());
        right[6]=1; // gap, not part of the map
        auto read=[&](int side,Offset p,Offset n){const auto &v=side?right:left;if(!n)return std::vector<unsigned char>();return std::vector<unsigned char>(v.begin()+p,v.begin()+p+n);};
        Offset relative=0;auto r=mappedRawDifferenceBlock(read,a,right.size(),relative);assert(r.ok&&!r.count);++tests;
        right[11]=1;relative=0;r=mappedRawDifferenceBlock(read,a,right.size(),relative);assert(r.ok&&r.first==11);++tests;
        right[11]=0;right.resize(12);relative=0;r=mappedRawDifferenceBlock(read,a,right.size(),relative);assert(r.ok&&r.first==16);++tests;
        relative=0;assert(!mappedRawDifferenceBlock([](int,Offset,Offset){return std::vector<unsigned char>();},a,12,relative).ok);++tests;
    }
    // Inverse scaling and storage bounds; no speculative or non-finite values.
    {
        const auto a=encodeScaled("x*2","x/2",26,2,false,false,false);assert(a&&*a==std::vector<unsigned char>({0,13}));++tests;
        const auto b=encodeScaled("x","x",-32768,2,true,true,false);assert(b&&*b==std::vector<unsigned char>({0,128}));++tests;
        const auto c=encodeScaled("x","x",1.5,4,false,false,true);assert(c&&*c==std::vector<unsigned char>({0x3f,0xc0,0,0}));++tests;
        assert(!encodeScaled("x","x",256,1,false,false,false)&&!encodeScaled("x","x",-1,1,false,false,false));++tests;
        assert(!encodeScaled("x*2","",26,2,false,false,false)&&!encodeScaled("sqrt(x)","x",2,2,false,false,false));++tests;
        assert(!encodeScaled("x","x/0",2,2,false,false,false)&&!encodeScaled("x","x",std::numeric_limits<double>::infinity(),4,false,false,true));++tests;
        const auto d=encodeScaled("x*2","x/2",25,2,false,false,false);assert(d&&*d==std::vector<unsigned char>({0,13}));++tests;
    }
    {
        unsigned char data[256];for(int i=0;i<256;++i)data[i]=static_cast<unsigned char>(i);
        const auto stats=byteStatistics(data,256);assert(stats.entropy==8&&stats.zeros==1&&stats.erased==1);++tests;
        std::vector<unsigned char> erased(128,255);const auto pad=byteStatistics(erased.data(),128);assert(pad.entropy==0&&pad.erased==128&&pad.zeros==0);++tests;
        const unsigned char curve[]={1,2,3,4,10,10,12,13};
        const auto found=findCandidateTables(curve,8,1,false,false,false,4,1);assert(!found.candidates.empty()&&found.candidates.front().x==0&&found.candidates.front().data==4);++tests;
        const unsigned char surface[]={1,2,3,4,10,20,30,31,32,33,34,35,36,37};
        const auto map=findCandidateTables(surface,14,1,false,false,false,4,2);assert(!map.candidates.empty()&&map.candidates.front().y==4&&map.candidates.front().data==6);++tests;
        const unsigned char constant[]={1,2,3,4,10,10,10,10};assert(findCandidateTables(constant,8,1,false,false,false,4,1).candidates.empty());++tests;
        assert(findCandidateTables(curve,8,0,false,false,false,4,1).candidates.empty());++tests;
    }
    if(argc==3){
        const auto first=load(argv[1]),second=load(argv[2]);
        assert(first.size()==second.size());Offset count=0;std::vector<Offset> found;
        auto read=[&](int side,Offset p,Offset len){const auto &v=side?second:first;return std::vector<unsigned char>(v.begin()+p,v.begin()+p+len);};
        for(Offset p=0;p<Offset(first.size());p+=blockSize){auto r=block(read,first.size(),second.size(),p,std::min(blockSize,Offset(first.size())-p));assert(r.ok);count+=r.count;if(r.count)for(Offset i=r.first;i<=r.last;++i)if(first[i]!=second[i])found.push_back(i);}
        assert(count==6&&found==std::vector<Offset>({0x19064,0x19065,0x19066,0x19067,0x17fffe,0x17ffff}));++tests;
        std::cout<<"PASS: exact six differences in two real ROMs\n";
    }
    std::cout<<"PASS: "<<tests<<" core scenarios (bounded scan, address index, definition priority, decoding, strict metadata, signed difference)\n";
    return 0;
}
