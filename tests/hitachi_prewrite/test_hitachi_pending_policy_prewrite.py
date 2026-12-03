#!/usr/bin/env python3
"""Exercise the direct ISO15765 pending policy and Hitachi's scoped override."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from test_hitachi_write_prewrite import STUB
from source_support import decode_source

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('source_root',type=Path)
p.add_argument('--no-sanitizers',action='store_true')
a=p.parse_args();root=a.source_root.resolve()
s=decode_source((root/'serial_port/serial_port_actions_direct.cpp').read_bytes())
h=decode_source((root/'serial_port/serial_port_actions_direct.h').read_bytes())
f=decode_source((root/'serial_port/serial_port_actions.h').read_bytes())
start=s.index('QByteArray SerialPortActionsDirect::read_past_response_pending(')
method=s[start:s.index('\n}',start)+2]
start=h.index('    bool set_raw_iso15765_replies(bool enabled)')
setter=h[start:h.index('\n    }',start)+6]
start=f.index('    class RawIso15765Replies')
scope=f[start:f.index('\n    };',start)+7]
cpp=r'''
#include "qt_stubs.h"
#include <algorithm>
#include <iostream>
using qint64=int64_t;
template<class T>T qMin(T a,T b){return std::min(a,b);}
template<class T>T qMax(T a,T b){return std::max(a,b);}
struct SerialPortActionsDirect {
    bool raw_iso15765_replies=false,last_receive_error=false,is_iso15765_connection=true,is_can_connection=false;
    int calls=0;
    std::vector<QByteArray> frames;
    QByteArray read_j2534_data(unsigned long timeout){++calls;clockMs+=timeout;return frames.empty()?QByteArray():frames.at(std::min(size_t(calls-1),frames.size()-1));}
    QByteArray read_past_response_pending(QByteArray,unsigned long);
'''+setter+r'''
};
struct SerialPortActions {
    SerialPortActionsDirect direct;
    bool set_raw_iso15765_replies(bool enabled){return direct.set_raw_iso15765_replies(enabled);}
'''+scope+r'''
};
'''+method+r'''
int main(){
 int n=0;const auto pending=QByteArray::fromHex("000007E87F3178"),positive=QByteArray::fromHex("000007E871010201");
 {SerialPortActions s;s.direct.frames={positive};assert(s.direct.read_past_response_pending(pending,2000).b==positive.b&&s.direct.calls==1);++n;}
 {SerialPortActions s;{SerialPortActions::RawIso15765Replies guard(s);assert(s.direct.read_past_response_pending(pending,2000).b==pending.b&&!s.direct.calls);}
  s.direct.frames={positive};assert(!s.direct.raw_iso15765_replies&&s.direct.read_past_response_pending(pending,2000).b==positive.b&&s.direct.calls==1);++n;}
 {SerialPortActions s;s.direct.set_raw_iso15765_replies(true);{SerialPortActions::RawIso15765Replies guard(s);assert(s.direct.raw_iso15765_replies);}assert(s.direct.raw_iso15765_replies);++n;}
 {SerialPortActions s;s.direct.is_can_connection=true;assert(s.direct.read_past_response_pending(pending,2000).b==pending.b&&!s.direct.calls);++n;}
 {SerialPortActions s;s.direct.is_iso15765_connection=false;assert(s.direct.read_past_response_pending(pending,2000).b==pending.b&&!s.direct.calls);++n;}
 {SerialPortActions s;s.direct.last_receive_error=true;assert(s.direct.read_past_response_pending(pending,2000).b==pending.b&&!s.direct.calls);++n;}
 {SerialPortActions s;s.direct.frames={pending};clockMs=0;assert(s.direct.read_past_response_pending(pending,2000).b==pending.b&&s.direct.calls==2&&clockMs==10000);++n;}
 std::cout<<"PASS "<<n<<" ISO15765 scoped pending-policy scenarios\n";
}
'''
with tempfile.TemporaryDirectory() as td:
    t=Path(td);(t/'qt_stubs.h').write_text(STUB);src=t/'test.cpp';exe=t/'test.exe';src.write_text(cpp)
    flags=[] if a.no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
    subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,'-I',str(t),str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
