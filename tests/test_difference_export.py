#!/usr/bin/env python3
"""Exercise the production TXT byte writer with exact, bounded reads and output failures."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'hexedit/rom_inspector.cpp').read_text(encoding='utf-8')
editor = (root / 'hexedit/hexedit.cpp').read_text(encoding='utf-8')
assert 'fileMenu->addAction(saveDifferencesAct);' in editor
assert 'saveDifferencesAct->setEnabled(false);' in editor
assert 'connect(inspector, &RomInspector::comparisonChanged, saveDifferencesAct, &QAction::setEnabled);' in editor
assert '++differenceRevision;exportPending=false;' in source
assert 'if(revision!=differenceRevision||differencesDirty||!secondOpen)' in source
assert 'if(differencesDirty||editTimer->isActive())' in source
assert 'if(exportPending)' in source and 'saveDifferenceReportDialog();' in source
report = source.split('bool RomInspector::writeDifferenceReport(', 1)[1].split('void RomInspector::selectMapPair(', 1)[0]
assert 'QSaveFile file(path);' in report and 'file.cancelWriting()' in report and 'file.commit()' in report
assert 'entry->changed!=comparable' in report and 'Not comparable - not confirmed changes' in report
assert 'comparisonRead(side,pos,n)' in report and 'comparisonFileOffset(side,pos)' in report
assert 'samePath(entry.path)' in report and 'samePath(paths[side])' in report
assert 'Table coverage incomplete' in report
assert not any(x in report for x in ('overwriteBatch(', 'saveRom(', 'calculateChecksum(', 'correctChecksum('))
print('PASS: menu, complete-scan guard, atomic write, ROM path protection, report sections (static)')

program = r'''
#include "hexedit/rom_inspector_core.h"
#include "wrx02_layout.h"
#include <cassert>
#include <iostream>
#include <random>
#include <sstream>
#include <array>
using namespace rom_inspector;
using Bytes=std::vector<unsigned char>;
int main(){
    std::array<Bytes,2> rom{{{0x41,0x00,0xFF},{0x42,0x00,0x00,0x58}}};
    Offset maxRead=0;
    auto read=[&](int side,Offset pos,Offset n){
        maxRead=std::max(maxRead,n);assert(n<=blockSize);
        if(!n)return Bytes{};
        assert(pos>=0&&pos+n<=Offset(rom[side].size()));
        return Bytes(rom[side].begin()+pos,rom[side].begin()+pos+n);
    };
    auto display=[](Offset p){return p;};auto file=[](int,Offset p){return p;};
    std::string out;auto write=[&](const std::string &text){out+=text;return true;};
    auto range=[&](Offset first,Offset end){return writeDifferenceRange(read,rom[0].size(),rom[1].size(),{first,end},display,file,write);};
    assert(range(0,1)&&range(2,4));
    assert(out=="0x000000\t0x000000\t0x000000\t41\t42\n0x000002\t0x000002\t0x000002\tFF\t00\n0x000003\t--\t0x000003\t--\t58\n");
    out.clear();assert(!range(1,2)&&out.empty()); // stale equal byte
    assert(!range(-1,1)&&!range(4,5)&&!range(2,2));
    auto shortRead=[](int,Offset,Offset){return Bytes{};};
    assert(!writeDifferenceRange(shortRead,3,4,{0,1},display,file,write));
    auto fail=[](const std::string&){return false;};
    assert(!writeDifferenceRange(read,3,4,{0,1},display,file,fail));
    auto badFile=[](int,Offset){return Offset(-1);};
    assert(!writeDifferenceRange(read,3,4,{0,1},display,badFile,write));
    std::swap(rom[0],rom[1]);out.clear();assert(range(3,4));
    assert(out=="0x000003\t0x000003\t--\t58\t--\n");
    // Real WRX02 dense-to-file mapping, including the boundary between banks.
    rom[0].assign(wrx02_layout::compactSize,0);rom[1].assign(wrx02_layout::expandedSize,0);
    rom[1][wrx02_layout::ramStart-1]=1;rom[1][wrx02_layout::ramEnd]=2;
    auto dense=[&](int side,Offset pos,Offset n){return wrx02_layout::readDense([&](Offset off,Offset len){return read(side,off,len);},rom[side].size(),pos,n);};
    auto logicalFile=[&](int side,Offset pos){return wrx02_layout::fileOffset(rom[side].size(),pos);};
    out.clear();assert(writeDifferenceRange(dense,wrx02_layout::compactSize,wrx02_layout::compactSize,{0x1FFFF,0x20001},wrx02_layout::flashAddress,logicalFile,write));
    assert(out=="0x01FFFF\t0x01FFFF\t0x01FFFF\t00\t01\n0x028000\t0x020000\t0x028000\t00\t02\n");
    // Compare complete scan ranges to an independent per-byte reference.
    std::mt19937 rng(1201);
    for(int test=0;test<1000;++test){
        for(auto &image:rom){image.resize(rng()%300);for(auto &byte:image)byte=rng()%8;}
        auto a=Offset(rom[0].size()),b=Offset(rom[1].size());
        std::vector<DifferenceRange> ranges;
        assert(uncoveredDifferenceBlock(read,a,b,0,std::max(a,b),{},ranges).ok);
        out.clear();for(const auto &r:ranges)assert(range(r.first,r.end));
        std::istringstream lines(out);std::string line;
        for(Offset p=0;p<std::max(a,b);++p){
            int av=p<a?rom[0][p]:-1,bv=p<b?rom[1][p]:-1;if(av==bv)continue;
            assert(std::getline(lines,line));std::replace(line.begin(),line.end(),'\t',' ');
            std::istringstream row(line);std::string address,ao,bo,old,newValue,extra;
            assert(row>>address>>ao>>bo>>old>>newValue);assert(!(row>>extra));
            assert(std::stoll(address,nullptr,16)==p);
            assert(av<0?ao=="--":std::stoll(ao,nullptr,16)==p);
            assert(bv<0?bo=="--":std::stoll(bo,nullptr,16)==p);
            assert(av<0?old=="--":std::stoi(old,nullptr,16)==av);
            assert(bv<0?newValue=="--":std::stoi(newValue,nullptr,16)==bv);
        }
        assert(!std::getline(lines,line));
    }
    rom[0].assign(blockSize+5,0);rom[1].assign(blockSize+7,255);
    maxRead=0;int blocks=0;std::size_t rows=0;
    auto count=[&](const std::string &text){++blocks;rows+=std::count(text.begin(),text.end(),'\n');return true;};
    assert(writeDifferenceRange(read,rom[0].size(),rom[1].size(),{0,blockSize+7},display,file,count));
    assert(blocks==2&&maxRead==blockSize&&rows==blockSize+7);
    std::cout<<"PASS: exact byte values, both tails, stale/read/write/mapping failures, WRX02 offsets, 1000 randomized pairs and bounded multi-block export\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'test.cpp'
    exe = Path(tmp) / 'test'
    cpp.write_text(program, encoding='utf-8')
    subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
