#!/usr/bin/env python3
"""Exercise the Windows responsive receive branch using WinAPI/Qt/J2534 doubles."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from source_support import decode_source

CPP=r'''
#include <cassert>
#include <cstdint>
#include <cstddef>
#include <deque>
#include <iostream>
#include <string>
#include <algorithm>
#include <utility>
#define emit
using qint64=std::int64_t;
using QByteArray=std::string;
struct QString:std::string {using std::string::string;QString(std::string s):std::string(std::move(s)){}static QString number(long v){return std::to_string(v);}};
static qint64 now=0;
struct QElapsedTimer {qint64 startAt=0;void start(){startAt=now;}qint64 elapsed()const{return now-startAt;}};
template<class T>T qMin(T a,T b){return std::min(a,b);}
template<class T>struct QScopedValueRollback {T &v,old;QScopedValueRollback(T &x,T y):v(x),old(x){v=y;}~QScopedValueRollback(){v=old;}};
struct QThread {static void* currentThread(){return nullptr;}static void msleep(int ms){now+=ms;}};
struct QEvent {enum {UpdateRequest};};
struct QEventLoop {enum {ExcludeUserInputEvents=1,ExcludeSocketNotifiers=2};};
struct QCoreApplication {static QCoreApplication* instance(){return nullptr;}void* thread(){return nullptr;}static void sendPostedEvents(void*,int){}static void processEvents(int,int){}};
struct MSG {};
constexpr int WM_PAINT=1,PM_REMOVE=2;
static bool PeekMessageW(MSG*,void*,int,int,int){return false;}static void DispatchMessageW(MSG*){}
constexpr long STATUS_NOERROR=0,ERR_TIMEOUT=9,ERR_BUFFER_EMPTY=16,ERR_FAILED=7;
constexpr unsigned long TX_DONE=1,START_OF_MESSAGE=2,TX_MSG_TYPE=4;
struct PASSTHRU_MSG {unsigned long DataSize=0,RxStatus=0;unsigned char Data[32]{};};
struct Event {long status;unsigned long count;unsigned long size=0,flags=0;};
struct J2534 {
 std::deque<Event> events;int calls=0;
 template<class Idle>long PassThruReadMsgs(unsigned long,PASSTHRU_MSG* msg,unsigned long* count,unsigned long ms,Idle){
  ++calls;if(events.empty()){now+=ms;*count=0;return ERR_TIMEOUT;}
  auto e=events.front();events.pop_front();++now;*count=e.count;msg->DataSize=e.size;msg->RxStatus=e.flags;msg->Data[0]=42;return e.status;
 }
};
struct SerialPortActionsDirect {
 bool j2534_read_active=false,responsive_j2534_reads=true,is_iso15765_connection=true,is_can_connection=false,last_receive_error=false;
 unsigned long chanID=1;J2534 adapter;J2534* j2534=&adapter;int errors=0;
 template<class T>void LOG_E(T,bool,bool){++errors;}
 QByteArray read_j2534_data(unsigned long timeout);
 QByteArray read_serial_data(unsigned long timeout){last_receive_error=false;return read_j2534_data(timeout);}
 bool last_receive_failed()const{return last_receive_error;}
};
struct SerialPortActions {
 bool direct=true;SerialPortActionsDirect* serial_direct=nullptr;
 bool isDirectConnection(){return direct;}
 bool last_receive_failed();
};
'''
CASES=r'''
int main(){int n=0;
 {SerialPortActionsDirect d;assert(d.read_serial_data(100).empty()&&!d.last_receive_failed()&&now>=100);++n;}
 {SerialPortActionsDirect d;d.adapter.events={{ERR_BUFFER_EMPTY,0},{STATUS_NOERROR,0},{STATUS_NOERROR,1,1}};auto r=d.read_serial_data(100);assert(r.size()==1&&r[0]==42&&!d.last_receive_failed());++n;}
 {SerialPortActionsDirect d;d.adapter.events={{STATUS_NOERROR,1,1,TX_DONE},{STATUS_NOERROR,1,1,START_OF_MESSAGE},{STATUS_NOERROR,1,1,TX_MSG_TYPE},{STATUS_NOERROR,1,1}};assert(d.read_serial_data(100).size()==1&&d.adapter.calls==4&&!d.last_receive_failed());++n;}
 for(auto e:{Event{ERR_FAILED,0},Event{STATUS_NOERROR,2},Event{STATUS_NOERROR,1,33}}){SerialPortActionsDirect d;d.adapter.events={e};assert(d.read_serial_data(100).empty()&&d.last_receive_failed()&&d.errors==1&&d.adapter.calls==1);assert(d.read_serial_data(100).empty()&&!d.last_receive_failed());++n;}
 {SerialPortActionsDirect d;d.j2534_read_active=true;assert(d.read_serial_data(100).empty()&&d.last_receive_failed()&&d.adapter.calls==0);++n;}
 {SerialPortActionsDirect d;d.adapter.events={{ERR_FAILED,0}};d.read_serial_data(100);SerialPortActions s;s.serial_direct=&d;assert(s.last_receive_failed());s.direct=false;assert(!s.last_receive_failed());s.direct=true;s.serial_direct=nullptr;assert(!s.last_receive_failed());++n;}
 std::cout<<"PASS "<<n<<" responsive J2534 receive/error propagation cases (WinAPI, Qt and adapter doubles)\n";
}
'''

def run(root, no_sanitizers):
 s=decode_source((root/'serial_port/serial_port_actions_direct.cpp').read_bytes());h=decode_source((root/'serial_port/serial_port_actions_direct.h').read_bytes());a=decode_source((root/'serial_port/serial_port_actions.cpp').read_bytes())
 pos=s.index('QByteArray SerialPortActionsDirect::read_j2534_data(')
 b=s.index('#if defined(_WIN32)',pos);e=s.index('#endif',b)
 method=s[pos:b]+s[b+len('#if defined(_WIN32)'):e]+'\n return {};\n}\n'
 assert 'QByteArray SerialPortActionsDirect::read_serial_data(uint16_t timeout)\n{\n    last_receive_error = false;' in s
 assert 'bool last_receive_failed() const { return last_receive_error; }' in h
 assert 'bool last_receive_error = false;' in h
 i=a.index('bool SerialPortActions::last_receive_failed()');method+='\n'+a[i:a.index('\n}',i)+2]
 with tempfile.TemporaryDirectory() as td:
  t=Path(td);src=t/'test.cpp';exe=t/'test.exe';src.write_text(CPP+method+CASES,encoding='utf-8',errors='surrogateescape')
  flags=[] if no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
  subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,str(src),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)

if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('source_root',type=Path);p.add_argument('--no-sanitizers',action='store_true');a=p.parse_args();run(a.source_root.resolve(),a.no_sanitizers)
