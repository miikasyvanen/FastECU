#!/usr/bin/env python3
"""Exercise actual write admission and Test Write/Stop before transfer."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from test_hitachi_write_prewrite import STUB
from source_support import ROOT_DRIVER, decode_source

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('source_root',type=Path)
p.add_argument('--no-sanitizers',action='store_true')
a=p.parse_args();root=a.source_root.resolve()
s=decode_source((root/(ROOT_DRIVER+'.cpp')).read_bytes());i=s.index('int FlashEcuSubaruHitachiSH72543rCan::write_mem()');method=s[i:s.index('\n}',i)+2]
stub=STUB.replace('int size() const { return int(b.size()); }','const char *constData()const{return b.data();}\n    bool operator!=(const QByteArray &v)const{return b!=v.b;}\n    int size() const { return int(b.size()); }')
cpp=r'''
#include "qt_stubs.h"
#include "rom_checksum_profile.h"
#include <memory>
#include <iostream>
#define emit
#define STATUS_SUCCESS 0
#define STATUS_ERROR 1
template<class T>using QScopedArrayPointer=std::unique_ptr<T[]>;
struct flashblock {uint32_t start,len;};
struct flashdev_t {const char *name;uint32_t romsize,numblocks;const flashblock *fblocks;};
static const flashblock blocks2[]={{0,0x6000},{0x6000,0x1FA000}};
static const flashblock blocks25[]={{0,0x6000},{0x6000,0x27A000}};
static const flashblock blocks15[]={{0,0x8000},{0x8000,0x178000}};
static const flashdev_t flashdevices[]={{"SH7059",0x180000,2,blocks15},{"SH72543R",0x200000,2,blocks2},{"SH72544R",0x280000,2,blocks25}};
static void put(std::string &a,size_t p,uint16_t v){a.at(p)=char(v>>8);a.at(p+1)=char(v);}
struct FlashEcuSubaruHitachiSH72543rCan {
    struct Cal{QByteArray FullRomData;}cal;Cal *ecuCalDef=&cal;
    int mcu_type_index=0,erases=0,writes=0;
    bool kernel_alive=false,sh7059_identity_confirmed=true,stopped_before_erase=false,stop=false,eraseFail=false,shortTransform=false;
    QByteArray sh7059_cal_id{"TEST1234"};
    uint32_t flashbytescount=0,flashbytesindex=0;
    explicit FlashEcuSubaruHitachiSH72543rCan(int model,bool alternate=false):mcu_type_index(model){
        const auto &p=rom_checksum_profile::profiles[model];auto &b=cal.FullRomData.b;b.resize(p.size,0);
        put(b,p.start,0x5555);put(b,p.size-14,0xAAAA);
        if(model==0)b.replace(alternate?0x18FC4:0x19040,8,"TEST1234");
        put(b,p.size-2,uint16_t(0x5AA5-rom_checksum_profile::sumWords(b.data(),p.start,b.size())));
    }
    void LOG_I(const QString&,bool,bool){}void LOG_W(const QString&,bool,bool){}void LOG_E(const QString&,bool,bool){}
    QByteArray encrypt_payload(QByteArray data,uint32_t){if(shortTransform)data.b.pop_back();return data;}
    int erase_mem(){++erases;stopped_before_erase=stop;return eraseFail?STATUS_ERROR:STATUS_SUCCESS;}
    int reflash_block(const uint8_t*,const flashdev_t *m,unsigned n){assert(m==&flashdevices[mcu_type_index]&&n==1);++writes;return STATUS_SUCCESS;}
    int write_mem();
};
'''+method+r'''
int main(){int n=0;
 for(int model=0;model<3;++model){
   {FlashEcuSubaruHitachiSH72543rCan d(model);assert(d.write_mem()==STATUS_SUCCESS&&d.erases==1&&d.writes==1);++n;}
   {FlashEcuSubaruHitachiSH72543rCan d(model);d.stop=true;assert(d.write_mem()==STATUS_SUCCESS&&d.erases==1&&d.writes==0);++n;}
   {FlashEcuSubaruHitachiSH72543rCan d(model);d.eraseFail=true;assert(d.write_mem()==STATUS_ERROR&&d.erases==1&&d.writes==0);++n;}
   {FlashEcuSubaruHitachiSH72543rCan d(model);d.shortTransform=true;assert(d.write_mem()==STATUS_ERROR&&!d.erases&&!d.writes);++n;}
   {FlashEcuSubaruHitachiSH72543rCan d(model);d.cal.FullRomData.b.pop_back();assert(d.write_mem()==STATUS_ERROR&&!d.erases&&!d.writes);++n;}
   {FlashEcuSubaruHitachiSH72543rCan d(model);d.cal.FullRomData.b.back()^=1;assert(d.write_mem()==STATUS_ERROR&&!d.erases&&!d.writes);++n;}
   {FlashEcuSubaruHitachiSH72543rCan d(model);d.cal.FullRomData.b[rom_checksum_profile::profiles[model].start]^=1;assert(d.write_mem()==STATUS_ERROR&&!d.erases&&!d.writes);++n;}
 }
 {FlashEcuSubaruHitachiSH72543rCan d(0,true);assert(d.write_mem()==STATUS_SUCCESS&&d.erases==1&&d.writes==1);++n;}
 {FlashEcuSubaruHitachiSH72543rCan d(0);d.sh7059_cal_id.b="OTHER123";assert(d.write_mem()==STATUS_ERROR&&!d.erases&&!d.writes);++n;}
 {FlashEcuSubaruHitachiSH72543rCan d(0);d.sh7059_identity_confirmed=false;assert(d.write_mem()==STATUS_ERROR&&!d.erases&&!d.writes);++n;}
 std::cout<<"PASS "<<n<<" actual write admission, ROM geometry and stop-before-transfer scenarios\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    t=Path(td);(t/'qt_stubs.h').write_text(stub);src=t/'test.cpp';exe=t/'test.exe';src.write_text(cpp)
    flags=[] if a.no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
    subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,'-I',str(t),'-I',str(root),str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
