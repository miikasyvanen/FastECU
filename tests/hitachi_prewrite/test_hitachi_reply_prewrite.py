#!/usr/bin/env python3
"""Compile actual response classifiers and bounded wait functions, no ECU access."""
import argparse
from pathlib import Path
import subprocess
import tempfile
CPP=r'''
#include "modules/ecu/hitachi_sh7254r_reply.h"
#include <cassert>
#include <deque>
#include <iostream>
#include <string>
#include <vector>
using namespace HitachiSh7254rReply;
using Frame=std::string;
static Frame reply(std::initializer_list<unsigned> v){Frame f={0,0,7,char(0xE8)};for(auto b:v)f.push_back(char(b));return f;}
struct Event {int delay;Frame frame;bool error=false;};
struct Fake {
 std::deque<Event> events;int now=0,cancelAt=-1;bool failed=false;std::vector<int> waits;
 Frame read(int ms){assert(ms>0);waits.push_back(ms);failed=false;if(events.empty()){now+=ms;return {};}
 auto &e=events.front();if(e.delay>ms){e.delay-=ms;now+=ms;return {};}
 now+=e.delay;auto frame=e.frame;failed=e.error;events.pop_front();return frame;}
 Result diagnostic(Frame &f){return wait(f,0x23,{0x63},9,2000,10000,[&](int ms){return read(ms);},[&]{return now;},[&]{return cancelAt>=0&&now>=cancelAt;},[&]{return failed;});}
 Result completion(Frame &f,int routine=1){return waitCompletion(f,0x31,{0x71,1,2,uint8_t(routine)},5000,2000,[&](int ms){return read(ms);},[&]{return now;},[&]{return failed;});}
};
int main(){int n=0;Frame out;const auto good=reply({0x63,1,2,3,4}),pending=reply({0x7f,0x23,0x78}),negative=reply({0x7f,0x23,0x22});auto foreign=good;foreign[3]=char(0xe9);
 {Fake f;assert(f.diagnostic(out)==Result::Timeout&&f.now==2000);++n;}
 {Fake f{{{10,good}}};assert(f.diagnostic(out)==Result::Positive&&out==good);++n;}
 {Fake f{{{10,pending},{500,{}},{2000,pending},{500,{}},{5000,good}}};assert(f.diagnostic(out)==Result::Positive&&f.now==8010);++n;}
 {Fake f{{{10,pending},{6000,pending},{5000,good}}};assert(f.diagnostic(out)==Result::PendingTimeout&&f.now==10010&&f.events.size()==1);++n;}
 {Fake f{{{10,{},true}}};assert(f.diagnostic(out)==Result::TransportError&&f.waits.size()==1);++n;}
 {Fake f{{{10,pending},{10,{},true},{10,good}}};assert(f.diagnostic(out)==Result::TransportError&&f.events.size()==1);++n;}
 {Fake f{{{10,pending},{10,negative}}};assert(f.diagnostic(out)==Result::Negative);++n;}
 {Fake f{{{10,pending},{10,good.substr(0,8)}}};assert(f.diagnostic(out)==Result::Invalid);++n;}
 {Fake f{{{10,foreign},{10,good}}};assert(f.diagnostic(out)==Result::Positive);++n;}
 {Fake f{{{10,pending},{10,good}}};f.cancelAt=15;assert(f.diagnostic(out)==Result::Cancelled);++n;}
 const auto done=reply({0x71,1,2,1}),verified=reply({0x71,1,2,2}),busy=reply({0x7f,0x31,0x78}),denied=reply({0x7f,0x31,0x22});
 {Fake f;assert(f.completion(out)==Result::Timeout&&f.now==5000);++n;}
 {Fake f{{{4300,done}}};assert(f.completion(out)==Result::Positive&&f.now==4300);++n;}
 {Fake f{{{100,busy},{2200,busy},{2100,done}}};assert(f.completion(out)==Result::Positive&&f.now==4400);++n;}
 {Fake f{{{100,busy},{3000,busy},{3000,done}}};assert(f.completion(out)==Result::PendingTimeout&&f.now==5000);++n;}
 {Fake f{{{100,busy},{2100,{},true},{100,done}}};assert(f.completion(out)==Result::TransportError&&f.events.size()==1);++n;}
 {Fake f{{{100,{},true}}};assert(f.completion(out)==Result::TransportError);++n;}
 {Fake f{{{100,busy},{2000,denied},{100,done}}};assert(f.completion(out)==Result::Negative&&f.events.size()==1);++n;}
 {Fake f{{{100,verified}}};assert(f.completion(out)==Result::Invalid);++n;}
 {Fake f{{{100,verified}}};assert(f.completion(out,2)==Result::Positive);++n;}
 assert(std::string(failureReason(Result::TransportError))!=failureReason(Result::Timeout));++n;
 assert(std::string(failureReason(Result::PendingTimeout))!=failureReason(Result::Timeout));++n;
 std::cout<<"PASS "<<n<<" response classification/deadline cases\n";
}
'''
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('source_root',type=Path);p.add_argument('--no-sanitizers',action='store_true');a=p.parse_args()
 with tempfile.TemporaryDirectory() as td:
  t=Path(td);src=t/'test.cpp';exe=t/'test.exe';src.write_text(CPP)
  flags=[] if a.no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
  subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers',*flags,'-I',str(a.source_root.resolve()),str(src),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
