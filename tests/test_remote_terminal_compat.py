#!/usr/bin/env python3
"""Compile production Terminal scope and QtRO dispatch against a pending-call double."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'serial_port/serial_port_actions.cpp').read_text(encoding='latin1')
header = (root / 'serial_port/serial_port_actions.h').read_text(encoding='latin1')
impl = source[source.index('template<typename Call>'):source.index('SerialPortActions::SerialPortActions(')]
scope = header[header.index('    class TerminalTransportScope'):header.index('    bool terminal_transport_valid();')]
private = header[header.index('    bool begin_terminal_transport();'):header.index('    unsigned long vBatt')]
# Include only the added private declarations, not other unrelated members.
private = private[:private.index('auto remote_rpc(Call call) -> decltype(call().returnValue());') + len('auto remote_rpc(Call call) -> decltype(call().returnValue());')]

def extract(sig):
    start = source.index(sig)
    return source[start:source.index('\n}\n', start)+3]

stubs = r'''
#include <cassert>
#include <cstdint>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
struct QString:std::string {using std::string::string; bool isEmpty()const{return empty();}};
struct QByteArray:std::string {using std::string::string; bool isEmpty()const{return empty();}};
#define tr(s) QString(s)
#define emit
template<class T> struct QScopedValueRollback {
    T &v, old; QScopedValueRollback(T &v,T next):v(v),old(v){v=next;} ~QScopedValueRollback(){v=old;}
};
struct QRemoteObjectReplica {enum State {Valid,Suspect};};
struct QRemoteObjectPendingCall {enum Error {NoError,InvalidMessage};};
struct Remote;
template<class T> struct Pending {
    Remote *r; T value;
    bool waitForFinished(int timeout);
    QRemoteObjectPendingCall::Error error();
    T returnValue(){return value;}
};
struct Remote {
    QRemoteObjectReplica::State status=QRemoteObjectReplica::Valid;
    bool opened=false,openOk=true,resetOk=true,timeout=false,error=false;
    bool inconsistentOpen=false;
    int calls=0,opens=0,resets=0,reads=0,writes=0,waits=0;
    std::function<void()> during;
    QByteArray response="reply";
    QRemoteObjectReplica::State state(){return status;}
    template<class T> Pending<T> reply(T v){++calls;return {this,v};}
    Pending<bool> is_serial_port_open(){return reply(opened);}
    Pending<QString> open_serial_port(){++opens;opened=openOk||inconsistentOpen;return reply(openOk?QString("remote"):QString());}
    Pending<bool> reset_connection(){++resets;if(resetOk)opened=false;return reply(resetOk);}
    Pending<QByteArray> write_serial_data_echo_check(QByteArray){++writes;return reply(QByteArray());}
    Pending<QByteArray> read_serial_data(uint16_t t){assert(t==50);++reads;return reply(response);}
};
template<class T> bool Pending<T>::waitForFinished(int t){assert(t==10000);++r->waits;if(r->during){auto f=std::move(r->during);r->during=nullptr;f();}return !r->timeout;}
template<class T> QRemoteObjectPendingCall::Error Pending<T>::error(){return r->error?QRemoteObjectPendingCall::InvalidMessage:QRemoteObjectPendingCall::NoError;}
namespace qtrohelper {template<class T>T slot_sync(Pending<T> p){return p.returnValue();}}
struct Direct {
    bool opened=false;
    int opens=0,releases=0,reads=0,writes=0;
    bool is_serial_port_open(){return opened;}
    QString open_serial_port(){return "local";}
    void reset_connection(){opened=false;}
};
struct SerialPortActions {
    Remote remote; Remote *serial_remote=&remote;
    Direct direct; Direct *serial_direct=&direct;
    bool local=false,busy=false;
    int warnings=0;
    bool isDirectConnection(){return local;}
    void LOG_W(QString,bool,bool){++warnings;}
    void LOG_D(QString,bool,bool){}
    void stateChanged(QRemoteObjectReplica::State,QRemoteObjectReplica::State){}
    void serialRemoteStateChanged(QRemoteObjectReplica::State,QRemoteObjectReplica::State);
    void set_comm_busy(bool v){busy=v;}
    bool is_serial_port_open(); QString open_serial_port(); bool reset_connection();
    QByteArray write_serial_data_echo_check(QByteArray v){return remote_rpc([&]{return remote.write_serial_data_echo_check(v);});}
    QByteArray read_serial_data(uint16_t t){return remote_rpc([&]{return remote.read_serial_data(t);});}
    bool open_serial_port_checked(QString &){++direct.opens;return direct.opened=true;}
    bool release_serial_port_checked(){++direct.releases;direct.opened=false;return true;}
    bool write_serial_frame_checked(const QByteArray &){++direct.writes;return direct.opened;}
    bool read_serial_frame_checked(uint16_t,QByteArray &b){++direct.reads;b="local";return direct.opened;}
'''+scope+'''
    bool terminal_transport_valid(); void invalidate_terminal_transport(); bool terminal_can_configure();
    bool release_terminal_handover(); bool open_terminal_port(QString &);
    bool release_terminal_port(); bool terminal_port_open();
    bool write_terminal_frame(const QByteArray &); bool read_terminal_frame(uint16_t,QByteArray &);
private:
'''+private+'''
};
'''
cases=r'''
int main(){
 using Scope=SerialPortActions::TerminalTransportScope;
 int n=0;
 auto test=[&](const char *name,void(*f)()){f();++n;std::cout<<name<<" PASS\n";};
 test("Legacy calls outside scope unchanged",[]{SerialPortActions s;s.remote.opened=true;assert(s.is_serial_port_open()&&s.remote.waits==0);});
 test("No source no scope",[]{SerialPortActions s;s.remote.status=QRemoteObjectReplica::Suspect;Scope p(s);assert(!p.available()&&!s.release_terminal_handover()&&s.remote.calls==0);});
 test("Reserved handover open IO and close",[]{SerialPortActions s;s.remote.opened=true;{Scope p(s);QString e;QByteArray b;assert(p.available()&&s.release_terminal_handover()&&s.remote.resets==1&&s.terminal_can_configure()&&s.open_terminal_port(e)&&s.remote.opens==1&&s.write_terminal_frame("cmd")&&s.read_terminal_frame(50,b)&&b=="reply"&&s.release_terminal_port()&&s.remote.resets==2&&s.remote.writes==1&&s.remote.reads==1);}Scope q(s);assert(q.available()&&!s.warnings);});
 test("Unexpected open channel prevents acquisition and reset",[]{SerialPortActions s;Scope p(s);s.remote.opened=true;QString e;assert(!s.terminal_can_configure()&&!s.open_terminal_port(e)&&!s.remote.opens&&!s.remote.resets);});
 test("Clean open failure permits explicit retry",[]{SerialPortActions s;Scope p(s);QString e;s.remote.openOk=false;assert(!s.open_terminal_port(e)&&s.terminal_transport_valid()&&s.remote.opens==1&&!s.remote.resets);s.remote.openOk=true;assert(s.open_terminal_port(e)&&s.remote.opens==2&&s.release_terminal_port());});
 test("Inconsistent open result faults without reset",[]{SerialPortActions s;Scope p(s);QString e;s.remote.openOk=false;s.remote.inconsistentOpen=true;assert(!s.open_terminal_port(e)&&!s.terminal_transport_valid()&&!s.release_terminal_port()&&!s.remote.resets);});
 test("Timeout is sticky, no new Terminal RPC",[]{SerialPortActions s;{Scope p(s);s.remote.timeout=true;assert(!s.release_terminal_handover());int c=s.remote.calls;QString e;assert(!s.open_terminal_port(e)&&!s.release_terminal_port()&&s.remote.calls==c);}s.remote.timeout=false;Scope q(s);assert(!q.available()&&s.warnings==1);});
 test("Remote call error is not a successful empty read",[]{SerialPortActions s;Scope p(s);QString e;assert(s.open_terminal_port(e));s.remote.during=[&]{s.remote.error=true;};QByteArray b="stale";assert(!s.read_terminal_frame(50,b)&&b.empty()&&!s.release_terminal_port()&&!s.remote.resets);});
 test("Source loss and recovery during RPC remains faulted",[]{SerialPortActions s;Scope p(s);QString e;assert(s.open_terminal_port(e));s.remote.during=[&]{s.remote.status=QRemoteObjectReplica::Suspect;s.serialRemoteStateChanged(s.remote.status,QRemoteObjectReplica::Valid);s.remote.status=QRemoteObjectReplica::Valid;s.serialRemoteStateChanged(s.remote.status,QRemoteObjectReplica::Suspect);};assert(!s.write_terminal_frame("cmd")&&!s.terminal_transport_valid()&&!s.release_terminal_port()&&!s.remote.resets);});
 test("Reentrant RPC does not dispatch",[]{SerialPortActions s;Scope p(s);s.remote.during=[&]{int c=s.remote.calls;assert(!s.is_serial_port_open()&&s.remote.calls==c);};assert(!s.release_terminal_handover()&&s.remote.calls==1&&!s.terminal_transport_valid());});
 test("Release rejection is sticky without second reset",[]{SerialPortActions s;Scope p(s);QString e;assert(s.open_terminal_port(e));s.remote.resetOk=false;assert(!s.release_terminal_port()&&!s.release_terminal_port()&&s.remote.resets==1&&!s.terminal_transport_valid());});
 test("Empty remote receive is a valid timeout",[]{SerialPortActions s;Scope p(s);QString e;QByteArray b="stale";assert(s.open_terminal_port(e));s.remote.response.clear();assert(s.read_terminal_frame(50,b)&&b.empty()&&s.release_terminal_port());});
 test("Failed settings restoration blocks more RPCs",[]{SerialPortActions s;Scope p(s);s.invalidate_terminal_transport();int c=s.remote.calls;assert(!s.terminal_can_configure()&&!s.release_terminal_port()&&s.remote.calls==c);});
 test("Local checked path unchanged",[]{SerialPortActions s;s.local=true;Scope p(s);QString e;QByteArray b;assert(p.available()&&s.release_terminal_handover()&&s.open_terminal_port(e)&&s.write_terminal_frame("cmd")&&s.read_terminal_frame(50,b)&&b=="local"&&s.release_terminal_port()&&s.remote.calls==0&&s.direct.opens==1&&s.direct.releases==2&&s.direct.reads==1&&s.direct.writes==1);});
 std::cout<<n<<"/"<<n<<" remote compatibility scenarios PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'remote.cpp'; exe=Path(d)/'remote'
    cpp.write_text(stubs+impl+'\n'.join(extract(s) for s in ('bool SerialPortActions::is_serial_port_open(', 'QString SerialPortActions::open_serial_port(', 'bool SerialPortActions::reset_connection(', 'void SerialPortActions::serialRemoteStateChanged('))+cases)
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
