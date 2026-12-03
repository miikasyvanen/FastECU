#!/usr/bin/env python3
"""Exercise the normal production Write path with isolated Qt/ECU doubles."""
import argparse
from pathlib import Path
import tempfile
import subprocess
from test_hitachi_write_prewrite import STUB
from source_support import ROOT_DRIVER, decode_source

CPP=r'''
#include "qt_stubs.h"
#include "modules/ecu/hitachi_sh7254r_reply.h"
#include <iostream>
#include <algorithm>
#define emit
#define STATUS_SUCCESS 0
#define STATUS_ERROR 1
using HitachiSh7254rReply::Result;
using qulonglong=unsigned long long;
template<class T> struct QScopedValueRollback {T &ref,old;QScopedValueRollback(T &x,T v):ref(x),old(x){ref=v;}~QScopedValueRollback(){ref=old;}};
struct FakeSerial {
    bool direct=true,open=false,adapter=true,busy=false,releaseOk=true;
    int releases=0;
    unsigned long millivolts=12080;
    bool isDirectConnection(){return direct;}
    bool is_serial_port_open(){return open;}
    bool get_use_openport2_adapter(){return adapter;}
    bool get_is_comm_busy(){return busy;}
    unsigned long read_vbatt(){return millivolts;}
    bool release_serial_port_checked(){++releases;if(releaseOk)open=false;return releaseOk;}
    bool reset_connection(){return release_serial_port_checked();}
};
struct flashblock {uint32_t start;};
struct flashdev_t {uint32_t romsize;flashblock fblocks[1];};
static const flashdev_t flashdevices[]={{0x200000,{{0x6000}}},{0x280000,{{0x6000}}},{0x180000,{{0x8000}}}};
struct FlashEcuSubaruHitachiSH72543rCan;
struct QPushButton {};
struct QMessageBox {
    enum {Ok=1,Cancel=2,Yes=4,Warning=8,NoButton=0,AcceptRole=9,RejectRole=10};
    FlashEcuSubaruHitachiSH72543rCan *owner;
    QPushButton erase,stop;
    QPushButton *defaultButton=nullptr,*escapeButton=nullptr;
    QMessageBox(int,const QString&,const QString&,int,FlashEcuSubaruHitachiSH72543rCan *d):owner(d){}
    QPushButton *addButton(const QString&,int role){return role==AcceptRole?&erase:&stop;}
    void setDefaultButton(QPushButton *b){defaultButton=b;}
    void setEscapeButton(QPushButton *b){escapeButton=b;}
    void exec();
    QPushButton *clickedButton();
    static int question(FlashEcuSubaruHitachiSH72543rCan*,const QString&,const QString&,int,int);
    static int warning(FlashEcuSubaruHitachiSH72543rCan*,const QString&,const QString&,int=Ok,int=Ok);
    static int information(FlashEcuSubaruHitachiSH72543rCan*,const QString&,const QString&,int=Ok,int=Ok);
};
struct FileActions {static QString parse_nrc_message(const QByteArray&){return "NRC";}};
struct Button {QString text;void setText(const QString &s){text=s;}};
struct FlashEcuSubaruHitachiSH72543rCan {
    FakeSerial port;FakeSerial *serial=&port;
    Button battery;struct Ui {Button *vBattLabel;} uiObj{&battery};Ui *ui=&uiObj;
    struct Cal {QByteArray FullRomData;} cal;Cal *ecuCalDef=&cal;
    std::string cmd_type="write";
    bool operation_active=false,transport_unusable=false,kill_process=false;
    bool kernel_alive=false,sh7059_identity_confirmed=false,sh7059_geometry_confirmed=false,write_in_progress=false,read_cleanup_ok=true,diagnostic_unresolved=false;
    bool car_quieted=false,stopped_before_erase=false,erase_started=false;
    bool existingKernel=false,confirmErase=true,verifiedGeometry=false,geometryOk=true;
    bool prewrite_engine_running=false;
    int geometryChecks=0,voltageReads=0,rpmReads=0;
    bool firstProbe=true;
    int programming_mode=-1,mode=0xA0,quietCalls=0,wakeCalls=0,confirmCalls=0,transfers=0,probeNrc=0x31,benchNrc=0,carNrc=0;
    QString entry_way;
    QByteArray sh7059_cal_id;
    int mcu_type_index=2,connects=0,writes=0,erases=0,finished=0,warnings=0,errors=0,opens=0,ignition=0;
    int voltage=151,rpmRaw=0,voltageBytes=1,rpmBytes=2;
    Result voltageStatus=Result::Positive,rpmStatus=Result::Positive,downloadStatus=Result::Positive,authStatus=Result::Positive;
    bool writeOk=true,largerAccepted=false,connectOk=true,openOk=true,quietOk=true;
    Result eraseStatus=Result::Positive;
    std::vector<std::string> requests;
    int confirm=QMessageBox::Ok,recovery=QMessageBox::Yes;
    std::vector<uint8_t> services;
    std::vector<std::string> log;
    QString tr(const char *s){return s;}
    void LOG_I(const QString &s,bool,bool){log.push_back(s.b);}void LOG_D(const QString&,bool,bool){}
    void LOG_W(const QString &s,bool,bool){++warnings;log.push_back(s.b);}void LOG_E(const QString &s,bool,bool){++errors;log.push_back(s.b);}
    void external_logger(const char*){assert(operation_active);++finished;}
    void set_progressbar_value(int){}
    void set_operation_busy(bool busy){operation_active=busy;}
    bool open_connection(){++opens;return port.open=openOk;}
    bool read_identifiers(bool forOperation=false){
        if(forOperation)sh7059_identity_confirmed=connectOk;
        return connectOk;
    }
    int connect_bootloader();
    bool confirm_sh7059_geometry(){
        ++geometryChecks;
        // Real geometry reads are exercised separately in the read suite.
        // This boundary must be reached only after both telemetry exchanges.
        assert(voltageReads==1&&rpmReads==1);
        assert(std::count(services.begin(),services.end(),0x27)==0);
        sh7059_geometry_confirmed=verifiedGeometry;return geometryOk;
    }
    int read_mem(uint32_t,uint32_t){return STATUS_SUCCESS;}
    int write_mem(){++writes;assert(operation_active&&write_in_progress);if(erase_mem()!=STATUS_SUCCESS)return STATUS_ERROR;if(stopped_before_erase)return STATUS_SUCCESS;++transfers;return writeOk?STATUS_SUCCESS:STATUS_ERROR;}
    QString parse_message_to_hex(const QByteArray&){return "flag";}
    bool broadcast_frames(bool wake){if(wake){++wakeCalls;return true;}++quietCalls;if(!quietOk)diagnostic_unresolved=true;return quietOk;}
    QByteArray generate_can_seed_key(const QByteArray&){return QByteArray::fromHex("01020304");}
    QByteArray request_download_message(uint32_t length=0){auto a=QByteArray::fromHex("000007E034");a.append(char(length!=0));return a;}
    void delay(int){}
    Result programming_exchange(const QByteArray &request,QByteArray &response,uint8_t service,std::initializer_list<uint8_t>,int=0,int=0){
        assert(!diagnostic_unresolved);services.push_back(service);requests.push_back(request.b);response.clear();
        auto finish=[&](Result result){if(result==Result::TransportError||result==Result::PendingTimeout||result==Result::Cancelled||result==Result::Invalid)diagnostic_unresolved=true;return result;};
        auto neg=[&](int nrc){response=QByteArray::fromHex("000007E87F");response.append(char(service));response.append(char(nrc));return Result::Negative;};
        switch(service){
        case 0x10:{auto sub=uint8_t(request.at(5));if(sub==0x43&&benchNrc)return neg(benchNrc);if(sub==2&&carNrc)return neg(carNrc);response=QByteArray::fromHex("000007E850");response.append(char(sub));return Result::Positive;}
        case 0x27:
            assert(voltageReads==1&&rpmReads==1);
            if(authStatus!=Result::Positive)return finish(authStatus);
            response=uint8_t(request.at(5))==1?QByteArray::fromHex("000007E8670101020304"):QByteArray::fromHex("000007E86702");return Result::Positive;
        case 0xA8:
            response=QByteArray::fromHex("000007E8E8");
            if(request.size()==9){
                const auto address=uint8_t(request.at(8));
                if(address!=0x1C){response.append(char(address==0xD7?mode:0));return Result::Positive;}
                ++voltageReads;
                assert(std::count(services.begin(),services.end(),0x27)==0);
                if(voltageBytes>0)response.append(char(voltage));
                if(voltageBytes>1)response.append(char(0));
                return finish(voltageStatus);
            }
            assert(request.size()==12);
            ++rpmReads;
            assert(std::count(services.begin(),services.end(),0x27)==0);
            if(rpmBytes>0)response.append(char(rpmRaw>>8));
            if(rpmBytes>1)response.append(char(rpmRaw));
            if(rpmBytes>2)response.append(char(0));
            return finish(rpmStatus);
        case 0x34:
            if(firstProbe){firstProbe=false;++connects;
                if(existingKernel){response=QByteArray::fromHex("000007E874200104");return Result::Positive;}
                return Result::Timeout;
            }
            if(request.at(5)&&!largerAccepted)return neg(probeNrc);
            response=QByteArray::fromHex("000007E874200104");return request.at(5)?Result::Positive:finish(downloadStatus);
        case 0x31:++erases;return finish(eraseStatus);
        default:assert(false);return Result::Invalid;
        }
    }
    void log_adapter_voltage();bool prewrite_conditions();int enter_kernel_session();QByteArray uds_request(uint16_t,const QByteArray&,int=200);int erase_mem();void execute_operation(int);
    void run_action(bool);void close_connection();
    bool has(const char *s)const{for(const auto &v:log)if(v.find(s)!=std::string::npos)return true;return false;}
};
void QMessageBox::exec(){++owner->confirmCalls;assert(defaultButton==&stop&&escapeButton==&stop);}
QPushButton *QMessageBox::clickedButton(){return owner->confirmErase?&erase:&stop;}
int QMessageBox::question(FlashEcuSubaruHitachiSH72543rCan *d,const QString&,const QString&,int,int){return d->recovery;}
int QMessageBox::warning(FlashEcuSubaruHitachiSH72543rCan *d,const QString&,const QString&,int,int){return d->confirm;}
int QMessageBox::information(FlashEcuSubaruHitachiSH72543rCan *d,const QString&,const QString &s,int,int){if(s.b.find("Please turn the ignition OFF")!=std::string::npos)++d->ignition;return Ok;}
'''
CASES=r'''
int main(){
 int n=0;
 auto released=[](const FlashEcuSubaruHitachiSH72543rCan &d){assert(d.opens==1&&d.port.releases==1&&!d.port.open&&!d.operation_active&&d.finished==1&&!d.write_in_progress);};
 for(int model=0;model<3;++model){
    {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.run_action(false);released(d);assert(d.connects==1&&d.writes==1&&d.erases==1&&d.ignition==1);
     assert(d.voltageReads==1&&d.rpmReads==1&&d.geometryChecks==int(model==2));
     assert(d.services.size()==size_t(model==1?11:12));
     assert(d.services[0]==0x34&&d.services[1]==0xA8&&d.services[2]==0xA8&&d.services[3]==0xA8&&d.services[4]==0xA8&&d.services[5]==0x10&&d.services[6]==0x27&&d.services[7]==0x27&&d.services[8]==0x10&&d.services.back()==0x31);++n;}
    for(int voltage:{137,138,175,176}){FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.voltage=voltage;d.run_action(false);released(d);assert(d.erases==1&&d.has("outside requested range.")== (voltage==137||voltage==176));++n;}
    for(int rpm:{0,1,3200}){FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.rpmRaw=rpm;d.run_action(false);released(d);assert(d.erases==1&&d.has("ENGINE MUST BE STOPPED")== (rpm!=0));++n;}
    {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.voltageStatus=Result::Timeout;d.rpmStatus=Result::Negative;d.run_action(false);released(d);assert(d.erases==1&&d.has("ECU voltage unavailable")&&d.has("Engine speed unavailable"));++n;}
    {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.voltageBytes=2;d.rpmBytes=1;d.run_action(false);released(d);assert(d.erases==1&&d.has("ECU voltage unavailable")&&d.has("Engine speed unavailable"));++n;}
    for(auto status:{Result::TransportError,Result::PendingTimeout,Result::Cancelled,Result::Invalid})for(bool rpm:{false,true}){FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;(rpm?d.rpmStatus:d.voltageStatus)=status;d.run_action(false);released(d);assert(d.erases==0&&d.ignition==0&&d.diagnostic_unresolved&&std::count(d.services.begin(),d.services.end(),0xA8)==(rpm?2:1));++n;}
    {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.authStatus=Result::Negative;d.run_action(false);released(d);assert(d.erases==0&&d.voltageReads==1&&d.rpmReads==1);++n;}
    {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.downloadStatus=Result::Timeout;d.run_action(false);released(d);assert(d.erases==0&&d.ignition==0);++n;}
    {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.writeOk=false;d.run_action(false);released(d);assert(d.erases==1&&d.ignition==0);++n;}
    {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.confirm=QMessageBox::Cancel;d.run_action(false);released(d);assert(d.services.empty()&&d.connects==0&&d.erases==0);++n;}
    {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.connectOk=false;d.run_action(false);released(d);assert(d.erases==0&&d.writes==0);++n;}
 }
 for(int model=0;model<3;++model){
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.mode=0;d.run_action(false);released(d);assert(d.quietCalls==1&&d.wakeCalls==1&&d.erases==1&&d.transfers==1&&d.ignition==1&&d.confirmCalls==1);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.mode=0;d.rpmRaw=1;d.run_action(false);released(d);assert(!d.quietCalls&&!d.wakeCalls&&!d.erases&&!d.transfers&&!d.confirmCalls&&d.has("ENGINE MUST BE STOPPED")&&std::count(d.services.begin(),d.services.end(),0x27)==0);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.mode=0;d.rpmStatus=Result::PendingTimeout;d.run_action(false);released(d);assert(!d.quietCalls&&!d.wakeCalls&&!d.erases&&!d.confirmCalls&&d.diagnostic_unresolved);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.mode=0;d.carNrc=0x22;d.run_action(false);released(d);assert(!d.erases&&!d.confirmCalls&&d.quietCalls==1&&d.wakeCalls==1&&std::count(d.services.begin(),d.services.end(),0x10)==1);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.benchNrc=0x12;d.run_action(false);released(d);assert(d.erases==1&&d.quietCalls==1&&d.wakeCalls==1);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.cmd_type="test_write";d.run_action(false);released(d);assert(d.stopped_before_erase&&!d.erases&&!d.transfers&&!d.ignition&&!d.confirmCalls);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.confirmErase=false;d.run_action(false);released(d);assert(d.stopped_before_erase&&!d.erases&&!d.transfers&&!d.ignition&&d.confirmCalls==1);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.mode=0;d.writeOk=false;d.run_action(false);released(d);assert(d.erase_started&&d.erases==1&&!d.wakeCalls&&!d.ignition);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.mode=0;d.eraseStatus=Result::Timeout;d.run_action(false);released(d);assert(d.erases==1&&d.erase_started&&!d.transfers&&!d.wakeCalls&&!d.ignition);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.existingKernel=true;d.recovery=QMessageBox::Cancel;d.run_action(false);released(d);assert(d.services.size()==1&&d.services[0]==0x34&&!d.erases&&!d.confirmCalls);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.existingKernel=true;d.run_action(false);released(d);assert(d.erases==1&&d.confirmCalls==1&&std::count(d.services.begin(),d.services.end(),0xA8)==0);++n;}
 }
 for(int model:{0,2})for(int nrc:{0x22,0x33,0x78}){FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.probeNrc=nrc;d.run_action(false);released(d);assert(!d.erases&&!d.confirmCalls);++n;}
 // NRC 22 is not general proof of size. Only a fresh normal SH7059
 // geometry check can allow the following exact selected-window request.
 for(int model:{0,2})for(bool known:{false,true})for(bool recovery:{false,true}){
    FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.probeNrc=0x22;d.verifiedGeometry=known;d.existingKernel=recovery;
    d.run_action(false);released(d);const bool accepted=model==2&&known&&!recovery;
    assert(d.erases==int(accepted)&&d.confirmCalls==int(accepted));
    assert(d.has("No erase requested by this operation.")==!accepted);++n;
 }
 {FlashEcuSubaruHitachiSH72543rCan d;d.verifiedGeometry=true;d.probeNrc=0x22;d.downloadStatus=Result::Negative;d.run_action(false);released(d);assert(!d.erases&&!d.confirmCalls);++n;}
 {FlashEcuSubaruHitachiSH72543rCan d;d.verifiedGeometry=true;d.probeNrc=0x22;d.largerAccepted=true;d.run_action(false);released(d);assert(!d.erases&&!d.confirmCalls);++n;}
 {FlashEcuSubaruHitachiSH72543rCan d;d.verifiedGeometry=true;d.probeNrc=0x22;d.cmd_type="test_write";d.run_action(false);released(d);assert(d.stopped_before_erase&&!d.erases&&!d.transfers&&!d.confirmCalls);++n;}
 for(unsigned long mv:{0UL,10999UL,11000UL,14000UL,14001UL}){FlashEcuSubaruHitachiSH72543rCan d;d.port.millivolts=mv;d.log_adapter_voltage();assert(d.warnings==int(mv<11000||mv>14000));++n;}
 {FlashEcuSubaruHitachiSH72543rCan d;d.cmd_type="read";d.port.millivolts=10999;d.log_adapter_voltage();assert(d.warnings==0);++n;}
 {FlashEcuSubaruHitachiSH72543rCan d;d.port.direct=false;d.log_adapter_voltage();assert(d.has("Adapter voltage unavailable"));++n;}
 {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=0;d.largerAccepted=true;d.run_action(false);released(d);assert(d.erases==0);++n;}
 {FlashEcuSubaruHitachiSH72543rCan d;d.port.releaseOk=false;d.run_action(false);assert(d.transport_unusable&&d.port.releases==1&&!d.operation_active);d.run_action(false);assert(d.opens==1);++n;}
 {FlashEcuSubaruHitachiSH72543rCan d;d.openOk=false;d.run_action(false);assert(d.opens==1&&d.port.releases==0&&d.connects==0&&!d.operation_active);++n;}
 for(int model=0;model<3;++model){
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.mode=0;d.cmd_type="test_write";d.run_action(false);released(d);assert(d.voltageReads==1&&d.rpmReads==1&&d.stopped_before_erase&&!d.erases);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.benchNrc=0x12;d.rpmRaw=4;d.run_action(false);released(d);assert(d.voltageReads==1&&d.rpmReads==1&&!d.erases&&!d.quietCalls&&std::count(d.services.begin(),d.services.end(),0x27)==0);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.existingKernel=true;d.cmd_type="test_write";d.run_action(false);released(d);assert(!d.voltageReads&&!d.rpmReads&&!d.geometryChecks&&d.stopped_before_erase&&!d.erases);++n;}
  {FlashEcuSubaruHitachiSH72543rCan d;d.mcu_type_index=model;d.cmd_type="read";d.run_action(false);released(d);assert(d.services.empty()&&!d.voltageReads&&!d.rpmReads&&!d.geometryChecks);++n;}
 }
 {FlashEcuSubaruHitachiSH72543rCan d;d.geometryOk=false;d.run_action(false);released(d);assert(d.geometryChecks==1&&d.voltageReads==1&&d.rpmReads==1&&!d.erases&&!d.writes);++n;}
 std::cout<<"PASS "<<n<<" normal prewrite, warning and transport release decisions (Qt and ECU doubles)\n";
}
'''

def run(root, no_sanitizers):
 s=decode_source((root/(ROOT_DRIVER+'.cpp')).read_bytes());h=decode_source((root/(ROOT_DRIVER+'.h')).read_bytes());methods=[]
 for kind,name in [('void','log_adapter_voltage'),('bool','prewrite_conditions'),('int','erase_mem'),('void','execute_operation'),('void','run_action'),('void','close_connection'),('QByteArray','uds_request'),('int','enter_kernel_session'),('int','connect_bootloader')]:
  i=s.index(f'{kind} FlashEcuSubaruHitachiSH72543rCan::{name}(');methods.append(s[i:s.index('\n}',i)+2])
 # Assert that no newly added alternate write entry or retained state survives.
 for token in ('run_repeat_write','repeat_button','repeat_in_progress','repeat_ready','repeat_image','Repeat write'):
  assert token not in s and token not in h, 'Unexpected alternate write entry: '+token
 assert 'result = connect_bootloader();' in methods[3]
 assert '        close_connection();' in methods[4]
 assert methods[8].index('prewrite_conditions()') < methods[8].index('confirm_sh7059_geometry()')
 assert 'prewrite_conditions(' not in methods[7]
 stub=STUB.replace('void append(char c) { b.push_back(c); }','void append(char c) { b.push_back(c); }\n    void append(const QByteArray &a){b+=a.b;}').replace('int size() const { return int(b.size()); }','bool operator==(const QByteArray &v) const {return b==v.b;}\n    int size() const { return int(b.size()); }').replace('static QString number(int n)', 'void clear(){b.clear();} static QString number(int n, int=10)')
 with tempfile.TemporaryDirectory() as td:
  t=Path(td);(t/'qt_stubs.h').write_text(stub);src=t/'test.cpp';exe=t/'test.exe';src.write_text(CPP+'\n'.join(methods)+CASES,encoding='utf-8',errors='surrogateescape')
  flags=[] if no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
  subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,'-I',str(t),'-I',str(root),str(src),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)

if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('source_root',type=Path);p.add_argument('--no-sanitizers',action='store_true');a=p.parse_args();run(a.source_root.resolve(),a.no_sanitizers)
