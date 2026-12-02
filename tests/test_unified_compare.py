#!/usr/bin/env python3
"""Compile the actual raw-image comparison helpers; check unified UI wiring.
Native Qt rendering and file dialogs are covered separately in hex_editor_test.pro.
No external ROM fixtures or ECU connection are required.
"""
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
read = lambda path: (root / path).read_text()
menu, editor, inspector = map(read, ('menu_actions.cpp', 'hexedit/hexedit.cpp', 'hexedit/rom_inspector.cpp'))
assert 'if (action == "compare_rom")\n        show_hex_editor(true);' in menu
assert 'if(compare)editor->openComparison();' in menu
assert 'return inspector->openComparison();' in editor
assert 'if(!opened[0]&&!opened[1])return false;' in inspector
assert 'if(documents.list&&documentSelectors[missing]->count()>1)' in inspector
assert 'choosingComparison=true;updateRomHeaders();updateComparisonControls();fitPanels();' in inspector
assert 'if(!chooseSecondFile())return false;' in inspector
assert 'differenceTabs->setCurrentIndex(1);\n    selectDifferencePage(true);' in inspector
assert 'connect(openSecond,&QPushButton::clicked,this,[this]{const bool requested=choosingComparison;if(chooseSecondFile()&&requested&&secondOpen)selectDifferencePage(true);});' in inspector
assert 'differenceTabs->addTab(romInformation,tr("ROM information"));' in inspector
assert 'romInformation->setReadOnly(true)' in inspector
assert 'rom_compare_dialog' not in read('FastECU.pro') and not (root/'rom_compare_dialog.cpp').exists() and not (root/'rom_compare_dialog.h').exists()
assert 'showRomCompareDialog' not in menu
assert 'compare_rom' in read('file_actions.cpp')
assert len([x for x in ET.parse(root/'config/menu.cfg').iter('menuitem') if x.get('id')=='compare_rom'])==1
info = inspector.split('void RomInspector::refreshRomInformation(){',1)[1].split('\nvoid RomInspector::refreshDataInspector()',1)[0]
assert 'if(!secondOpen){romInformation->clear();return;}' in info
assert 'differenceTabs->currentWidget()!=romInformation' in info
assert 'size>maxRomBytes' in info and 'bytes.size()!=size' in info
assert 'rom_compare::describe(images[side])' in info and 'rom_compare::differentByteCount(images[0],images[1])' in info
assert not any(x in info for x in ('overwriteBatch(', 'saveRom(', 'calculateChecksum(', 'correctChecksum(', 'comparisonRead('))
for start,end in [('refreshAfterEdit','refreshComparison'),('refreshComparison','initialDirectory')]:
    body=inspector.split('void RomInspector::'+start+'(){',1)[1].split('RomInspector::'+end+'(',1)[0]
    assert 'refreshRomInformation();' in body
print('PASS: shared menu route, stable menu ID, old dialog removal, read-only and bounded information tab, refresh wiring (static)')

program = r'''
#include "rom_compare.h"
#include <cassert>
#include <iostream>
#include <random>
using rom_compare::Bytes;
int main(){
    using rom_compare::describe;
    using rom_compare::differentByteCount;
    using rom_compare::differingOffsets;
    assert(describe({}).sha256=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    assert(describe({'a','b','c'}).sha256=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    assert(!describe({'a','b','c'}).checksumKnown);
    Bytes a(rom_checksum_profile::profiles[0].size,0);
    a[0x8000]=a[0x8001]=0x55;a[0x17FFF2]=a[0x17FFF3]=0xAA;
    const std::string id="TEST1234";
    std::copy(id.begin(),id.end(),a.begin()+0x19040);
    // Independently set the compensating word using a direct BE16 sum.
    unsigned sum=0;for(size_t i=0x8000;i<a.size();i+=2)sum+=(unsigned(a[i])<<8)|a[i+1];
    auto word=std::uint16_t(0x5AA5-sum);a[a.size()-2]=word>>8;a.back()=word&255;
    auto baseline=a;auto valid=describe(a);
    assert(valid.checksumKnown&&valid.checksum==0x5AA5&&a==baseline);
    auto b=a;b.back()^=1;auto before=b;auto invalid=describe(b);
    assert(invalid.checksumKnown&&invalid.checksum!=0x5AA5&&invalid.sha256!=valid.sha256&&b==before);
    assert(differentByteCount(a,b)==1&&differentByteCount(a,a)==0);
    b[0x8000]^=1;assert(!describe(b).checksumKnown);
    assert(differentByteCount({},{})==0&&differentByteCount({}, {1,2})==2&&differentByteCount({1,2},{})==2);
    assert(differentByteCount({1,2,3},{1,4})==2);
    std::mt19937 rng(12345);
    for(int i=0;i<2000;++i){
        Bytes first(rng()%513), second(rng()%513);
        for(auto &byte:first)byte=rng()%16;
        for(auto &byte:second)byte=rng()%16;
        const auto count=differentByteCount(first,second);
        assert(count==differingOffsets(first,second).size());
        assert(count==differentByteCount(second,first));
        assert(differentByteCount(first,first)==0);
    }
    Bytes large(16*1024*1024,0),other(large.size(),0xff);
    assert(differentByteCount(large,other)==large.size());
    std::cout<<"PASS: real SHA-256, SH7059 valid/invalid/unknown checksum, read-only input, unequal sizes, 2000 randomized comparisons, 16 MiB count\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    source=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
    source.write_text(program)
    subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-I',str(root),str(source),'-lcrypto','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
