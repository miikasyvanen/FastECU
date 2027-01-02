#!/usr/bin/env python3
"""Compile the actual checked Windows acquisition/release and frame functions.
The Qt/WinAPI/J2534 doubles deliberately distinguish device, channel and driver
state. No vendor DLL, real adapter or GUI is used.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'serial_port/serial_port_actions_direct.cpp').read_text()

def extract(sig):
    start = source.index(sig)
    return source[start:source.index('\n}\n', start)+3]

stubs = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#define Q_OS_WIN32
#define _WIN32
#define emit
#define LOG_D(...) do {} while(0)
#define LOG_E(...) do {} while(0)
#define tr(s) QString(s)
using std::string;
struct QByteArray : string {
    using string::string;
    QByteArray() = default;
    QByteArray(const string &s):string(s){}
    int size()const{return static_cast<int>(string::size());}
    bool isEmpty()const{return empty();}
    bool contains(char c)const{return find(c)!=npos;}
    const char *constData()const{return c_str();}
};
struct QString : string {
    using string::string;
    QString()=default;
    QString(const string &s):string(s){}
    bool isEmpty()const{return empty();}
    QByteArray toLocal8Bit()const{return *this;}
    static QString fromLocal8Bit(const char *s){return s;}
    static QString number(unsigned long n){return std::to_string(n);}
    unsigned toUInt() const{return std::stoul(*this);}
    int toInt() const{return std::stoi(*this);}
    bool contains(const char *s)const{return find(s)!=npos;}
    QString section(const char *sep,int i,int)const{
        auto n=find(sep);if(i==0)return substr(0,n);
        return n==npos?QString():QString(substr(n+strlen(sep)));
    }
    QString arg(unsigned long n,int,int base)const{
        auto s=*this;auto p=s.find("%1");assert(p!=npos);std::ostringstream o;
        if(base==16) o<<std::hex;
        o<<n;s.replace(p,2,o.str());return s;
    }
};
struct QStringList : std::vector<QString> {
    using std::vector<QString>::vector;
    const QString &first()const{return front();}
};
struct DriverMap : std::map<QString,QString> {
    using std::map<QString,QString>::map;
    bool contains(const QString &s)const{return count(s)!=0;}
    QString value(const QString &s)const{return at(s);}
};
constexpr long STATUS_NOERROR=0,STATUS_SUCCESS=0,STATUS_ERROR=1;
constexpr long ERR_INVALID_DEVICE_ID=0x1a,ERR_DEVICE_IN_USE=0x0e,ERR_CHANNEL_IN_USE=0x14,ERR_DEVICE_NOT_CONNECTED=8,ERR_FAILED=7,ERR_TIMEOUT=9,ERR_BUFFER_EMPTY=16;
constexpr unsigned CAN=5,ISO15765=6,ISO9141=3,ISO14230=4,DSTI_ISO9141=0x8001;
constexpr unsigned FLOW_CONTROL_FILTER=3;
constexpr unsigned CAN_29BIT_ID=0x100,ISO9141_NO_CHECKSUM=0x200,CAN_ID_BOTH=0x800,ISO9141_K_LINE_ONLY=0x1000,ISO15765_FRAME_PAD=0x40;
constexpr unsigned TX_MSG_TYPE=1,START_OF_MESSAGE=2,RX_BREAK=4,TX_DONE=8,ISO15765_PADDING_ERROR=16;
constexpr int PASSTHRU_MSG_DATA_SIZE=4128;
struct PASSTHRU_MSG {
    unsigned long ProtocolID=0,RxStatus=0,TxFlags=0,Timestamp=0,DataSize=0,ExtraDataIndex=0;
    unsigned char Data[PASSTHRU_MSG_DATA_SIZE]={};
};
struct Fixture {
    bool load=true,device=false,channel=false,portAvailable=true;
    bool disconnectOk=true,closeOk=true,bridge=false,exited=false;
    long openStatus=0,connectStatus=0,writeStatus=0,readStatus=ERR_TIMEOUT;
    int timings=STATUS_SUCCESS,filters=STATUS_SUCCESS;
    unsigned long writeCount=1,readCount=0,readTimeout=0;
    PASSTHRU_MSG received,sent;
    unsigned protocol=0;string detail="driver detail";
    std::vector<string> calls;
    int n(const string&s)const{return std::count(calls.begin(),calls.end(),s);}
} f;
struct J2534 {
    bool J2534_init_ok=false;
    string path;
    void disable(){f.calls.push_back("disable");}
    void setDllName(const char*s){path=s;}
    void getDllName(char*s){strcpy(s,path.c_str());}
    bool usesBridge()const{return f.bridge;}
    bool stopBridgeAndConfirm(){if(f.exited)f.device=f.channel=false;return f.exited;}
    bool init(){f.calls.push_back("load");return f.load;}
    bool is_serial_port_open()const{return J2534_init_ok;}
    long PassThruStartMsgFilter(unsigned long channel,unsigned kind,PASSTHRU_MSG *mask,PASSTHRU_MSG *pattern,PASSTHRU_MSG *flow,unsigned long *id){
        assert(f.channel&&channel==73&&kind==FLOW_CONTROL_FILTER);
        assert(mask->ProtocolID==ISO15765&&mask->DataSize==4&&pattern->DataSize==4&&flow->DataSize==4);
        assert(!memcmp(mask->Data,"\xff\xff\xff\xff",4)&&!memcmp(pattern->Data,"\0\0\x07\xe8",4));
        assert(!memcmp(flow->Data,"\0\0\x07\xe0",4)&&flow->TxFlags==ISO15765_FRAME_PAD);
        f.calls.push_back("extraFilter");if(f.filters!=STATUS_SUCCESS)return ERR_FAILED;
        *id=1;return 0;
    }
    long PassThruOpen(const void*,unsigned long *id){
        f.calls.push_back("open");if(f.openStatus)return f.openStatus;
        assert(!f.device);f.device=true;*id=41;return 0;
    }
    long PassThruConnect(unsigned long id,unsigned p,unsigned long,unsigned long,unsigned long *channel){
        f.calls.push_back("connect");assert(f.device&&id==41&&!f.channel);f.protocol=p;
        if(f.connectStatus)return f.connectStatus;
        f.channel=true;*channel=73;return 0;
    }
    long PassThruGetLastError(char *s){strcpy(s,f.detail.c_str());return 0;}
    long PassThruDisconnect(unsigned long ch){
        f.calls.push_back("disconnect");assert(f.device&&f.channel&&ch==73);
        if(!f.disconnectOk)return ERR_FAILED;
        f.channel=false;return 0;
    }
    long PassThruClose(unsigned long id){
        f.calls.push_back("close");assert(f.device&&id==41);
        if(!f.closeOk)return ERR_FAILED;
        f.device=false;f.channel=false;return 0;
    }
    long PassThruWriteMsgs(unsigned long ch,PASSTHRU_MSG *m,unsigned long *count,unsigned long){
        assert(f.device&&f.channel&&ch==73&&*count==1);f.calls.push_back("write");f.sent=*m;*count=f.writeCount;return f.writeStatus;
    }
    long PassThruReadMsgs(unsigned long ch,PASSTHRU_MSG *m,unsigned long *count,unsigned long timeout){
        assert(f.device&&f.channel&&ch==73&&*count==1);f.calls.push_back("read");f.readTimeout=timeout;*m=f.received;*count=f.readCount;return f.readStatus;
    }
};
struct QIODevice {enum {ReadWrite};};
struct QSerialPort {
    enum Parity{NoParity};enum {Data8,OneStop,NoFlowControl};
    enum SerialPortError{NoError,TimeoutError,ResourceError};
    bool opened=false,blocked=false;
    SerialPortError lastError=NoError;
    string port,received;
    bool isOpen()const{return opened;}
    void close(){f.calls.push_back("serialClose");opened=false;}
    void setPortName(const QString&s){port=s;}
    void setBaudRate(int){} void setDataBits(int){} void setStopBits(int){} void setParity(Parity){} void setFlowControl(int){}
    bool open(int){assert(blocked);f.calls.push_back("serialOpen");return opened=f.portAvailable;}
    QString errorString()const{return "permission denied";}
    SerialPortError error()const{return lastError;}
    int bytesAvailable()const{return received.size();}
    bool waitForReadyRead(int){assert(blocked);lastError=TimeoutError;return false;}
    QByteArray read(int n){auto s=received.substr(0,n);received.erase(0,s.size());return s;}
    int write(const QByteArray &b){assert(blocked);f.calls.push_back("serialWrite");return b.size();}
};
struct QSignalBlocker {
    QSerialPort *p;bool old;
    explicit QSignalBlocker(QSerialPort*q):p(q),old(q->blocked){p->blocked=true;}
    ~QSignalBlocker(){p->blocked=old;}
};
struct SerialPortActionsDirect {
    J2534 *j2534=new J2534;QSerialPort device;QSerialPort *serial=&device;
    QStringList serial_port_list={"OpenPort"};DriverMap installed_drivers={{"OpenPort","C:/vendor.dll"}};
    QString serial_port,serial_port_prefix_win,openedSerialPort,serial_port_baudrate="4800",can_speed="500000";
    bool checked_release_failed=false,last_release_ok=false,J2534_open_ok=false,J2534_connect_ok=false;
    bool J2534_init_ok=false,J2534_is_denso_dsti=false,J2534_get_version_ok=false,J2534_timing_ok=false,J2534_filters_ok=false;
    bool is_can_connection=false,is_iso15765_connection=true,is_iso14230_connection=false,use_openport2_adapter=false;
    unsigned serial_port_parity=0,protocol=ISO9141,flags=0;unsigned long devID=0,chanID=0,baudrate=0;
    bool extended=false,is_29_bit_id=false;
    struct Filters:std::map<uint32_t,uint32_t>{
        bool contains(uint32_t k)const{return count(k)!=0;}
        uint32_t value(uint32_t k)const{return at(k);}
        void insert(uint32_t k,uint32_t v){(*this)[k]=v;}
    }iso15765_flow_filters;
    int start_iso15765_flow_filter(uint32_t,uint32_t);
    bool add_iso15765_filter_checked(uint32_t,uint32_t);
    bool j2534_read_active=false; // also support the independent #170 guard when merged
    ~SerialPortActionsDirect(){delete j2534;}
    bool is_serial_port_open(){return serial->isOpen()||(J2534_init_ok&&j2534->is_serial_port_open());}
    unsigned long can_id_flag(){return extended?CAN_29BIT_ID:0;}
    void reportJ2534Error(){f.calls.push_back("report");}
    int set_j2534_can_timings(){f.calls.push_back("timings");return f.timings;}
    int set_j2534_iso9141_timings(){return set_j2534_can_timings();}
    int set_j2534_can_filters(){f.calls.push_back("filters");return f.filters;}
    int set_j2534_iso9141_filters(){return set_j2534_can_filters();}
    QByteArray write_serial_data_echo_check(const QByteArray&){assert(false);return {};}
    QByteArray read_serial_data(uint16_t){assert(false);return {};}
    void delay(int){}
    QString checked_open_error(const QString&,long);
    bool hasJ2534Route(const QString &) const;
    bool open_serial_port_checked(QString&);
    bool release_serial_port_checked();
    void reset_connection();
    void close_serial_port();
    void close_j2534_serial_port();
    int set_j2534_can(long*);
    int set_j2534_iso9141(long*);
    bool write_serial_frame_checked(const QByteArray&);
    bool read_serial_frame_checked(uint16_t,QByteArray&);
};
'''
# No generic raw-driver interface is duplicated in the test. The complete
# production connection methods, including status forwarding, are compiled.
methods = [
    'int SerialPortActionsDirect::start_iso15765_flow_filter(',
    'bool SerialPortActionsDirect::add_iso15765_filter_checked(',
    'QString SerialPortActionsDirect::checked_open_error(',
    'bool SerialPortActionsDirect::hasJ2534Route(',
    'bool SerialPortActionsDirect::open_serial_port_checked(',
    'bool SerialPortActionsDirect::release_serial_port_checked(',
    'void SerialPortActionsDirect::reset_connection(',
    'void SerialPortActionsDirect::close_serial_port(',
    'void SerialPortActionsDirect::close_j2534_serial_port(',
    'int SerialPortActionsDirect::set_j2534_can(',
    'int SerialPortActionsDirect::set_j2534_iso9141(',
    'bool SerialPortActionsDirect::write_serial_frame_checked(',
    'bool SerialPortActionsDirect::read_serial_frame_checked(',
]
cases = r'''
int main(){
 int count=0;
 auto test=[&](const char *name,void(*fn)()){f=Fixture();fn();++count;std::cout<<name<<" PASS\n";};
 test("OBD flow filter is additive and idempotent",[]{
    SerialPortActionsDirect s;QString e;assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8));
    assert(s.open_serial_port_checked(e));s.iso15765_flow_filters.insert(0x7aa,0x7a2);
    assert(s.add_iso15765_filter_checked(0x7e0,0x7e8)&&s.add_iso15765_filter_checked(0x7e0,0x7e8));
    assert(!s.add_iso15765_filter_checked(0x7e0,0x7aa)&&s.iso15765_flow_filters.value(0x7aa)==0x7a2);
    assert(s.iso15765_flow_filters.size()==2&&f.n("extraFilter")==1&&s.release_serial_port_checked());
 });
 test("Filter rejection preserves main channel",[]{
    SerialPortActionsDirect s;QString e;assert(s.open_serial_port_checked(e));
    s.iso15765_flow_filters.insert(0x7aa,0x7a2);f.filters=STATUS_ERROR;
    assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8)&&s.iso15765_flow_filters.size()==1);
    assert(f.n("extraFilter")==1&&f.n("report")==1&&s.is_serial_port_open());
    s.is_29_bit_id=true;assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8));
    s.is_29_bit_id=false;s.j2534_read_active=true;assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8));
    s.j2534_read_active=false;s.is_iso15765_connection=false;
    assert(!s.add_iso15765_filter_checked(0x7e0,0x7e8)&&f.n("extraFilter")==1&&s.release_serial_port_checked());
 });
 test("No adapter selected", []{SerialPortActionsDirect s;QString e;s.serial_port_list.clear();assert(!s.open_serial_port_checked(e)&&f.calls.empty());});
 test("Existing local session not reset", []{SerialPortActionsDirect s;QString e;s.device.opened=true;assert(!s.open_serial_port_checked(e)&&f.calls.empty());});
 test("DLL path validation", []{SerialPortActionsDirect s;QString e;s.installed_drivers["OpenPort"]=string(256,'a');assert(!s.open_serial_port_checked(e)&&f.calls.empty());});
 test("Driver load failure", []{SerialPortActionsDirect s;QString e;f.load=false;assert(!s.open_serial_port_checked(e)&&f.n("open")==0&&f.n("serialOpen")==0);});
 test("Device busy, no close, no fallback, no exchange", []{SerialPortActionsDirect s;QString e;f.openStatus=ERR_DEVICE_IN_USE;assert(!s.open_serial_port_checked(e)&&e.find("in use")!=string::npos&&e.find("driver detail")!=string::npos&&f.n("open")==1&&f.n("connect")==0&&f.n("close")==0&&f.n("disconnect")==0&&f.n("serialOpen")==0);QByteArray b;assert(!s.write_serial_frame_checked("hello")&&!s.read_serial_frame_checked(50,b)&&f.n("write")==0&&f.n("read")==0);});
 test("Device absent, no foreign handle cleanup", []{SerialPortActionsDirect s;QString e;f.openStatus=ERR_DEVICE_NOT_CONNECTED;assert(!s.open_serial_port_checked(e)&&e.find("not connected")!=string::npos&&f.n("close")==0);});
 test("Channel busy releases only acquired device", []{SerialPortActionsDirect s;QString e;f.connectStatus=ERR_CHANNEL_IN_USE;assert(!s.open_serial_port_checked(e)&&e.find("in use")!=string::npos&&f.n("open")==1&&f.n("connect")==1&&f.n("close")==1&&f.n("disconnect")==0&&f.n("filters")==0&&!f.device);});
 test("Timing failure cleans acquired handles", []{SerialPortActionsDirect s;QString e;f.timings=STATUS_ERROR;assert(!s.open_serial_port_checked(e)&&f.n("timings")==1&&f.n("filters")==0&&f.n("disconnect")==1&&f.n("close")==1&&!s.is_serial_port_open());});
 test("Filter failure cleans acquired handles", []{SerialPortActionsDirect s;QString e;f.filters=STATUS_ERROR;assert(!s.open_serial_port_checked(e)&&f.n("filters")==1&&f.n("disconnect")==1&&f.n("close")==1&&!s.is_serial_port_open());});
 test("Exactly one acquisition, success and release", []{SerialPortActionsDirect s;QString e;assert(s.open_serial_port_checked(e)&&s.is_serial_port_open()&&f.n("open")==1&&f.n("connect")==1&&f.n("close")==0&&f.n("timings")==1&&f.n("filters")==1);assert(s.release_serial_port_checked()&&!f.channel&&!f.device&&f.n("disconnect")==1&&f.n("close")==1);});
 test("Release failure prevents reopening", []{SerialPortActionsDirect s;QString e;assert(s.open_serial_port_checked(e));f.closeOk=false;assert(!s.release_serial_port_checked()&&s.checked_release_failed&&f.n("close")==1);assert(!s.open_serial_port_checked(e)&&f.n("open")==1&&!s.release_serial_port_checked());});
 test("Retry close after wake without reusing channel", []{SerialPortActionsDirect s;QString e;assert(s.open_serial_port_checked(e));f.closeOk=false;assert(!s.release_serial_port_checked()&&!s.is_serial_port_open());f.closeOk=true;assert(s.release_serial_port_checked()&&f.n("disconnect")==1&&f.n("close")==2);assert(s.open_serial_port_checked(e)&&s.release_serial_port_checked());});
 test("Device close supersedes stale channel", []{SerialPortActionsDirect s;QString e;assert(s.open_serial_port_checked(e));f.disconnectOk=false;assert(s.release_serial_port_checked()&&!f.channel&&!f.device);});
 test("Bridge close requires confirmed host exit", []{SerialPortActionsDirect s;QString e;assert(s.open_serial_port_checked(e));f.bridge=true;f.closeOk=false;assert(!s.release_serial_port_checked()&&!s.open_serial_port_checked(e));f.exited=true;assert(s.release_serial_port_checked()&&s.open_serial_port_checked(e)&&s.release_serial_port_checked());});
 test("Partial acquisition close failure latches", []{SerialPortActionsDirect s;QString e;f.connectStatus=ERR_CHANNEL_IN_USE;f.closeOk=false;assert(!s.open_serial_port_checked(e)&&s.checked_release_failed&&f.n("disconnect")==0&&f.n("close")==1);assert(!s.open_serial_port_checked(e)&&f.n("open")==1);});
 test("Checked Logger -> legacy ROM session -> checked Logger on one adapter", []{
    SerialPortActionsDirect s;QString error;
    assert(s.open_serial_port_checked(error));
    assert(s.add_iso15765_filter_checked(0x7e0,0x7e8));
    s.j2534_read_active=true;
    assert(!s.release_serial_port_checked()&&f.channel&&!f.n("close")&&!f.n("disconnect"));
    s.j2534_read_active=false;
    assert(s.release_serial_port_checked()&&!f.channel&&!f.device&&!s.J2534_open_ok);
    // Model a successful legacy open. ROM modules do not set the checked-open flag.
    s.J2534_init_ok=s.j2534->J2534_init_ok=true;f.device=f.channel=true;s.devID=41;s.chanID=73;
    assert(!s.open_serial_port_checked(error)&&f.n("open")==1&&f.n("close")==1);
    s.reset_connection();
    assert(s.last_release_ok&&!f.channel&&!f.device&&f.n("disconnect")==2&&f.n("close")==2);
    assert(s.open_serial_port_checked(error)&&f.n("open")==2&&s.release_serial_port_checked());
 });
 test("Legacy ROM cleanup retries a failed disconnect before Logger acquisition", []{
    SerialPortActionsDirect s;QString error;
    s.J2534_init_ok=s.j2534->J2534_init_ok=true;f.device=f.channel=true;s.devID=41;s.chanID=73;
    f.disconnectOk=false;s.reset_connection();
    assert(f.n("disconnect")==5&&f.n("close")==1&&!f.device&&!f.channel);
    f.disconnectOk=true;
    assert(s.open_serial_port_checked(error)&&s.release_serial_port_checked());
 });
 test("TR-01: ROM cleanup after failed checked close allows Logger to open",[]{
    SerialPortActionsDirect s;QString error;
    assert(s.open_serial_port_checked(error));
    f.closeOk=false;assert(!s.release_serial_port_checked()&&s.checked_release_failed);
    f.closeOk=true;s.reset_connection();
    assert(!f.device&&!s.checked_release_failed&&s.last_release_ok);
    assert(f.n("close")==2&&f.n("disconnect")==1);
    assert(s.open_serial_port_checked(error)&&s.release_serial_port_checked());
 });
 test("TR-01: idle reset cannot confirm a lost device",[]{
    SerialPortActionsDirect s;QString error;s.checked_release_failed=true;
    s.reset_connection();
    assert(s.checked_release_failed&&!s.last_release_ok&&!s.release_serial_port_checked());
    assert(!s.open_serial_port_checked(error)&&!f.n("open")&&!f.n("close"));
 });
 test("TR-02: failed legacy close retains the device and blocks acquisition until retry",[]{
    SerialPortActionsDirect s;QString error;
    s.J2534_init_ok=s.j2534->J2534_init_ok=true;f.device=f.channel=true;s.devID=41;s.chanID=73;
    f.closeOk=false;s.reset_connection();
    assert(f.n("close")==5&&f.device&&!f.channel&&s.checked_release_failed&&!s.last_release_ok);
    assert(!s.is_serial_port_open()&&!s.open_serial_port_checked(error)&&!f.n("open"));
    f.closeOk=true;assert(s.release_serial_port_checked());
    assert(f.n("disconnect")==1&&f.n("close")==6&&!f.device);
    assert(s.open_serial_port_checked(error)&&s.release_serial_port_checked());
 });
 test("TR-02: retry after failed disconnect and close keeps both original handles",[]{
    SerialPortActionsDirect s;
    s.J2534_init_ok=s.j2534->J2534_init_ok=true;f.device=f.channel=true;s.devID=41;s.chanID=73;
    f.disconnectOk=f.closeOk=false;
    assert(!s.release_serial_port_checked()&&f.channel&&f.device);
    f.disconnectOk=f.closeOk=true;
    assert(s.release_serial_port_checked()&&f.n("disconnect")==6&&f.n("close")==6);
 });
 test("TR-02: lost legacy bridge needs confirmed host exit",[]{
    SerialPortActionsDirect s;QString error;
    s.J2534_init_ok=true;s.j2534->J2534_init_ok=false;
    f.bridge=f.device=f.channel=true;s.devID=41;s.chanID=73;
    f.disconnectOk=f.closeOk=false;
    assert(!s.release_serial_port_checked()&&s.checked_release_failed);
    assert(!s.open_serial_port_checked(error)&&!f.n("open"));
    f.exited=true;assert(s.release_serial_port_checked()&&!f.device&&!s.checked_release_failed);
 });
 test("TR-01: partial checked acquisition can retry close without disconnect",[]{
    SerialPortActionsDirect s;QString error;
    f.connectStatus=ERR_CHANNEL_IN_USE;f.closeOk=false;
    assert(!s.open_serial_port_checked(error)&&s.checked_release_failed&&f.device);
    f.closeOk=true;s.reset_connection();
    assert(!s.checked_release_failed&&!f.device&&!f.n("disconnect")&&f.n("close")==2);
 });
 test("Legacy successful handover", []{SerialPortActionsDirect s;s.J2534_init_ok=s.j2534->J2534_init_ok=true;f.device=f.channel=true;s.devID=41;s.chanID=73;assert(s.release_serial_port_checked()&&f.n("disconnect")==1&&f.n("close")==1);});
 test("Raw CAN requires registered J2534", []{SerialPortActionsDirect s;QString e;s.serial_port_list={"COM1 - cable"};assert(!s.open_serial_port_checked(e)&&f.calls.empty());});
 test("Plain serial busy has no J2534 fallback", []{SerialPortActionsDirect s;QString e;s.serial_port_list={"COM1 - cable"};s.is_iso15765_connection=false;f.portAvailable=false;assert(!s.open_serial_port_checked(e)&&f.n("serialOpen")==1&&f.n("open")==0);});
 test("Plain serial timeout is not a reset", []{SerialPortActionsDirect s;QString e;s.serial_port_list={"COM1 - cable"};s.is_iso15765_connection=false;assert(s.open_serial_port_checked(e));QByteArray b;assert(s.read_serial_frame_checked(50,b)&&b.empty()&&s.is_serial_port_open());assert(s.write_serial_frame_checked("abc"));assert(s.release_serial_port_checked()&&f.n("serialClose")==1);});
 test("K-Line connection uses KWP settings", []{SerialPortActionsDirect s;QString e;s.is_iso15765_connection=false;s.is_iso14230_connection=true;assert(s.open_serial_port_checked(e)&&f.protocol==ISO14230);assert(s.release_serial_port_checked());});
 test("Send checks count and driver status", []{SerialPortActionsDirect s;QString e;assert(s.open_serial_port_checked(e));assert(s.write_serial_frame_checked(QByteArray("\0\0\x07\xe0\x09\x06",6))&&f.sent.DataSize==6&&f.sent.ProtocolID==ISO15765);f.writeCount=0;assert(!s.write_serial_frame_checked("abcdef"));f.writeCount=1;f.writeStatus=ERR_FAILED;assert(!s.write_serial_frame_checked("abcdef"));assert(s.release_serial_port_checked());});
 test("Receive timeout and service frame do not repeat call", []{SerialPortActionsDirect s;QString e;QByteArray b;assert(s.open_serial_port_checked(e));assert(s.read_serial_frame_checked(37,b)&&b.empty()&&f.readTimeout==37&&f.n("read")==1);f.readStatus=0;f.readCount=1;f.received.RxStatus=START_OF_MESSAGE;assert(s.read_serial_frame_checked(50,b)&&b.empty()&&f.n("read")==2);assert(s.release_serial_port_checked());});
 test("Receive exact payload and reject malformed count/size/status", []{SerialPortActionsDirect s;QString e;QByteArray b;assert(s.open_serial_port_checked(e));f.readStatus=0;f.readCount=1;f.received.ProtocolID=ISO15765;f.received.DataSize=6;memcpy(f.received.Data,"abcdef",6);assert(s.read_serial_frame_checked(50,b)&&b=="abcdef");f.received.DataSize=4129;assert(!s.read_serial_frame_checked(50,b)&&b.empty());f.received.DataSize=6;f.readCount=2;assert(!s.read_serial_frame_checked(50,b));f.readCount=1;f.received.RxStatus=ISO15765_PADDING_ERROR;assert(!s.read_serial_frame_checked(50,b));assert(s.release_serial_port_checked());});
 test("Release an idle interface", []{SerialPortActionsDirect s;assert(s.release_serial_port_checked()&&!f.n("close")&&!f.n("disconnect"));});
 std::cout<<count<<"/"<<count<<" checked acquisition/release/driver scenarios PASS\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'acquisition.cpp'; exe=Path(d)/'acquisition'
    cpp.write_text(stubs+'\n'+'\n'.join(extract(s) for s in methods)+cases)
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
