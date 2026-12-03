#!/usr/bin/env python3
"""Exercise actual MainWindow terminal handover and logger callback methods.
Qt widgets, timers, driver ownership and the existing logger stop command are
modeled; this is not a native GUI or hardware test.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]

def extract(path, sig):
    s=(root/path).read_text()
    p=s.index(sig)
    return s[p:s.index('\n}\n',p)+3]

stubs=r'''
#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>
#include <functional>
#include <algorithm>
#include <utility>
#define tr(s) std::string(s)
using QString=std::string;
struct QByteArray : std::string {
    using std::string::string;
    QByteArray()=default;
    QByteArray(const std::string&s):std::string(s){}
    int length()const{return size();}
    void remove(int p,int n){erase(p,n);}
};
struct QStringList:std::vector<QString>{
    using std::vector<QString>::vector;
    int size()const{return std::vector<QString>::size();}
    QStringList &operator<<(const QString&s){push_back(s);return *this;}
};
template<typename T> struct QScopedValueRollback{
    T &v,previous;QScopedValueRollback(T &value,T now):v(value),previous(value){v=now;}
    ~QScopedValueRollback(){v=previous;}
};
struct QTimer {
    static std::vector<std::function<void()>> queue;
    bool active=true;
    void stop(){active=false;}
    void start(){active=true;}
    bool isActive() const{return active;}
    template<typename Owner,typename F>static void singleShot(int,Owner*,F fn){queue.push_back(fn);}
    static void drain(){while(!queue.empty()){auto fn=queue.front();queue.erase(queue.begin());fn();}}
};
std::vector<std::function<void()>> QTimer::queue;
struct Widget{int index=0;bool enabled=false;int currentIndex()const{return index;}void setEnabled(bool x){enabled=x;}};
struct File{bool closed=false;void close(){closed=true;}};
struct QObject{template<typename... T>static void connect(T&&...) {}};
struct SystemLogger{void log_messages() {}};
struct MainWindow;
struct QMessageBox{
    enum {Yes=1, Cancel=2};
    static int warnings, questions, answer;
    static void warning(void*,const QString&,const QString&){++warnings;}
    static int question(void*,const QString&,const QString&,int,int){++questions;return answer;}
};
int QMessageBox::warnings=0;
int QMessageBox::questions=0;
int QMessageBox::answer=QMessageBox::Yes;
struct SerialPortActions{
    bool direct=true,open=true,busy=true,releaseOk=true,adapter=true,selectOk=true,reading=false,sending=false;
    QStringList ports={"prior"};
    int reads=0,releases=0,sets=0;
    std::function<void()> duringRead;
    QByteArray nextRead;
    std::vector<std::string> events;
    bool isDirectConnection()const{return direct;}
    bool remoteValid=true,scopeActive=false;
    struct TerminalTransportScope {
        SerialPortActions &owner; bool started;
        explicit TerminalTransportScope(SerialPortActions &s):owner(s),started(s.direct || s.remoteValid){if(started)owner.scopeActive=true;}
        ~TerminalTransportScope(){if(started)owner.scopeActive=false;}
        bool available()const{return started;}
    };
    bool terminal_transport_valid()const{return direct || (scopeActive && remoteValid);}
    bool terminal_can_configure()const{return direct || (terminal_transport_valid()&&!open);}
    bool release_terminal_handover(){assert(scopeActive);return terminal_transport_valid()&&release_serial_port_checked();}
    bool responsive_j2534_wait_enabled()const{return false;} // #170 merge compatibility
    bool is_serial_port_open()const{return open;}
    bool release_serial_port_checked(){assert(!reading&&!sending);++releases;events.push_back("release");if(releaseOk)open=false;return releaseOk;}
    void set_comm_busy(bool v){busy=v;}
    QStringList get_serial_port_list()const{return ports;}
    bool set_serial_port_list(const QStringList &p){++sets;if(!selectOk)return false;ports=p;return true;}
    bool get_use_openport2_adapter()const{return adapter;}
    QByteArray read_serial_data(int){assert(!reading&&!sending);reading=true;++reads;if(duringRead){auto hook=std::move(duringRead);hook();}reading=false;return nextRead;}
};
struct DataTerminal {
    static int windows;
    SerialPortActions *serial;MainWindow *owner;
    DataTerminal(SerialPortActions *,MainWindow *);
    ~DataTerminal();
    void LOG_E(){}void LOG_W(){}void LOG_I(){}void LOG_D(){}
    void exec();
};
int DataTerminal::windows=0;
struct MainWindow {
    Widget port,refresh;Widget *serial_port_list=&port,*refresh_serial_port_list=&refresh;
    QStringList serial_ports={"OpenPort"};
    SerialPortActions transport;SerialPortActions *serial=&transport;
    QTimer logTimer,readTimer,batteryTimer;QTimer *logging_poll_timer=&logTimer,*logparams_poll_timer=&readTimer,*vbatt_timer=&batteryTimer;
    bool failRemoteInTerminal=false,failRestore=false;
    bool newLoggerOwned=false;
    bool logger_owns_transport() const { return newLoggerOwned; }
    bool warn_logger_busy(){if(!newLoggerOwned)return false;++QMessageBox::warnings;return true;}
    bool terminal_active=false,terminal_requested=false,ecu_connection_active=false,ecu_operation_active=false,interface_operation_active=false,logger_control_active=false;
    bool can_listener_on=false,simulate_obd_on=false,haltech_ic7_display_on=false,logparams_read_active=false,log_send_active=false,logging_request_active=false;
    bool logging_state=true,log_params_request_started=true,datalog_file_open=true,ecu_init_complete=true,ecu_init_started=false;
    File datalog_file;QString ecuid="ECU",protocol="SSM";SystemLogger logger;SystemLogger *syslogger=&logger;
    int logStarts=0,logStops=0,parsed=0;
    std::function<void()> duringSend;
    void set_status_bar_label(bool,bool,const QString&){}
    void delay(int){}
    void send_log_request(){
        QScopedValueRollback<bool> active(log_send_active,true);
        assert(!serial->reading&&!serial->sending);
        serial->sending=true;
        if(logging_state)++logStarts;else{++logStops;serial->events.push_back("stop");assert(!logTimer.active&&!readTimer.active&&!batteryTimer.active);}
        if(duringSend){auto hook=std::move(duringSend);hook();}
        serial->sending=false;
    }
    void parse_log_params(const QByteArray&,const QString&){++parsed;}
    void show_terminal_window();void queue_terminal_handover();void log_ssm_values();void read_log_serial_data();
};
DataTerminal::DataTerminal(SerialPortActions *s,MainWindow *m):serial(s),owner(m){
    assert(!s->open&&!s->reading&&!s->sending&&owner->terminal_active&&!owner->terminal_requested);
    assert(!owner->logging_state&&!owner->log_params_request_started&&!owner->datalog_file_open);
    assert(!owner->logTimer.active&&!owner->readTimer.active&&!owner->batteryTimer.active);
    assert(!owner->ecu_init_complete&&!owner->ecu_init_started&&owner->ecuid.empty());
    assert(s->ports==QStringList{"OpenPort"});
    ++windows;s->events.push_back("window");
}
DataTerminal::~DataTerminal(){assert(owner->terminal_active&&serial->ports==QStringList{"OpenPort"});serial->events.push_back("destroy");}
void DataTerminal::exec(){owner->log_ssm_values();owner->read_log_serial_data();owner->show_terminal_window();assert(owner->terminal_active);if(owner->failRemoteInTerminal)serial->remoteValid=false;if(owner->failRestore)serial->selectOk=false;}
'''
methods=[('menu_actions.cpp','void MainWindow::show_terminal_window('),('menu_actions.cpp','void MainWindow::queue_terminal_handover('),('log_operations_ssm.cpp','void MainWindow::log_ssm_values('),('log_operations_ssm.cpp','void MainWindow::read_log_serial_data(')]
cases=r'''
int main(){
 int count=0;
 auto test=[&](const char*name,void(*fn)()){DataTerminal::windows=0;QMessageBox::warnings=0;QMessageBox::questions=0;QMessageBox::answer=QMessageBox::Yes;QTimer::queue.clear();fn();assert(QTimer::queue.empty());++count;std::cout<<name<<" PASS\n";};
 test("New logger owns adapter: no stop, release, reconfigure or terminal window",[]{MainWindow m;m.newLoggerOwned=true;m.show_terminal_window();m.log_ssm_values();m.read_log_serial_data();assert(DataTerminal::windows==0&&QMessageBox::warnings==1&&m.logging_state&&m.logTimer.active&&m.readTimer.active&&m.batteryTimer.active&&m.transport.open&&m.transport.releases==0&&m.transport.sets==0&&m.transport.reads==0&&m.logStarts==0&&m.logStops==0);});
 test("Logger stops before release and terminal, no restart",[]{MainWindow m;m.show_terminal_window();assert(DataTerminal::windows==1&&m.logStops==1&&m.logStarts==0&&m.datalog_file.closed&&!m.logging_state&&!m.terminal_active&&m.transport.ports==QStringList{"prior"});assert((m.transport.events==std::vector<std::string>{"stop","release","window","destroy"}));});
 test("Idle adapter released without sending logger stop",[]{MainWindow m;m.logging_state=false;m.show_terminal_window();assert(DataTerminal::windows==1&&m.logStops==0&&m.transport.releases==1);});
 test("Invalid port keeps existing logger",[]{MainWindow m;m.port.index=-1;m.show_terminal_window();assert(DataTerminal::windows==0&&QMessageBox::warnings==1&&m.logging_state&&m.logTimer.active&&m.transport.releases==0);});
 test("Remote compatibility handover after explicit consent",[]{MainWindow m;m.transport.direct=false;m.show_terminal_window();assert(DataTerminal::windows==1&&QMessageBox::questions==1&&m.logStops==1&&m.transport.releases==1&&!m.logging_state&&!m.transport.scopeActive&&m.transport.ports==QStringList{"prior"}&&!m.logTimer.active&&!m.readTimer.active&&!m.batteryTimer.active);});
 test("Remote loss prevents automatic reopen after Terminal closes",[]{MainWindow m;m.transport.direct=false;m.failRemoteInTerminal=true;m.show_terminal_window();assert(DataTerminal::windows==1&&!m.logTimer.active&&!m.readTimer.active&&!m.batteryTimer.active&&m.transport.sets==1&&!m.transport.scopeActive&&m.transport.releases==1&&QMessageBox::warnings==1);});
 test("Remote handover release failure prevents automatic reopen",[]{MainWindow m;m.transport.direct=false;m.transport.releaseOk=false;m.show_terminal_window();assert(DataTerminal::windows==0&&!m.logTimer.active&&!m.readTimer.active&&!m.batteryTimer.active&&m.transport.releases==1&&m.transport.sets==0);});
 test("Remote selection restoration failure leaves logger stopped",[]{MainWindow m;m.transport.direct=false;m.failRestore=true;m.show_terminal_window();assert(DataTerminal::windows==1&&QMessageBox::warnings==1&&m.transport.sets==2&&m.transport.ports==QStringList{"OpenPort"}&&!m.logTimer.active&&!m.readTimer.active&&!m.batteryTimer.active&&!m.transport.scopeActive);});
 test("Remote consent declined leaves logger untouched",[]{MainWindow m;m.transport.direct=false;QMessageBox::answer=QMessageBox::Cancel;m.show_terminal_window();assert(DataTerminal::windows==0&&QMessageBox::questions==1&&m.logging_state&&m.logTimer.active&&m.transport.releases==0&&m.logStops==0);});
 test("Remote source unavailable leaves logger untouched",[]{MainWindow m;m.transport.direct=false;m.transport.remoteValid=false;m.show_terminal_window();assert(DataTerminal::windows==0&&QMessageBox::warnings==1&&m.logging_state&&m.transport.releases==0&&m.logStops==0);});
 test("Remote active logger callback does not change timers or acquire",[]{MainWindow m;m.transport.direct=false;m.logparams_read_active=true;m.show_terminal_window();assert(DataTerminal::windows==0&&QMessageBox::questions==0&&m.logging_state&&m.logTimer.active&&m.readTimer.active&&m.transport.releases==0&&!m.terminal_requested);});
 test("Active programming prevents terminal handover",[]{MainWindow m;m.ecu_operation_active=true;m.show_terminal_window();assert(DataTerminal::windows==0&&m.transport.releases==0&&m.logging_state);});
 test("Active interface call prevents terminal handover",[]{MainWindow m;m.interface_operation_active=true;m.show_terminal_window();assert(DataTerminal::windows==0&&m.transport.releases==0&&m.logging_state);});
 test("Failed release stops logger but never opens terminal",[]{MainWindow m;m.transport.releaseOk=false;m.show_terminal_window();assert(DataTerminal::windows==0&&m.logStops==1&&m.transport.releases==1&&!m.logging_state&&!m.readTimer.active&&!m.terminal_active&&QMessageBox::warnings==1);});
 test("Select failure never opens terminal",[]{MainWindow m;m.transport.selectOk=false;m.show_terminal_window();assert(DataTerminal::windows==0&&m.transport.releases==1&&!m.logging_state&&QMessageBox::warnings==1);});
 test("Request during read waits for return and prevents new work",[]{MainWindow m;m.transport.duringRead=[&]{m.show_terminal_window();assert(m.terminal_requested&&!m.logTimer.active&&!m.readTimer.active&&m.transport.releases==0);m.show_terminal_window();m.log_ssm_values();m.read_log_serial_data();assert(m.logStarts==0&&m.transport.reads==1);};m.read_log_serial_data();assert(m.terminal_requested&&!m.logparams_read_active&&DataTerminal::windows==0&&m.transport.releases==0);QTimer::drain();assert(DataTerminal::windows==1&&m.logStops==1&&!m.terminal_requested);});
 test("Request during send waits for return",[]{MainWindow m;m.duringSend=[&]{m.show_terminal_window();assert(m.terminal_requested&&m.transport.releases==0);};m.log_ssm_values();assert(m.terminal_requested&&!m.log_send_active&&m.logStarts==1);QTimer::drain();assert(DataTerminal::windows==1&&m.logStops==1);});
 test("K-Line short read during handover never indexes missing header",[]{MainWindow m;m.transport.adapter=false;m.transport.nextRead="";m.transport.duringRead=[&]{m.show_terminal_window();};m.read_log_serial_data();assert(m.transport.reads==1&&m.terminal_requested);QTimer::drain();assert(DataTerminal::windows==1);});
 test("K-Line timeout without handover is bounded",[]{MainWindow m;m.transport.adapter=false;m.read_log_serial_data();assert(m.transport.reads==100&&!m.logparams_read_active&&m.parsed==0);});
 std::cout<<count<<"/"<<count<<" logger handover scenarios PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'handover.cpp';exe=Path(d)/'handover'
    cpp.write_text(stubs+'\n'+'\n'.join(extract(*m) for m in methods)+cases)
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
