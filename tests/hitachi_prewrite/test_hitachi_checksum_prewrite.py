#!/usr/bin/env python3
"""Compile actual checksum profile code; optionally check a read-only real BIN."""
import argparse
from pathlib import Path
import subprocess
import tempfile
CPP=r'''
#include "rom_checksum_profile.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <algorithm>
using namespace rom_checksum_profile;
static uint16_t independent(const Profile &p,const std::string &a){
    uint64_t sum=0;
    for(size_t i=p.start;i<a.size();i+=2) sum+=256u*static_cast<unsigned char>(a[i])+static_cast<unsigned char>(a[i+1]);
    return uint16_t(sum&0xFFFF);
}
static void put(std::string &s,size_t pos,uint16_t value){s[pos]=char(value>>8);s[pos+1]=char(value);}
int main(int argc,char **argv){
    int n=0;
    for(const auto &p:profiles){
        std::string a(p.size,0);
        put(a,p.start,0x5555);put(a,p.size-14,0xAAAA);
        if(p.algorithm==Algorithm::Hitachi7059)a.replace(0x19040,8,"TEST1234");
        put(a,p.size-2,uint16_t(0x5AA5-independent(p,a)));
        assert(inspect(p,a.data(),a.size()).state==State::Pass);++n;
        auto before=a;
        assert(correct(p,&a[0],a.size())==Correction::Unchanged&&a==before);++n;
        for(size_t pos:{p.start+0x100,p.size-1,p.size-2}){
            auto edited=before;edited[pos]^=1;a=edited;
            assert(correct(p,&a[0],a.size())==Correction::Corrected);
            assert(independent(p,a)==0x5AA5&&a.compare(0,a.size()-2,edited,0,a.size()-2)==0);
            assert(inspect(p,a.data(),a.size()).state==State::Pass);++n;
        }
        a=before;a[p.start]^=1;auto broken=a;
        assert(correct(p,&a[0],a.size())==Correction::InvalidLayout&&a==broken);++n;
        a=before;assert(correct(p,&a[0],a.size()-1)==Correction::InvalidLayout&&a==before);++n;
        a=before;a[p.size-14]^=1;broken=a;
        assert(correct(p,&a[0],a.size())==Correction::InvalidLayout&&a==broken);++n;
        a=before;const size_t mirror=p.algorithm==Algorithm::Hitachi7059?0x8010:0x6010;a[mirror]^=1;broken=a;
        assert(correct(p,&a[0],a.size())==Correction::InvalidLayout&&a==broken);++n;
    }
    if(argc==2){
        std::ifstream in(argv[1],std::ios::binary);assert(in);
        std::string a((std::istreambuf_iterator<char>(in)),{});
        const Profile *p=nullptr;for(const auto &x:profiles)if(x.size==a.size())p=&x;
        assert(p&&inspect(*p,a.data(),a.size()).state==State::Pass&&independent(*p,a)==0x5AA5);
        auto original=a;a[p->start+0x100]^=1;
        auto edited=a;assert(correct(*p,&a[0],a.size())==Correction::Corrected);
        assert(independent(*p,a)==0x5AA5&&a.compare(0,a.size()-2,edited,0,a.size()-2)==0);
        a[p->start+0x100]^=1;assert(correct(*p,&a[0],a.size())==Correction::Corrected&&a==original);
        std::cout<<"PASS real BIN correction/reversal in memory only\n";++n;
    }
    std::cout<<"PASS "<<n<<" checksum cases across three profiles\n";
}
'''
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('source_root',type=Path);p.add_argument('--bin',type=Path);p.add_argument('--no-sanitizers',action='store_true');a=p.parse_args()
 with tempfile.TemporaryDirectory() as td:
  t=Path(td);src=t/'test.cpp';exe=t/'test.exe';src.write_text(CPP)
  flags=[] if a.no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
  subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,'-I',str(a.source_root.resolve()),str(src),'-o',str(exe)],check=True)
  subprocess.run([str(exe)]+([str(a.bin.resolve())] if a.bin else []),check=True)
