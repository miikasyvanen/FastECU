// Independent reference traversal of RomRaider Table3D.populateTable.
#include "../definition_normalized.h"
#include <cassert>
#include <iostream>
#include <random>
using namespace rom_inspector;
static unsigned checks=0;
static void check(bool result){++checks;assert(result);}
int main(){
    std::mt19937 gen(72544);
    for(int trial=0;trial<512;++trial){
        const Offset x=1+gen()%13,y=1+gen()%11,w=1+gen()%4,pad=gen()%7,interval=1+gen()%3,start=1+gen()%3;
        const bool swap=gen()%2,fx=gen()%2,fy=gen()%2;
        const Offset base=13,size=65536,first=base+(start-1)*w;
        auto layout=layoutSpan(base,w,start,interval,x,y,pad,swap,fx,fy,0,false,{},size);
        check(bool(layout)); const auto &s=*layout;
        std::vector<unsigned char> expected(static_cast<size_t>(s.end()-first),0),actual(expected.size(),0);
        Offset offset=0;
        for(Offset i=0;i<(swap?x:y);++i){
            for(Offset j=0;j<(swap?y:x);++j){
                Offset col=fy?(swap?y:x)-j-1:j,row=fx?(swap?x:y)-i-1:i;
                if(swap)std::swap(col,row);
                const Offset logical=row*x+col,p=first+offset*w*interval;
                check(s.address(logical)==p);
                for(Offset b=0;b<w;++b){auto element=s.element(p+b);check(element&&*element==logical);expected.at(p+b-first)=0xff;}
                ++offset;
            }
            offset+=pad;
        }
        markSpan(s,first,actual);check(expected==actual);
        for(Offset p=first;p<s.end();++p)check(bool(s.element(p))==bool(expected[p-first]));
    }
    for(bool little:{false,true}){
        auto m=layoutSpan(0,2,1,1,2,1,0,false,false,false,0x0ff0,little,{},4);check(bool(m));
        unsigned char before[2]={0xa5,0xc3};
        auto decoded=decodeCell(*m,0,before,little,true,false);check(decoded&&*decoded==(little?0x3a:0x5c));
        auto encoded=encodeCellRaw(*m,0,0x12,little,true,false,before);check(bool(encoded));
        auto roundtrip=decodeCell(*m,0,(*encoded).data(),little,true,false);check(roundtrip&&*roundtrip==0x12);
        for(int i=0;i<2;++i)check(((before[i]^(*encoded)[i])&~m.operator*().maskByte(0x0ff0,i))==0);
        check(!encodeCellRaw(*m,0,256,little,false,false,before));
        check(!encodeCellRaw(*m,0,0,little,false,true,before));
        check(!decodeCell(*m,0,before,!little,false,false));
    }
    auto hi=layoutSpan(0,4,1,1,1,1,0,false,false,false,0x80000000,false,{},4);check(bool(hi));
    unsigned char word[]={0x70,0x12,0x34,0x56};auto set=encodeCellRaw(*hi,0,1,false,true,false,word);check(set&&*set==std::vector<unsigned char>({0xf0,0x12,0x34,0x56}));
    auto bit=layoutSpan(4,1,1,1,2,1,0,false,false,false,0,false,{1,8},16);check(bool(bit));
    const auto &s=*bit;check(s.address(0)==4&&s.address(1)==4&&s.end()==5&&s.byteMask(4)==9);
    unsigned char a=0x82,b=0x49;check(*decodeCell(s,0,&a,false,false,false)==0&&*decodeCell(s,1,&b,false,false,false)==1);
    auto v0=encodeCellRaw(s,0,1,false,false,false,&a),v1=encodeCellRaw(s,1,1,false,false,false,&a);check(v0&&v1);
    MaskedByteEdit edit;check(edit.assign(a,(*v0)[0],1));check(edit.assign(a,(*v1)[0],8));check(edit.value==0x8b&&edit.mask==9);
    check(!edit.assign(a,0,1)&&edit.value==0x8b);check(edit.assign(a,1,1)&&edit.value==0x8b);
    unsigned char dest=a;check(mergeCell(s,0,&b,&dest)&&mergeCell(s,1,&b,&dest)&&dest==0x8b);
    check(!cellDiffers(s,0,&dest,&b)&&!cellDiffers(s,1,&dest,&b));
    std::vector<unsigned char> left(16,0),right(16,0);left[4]=a;right[4]=b;
    auto read=[&](int side,Offset p,Offset n){auto &v=side?right:left;return std::vector<unsigned char>(v.begin()+p,v.begin()+p+n);};
    Offset relative=0;auto d=seriesDifferenceBlock(read,s,s,relative);check(d.ok&&d.count==1&&d.first==4);
    left[4]=dest;relative=0;d=seriesDifferenceBlock(read,s,s,relative);check(d.ok&&d.count==0);
    std::vector<DifferenceRange> ranges;auto raw=uncoveredDifferenceBlock(read,16,16,0,16,{s},ranges);check(raw.ok&&raw.count==1&&ranges.size()==1&&ranges[0].first==4);
    left[4]=b^8;ranges.clear();raw=uncoveredDifferenceBlock(read,16,16,0,16,{s},ranges);check(raw.ok&&!raw.count&&ranges.empty());
    auto padded=layoutSpan(0,1,1,1,2,2,3,false,false,false,0xf0,false,{},16);check(bool(padded));
    left.assign(16,0);right=left;right[2]=0xff;right[5]=0x01;relative=0;d=seriesDifferenceBlock(read,*padded,*padded,relative);check(d.ok&&!d.count);
    ranges.clear();raw=uncoveredDifferenceBlock(read,16,16,0,16,{*padded},ranges);check(raw.ok&&raw.count==2&&ranges.size()==2);
    right[5]=0xf1;relative=0;d=seriesDifferenceBlock(read,*padded,*padded,relative);check(d.ok&&d.first==5);
    AddressIndex index;index.add(*padded,0,0);index.finish();check(index.find(2).empty()&&index.find(5).size()==1);
    auto moved=layoutSpan(8,1,1,1,2,2,3,false,false,false,0xf0,false,{},16);check(moved&&sameLayout(*moved,*padded));
    relative=0;right.assign(16,0);right[13]=0xf0;d=seriesDifferenceBlock(read,*padded,*moved,relative);check(d.ok&&d.first==5);
    check(!layoutSpan(0,1,1,1,2,1,0,false,false,false,0x101,false,{},16));
    check(!layoutSpan(0,1,1,1,2,1,0,false,false,false,0x5,false,{},16));
    check(!layoutSpan(0,1,1,1,2,1,0,false,false,false,0,false,{1,1},16));
    check(!layoutSpan(0,1,1,1,2,1,0,false,false,false,0,false,{1,256},16));
    check(!layoutSpan(0,2,1,1,3,2,9,false,false,false,0,false,{},16));
    check(!sameLayout(s,*layoutSpan(4,1,1,1,2,1,0,false,false,false,0,false,{8,1},16)));
    using namespace definition_resolver;
    Node rom;rom.tag="rom";
    Node table;table.tag="table";table.attributes={{"type","BitwiseSwitch"},{"name","Flags"},{"storageaddress","4"}};
    Node bit0;bit0.tag="bit";bit0.attributes={{"position","0"},{"name","Flag, one"}};
    Node bit3=bit0;bit3.attributes={{"position","3"},{"name","Flag two"}};table.children={bit0,bit3};
    Node child;child.tag="table";child.attributes={{"storageaddress","5"}};
    auto inherited=merge(table,child);Table normalized;std::string reason;
    check(!normalizeTable(inherited,rom,true,16,normalized,reason));
    check(normalizeTable(inherited,rom,true,16,normalized,reason,true)&&normalized.x.fixed.size()==2&&normalized.x.fixed[0]=="Flag, one"&&normalized.data.layout.first==5);
    child.children={bit3};normalized=Table{};check(normalizeTable(merge(table,child),rom,true,16,normalized,reason,true)&&normalized.data.layout.bits==std::vector<uint32_t>{8});
    child.children={bit3,bit3};normalized=Table{};check(!normalizeTable(merge(table,child),rom,true,16,normalized,reason,true));
    Node numeric;numeric.tag="table";numeric.attributes={{"type","1D"},{"name","Bad"},{"storageaddress","0"},{"storagetype","float"},{"mask","ff"}};Node scale;scale.tag="scaling";scale.attributes={{"expression","x"}};numeric.children={scale};
    normalized=Table{};check(!normalizeTable(numeric,rom,true,16,normalized,reason,true));
    std::cout<<"PASS: 512 reference traversal scenarios + focused masked/switch tests; "<<checks<<" assertions\n";
}
