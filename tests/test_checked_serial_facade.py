#!/usr/bin/env python3
"""Compile the production checked SerialPortActions facade with a transport double.
No adapter, Qt event loop, or hardware is exercised.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'serial_port/serial_port_actions.cpp').read_text(encoding='latin1')
methods = ('reset_connection', 'add_iso15765_filter_checked', 'open_serial_port_checked', 'release_serial_port_checked',
           'write_serial_frame_checked', 'read_serial_frame_checked')

def extract(name):
    start = source.index('bool SerialPortActions::' + name + '(')
    return source[start:source.index('\n}\n', start)+3]

stubs = r'''
#include <cassert>
#include <cstdint>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
using QString=std::string;
struct QByteArray:std::string {
    using std::string::string;
    bool isEmpty()const{return empty();}
};
#define tr(s) QString(s)
template<class T> struct QScopedValueRollback {
    T &value,previous;
    QScopedValueRollback(T &v,T next):value(v),previous(v){value=next;}
    ~QScopedValueRollback(){value=previous;}
};
struct Direct {
    void reset_connection(){open=false;}
    int opens=0,releases=0,writes=0,reads=0;
    bool open=false,openOk=true,releaseOk=true,ioOk=true;
    bool *busy=nullptr;
    std::function<void()> during;
    void check(){assert(*busy);if(during){auto callback=std::move(during);callback();}}
    bool add_iso15765_filter_checked(uint32_t tx,uint32_t rx){check();return tx==0x7e0&&rx==0x7e8&&ioOk;}
    bool open_serial_port_checked(QString &error){++opens;check();if(!openOk){error="busy";return false;}return open=true;}
    bool release_serial_port_checked(){++releases;check();if(releaseOk)open=false;return releaseOk;}
    bool write_serial_frame_checked(const QByteArray &frame){++writes;check();assert(!frame.empty());return ioOk;}
    bool read_serial_frame_checked(uint16_t t,QByteArray &frame){++reads;check();assert(t==50);frame=QByteArray("reply");return ioOk;}
};
struct SerialPortActions {
    struct Remote {
        bool ok=false;
        bool reset_connection(){return ok;}
    } remote,*serial_remote=&remote;
    bool remote_rpc(std::function<bool()> call){return call();}
    bool reset_connection();
    Direct direct;Direct *serial_direct=&direct;
    bool local=true,checked_operation_active=false,is_comm_busy=false;
    SerialPortActions(){direct.busy=&is_comm_busy;}
    bool isDirectConnection(){return local;}
    bool is_serial_port_open(){return direct.open;}
    void set_comm_busy(bool v){is_comm_busy=v;}
    bool add_iso15765_filter_checked(uint32_t,uint32_t);
    bool open_serial_port_checked(QString &);
    bool release_serial_port_checked();
    bool write_serial_frame_checked(const QByteArray &);
    bool read_serial_frame_checked(uint16_t,QByteArray &);
};
'''
cases = r'''
int main(){
 int n=0;
 auto test=[&](const char* name,void(*fn)()){fn();++n;std::cout<<name<<" PASS\n";};
 test("TR-02: local reset propagates driver failure and refuses nested reset",[]{
    SerialPortActions s;s.direct.open=true;s.direct.releaseOk=false;
    s.direct.during=[&]{assert(!s.reset_connection());};
    assert(!s.reset_connection()&&s.direct.releases==1&&!s.is_comm_busy);
    s.direct.releaseOk=true;
    assert(s.reset_connection()&&!s.direct.open&&s.direct.releases==2);
 });
 test("TR-02: remote reset still returns the RPC result",[]{
    SerialPortActions s;s.local=false;assert(!s.reset_connection());
    s.remote.ok=true;assert(s.reset_connection()&&!s.direct.releases);
 });
 test("Additional filter requires an open local interface and rejects reentry",[]{
    SerialPortActions s;assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8));
    s.direct.open=true;s.local=false;assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8));
    s.local=true;s.direct.during=[&]{assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8)&&!s.release_serial_port_checked());};
    assert(s.add_iso15765_filter_checked(0x7e0,0x7e8)&&!s.is_comm_busy&&!s.checked_operation_active);
    s.direct.ioOk=false;assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8)&&!s.is_comm_busy);
 });
 test("Facade owns one checked acquisition",[]{SerialPortActions s;QString e;assert(s.open_serial_port_checked(e)&&e.empty()&&s.direct.opens==1&&!s.is_comm_busy&&!s.checked_operation_active);});
 test("Facade forwards driver failure",[]{SerialPortActions s;s.direct.openOk=false;QString e;assert(!s.open_serial_port_checked(e)&&e=="busy"&&s.direct.opens==1&&!s.is_comm_busy&&!s.checked_operation_active);});
 test("Active interface is not opened again",[]{SerialPortActions s;s.direct.open=true;QString e;assert(!s.open_serial_port_checked(e)&&s.direct.opens==0);});
 test("Remote ownership not inferred",[]{SerialPortActions s;s.local=false;s.direct.open=true;QString e;QByteArray b("old");assert(!s.open_serial_port_checked(e)&&!s.release_serial_port_checked()&&!s.write_serial_frame_checked("data")&&!s.read_serial_frame_checked(50,b)&&b.empty());assert(!s.direct.opens&&!s.direct.releases&&!s.direct.writes&&!s.direct.reads);});
 test("No I/O on closed interface",[]{SerialPortActions s;QByteArray b("old");assert(!s.write_serial_frame_checked("data")&&!s.read_serial_frame_checked(50,b)&&b.empty()&&!s.direct.writes&&!s.direct.reads);});
 test("Reentrant checked operations denied during acquisition",[]{SerialPortActions s;QString e;s.direct.during=[&]{QString err;QByteArray b("old");assert(!s.open_serial_port_checked(err)&&!err.empty()&&!s.release_serial_port_checked()&&!s.write_serial_frame_checked("a")&&!s.read_serial_frame_checked(50,b)&&b.empty()&&s.is_comm_busy);};assert(s.open_serial_port_checked(e)&&s.direct.opens==1&&!s.direct.releases&&!s.checked_operation_active);});
 test("Reentrant release denied during receive",[]{SerialPortActions s;s.direct.open=true;s.direct.during=[&]{assert(!s.release_serial_port_checked()&&s.is_comm_busy&&!s.direct.releases);};QByteArray b;assert(s.read_serial_frame_checked(50,b)&&b=="reply"&&s.direct.reads==1&&!s.checked_operation_active);assert(s.release_serial_port_checked()&&s.direct.releases==1&&!s.direct.open);});
 test("Release can stop a formerly busy logger",[]{SerialPortActions s;s.direct.open=true;s.is_comm_busy=true;assert(s.release_serial_port_checked()&&!s.is_comm_busy&&!s.direct.open&&s.direct.releases==1);});
 test("Checked I/O failure and release failure are propagated",[]{SerialPortActions s;s.direct.open=true;s.direct.ioOk=false;QByteArray b;assert(!s.write_serial_frame_checked("a")&&!s.read_serial_frame_checked(50,b)&&!s.is_comm_busy&&!s.checked_operation_active);s.direct.releaseOk=false;assert(!s.release_serial_port_checked()&&s.direct.open&&!s.checked_operation_active);});
 std::cout<<n<<"/"<<n<<" checked facade scenarios PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'facade.cpp'; exe=Path(d)/'facade'
    cpp.write_text(stubs+'\n'+'\n'.join(extract(name) for name in methods)+cases)
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
