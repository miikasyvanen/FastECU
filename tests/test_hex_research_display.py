#!/usr/bin/env python3
"""Exercise the production candidate, preview, numeric-display and range-index core.
This is an offline C++11/UBSan test, not a native Qt widget test.
"""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
code=r'''
#include "hexedit/rom_inspector_core.h"
#include <cassert>
#include <iostream>
#include <random>
#include <tuple>
using namespace rom_inspector;
using Key=std::tuple<Offset,Offset,Offset>;
int main(){
    std::uint64_t checks=0;
    auto verify=[&](bool ok){assert(ok);++checks;};
    std::mt19937 rng(12012026);
    // Independent numerical reconstruction, including every incomplete length.
    for(int test=0;test<1000;++test){
        unsigned char bytes[4];for(auto &b:bytes)b=static_cast<unsigned char>(rng());
        for(int width:{1,2,4})for(bool little:{false,true}){
            std::uint32_t expected=0;
            for(int i=0;i<width;++i)expected=(expected<<8)|bytes[little?width-i-1:i];
            for(int available=0;available<=4;++available){
                const auto n=displayUnsigned(bytes,available,width,little);
                verify(available<width?!n:n&&*n==expected);
            }
        }
    }
    const unsigned char max[]={255,255,255,255};
    verify(*displayUnsigned(max,4,4,false)==0xffffffffu);
    verify(!displayUnsigned(max,4,3,false)&&!displayUnsigned(nullptr,4,4,false));
    verify(displayCharsPerByte(0)==3&&displayCharsPerByte(1)==4&&displayCharsPerByte(2)==3&&displayCharsPerByte(4)==3);
    // Build exact changed byte rows from independently generated image pairs.
    DifferenceIndex index;
    for(int trial=0;trial<1000;++trial){
        std::vector<unsigned char> a(rng()%300),b(rng()%300);
        for(auto &v:a)v=static_cast<unsigned char>(rng()%8);
        for(auto &v:b)v=static_cast<unsigned char>(rng()%8);
        const Offset total=std::max(a.size(),b.size());
        std::vector<Offset> expected;
        std::vector<DifferenceRange> ranges;
        for(Offset p=0;p<total;++p){
            int av=p<Offset(a.size())?a[p]:-1,bv=p<Offset(b.size())?b[p]:-1;
            if(av==bv)continue;
            expected.push_back(p);appendDifferenceRange(ranges,p,p+1);
            const auto delta=byteDifference(av,bv);
            verify(av<0||bv<0?!delta:delta&&*delta==bv-av);
        }
        index.setWordWidth(1);
        index.replace(ranges);verify(index.rangeCount()==ranges.size()&&index.size()==Offset(expected.size()));
        for(Offset i=0;i<index.size();++i){auto pos=index.offsetAt(i);verify(pos&&*pos==expected[i]);}
        for(std::size_t i=0;i<ranges.size();++i){auto p=index.rangeAt(i);verify(p&&p->first==ranges[i].first&&p->end==ranges[i].end);}
        verify(!index.offsetAt(-1)&&!index.offsetAt(index.size())&&!index.rangeAt(ranges.size()));
        for(int width:{2,4,1}){
            std::vector<Offset> words;
            for(Offset p:expected){const auto w=p-p%width;if(words.empty()||words.back()!=w)words.push_back(w);}
            index.setWordWidth(width);
            verify(index.size()==Offset(words.size())&&index.rangeCount()==ranges.size());
            for(std::size_t j=0;j<ranges.size();++j){auto r=index.rangeAt(j);verify(r&&r->first==ranges[j].first&&r->end==ranges[j].end);}
            for(Offset row=0;row<index.size();++row){
                const auto p=index.offsetAt(row);verify(p&&*p==words[row]&&*p%width==0);
                for(bool little:{false,true}){
                    const auto word=[&](const std::vector<unsigned char>& image)->Result<std::uint32_t>{
                        if(*p>=Offset(image.size()))return {};
                        return displayUnsigned(image.data()+*p,Offset(image.size())-*p,width,little);
                    };
                    const auto ref=[&](const std::vector<unsigned char>& image)->Result<std::uint32_t>{
                        if(*p+width>Offset(image.size()))return {};
                        std::uint32_t n=0;for(int k=0;k<width;++k)n=n*256+image[*p+(little?width-k-1:k)];return n;
                    };
                    const auto av=word(a),bv=word(b),ar=ref(a),br=ref(b);
                    verify(bool(av)==bool(ar)&&bool(bv)==bool(br));
                    if(ar)verify(*av==*ar);
                    if(br)verify(*bv==*br);
                    if(ar&&br)verify(unsignedDifference(*av,*bv)==std::int64_t(*br)-std::int64_t(*ar));
                }
            }
            verify(!index.offsetAt(-1)&&!index.offsetAt(index.size()));
        }
    }
    verify(unsignedDifference(0xffffffffu,0)==-4294967295LL&&unsignedDifference(0,0xffffffffu)==4294967295LL);
    for(int count=1;count<4097;++count)for(int width:{0,1,2,4}){
        const int effective=displayBytesPerLine(count,width);
        verify(width<2?effective==count:(effective%width==0&&effective>=width&&effective==std::max(width,count-count%width)));
    }
    const auto lim=std::numeric_limits<Offset>::max();
    index.replace({{0,100},{lim-10,lim}});verify(index.size()==110&&*index.offsetAt(109)==lim-1);
    index.setWordWidth(4);verify(index.size()==28&&*index.offsetAt(27)==(lim-1)/4*4);
    index.setWordWidth(1);
    index.replace({{1,4},{3,6}});verify(index.size()==0&&index.rangeCount()==0);
    index.replace({{-1,2}});verify(index.size()==0);index.replace({{2,2}});verify(index.size()==0);
    index.replace({{0,8*1024*1024}});verify(index.size()==8*1024*1024&&index.rangeCount()==1&&*index.offsetAt(123456)==123456);
    verify(*byteDifference(255,0)==-255&&*byteDifference(0,255)==255&&!byteDifference(-1,5)&&!byteDifference(1,256));
    // Brute force all allowed candidate starts, independent of the run-based search.
    const auto reference=[](const std::vector<unsigned char>& bytes,int width,bool little,bool sign,int cols,int rows){
        const int ny=rows>1?rows:0,n=cols+ny+cols*rows;
        std::vector<Key> out;
        const auto raw=[&](Offset p){std::uint64_t value=0;for(int i=0;i<width;++i)value=value*256+bytes[p+(little?width-i-1:i)];
            return sign&&value>=(std::uint64_t(1)<<(width*8-1))?std::int64_t(value)-std::int64_t(std::uint64_t(1)<<(width*8)):std::int64_t(value);};
        for(Offset start=0;start+Offset(n)*width<=Offset(bytes.size());start+=width){
            bool good=true;
            for(int i=1;i<cols;++i)if(raw(start+i*width)<=raw(start+(i-1)*width))good=false;
            const Offset y=start+cols*width,d=y+ny*width;
            for(int i=1;i<ny;++i)if(raw(y+i*width)<=raw(y+(i-1)*width))good=false;
            bool varied=false;for(int i=1;i<cols*rows;++i)if(raw(d+i*width)!=raw(d))varied=true;
            if(good&&varied)out.emplace_back(start,ny?y:-1,d);
        }
        return out;
    };
    auto paged=[&](const std::vector<unsigned char>&bytes,int width,bool little,bool sign,int cols,int rows,std::size_t pageSize,Offset budget){
        std::vector<Key> found;Offset start=0;int pages=0;
        while(start>=0){
            verify(++pages<=int(bytes.size())+1);
            const auto page=findCandidateTables(bytes.data()+start,bytes.size()-start,width,little,sign,false,cols,rows,pageSize,budget);
            verify(page.candidates.size()<=pageSize);
            for(const auto &c:page.candidates)found.emplace_back(start+c.x,c.y<0?-1:start+c.y,start+c.data);
            verify(page.limited==(page.nextStart>=0));
            if(page.nextStart<0)break;
            verify(page.nextStart>0&&page.nextStart%width==0&&start+page.nextStart<Offset(bytes.size()));start+=page.nextStart;
        }
        return found;
    };
    for(int trial=0;trial<400;++trial){
        int width=1<<(trial%3);bool little=trial&1,sign=trial&2;int cols=4+rng()%3,rows=1+rng()%3;
        std::vector<unsigned char> bytes(60+rng()%180);for(auto &b:bytes)b=static_cast<unsigned char>(rng());
        auto expected=reference(bytes,width,little,sign,cols,rows);
        verify(paged(bytes,width,little,sign,cols,rows,1+rng()%9,1+rng()%30)==expected);
    }
    std::vector<unsigned char> large(10000);for(std::size_t i=0;i<large.size();++i)large[i]=i%100;
    const auto referenceLarge=reference(large,1,false,false,4,1);
    verify(referenceLarge.size()>200);verify(paged(large,1,false,false,4,1,200,16*1024*1024)==referenceLarge);
    // Non-zero start, overlapping candidates and a tiny scan budget.
    std::vector<unsigned char> suffix(large.begin()+37,large.end());verify(paged(suffix,1,false,false,4,2,200,8)==reference(suffix,1,false,false,4,2));
    // Preview only: verify adjusted geometry, independent storage and scaling.
    const std::vector<unsigned char> data={0x12,0x34,0xff,0xff,0x80,0x00,0x00,0x00};const auto unchanged=data;
    auto preview=previewCandidateSeries(data.data(),data.size(),0,3,2,false,false,false,"x*0.25-10","(x+10)*4");
    verify(preview.error==CandidatePreviewError::None&&preview.reversible&&preview.values==std::vector<double>({0x1234*0.25-10,65535*0.25-10,32768*0.25-10}));
    preview=previewCandidateSeries(data.data(),data.size(),0,3,2,true,true,false,"x","x");
    verify(preview.error==CandidatePreviewError::None&&preview.reversible&&preview.values==std::vector<double>({0x3412,-1,128}));
    preview=previewCandidateSeries(data.data(),data.size(),2,3,2,false,true,false,"x*2","x");
    verify(preview.error==CandidatePreviewError::None&&!preview.reversible&&preview.values[0]==-2);
    preview=previewCandidateSeries(data.data(),data.size(),2,3,2,false,true,false,"x","");
    verify(preview.error==CandidatePreviewError::None&&!preview.reversible);
    verify(previewCandidateSeries(data.data(),data.size(),0,3,2,false,false,false,"x/0","x").error==CandidatePreviewError::Forward);
    verify(previewCandidateSeries(data.data(),data.size(),0,3,2,false,false,false,"invalid","x").error==CandidatePreviewError::Forward);
    for(Offset off:{-1,4,7,8})verify(previewCandidateSeries(data.data(),data.size(),off,3,2,false,false,false,"x","x").error==CandidatePreviewError::Geometry);
    const unsigned char floats[]={0x3f,0x80,0,0,0x40,0,0,0,0x7f,0x80,0,0};
    preview=previewCandidateSeries(floats,12,0,2,4,false,false,true,"x*2","x/2");
    verify(preview.error==CandidatePreviewError::None&&preview.reversible&&preview.values==std::vector<double>({2,4}));
    verify(previewCandidateSeries(floats,12,0,3,4,false,false,true,"x","x").error==CandidatePreviewError::Raw);
    verify(data==unchanged);
    std::cout<<"PASS "<<checks<<" research/display/range assertions (1000 random image pairs, 400 search fixtures, multi-page and preview checks)\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'research.cpp';exe=Path(d)/'research';cpp.write_text(code)
    subprocess.run(['g++','-std=c++11','-O1','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
inspector=(root/'hexedit/rom_inspector.cpp').read_text();hexedit=(root/'hexedit/qhexedit/qhexedit.cpp').read_text()
assert 'addressDifferenceList=new QTableView' in inspector and 'AddressDifferenceModel(this,addressDifferenceList)' in inspector
assert 'addressDifferenceModel->offsetAt(row)' in inspector and 'addressDifferenceModel->rangeCount()' in inspector
assert 'result->item(i,2)->setForeground' in inspector and 'view->gotoByteAtTop(address);view->setResearchAddress(address);' in inspector
assert 'found.nextStart<0?-1:base+found.nextStart' in inspector and 'file.commit()' in inspector
assert 'for(auto *view:views)view->setDisplayFormat' in inspector and 'addressDifferenceModel->setDisplayFormat(width,little)' in inspector and 'displayUnsigned(' in hexedit
assert 'if (!_readOnly && !_displayBytes)' in hexedit and 'if (!_displayBytes && (event->key() == Qt::Key_Insert)' in hexedit
print('PASS: source wiring for four columns, pagination, purple marker, XML save and numeric view; native Qt NOT_RUN')
