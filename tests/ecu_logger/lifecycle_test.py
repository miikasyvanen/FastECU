#!/usr/bin/env python3
"""Compile actual logger lifecycle/response methods using local Qt/adapter doubles."""
import argparse
from pathlib import Path
import subprocess
import tempfile
import sys
p=argparse.ArgumentParser(description=__doc__);p.add_argument('--no-sanitizers',action='store_true');a=p.parse_args()
root=Path(__file__).resolve().parents[2]
s=(root/'ecu_logger_window.cpp').read_text()
def extract(signature):
    start=s.index(signature);line_end=s.index('\n',start)
    # Some production helpers are single-line definitions.
    end=line_end if s[start:line_end].endswith('}') else s.index('\n}',start)+2
    return s[start:end]+'\n'
methods=''.join(extract(sig) for sig in (
 'bool EcuLoggerWindow::recoverSession(', 'bool EcuLoggerWindow::beginExchange(', 'EcuLoggerWindow::Reply EcuLoggerWindow::receiveStep(',
 'EcuLoggerWindow::Reply EcuLoggerWindow::exchange(', 'Bytes EcuLoggerWindow::valueRequest(',
 'QString EcuLoggerWindow::identityText(', 'int EcuLoggerWindow::convertValue(', 'int EcuLoggerWindow::convertValueAt(', 'void EcuLoggerWindow::clearIdentity(', 'void EcuLoggerWindow::updateAvailability(',
 'bool EcuLoggerWindow::readVehicleInfo(', 'bool EcuLoggerWindow::initializeEcu(', 'bool EcuLoggerWindow::installPlan(', 'bool EcuLoggerWindow::configureSubuds(', 'bool EcuLoggerWindow::connectEcu(',
 'bool EcuLoggerWindow::openAndInitialize(',
 'void EcuLoggerWindow::disconnectEcu(', 'void EcuLoggerWindow::attemptReconnect(', 'void EcuLoggerWindow::startPolling(',
 'bool EcuLoggerWindow::canStream(', 'bool EcuLoggerWindow::stopStream(', 'void EcuLoggerWindow::stopPolling(', 'void EcuLoggerWindow::pollOne(', 'void EcuLoggerWindow::reject(',
 'void EcuLoggerWindow::scheduleReconnect(',
 'void EcuLoggerWindow::updateControls(', 'void EcuLoggerWindow::resetData(',
 'void EcuLoggerWindow::refreshSample(', 'void EcuLoggerWindow::clearSamples('))
methods += extract('void EcuLoggerWindow::closeEvent(')
stub=r'''
#include "ecu_logger_subuds.h"
#include <cassert>
#include <deque>
#include <iostream>
#include <sstream>
#include <iomanip>
#define emit
#include <functional>
#include <set>
#include <utility>
#include <vector>
using namespace ecu_logger;
using qint64=long long;
#define QStringLiteral(x) QString(x)
struct QLatin1Char{explicit QLatin1Char(char){}};
struct QString:std::string{
    using std::string::string;
    QString()=default;QString(const std::string&s):std::string(s){}
    bool isEmpty()const{return empty();}std::string toStdString()const{return *this;}
    static QString fromStdString(const std::string&s){return QString(s);}
    QString arg(const QString &v)const{auto s=*this;auto p=s.find('%');if(p!=npos)s.replace(p,2,v);return s;}
    QString arg(int v)const{return arg(QString(std::to_string(v)));}
    QString arg(int v,int,int,QLatin1Char)const{return arg(v);}
};
static QString tr(const char *s){return s;}
QString displayNumber(double v,int decimals){std::ostringstream s;s<<std::fixed<<std::setprecision(decimals)<<v;return s.str();}
struct QLabel{QString text,tooltip;int updates=0;void setText(const QString&v){text=v;++updates;}void setToolTip(const QString&v){tooltip=v;}};
struct Button{bool enabled=true;int transitions=0;QString text;void setEnabled(bool v){if(enabled!=v)++transitions;enabled=v;}void setText(const QString&v){text=v;}};
struct QStringList:std::vector<QString>{QStringList &operator<<(const QString&s){push_back(s);return *this;}};
struct QByteArray:std::string{using std::string::string;QByteArray()=default;QByteArray(const std::string&s):std::string(s){}};
Bytes bytes(const QByteArray &v){return Bytes(v.begin(),v.end());}
QByteArray array(const Bytes &v){return QByteArray(reinterpret_cast<const char*>(v.data()),v.size());}
template<class T>T qMin(T a,T b){return std::min(a,b);}template<class T>T qMax(T a,T b){return std::max(a,b);}
template<class T>struct Vec:std::vector<T>{using std::vector<T>::vector;int size()const{return int(std::vector<T>::size());}bool isEmpty()const{return this->empty();}void append(const T&v){this->push_back(v);}void fill(const T&v,int n){this->assign(n,v);}int count(const T&v)const{return int(std::count(this->begin(),this->end(),v));}int indexOf(const T&v)const{auto i=std::find(this->begin(),this->end(),v);return i==this->end()?-1:int(i-this->begin());}};
static qint64 now=0;
struct QElapsedTimer{qint64 begin=0;void start(){begin=now;}void invalidate(){begin=-1;}bool isValid()const{return begin>=0;}qint64 elapsed()const{return now-begin;}qint64 nsecsElapsed()const{return elapsed()*1000000;}qint64 restart(){auto b=begin;begin=now;return now-b;}};
struct QThread{static void msleep(int v){now+=v;}};struct QEventLoop{enum{ExcludeUserInputEvents};};struct QCoreApplication{static void processEvents(int,int){}};
struct QSerialPort{enum{NoParity};};
struct QTimer{bool active=false;int delay=0;void start(int v){delay=v;active=true;}void stop(){active=false;}};
struct QMessageBox{static int warnings;static void warning(void*,const QString&,const QString&){++warnings;}};int QMessageBox::warnings=0;
struct QCloseEvent{bool ignored=false;void ignore(){ignored=true;}};
struct QDialog{int closed=0;void reject(){++closed;}void closeEvent(QCloseEvent*){++closed;}};
namespace Qt{enum{Unchecked,Checked,NoItemFlags=0,ItemIsEnabled=1,ItemIsUserCheckable=2,ItemIsSelectable=4};}
struct Item{int checked=0,flags=7;void setCheckState(int v){checked=v;}void setFlags(int v){flags=v;}void setToolTip(const QString&){};};
struct Table{Item items[256][2];bool enabled=true;Item*item(int row,int col){return &items[row][col];}void setEnabled(bool v){enabled=v;}};
struct SerialPortActions{
    struct RawIso15765Replies{SerialPortActions&s;bool old;RawIso15765Replies(SerialPortActions&v):s(v),old(v.raw){s.raw=true;}~RawIso15765Replies(){s.raw=old;}};
    struct Input{bool ok;Bytes data;};
    bool j2534=false,breakOk=true,lost=false;
    int breaks=0;
    bool hasJ2534Route(const QString&)const{return j2534;}
    bool stopSsmStream(bool &removed){assert(open&&!j2534);++breaks;removed=lost;return breakOk;}
    bool filterOk=true;int extraFilters=0;
    bool add_iso15765_filter_checked(uint32_t tx,uint32_t rx){assert(open&&((tx==0x7e0&&rx==0x7e8)||(tx==0x7e1&&rx==0x7e9)));++extraFilters;return filterOk;}
    bool responsive_j2534_wait_enabled()const{return false;}
    bool direct=true,open=false,busy=false,raw=false,openOk=true,releaseOk=true,sendOk=true;
    int opens=0,releases=0,sets=0,reads=0;std::vector<Bytes> sent;std::deque<Input> incoming;
    bool isDirectConnection(){return direct;}bool is_serial_port_open(){return open;}bool get_is_comm_busy(){return busy;}
    bool set_serial_port_list(const QStringList&){++sets;return true;}
    bool set_add_ssm_header(bool){++sets;return true;}bool set_add_iso9141_header(bool){++sets;return true;}bool set_add_iso14230_header(bool){++sets;return true;}
    bool set_is_iso14230_connection(bool){++sets;return true;}bool set_is_can_connection(bool){++sets;return true;}bool set_is_iso15765_connection(bool){++sets;return true;}
    bool set_is_29_bit_id(bool){++sets;return true;}bool set_can_speed(const QString&){++sets;return true;}bool set_serial_port_baudrate(const QString&){++sets;return true;}
    bool set_serial_port_parity(int){++sets;return true;}unsigned tx=0,rx=0;
    bool set_iso15765_source_address(unsigned v){++sets;tx=v;return true;}
    bool set_iso15765_destination_address(unsigned v){++sets;rx=v;return true;}
    void set_read_vbatt(bool){}
    QString open_serial_port(){assert(false);return {};}
    bool reset_connection(){assert(false);return false;}
    bool open_serial_port_checked(QString &error){++opens;if(!openOk){error="device in use";return false;}assert(!open);open=true;return true;}
    bool release_serial_port_checked(){++releases;if(releaseOk)open=false;return releaseOk;}
    bool write_serial_frame_checked(const QByteArray&v){assert(open);sent.push_back(bytes(v));return sendOk;}
    bool read_serial_frame_checked(uint16_t ms,QByteArray&v){assert(open&&raw);++reads;v.clear();if(incoming.empty()){now+=ms;return true;}auto next=incoming.front();incoming.pop_front();now+=next.data.empty()?ms:1;v=array(next.data);return next.ok;}
    void reply(const Bytes &p,unsigned id=0x7e8){incoming.push_back({true,canFrame(id,p)});}
    void empty(){incoming.push_back({true,{}});}void fail(){incoming.push_back({false,{}});}
};
struct Conversion{Storage type;QString expression="x/4";int decimals=0;};
struct Parameter{bool tcu=false;std::vector<MaskedAddress> masked;std::map<std::string,std::vector<uint32_t>> byEcu;int pid=0xc,ecuByte=-1,ecuBit=-1,bit=-1;QString id="P1",name="RPM",description;std::vector<uint32_t> addresses={0xe,0xf};std::vector<std::string> ecuIds;Vec<Conversion> conversions;};
struct SavedIds:std::set<QString>{bool isEmpty()const{return empty();}bool contains(const QString&s)const{return count(s)!=0;}};
static SavedIds savedIds;static QString savedEcu,savedProtocol;
static SavedIds savedLoggerSelection(const QString&,const QString &ecu,const QString &protocol){return ecu==savedEcu&&protocol==savedProtocol?savedIds:SavedIds{};}
struct Definition{bool fastPoll=false;bool tcu=false,dual=false,subuds=false;QString id="OBD";bool can=true;unsigned ecu=0x7e8,tester=0x7e0,secondaryTester=0,secondaryModule=0;int skipped=0;Vec<Parameter> parameters;};
struct EcuLoggerWindow:QDialog{
    enum class Reply{Waiting,Positive,Negative,Fault};
    struct Sample{bool seen=false,valid=false;double value=0,minimum=0,maximum=0;QLabel *current=nullptr,*minLabel=nullptr,*maxLabel=nullptr;};
    SerialPortActions adapter;SerialPortActions*serial_=&adapter;Table table;Table*parameters_=&table;QTimer timer;QTimer*pollTimer_=&timer;
    Button startButton,stopButton,recordButton,resetButton,protocolButton,ecuBox,tcuBox,transportBox;
    Button *transportSelector_=&transportBox,*ecuTarget_=&ecuBox,*tcuTarget_=&tcuBox;
    Button *start_=&startButton,*stop_=&stopButton,*record_=&recordButton,*reset_=&resetButton,*protocol_=&protocolButton;
    QLabel currentLabel,minLabel,maxLabel,identityLabel;QLabel *identityLabel_=&identityLabel;
    QString port_="OpenPort",statusText_,profileFile_,ecuId_,calId_;std::function<QString()> acquireGuard_=[] {return QString();};
    struct Session{bool saving()const{return false;}}session_;
    unsigned connectionEpoch_=0;
    int ssmInitLength_[2]={0,0};
    bool diagnosticsOnly_=false;
    bool noApplicableSelection_=false;
    bool temporarilyExcluded_=false;
    bool tcuOffline_=false;
    Vec<int> beforeConnect_;
    int lastNrc_=0,groupCount_=1,diagnostic_=0,cycles_=0,errors_=0,reqs_=0;
    QElapsedTimer statsClock_;QElapsedTimer debugStatsClock_;bool recovered_=false,singleSsm_=false;
    bool recoverSession(QString&);qint64 publishedNs=0;
    void updateStats(bool cycle){
        if(!cycle)return;
        ++cycles_;
        if(statsClock_.elapsed()>=500){
            publishedNs=statsCycleNs_/cycles_;cycles_=0;statsCycleNs_=0;statsClock_.start();
        }
    }
    bool runDiagnostic(QString&){return false;}
    void updateSessionControls(){}
    bool automatic=false;
    void startAutoRecording(){if(automatic)record=true;}
    QString tcuId_,reconnectTcuId_,cvn_,vin_,events;uint32_t requestRx_=0;int expectedDidLow_=-1;bool timedOut_=false;
    QString identityText()const;
    void beginConsoleSession(){}
    void traceVin(const Bytes&,const Bytes&,const QString&){}
    int slowCycles_=0;QElapsedTimer cycleClock_;qint64 txNs_=0,rxNs_=0,waitNs_=0,decodeNs_=0,uiNs_=0,waitStartNs_=0;
    void finishCycleTiming(qint64){statsCycleNs_+=cycleClock_.restart()*1000000;}QString lastSessionStamp_,lastRowStamp_;
    qint64 statsCycleNs_=0;struct TraceStub{bool isOpen()const{return false;}}trace_;
    void captureSession(const QString&st){lastSessionStamp_=st;}void showStoppedRate(){}
    QString csvTime(){return QString("7.500");}
    void logStart(){}void logEvent(const QString &message){events+=message;}
    bool streamRequested_=false,streamActive_=false,streamEligible_=false;
    bool canStream()const;bool stopStream();
    QString debugLines;bool batchPolling_=true;int debugCycles_=0;
    void debugLog(const QString &category,const QString &message){debugLines+=category+": "+message+"\n";}
    void closeDebugLog(){}
    void logCanProblem(const QString &reason,const Bytes &){events+=reason;}
    bool readVehicleInfo(QString&);
    int graphs=0;void startGraph(){graphs=0;}void appendGraph(){++graphs;}
    SubudsPages pages_;int subudsInterval_=33;unsigned revision_=0;
    Definition def;bool hasDefinition=true,owned_=false,busy_=false,connected_=false,polling_=false,fault_=false,rebuilding_=false,awaiting_=false,pending_=false,skipCsvCycle_=false,selectionEdited_=false,stopRequested_=false;
    int requestSid_=0,expected_=0,expectedPid_=-1,cursor_=0;QElapsedTimer requestClock_;Bytes rx_;
    Vec<int> wire_;Vec<Bytes> replies_;Vec<Bytes> verifyRaw_;bool closing_=false;
    struct DebugLog{bool opened_=false;bool isOpen()const{return opened_;}}debugLog_;
    void finishClose(bool released){if(closing_&&released)QDialog::reject();closing_=false;}
    void planInputs(){wire_=cycle_;}void calculateRows(){}void filterCalculated(){}
    Vec<int> selected_{1},units_{0},cycle_;Vec<bool> available_{true};Vec<Sample> samples_{1};bool record=false;int rows=0;
    EcuLoggerWindow(){Parameter p;Conversion c;c.type=storage("uint16",2);p.conversions.append(c);def.parameters.append(p);samples_[0].current=&currentLabel;samples_[0].minLabel=&minLabel;samples_[0].maxLabel=&maxLabel;updateControls();}
    @LOGGER_OWNER@
    bool recording()const{return record;}const Definition *definition()const{return hasDefinition?&def:nullptr;}
    void updateControls();void resetData();void clearSamples();void refreshSample(int);
    void stateChanged(){}void setStatus(const QString&s){statusText_=s;}
    void LOG_I(const QString&,bool,bool){}void LOG_W(const QString&,bool,bool){}
    void rebuildGauges(){}void filterParameters(){}void stopRecording(){record=false;}void appendCsvRow(const QString&st){++rows;lastRowStamp_=st;}
    void toggleRecording(){record=!record;}
    bool beginExchange(const Bytes&,uint8_t,int,QString&,LoggerRoute=LoggerRoute::Primary);Reply receiveStep(Bytes&,QString&);Reply exchange(const Bytes&,uint8_t,int,Bytes&,QString&,LoggerRoute=LoggerRoute::Primary);
    Bytes valueRequest(int)const;int convertValue(int,const Bytes&,double&,QString&)const;int convertValueAt(int,int,const Bytes&,double&,QString&)const;void clearIdentity();void updateAvailability();
    bool installPlan(const SubudsPlan&,QString&);bool configureSubuds(QString&);bool initializeEcu(QString&);bool connectEcu();bool openAndInitialize(QString&);void disconnectEcu();void attemptReconnect();void scheduleReconnect();void startPolling();void stopPolling();void pollOne();void closeEvent(QCloseEvent*);void reject();
    int autoReconnectAttempts_=0,autoReconnectMax_=3,reconnectBackoffMs_=0,cycleStartErrors_=0;
    bool reconnectPending_=false,reconnectStabilizing_=false,recordingBeforeFault_=false;
    int reconnectStableCycles_=0,reconnectStableNeeded_=5;
    QTimer reconnectTimer_;
    QString reconnectEcuId_,reconnectCalId_,reconnectCvn_,reconnectVin_;
    void tick(){assert(timer.active);timer.active=false;now+=timer.delay;pollOne();}
    void drain(int max=1000){while(timer.active&&max--)tick();assert(!timer.active||max>0);}
    void vin(bool uds=false){
        Bytes p=uds?Bytes{0x62,0xf1,0x90}:Bytes{0x49,2,1};
        const std::string id="TESTABC1234567890";p.insert(p.end(),id.begin(),id.end());adapter.reply(p);
    }
    void subuds(bool known=true){
        def.id="SH725XX";def.subuds=true;
        def.parameters[0].byEcu["92045C7007"]={0xfff8ab2a,0xfff8ab2b};
        if(adapter.filterOk||def.tester==0x7e0){calibration();vin();}
        adapter.reply({0x50,3,0,50,1,244},def.ecu);
        adapter.reply({0x62,0xf1,0x82,0x92,4,0x5c,0x70,uint8_t(known?7:8)},def.ecu);
    }
    void subudsOk(){
        subuds();adapter.reply({0x6c,3});adapter.reply({0x6c,2,0xf3,0});
        assert(connectEcu()&&polling_&&ecuId_=="92045C7007");
    }
    void calibration(){
        adapter.reply({0x49,4,1,'L','F','9','B','2','0','0','U'});
        adapter.reply({0x49,6,1,0x01,0x23,0xab,0xcd});
    }
    void connectOk(){adapter.reply({0x41,0,0,0x10,0,0});calibration();assert(connectEcu());assert(owned_&&connected_&&!busy_&&adapter.opens==1&&adapter.releases==0&&polling_&&timer.active);stopPolling();adapter.sent.clear();}
    void ssmIdentity(){adapter.reply({0xea,0xa3,0x10,0x0f,0x92,0x04,0x5c,0x70,0x07,0xf3,0xfa,0xc9,0x8c,0x0b,0x83,0xfe});adapter.reply({0x49,4,1,'L','F','6','A','2','0','0','A',0,0,0,0,0});adapter.reply({0x49,6,1,0x01,0x23,0xab,0xcd});vin();}
    void addParameter(const Parameter&p){def.parameters.append(p);selected_.append(0);units_.append(0);available_.append(true);samples_.resize(def.parameters.size());}
    void beginPoll(){startPolling();tick();assert(adapter.sent.size()==1&&awaiting_&&busy_);}
};
'''
# Compile both sides of the production ownership boundary on one adapter.
# Replace modal dialogs and ROM work only. Never invoke a flash module here.
main_window = (root / 'mainwindow.cpp').read_text(encoding='latin1')
menu = (root / 'menu_actions.cpp').read_text(encoding='latin1')
header = (root / 'ecu_logger_window.h').read_text()
for action, command in (('read_rom_from_ecu', 'read'), ('write_rom_to_ecu', 'write'),
                        ('test_write_rom_to_ecu', 'test_write')):
    assert f'if (action == "{action}")\n        start_ecu_operations("{command}");' in menu
assert 'setAcquireGuard([this] { return logger_acquire_blocker(); })' in main_window
owner = next(line.strip() for line in header.splitlines() if 'bool ownsTransport() const' in line)
stub = stub.replace('@LOGGER_OWNER@', owner)
start = main_window.index('int MainWindow::start_ecu_operations(')
end = main_window.index('    const int protocolIndex', start)
cleanup = main_window.index('    ecu_operation_active = false;', end)
assert main_window.index('serial->set_serial_port_list(', start) > end
assert main_window.index('serial->reset_connection();', start) > end
assert main_window.rindex('serial->reset_connection();', start, cleanup) > main_window.index('vbatt_timer->stop();', end)
warning = main_window.index('bool MainWindow::warn_logger_busy()')
warning_body = main_window[warning:main_window.index('\n}', warning)]
assert 'if (!logger_owns_transport()) return false;' in warning_body
assert warning_body.rstrip().endswith('return true;')
methods += r'''
template<class T> struct QScopedValueRollback {
    T &ref, old;
    QScopedValueRollback(T &r,T value):ref(r),old(r){ref=value;}
    ~QScopedValueRollback(){ref=old;}
};
struct MainWindow {
    EcuLoggerWindow *ecuLoggerWindow;
    SerialPortActions *serial;
    bool workspaceClosing=false,documentDialogActive=false,terminal_active=false,terminal_requested=false,
         ecu_operation_active=false,ecu_connection_active=false,interface_operation_active=false,
         logger_control_active=false,logging_state=false,logparams_read_active=false,log_send_active=false,
         logging_request_active=false,ecu_init_complete=false,can_listener_on=false,simulate_obd_on=false,
         haltech_ic7_display_on=false;
    int sessions=0;
    std::function<void()> duringRom;
    explicit MainWindow(EcuLoggerWindow &w):ecuLoggerWindow(&w),serial(&w.adapter){
        w.acquireGuard_=[this]{return logger_acquire_blocker();};
    }
    bool document_write_protocol_allowed(){return true;}
    void refresh_logger_source(){}
    bool logger_owns_transport() const;
    bool warn_logger_busy(){return logger_owns_transport();}
    QString logger_acquire_blocker();
    int start_ecu_operations(QString);
};
'''
for signature in ('bool MainWindow::logger_owns_transport()', 'QString MainWindow::logger_acquire_blocker()'):
    pos = main_window.index(signature)
    methods += main_window[pos:main_window.index('\n}', pos)+2] + '\n'
methods += main_window[start:end] + r'''
    assert(ecu_operation_active && !serial->open);
    ++sessions;
    if(duringRom)duringRom(); // prior to driver open
    serial->open=true;
    if(duringRom)duringRom(); // modal operation
    serial->open=false;
    if(duringRom)duringRom(); // after reset, before guard release
    return 1;
}
'''
# Exercise the local SH72543r configuration and checked acquisition/release
# without compiling or executing any ROM transfer commands.
hitachi = (root / 'modules/ecu/flash_ecu_subaru_hitachi_sh72543r_can.cpp').read_text(encoding='latin1')
methods += r'''
struct FlashEcuSubaruHitachiSH72543rCan {
    SerialPortActions *serial;
    bool transport_unusable=false;
    void LOG_E(const QString&,bool,bool){}
    bool open_connection();
    void close_connection();
};
'''
for signature in ('bool FlashEcuSubaruHitachiSH72543rCan::open_connection()',
                  'void FlashEcuSubaruHitachiSH72543rCan::close_connection()'):
    pos = hitachi.index(signature)
    methods += hitachi[pos:hitachi.index('\n}', pos)+2] + '\n'
cases=r'''
int main(){int n=0;auto test=[&](const char*name,std::function<void()> f){now=0;QMessageBox::warnings=0;savedIds.clear();savedEcu.clear();savedProtocol.clear();f();++n;std::cout<<name<<" PASS\n";};
 test("Diagnostics only -> ROM read -> diagnostics -> polling",[]{
    EcuLoggerWindow w;MainWindow app(w);
    for(int pass=0;pass<2;++pass){
        w.diagnosticsOnly_=true;
        w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();
        assert(w.connectEcu()&&!w.polling_&&w.owned_);
        w.diagnosticsOnly_=false;
        w.adapter.reply({0x43,0});Bytes data;QString error;
        assert(w.exchange({3},0x43,-1,data,error)==EcuLoggerWindow::Reply::Positive);
        assert(!app.start_ecu_operations("read")&&!app.start_ecu_operations("write"));
        w.disconnectEcu();assert(!w.ownsTransport());
        if(!pass)assert(app.start_ecu_operations("read"));
    }
    w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();
    assert(w.connectEcu()&&w.polling_);w.disconnectEcu();
 });
 test("Logger -> Read from ECU waits for reply and release -> Logger",[]{
    EcuLoggerWindow w;MainWindow app(w);w.connectOk();w.beginPoll();
    assert(!app.start_ecu_operations("read"));
    w.disconnectEcu();
    assert(w.awaiting_&&!app.start_ecu_operations("read")&&!app.sessions&&!w.adapter.releases);
    w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();
    assert(!w.ownsTransport()&&w.adapter.releases==1&&app.start_ecu_operations("read"));
    w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();
    assert(w.connectEcu()&&w.polling_&&w.adapter.opens==2&&app.sessions==1);
    w.disconnectEcu();assert(w.adapter.releases==2);
 });
 test("ROM read/write/test_write block Logger before, during and after driver I/O",[]{
    for(const char *command:{"read","write","test_write"}){
        EcuLoggerWindow w;MainWindow app(w);int attempts=0;
        app.duringRom=[&]{
            ++attempts;const bool open=w.adapter.open;
            assert(!w.connectEcu()&&w.adapter.open==open&&!w.adapter.sets&&!w.adapter.opens);
            assert(!w.adapter.releases&&w.adapter.sent.empty());
        };
        assert(app.start_ecu_operations(command)&&attempts==3&&!app.ecu_operation_active);
        w.connectOk();assert(!app.start_ecu_operations(command)&&app.sessions==1);
        w.disconnectEcu();
    }
 });
 test("Unconfirmed Logger release blocks all ROM operations until successful retry",[]{
    EcuLoggerWindow w;MainWindow app(w);w.connectOk();w.adapter.releaseOk=false;
    w.disconnectEcu();w.adapter.open=false; // driver no longer reports a usable channel
    for(const char *command:{"read","write","test_write"})assert(!app.start_ecu_operations(command));
    assert(w.ownsTransport()&&!app.sessions&&w.adapter.releases==1);
    w.adapter.releaseOk=true;w.disconnectEcu();
    assert(w.adapter.releases==2&&app.start_ecu_operations("read"));
 });
 test("Pending Logger reconnect cannot take a ROM read or write session",[]{
    for(const char *command:{"read","write","test_write"}){
        EcuLoggerWindow w;MainWindow app(w);w.connectOk();w.beginPoll();w.adapter.fail();w.tick();
        w.adapter.openOk=false;w.attemptReconnect();
        assert(w.reconnectPending_&&!w.ownsTransport());
        const int opens=w.adapter.opens,sets=w.adapter.sets,releases=w.adapter.releases;
        w.adapter.openOk=true;
        app.duringRom=[&]{
            w.attemptReconnect();
            assert(w.adapter.opens==opens&&w.adapter.sets==sets&&w.adapter.releases==releases);
        };
        assert(app.start_ecu_operations(command)&&app.sessions==1);
        w.disconnectEcu();w.attemptReconnect();assert(!w.adapter.open&&!w.reconnectPending_);
    }
 });
 test("Logger -> SH72543r local transport -> Logger reconfigures the controller pair",[]{
    EcuLoggerWindow w;MainWindow app(w);w.connectOk();w.disconnectEcu();
    w.adapter.set_iso15765_source_address(0x7a2);
    w.adapter.set_iso15765_destination_address(0x7aa);
    FlashEcuSubaruHitachiSH72543rCan rom{&w.adapter};
    assert(rom.open_connection()&&w.adapter.tx==0x7e0&&w.adapter.rx==0x7e8);
    const int sets=w.adapter.sets;
    assert(!w.connectEcu()&&w.adapter.sets==sets&&w.adapter.open);
    rom.close_connection();
    assert(!rom.transport_unusable&&!w.adapter.open&&w.adapter.releases==2);
    w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();
    assert(w.connectEcu()&&w.adapter.opens==3&&w.polling_);w.disconnectEcu();
 });
 test("SH72543r failed release disables the ROM session and blocks a still-open driver",[]{
    EcuLoggerWindow w;MainWindow app(w);FlashEcuSubaruHitachiSH72543rCan rom{&w.adapter};
    assert(rom.open_connection());w.adapter.releaseOk=false;rom.close_connection();
    assert(rom.transport_unusable&&!w.connectEcu()&&w.adapter.opens==1&&w.adapter.releases==1);
 });
 test("Busy owner: no configuration/open/release",[]{EcuLoggerWindow w;w.acquireGuard_=[] {return QString("Terminal owns adapter");};assert(!w.connectEcu()&&QMessageBox::warnings==1&&w.adapter.sets==0&&w.adapter.opens==0&&w.adapter.releases==0);});
 test("Existing local connection untouched",[]{EcuLoggerWindow w;w.adapter.open=true;assert(!w.connectEcu()&&w.adapter.sets==0&&w.adapter.open&&w.adapter.releases==0);});
 test("In-flight interface I/O untouched",[]{EcuLoggerWindow w;w.adapter.busy=true;assert(!w.connectEcu()&&w.adapter.sets==0&&w.adapter.opens==0);});
 test("Remote ownership not inferred",[]{EcuLoggerWindow w;w.adapter.direct=false;assert(!w.connectEcu()&&w.adapter.sets==0&&w.adapter.opens==0);});
 test("Failed driver acquisition never released by logger",[]{EcuLoggerWindow w;w.adapter.openOk=false;assert(!w.connectEcu()&&!w.owned_&&w.adapter.opens==1&&w.adapter.releases==0);});
 test("Missing definition does not open interface",[]{EcuLoggerWindow w;w.hasDefinition=false;assert(!w.connectEcu()&&w.adapter.opens==0&&w.adapter.sets==0);});
 test("Handshake timeout retains acquired adapter",[]{EcuLoggerWindow w;assert(!w.connectEcu()&&QMessageBox::warnings==1&&w.owned_&&w.fault_&&!w.connected_&&w.adapter.releases==0&&w.adapter.sent.size()==1);w.disconnectEcu();assert(!w.owned_&&w.adapter.releases==1);});
 test("OBD unsupported parameter prevents polling",[]{EcuLoggerWindow w;w.adapter.reply({0x41,0,0,0,0,0});assert(!w.connectEcu()&&w.owned_&&!w.connected_&&!w.available_[0]);assert(!QMessageBox::warnings&&!w.statusText_.empty());w.startPolling();assert(!w.timer.active&&w.adapter.sent.size()==1);});
 test("Two complete 300 ms cycles cross the statistics window",[]{
    EcuLoggerWindow w;w.connectOk();w.beginPoll();const auto t=now;
    for(int i=1;i<=2;++i){
        if(i==2)w.tick();
        w.adapter.reply({0x41,0xc,0x1f,0x40});now=t+300*i-w.timer.delay-1;w.tick();
    }
    assert(w.publishedNs==300000000&&w.statsCycleNs_==0&&w.cycles_==0);
    w.stopPolling();
 });
 test("Exact OBD reply and min/max",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();assert(w.adapter.sent[0]==canFrame(0x7e0,{1,0xc}));w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.samples_[0].value==2000&&w.samples_[0].minimum==2000&&w.samples_[0].maximum==2000);w.tick();w.adapter.reply({0x41,0xc,0x0f,0xa0});w.tick();assert(w.samples_[0].minimum==1000&&w.samples_[0].maximum==2000);w.stopPolling();assert(w.owned_&&w.connected_&&!w.timer.active&&w.adapter.releases==0);});
 test("Repeated Pending and empty reads never resend",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x7f,1,0x78});w.adapter.empty();w.adapter.reply({0x7f,1,0x78});w.adapter.reply({0x41,0xc,0x1f,0x40});for(int i=0;i<4;i++)w.tick();assert(w.samples_[0].value==2000&&w.adapter.sent.size()==1&&!w.adapter.raw);w.stopPolling();});
 test("Pending expiry retains ownership and stops",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x7f,1,0x78});w.drain();assert(!w.polling_&&!w.connected_&&w.fault_&&w.owned_&&w.adapter.sent.size()==1&&w.adapter.releases==0&&!w.samples_[0].valid&&w.statusText_.find("Pending")!=QString::npos);});
 test("Ordinary timeout distinct from Pending",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.drain();assert(w.statusText_.find("No ECU response")!=QString::npos&&w.adapter.sent.size()==1&&w.owned_&&!w.polling_);});
 test("Receive error distinct from timeout",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.fail();w.tick();assert(w.statusText_.find("Receive/transport")!=QString::npos&&w.adapter.sent.size()==1&&w.owned_&&!w.polling_);});
 test("Transmit error does not read or retry",[]{EcuLoggerWindow w;w.connectOk();int reads=w.adapter.reads;w.adapter.sendOk=false;w.startPolling();w.tick();assert(w.adapter.reads==reads&&w.adapter.sent.size()==1&&w.fault_&&w.owned_&&!w.timer.active);});
 test("Foreign CAN ID and wrong PID are ignored",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x41,0xc,0x1f,0x40},0x7e9);w.adapter.reply({0x41,0xd,1});w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();w.tick();assert(w.awaiting_&&!w.samples_[0].valid);w.tick();assert(w.samples_[0].value==2000&&w.adapter.sent.size()==1);w.stopPolling();});
 test("A bad individual PID leaves other channels polling and its CSV field invalid",[]{
    EcuLoggerWindow w;w.connectOk();
    Parameter p=w.def.parameters[0];p.pid=0x44;p.id="O44";w.addParameter(p);
    w.selected_[1]=1;w.beginPoll();w.adapter.reply({0x41,0xc,0x12});w.tick();
    assert(w.polling_&&!w.fault_&&!w.samples_[0].valid&&w.wire_==Vec<int>({1})&&w.cycle_.size()==2);
    w.tick();w.adapter.reply({0x41,0x44,0x7e,0xac});w.tick();
    assert(w.samples_[1].valid&&w.polling_&&w.errors_==1);
    w.tick();assert(w.adapter.sent.back()==canFrame(0x7e0,{1,0x44}));
 });
 test("An individual out-of-range refusal removes only the failing PID",[]{
    EcuLoggerWindow w;w.connectOk();
    Parameter p=w.def.parameters[0];p.pid=0x44;p.id="O44";w.addParameter(p);
    w.selected_[1]=1;w.beginPoll();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();
    w.tick();w.adapter.reply({0x7f,1,0x31});w.tick();
    assert(w.polling_&&w.samples_[0].valid&&!w.samples_[1].valid&&w.wire_==Vec<int>({0}));
    assert(w.cursor_==0&&w.errors_==1&&w.selected_[1]);
    assert(w.table.item(1,0)->checked==Qt::Unchecked&&w.cycle_.size()==2);
    w.stopPolling();assert(w.table.item(1,0)->checked==Qt::Checked);
 });
 test("F1: excluding every channel stops polling cleanly without auto-reconnect",[]{
    EcuLoggerWindow w;w.connectOk();
    Parameter p=w.def.parameters[0];p.pid=0x44;p.id="O44";w.addParameter(p);
    w.selected_[1]=1;w.record=true;
    w.beginPoll();
    // Channel 0: short frame (conversion kind==0) -> excluded, polling continues.
    w.adapter.reply({0x41,0xc,0x12});w.tick();
    assert(w.polling_&&!w.fault_&&w.wire_==Vec<int>({1})&&w.rows==0);
    // Channel 1: NRC 0x31 -> excluded -> wire_ empty -> clean stop, selection kept.
    w.tick();w.adapter.reply({0x7f,1,0x31});w.tick();
    assert(!w.polling_&&!w.fault_&&!w.reconnectPending_&&w.wire_.isEmpty()&&!w.timer.active);
    assert(w.statusText_.find("No readable parameters remain")!=QString::npos);
    assert(w.selected_==Vec<int>({1,1})&&!w.record&&w.rows==1);
});
 test("R09: CSV rows and RAW trace rows share one cycle stamp",[]{
    EcuLoggerWindow w;w.connectOk();w.record=true;
    w.beginPoll();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();
    assert(w.rows==1&&w.lastSessionStamp_==w.lastRowStamp_&&!w.lastSessionStamp_.isEmpty());
    w.stopPolling();
});
 test("R11: a changed CVN warns and the reconnect continues",[]{
    EcuLoggerWindow w;w.def.id="SSM";w.ssmIdentity();assert(w.connectEcu());
    const QString expectedId=w.ecuId_,expectedCvn=w.cvn_;assert(!expectedCvn.isEmpty());
    w.adapter.sent.clear();w.beginPoll();w.adapter.fail();w.tick();
    assert(w.fault_&&w.reconnectPending_&&w.owned_);
    w.attemptReconnect();
    assert(w.autoReconnectAttempts_==1&&w.reconnectCvn_==expectedCvn&&w.fault_);
    // Second attempt: the same ECU ID answers, but the CVN differs.
    w.adapter.reply({0xea,0xa3,0x10,0x0f,0x92,0x04,0x5c,0x70,0x07,0xf3,0xfa,0xc9,0x8c,0x0b,0x83,0xfe});
    w.adapter.reply({0x49,4,1,'L','F','6','A','2','0','0','A',0,0,0,0,0});
    w.adapter.reply({0x49,6,1,0x02,0x00,0x00,0x00});
    w.vin();
    w.attemptReconnect();
    assert(w.autoReconnectAttempts_==2&&w.ecuId_==expectedId&&w.polling_&&!w.fault_&&!w.reconnectPending_);
    assert(w.events.find("Reconnected")!=QString::npos);
    assert(w.events.find("the CVN changed")!=QString::npos);
    w.disconnectEcu();
});
 test("R12: exhausted auto-reconnect releases the adapter",[]{
    EcuLoggerWindow w;w.connectOk();
    w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_&&w.owned_);
    w.attemptReconnect();w.attemptReconnect();w.attemptReconnect();
    assert(w.autoReconnectAttempts_==3&&w.owned_&&w.fault_);
    w.attemptReconnect();   // exhausted: normal disconnect path releases.
    assert(w.autoReconnectAttempts_==0&&!w.owned_&&!w.connected_&&!w.fault_&&!w.polling_&&!w.reconnectPending_);
    assert(w.adapter.releases>=3);
    assert(w.statusText_.find("Auto-reconnect failed after 3 attempts")!=QString::npos);
    assert(w.statusText_.find("released")!=QString::npos);
    assert(w.startButton.enabled&&w.startButton.text=="Start");
});
 test("R12: exhausted auto-reconnect keeps Fault and Retry when release fails",[]{
    EcuLoggerWindow w;w.connectOk();
    w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_&&w.owned_);
    w.attemptReconnect();w.attemptReconnect();w.attemptReconnect();
    w.adapter.releaseOk=false;
    w.attemptReconnect();   // exhausted: disconnectEcu cannot release.
    assert(w.owned_&&w.fault_&&!w.connected_&&!w.polling_&&!w.reconnectPending_);
    assert(w.statusText_.find("Auto-reconnect failed after 3 attempts")!=QString::npos);
    assert(w.statusText_.find("could not be released")!=QString::npos);
    assert(w.startButton.enabled&&w.startButton.text=="Retry");
    assert(w.stopButton.enabled);
    w.adapter.releaseOk=true;w.disconnectEcu();assert(!w.owned_&&!w.fault_);
});
 test("Short positive response fails, never shown as zero",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x41,0xc,0x12});w.tick();assert(!w.samples_[0].valid&&!w.polling_&&!w.fault_&&w.wire_.isEmpty()&&w.adapter.sent.size()==1&&w.statusText_.find("No readable parameters remain")!=QString::npos);});
 test("A single parameter conversion failure keeps the logger polling",[]{EcuLoggerWindow w;w.def.id="SSM";w.ssmIdentity();Parameter extra;extra.id="P2";Conversion c2;c2.type=storage("uint16",2);c2.expression="1/(x-x)";extra.conversions.append(c2);w.addParameter(extra);w.selected_={1,1};assert(w.connectEcu());w.adapter.sent.clear();w.beginPoll();w.adapter.reply({0xe8,0x1f,0x40,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.samples_[0].value==2000);assert(!w.samples_[1].valid&&!w.samples_[1].seen);assert(!w.fault_&&w.polling_&&w.timer.active&&w.connected_);w.stopPolling();});
 test("Conversion failure does not stop the next poll cycle",[]{EcuLoggerWindow w;w.def.id="SSM";w.ssmIdentity();Parameter extra;extra.id="P2";Conversion c2;c2.type=storage("uint16",2);c2.expression="1/(x-x)";extra.conversions.append(c2);w.addParameter(extra);w.selected_={1,1};assert(w.connectEcu());w.adapter.sent.clear();w.beginPoll();w.adapter.reply({0xe8,0x1f,0x40,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&!w.samples_[1].valid);w.tick();w.adapter.reply({0xe8,0x27,0x10,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.samples_[0].value==2500&&!w.samples_[1].valid&&w.polling_&&!w.fault_);w.stopPolling();});
 test("Resolved negative response does not use stale sample",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x7f,1,0x11});w.tick();assert(!w.samples_[0].valid&&!w.fault_&&w.polling_&&w.timer.active);w.stopPolling();});
 test("Stop consumes in-flight reply but sends no next request",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.stopPolling();assert(w.timer.active&&w.awaiting_&&w.owned_&&w.adapter.releases==0);w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(!w.timer.active&&!w.awaiting_&&!w.polling_&&w.owned_&&w.adapter.sent.size()==1);w.disconnectEcu();assert(w.adapter.releases==1&&!w.owned_);});
 test("Stop drains in-flight reply then releases automatically",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.disconnectEcu();assert(w.owned_&&w.awaiting_&&w.stopRequested_&&w.adapter.releases==0&&!w.polling_&&!w.startButton.enabled&&!w.stopButton.enabled);w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(!w.owned_&&w.adapter.releases==1&&w.adapter.sent.size()==1&&!w.timer.active&&w.startButton.enabled&&!w.stopButton.enabled);});
 test("Release failure keeps ownership",[]{EcuLoggerWindow w;w.connectOk();w.adapter.releaseOk=false;w.disconnectEcu();assert(w.owned_&&w.fault_&&!w.connected_&&w.adapter.releases==1);assert(!w.connectEcu()&&w.adapter.opens==1);});
 test("Close drains adapter before closing",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();QCloseEvent e;w.closeEvent(&e);assert(e.ignored&&w.closed==0&&w.owned_);w.adapter.reply({0x41,0x0c,1,2});w.tick();assert(w.closed==1&&!w.owned_&&w.adapter.releases==1);});
 test("CSV skips a cycle already in progress",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.record=true;w.skipCsvCycle_=true;w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(w.rows==0&&!w.skipCsvCycle_);w.tick();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(w.rows==1);w.stopPolling();assert(!w.record);});
 test("SSM CAN Connect identifies ECU and CAL before starting automatically",[]{EcuLoggerWindow w;w.def.id="SSM";w.ssmIdentity();assert(w.connectEcu());assert(w.ecuId_=="92045C7007"&&w.calId_=="LF6A200A"&&w.polling_&&w.timer.active&&w.adapter.sent.size()==4&&w.cvn_=="0123ABCD"&&w.vin_=="TESTABC1234567890"&&w.adapter.sent[3]==canFrame(0x7e0,{9,2}));assert(w.adapter.sent[0]==canFrame(0x7e0,{0xaa})&&w.adapter.sent[1]==canFrame(0x7e0,{9,4}));assert(!w.samples_[0].valid);w.adapter.sent.clear();w.beginPoll();assert(w.adapter.sent[0]==canFrame(0x7e0,{0xa8,0,0,0,0xe,0,0,0xf}));w.adapter.reply({0xe8,0x1f,0x40});w.tick();assert(w.samples_[0].value==2000&&w.samples_[0].valid);w.stopPolling();w.disconnectEcu();assert(w.ecuId_.empty()&&w.calId_.empty()&&!w.samples_[0].valid);});
 test("Batch Polling batches SSM addresses by default",[]{EcuLoggerWindow w;w.def.id="SSM";w.ssmIdentity();Parameter extra;extra.id="P2";Conversion c2;c2.type=storage("uint16",2);extra.conversions.append(c2);w.addParameter(extra);w.selected_={1,1};assert(w.connectEcu());w.adapter.sent.clear();w.beginPoll();assert(w.adapter.sent[0]==canFrame(0x7e0,{0xa8,0,0,0,0xe,0,0,0xf,0,0,0xe,0,0,0xf}));w.adapter.reply({0xe8,0x1f,0x40,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.samples_[1].valid&&w.samples_[0].value==2000&&w.samples_[1].value==2000&&w.adapter.sent.size()==1);w.stopPolling();});
 test("Batch Polling off reads one SSM address per request",[]{EcuLoggerWindow w;w.def.id="SSM";w.ssmIdentity();Parameter extra;extra.id="P2";Conversion c2;c2.type=storage("uint16",2);extra.conversions.append(c2);w.addParameter(extra);w.selected_={1,1};w.batchPolling_=false;assert(w.connectEcu());w.adapter.sent.clear();w.beginPoll();assert(w.adapter.sent[0]==canFrame(0x7e0,{0xa8,0,0,0,0xe,0,0,0xf}));w.adapter.reply({0xe8,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.samples_[0].value==2000);w.tick();assert(w.adapter.sent.size()==2&&w.adapter.sent[1]==canFrame(0x7e0,{0xa8,0,0,0,0xe,0,0,0xf}));w.stopPolling();});
 test("Debug log records connect and poll transitions",[]{EcuLoggerWindow w;w.connectOk();assert(w.debugLines.find("connect: connected")!=QString::npos&&w.debugLines.find("poll: start")!=QString::npos&&w.debugLines.find("poll: stop")!=QString::npos);w.disconnectEcu();});
 test("RAW verification trail not captured while the debug log is closed",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.samples_[0].value==2000&&w.verifyRaw_.isEmpty());w.stopPolling();});
 test("RAW verification trail captured while the debug log is open",[]{EcuLoggerWindow w;w.connectOk();w.debugLog_.opened_=true;w.beginPoll();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.verifyRaw_.size()==1&&w.verifyRaw_[0]==Bytes({0x41,0xc,0x1f,0x40}));w.stopPolling();});
 test("Transport fault schedules bounded auto-reconnect",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.drain();assert(w.fault_&&w.owned_&&!w.polling_&&w.reconnectPending_&&w.reconnectTimer_.active);w.disconnectEcu();});
 test("Data-stage faults never auto-reconnect",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x41,0xc,0x12});w.tick();assert(!w.fault_&&!w.polling_&&!w.reconnectPending_&&!w.reconnectTimer_.active&&w.adapter.releases==0);assert(w.statusText_.find("No readable parameters remain")!=QString::npos);w.disconnectEcu();});
 test("Auto-reconnect reopens and resumes polling",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_&&w.reconnectPending_&&w.reconnectTimer_.active);w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();w.attemptReconnect();assert(w.adapter.releases==1&&w.adapter.opens==2&&w.owned_&&w.connected_&&!w.fault_&&w.autoReconnectAttempts_==1&&w.reconnectStabilizing_&&w.polling_&&w.timer.active);w.stopPolling();});
 test("Reconnect counter resets only after stable poll cycles",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.fail();w.tick();w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();w.attemptReconnect();assert(w.autoReconnectAttempts_==1&&w.reconnectStabilizing_);w.reconnectStableNeeded_=1;w.tick();w.adapter.reply({0x7f,1,0x11});w.tick();assert(w.autoReconnectAttempts_==1&&w.reconnectStabilizing_&&w.reconnectStableCycles_==0);w.tick();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(w.autoReconnectAttempts_==0&&!w.reconnectStabilizing_);w.stopPolling();});
 test("Auto-reconnect resumes recording active before the fault",[]{EcuLoggerWindow w;w.connectOk();w.record=true;w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_&&w.recordingBeforeFault_&&!w.recording());w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();w.attemptReconnect();assert(w.recording()&&!w.recordingBeforeFault_);w.stopPolling();});
 test("Disconnect cancels a pending reconnect with transport ownership",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.drain();assert(w.fault_&&w.owned_&&w.reconnectPending_&&w.reconnectTimer_.active);w.disconnectEcu();assert(!w.reconnectPending_&&!w.reconnectTimer_.active&&!w.owned_);const int opens=w.adapter.opens;w.attemptReconnect();assert(w.adapter.opens==opens&&!w.owned_);});
 test("Disconnect cancels a pending reconnect without transport ownership",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_&&w.reconnectPending_&&w.owned_);w.adapter.openOk=false;w.attemptReconnect();assert(!w.owned_&&w.fault_&&w.reconnectPending_&&w.reconnectTimer_.active);const int opens=w.adapter.opens;w.disconnectEcu();assert(!w.reconnectPending_&&!w.reconnectTimer_.active&&w.adapter.opens==opens);w.attemptReconnect();assert(w.adapter.opens==opens&&!w.owned_);});
 test("Auto-reconnect keeps the session identity across failed attempts",[]{EcuLoggerWindow w;w.def.id="SSM";w.ssmIdentity();assert(w.connectEcu());assert(w.ecuId_=="92045C7007"&&!w.calId_.isEmpty()&&!w.vin_.isEmpty());const QString expectedId=w.ecuId_,expectedCal=w.calId_,expectedCvn=w.cvn_,expectedVin=w.vin_;w.adapter.sent.clear();w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_&&w.reconnectPending_&&w.owned_);w.attemptReconnect();assert(w.autoReconnectAttempts_==1&&w.ecuId_.isEmpty()&&w.reconnectEcuId_==expectedId&&w.reconnectCalId_==expectedCal&&w.reconnectCvn_==expectedCvn&&w.reconnectVin_==expectedVin&&w.fault_&&w.reconnectPending_);w.adapter.reply({0xea,0xa3,0x10,0x0f,0x92,0x04,0x5c,0x70,0x08,0xf3,0xfa,0xc9,0x8c,0x0b,0x83,0xfe});w.adapter.reply({0x49,4,1,'L','F','6','A','2','0','0','A',0,0,0,0,0});w.adapter.reply({0x49,6,1,0x01,0x23,0xab,0xcd});w.vin();w.attemptReconnect();
 // Review S01: a successful re-initialization that answers with a different
 // ECU ID is a terminal failure - the interface is released, not held.
 assert(w.autoReconnectAttempts_==0&&!w.owned_&&!w.fault_&&!w.connected_&&!w.polling_&&!w.reconnectPending_);
 assert(w.statusText_.find("different ECU responded")!=QString::npos&&w.statusText_.find("92045C7007")!=QString::npos&&w.statusText_.find("released")!=QString::npos);
 assert(w.startButton.enabled&&w.startButton.text=="Start");});
 test("SSM resolves a masked address before issuing A8",[]{
    EcuLoggerWindow w;w.def.id="SSM";auto &p=w.def.parameters[0];
    p.masked.push_back({0x9200000007ULL,0xff000000ffULL,{0x123456,0x123457}});
    w.ssmIdentity();assert(w.connectEcu()&&w.available_[0]);
    assert(w.valueRequest(0)==ssmRequest({0x123456,0x123457}));w.disconnectEcu();
 });
 test("Masked SUBUDS selects a family address but preserves full ROM ID",[]{
    EcuLoggerWindow w;w.subuds();auto &p=w.def.parameters[0];p.byEcu.clear();
    p.masked.push_back({0x9200000007ULL,0xff000000ffULL,{0xfff8ab2a,0xfff8ab2b}});
    w.adapter.reply({0x6c,3});w.adapter.reply({0x6c,2,0xf3,0});
    assert(w.connectEcu()&&w.ecuId_=="92045C7007"&&w.polling_);w.disconnectEcu();
 });
 test("Ambiguous family does not install SUBUDS DIDs",[]{
    EcuLoggerWindow w;w.subuds();auto &p=w.def.parameters[0];p.byEcu.clear();
    p.masked.push_back({0x9200000007ULL,0xff000000ffULL,{1,2}});
    p.masked.push_back({0x9204000000ULL,0xffff000000ULL,{3,4}});
    assert(!w.connectEcu()&&!w.polling_);
    for(const auto &frame:w.adapter.sent)assert(frame.empty()||frame[0]!=0x2c);
    w.disconnectEcu();
 });
 test("SUBUDS auto-reconnect refuses a different ECU before installing temporary DIDs",[]{EcuLoggerWindow w;w.subudsOk();assert(w.ecuId_=="92045C7007");w.def.parameters[0].byEcu["92045C7008"]={0xfff8ab2a,0xfff8ab2b};w.adapter.sent.clear();w.adapter.fail();w.tick();w.tick();assert(w.fault_&&w.reconnectPending_&&w.owned_);w.calibration();w.vin();w.adapter.reply({0x50,3,0,50,1,244},w.def.ecu);w.adapter.reply({0x62,0xf1,0x82,0x92,4,0x5c,0x70,8},w.def.ecu);w.attemptReconnect();assert(w.autoReconnectAttempts_==1&&w.fault_&&w.statusText_.find("different ECU responded")!=QString::npos&&w.statusText_.find("Temporary definitions were not installed")!=QString::npos);bool didWrite=false;for(const auto &f:w.adapter.sent)if(!f.empty()&&f[0]==0x2c)didWrite=true;assert(!didWrite);w.disconnectEcu();});
 test("Auto-reconnect paused while the interface is busy",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_);w.acquireGuard_=[] {return QString("ROM write in progress");};w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();w.attemptReconnect();assert(!w.owned_&&!w.connected_&&w.statusText_.find("busy")!=QString::npos&&w.reconnectPending_&&w.reconnectTimer_.active);w.disconnectEcu();});
 test("Auto-reconnect gives up after the bounded attempts",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_);w.adapter.openOk=false;w.attemptReconnect();w.attemptReconnect();w.attemptReconnect();assert(w.autoReconnectAttempts_==3&&!w.owned_&&!w.connected_);w.attemptReconnect();assert(w.statusText_.find("Auto-reconnect failed")!=QString::npos);});
 test("Auto-reconnect stops when a different ECU responds",[]{EcuLoggerWindow w;w.def.id="SSM";w.ssmIdentity();assert(w.connectEcu()&&w.ecuId_=="92045C7007");w.adapter.sent.clear();w.beginPoll();w.adapter.fail();w.tick();assert(w.fault_);w.adapter.sent.clear();w.adapter.incoming.clear();w.adapter.reply({0xea,0xa3,0x10,0xf,0xc0,0x00,0xa0,0x40,0x07});w.adapter.reply({0x49,4,1,'L','F','9','D','0','0','0','d'});w.adapter.reply({0x7f,9,0x12});w.attemptReconnect();
 // Review S01: the SSM terminal "different ECU" outcome releases the adapter.
 assert(w.statusText_.find("different ECU")!=QString::npos&&!w.polling_&&!w.owned_&&!w.fault_&&!w.connected_);
 assert(w.adapter.releases>=1&&w.startButton.enabled&&w.startButton.text=="Start");});
 test("Reject mismatched routes and wrong controller rows before opening",[]{
    for(int mode=0;mode<4;++mode){
        EcuLoggerWindow w;
        if(mode==0){w.def.tester=0x7e1;w.def.ecu=0x7e9;}
        if(mode==1){w.def.dual=true;w.def.secondaryTester=0x7e1;w.def.secondaryModule=0x7e8;}
        if(mode==2)w.def.parameters[0].tcu=true;
        if(mode==3){w.def.tcu=true;w.def.parameters[0].tcu=true;}
        assert(!w.connectEcu()&&!w.adapter.opens&&w.adapter.sent.empty());
    }
 });
 test("Reject wrong batch routes immediately before transmit",[]{
    EcuLoggerWindow w;w.def.id="SSM";w.owned_=w.adapter.open=true;QString error;
    const auto request=ssmRequest({14,15,2,3});
    assert(!w.beginExchange(request,0xe8,-1,error,LoggerRoute::Transmission));
    assert(!w.beginExchange(request,0xe8,-1,error,LoggerRoute::VehicleInfo));
    w.def.dual=true;w.def.secondaryTester=0x7e0;w.def.secondaryModule=0x7e8;
    assert(!w.beginExchange(request,0xe8,-1,error,LoggerRoute::Transmission));
    assert(w.adapter.sent.empty()&&!w.awaiting_);
 });
 test("Dual SSM CAN batches, ignores stale ECU replies and retries on TCU only",[]{
    EcuLoggerWindow w;w.def.id="SSM";w.def.dual=true;w.def.secondaryTester=0x7e1;w.def.secondaryModule=0x7e9;
    for(int i=1;i<4;++i){
        auto p=w.def.parameters[0];p.tcu=i>=2;p.addresses={unsigned(2*i),unsigned(2*i+1)};
        w.addParameter(p);w.selected_[i]=1;
    }
    w.ssmIdentity();w.adapter.reply({0xea,0xa3,0x10,0xf,0x92,4,0x5c,0x70,8,0xf3},0x7e9);
    assert(w.connectEcu()&&w.adapter.extraFilters==1);
    w.tick();assert(w.adapter.sent.back()==canFrame(0x7e0,ssmRequest({14,15,2,3})));
    w.adapter.reply({0xe8,0,4,0,8});w.tick();
    w.tick();assert(w.adapter.sent.back()==canFrame(0x7e1,ssmRequest({4,5,6,7})));
    w.adapter.reply({0xe8,0,16,0,20},0x7e8);w.tick();assert(w.awaiting_&&!w.samples_[2].seen);
    w.adapter.reply({0x7f,0xa8,0x31},0x7e9);w.tick();
    for(unsigned a:{4u,6u}){
        w.tick();assert(w.adapter.sent.back()==canFrame(0x7e1,ssmRequest({a,a+1})));
        w.adapter.reply({0xe8,0,12},0x7e9);w.tick();
    }
    assert(w.samples_[2].value==3&&w.samples_[3].value==3);
    w.tick();assert(w.adapter.sent.back()==canFrame(0x7e0,ssmRequest({14,15})));
    w.adapter.reply({0xe8,0,4});w.tick();w.stopPolling();w.disconnectEcu();
 });
 test("Dual K-Line verifies both module addresses and does not batch across targets",[]{
    EcuLoggerWindow w;w.def.id="SSM";w.def.can=false;w.def.dual=true;w.def.secondaryTester=0xf0;w.def.secondaryModule=0x18;w.def.tester=0xf0;w.def.ecu=0x10;
    auto p=w.def.parameters[0];p.tcu=true;w.addParameter(p);w.selected_[1]=1;w.batchPolling_=true;
    for(int id:{0x10,0x18})w.adapter.incoming.push_back({true,ssmFrame(0xf0,id,{0xff,0xa3,0x10,0xf,0x92,0x04,0x5c,0x70,uint8_t(id)})});
    assert(w.connectEcu()&&w.ecuId_=="92045C7010"&&w.tcuId_=="92045C7018");
    for(int id:{0x10,0x18}){
        w.tick();assert(w.adapter.sent.back()[1]==id&&w.groupCount_==1);
        w.adapter.incoming.push_back({true,ssmFrame(0xf0,id,{0xe8,0x00,uint8_t(id)})});w.tick();
    }
    assert(w.samples_[0].value==4&&w.samples_[1].value==6);
    w.stopPolling();w.disconnectEcu();
 });
 test("Dual CAN rejects unavailable second filter without sending a request",[]{
    EcuLoggerWindow w;w.def.dual=true;w.def.secondaryTester=0x7e1;w.def.secondaryModule=0x7e9;w.adapter.filterOk=false;
    assert(!w.connectEcu()&&w.adapter.sent.empty()&&!w.polling_);w.disconnectEcu();
 });
 auto kklInit=[](EcuLoggerWindow &w){
    w.adapter.incoming.push_back({true,ssmFrame(0xf0,0x10,{0xff,0xa3,0x10,0xf,0x92,4,0x5c,0x70,7,0xf3})});
 };
 auto kkl=[&](EcuLoggerWindow &w){
    w.def.id="SSM";w.def.can=false;w.def.tester=0xf0;w.def.ecu=0x10;
    w.def.fastPoll=w.streamRequested_=true;
    kklInit(w);assert(w.connectEcu());w.adapter.sent.clear();w.beginPoll();
 };
 test("Fast polling requires explicit XML permission, single target and serial K-Line",[]{
    EcuLoggerWindow w;w.def.id="SSM";w.def.can=false;assert(!w.canStream());
    w.def.fastPoll=true;assert(w.canStream());w.def.dual=true;assert(!w.canStream());
    w.def.dual=false;w.adapter.j2534=true;assert(!w.canStream());
    w.adapter.j2534=false;w.def.can=true;assert(!w.canStream());
 });
 test("KKL streams two glued samples with one request then breaks before release",[&]{
    EcuLoggerWindow w;kkl(w);w.record=true;
    assert(w.adapter.sent[0]==ssmFrame(0x10,0xf0,{0xa8,1,0,0,0xe,0,0,0xf}));
    auto a=ssmFrame(0xf0,0x10,{0xe8,0x1f,0x40}),b=ssmFrame(0xf0,0x10,{0xe8,0x10,0});
    a.insert(a.end(),b.begin(),b.end());w.adapter.incoming.push_back({true,a});
    w.tick();assert(w.samples_[0].value==2000);const int reads=w.adapter.reads;w.tick();w.tick();
    assert(w.adapter.reads==reads);
    assert(w.samples_[0].value==1024&&w.rows==2&&w.adapter.sent.size()==1);
    w.tick();assert(w.awaiting_);w.disconnectEcu();
    assert(w.adapter.breaks==1&&w.adapter.releases==1&&!w.ownsTransport()&&!w.timer.active);
 });
 test("KKL failed break retains ownership until a successful retry",[&]{
    EcuLoggerWindow w;MainWindow app(w);kkl(w);w.adapter.breakOk=false;w.disconnectEcu();
    assert(w.ownsTransport()&&w.fault_&&!w.adapter.releases);
    assert(!app.start_ecu_operations("read")&&!app.sessions);
    w.adapter.breakOk=true;w.disconnectEcu();assert(!w.ownsTransport()&&w.adapter.releases==1);
    assert(app.start_ecu_operations("read")&&app.sessions==1);
 });
 test("KKL adapter loss rechecks ID before resuming continuous reads",[&]{
    EcuLoggerWindow w;kkl(w);w.adapter.breakOk=false;w.adapter.lost=true;
    w.adapter.fail();w.tick();assert(w.reconnectPending_&&!w.streamActive_);
    w.adapter.lost=false;w.adapter.breakOk=true;kklInit(w);w.attemptReconnect();
    assert(w.polling_&&w.adapter.sent.back()==ssmFrame(0x10,0xf0,{0xbf}));
    w.tick();assert(w.streamActive_&&w.adapter.sent.back()[5]==1);w.disconnectEcu();
 });
 test("KKL refusal falls back to one-shot reads after BREAK",[&]{
    EcuLoggerWindow w;kkl(w);w.adapter.incoming.push_back({true,ssmFrame(0xf0,0x10,{0x7f,0xa8,0x31})});
    w.tick();w.tick();assert(w.adapter.breaks==1&&!w.streamActive_&&w.adapter.sent.back()[5]==0);
 });
 test("KKL serial reconnect rejects a different ECU before restoring streaming",[&]{
    EcuLoggerWindow w;kkl(w);w.adapter.fail();w.tick();
    w.adapter.incoming.push_back({true,ssmFrame(0xf0,0x10,{0xff,0xa3,0x10,0xf,0x92,4,0x5c,0x70,8,0xf3})});
    w.attemptReconnect();assert(!w.polling_&&!w.ownsTransport()&&w.adapter.sent.back()==ssmFrame(0x10,0xf0,{0xbf}));
 });
 test("KKL malformed sample falls back without exclusion or recording",[&]{
    EcuLoggerWindow w;kkl(w);w.record=true;w.adapter.incoming.push_back({true,ssmFrame(0xf0,0x10,{0xe8,22})});
    w.tick();w.tick();assert(!w.rows&&w.wire_.size()==1&&w.adapter.breaks==1&&w.adapter.sent.back()[5]==0);
 });
 test("KKL oversized selection never starts streaming",[&]{
    EcuLoggerWindow w;for(int i=0;i<8;i++){auto p=w.def.parameters[0];w.addParameter(p);w.selected_[i+1]=1;}
    kkl(w);assert(!w.streamActive_&&w.adapter.sent[0][5]==0);
 });
 test("K-Line BF and fragmented SSM2 reply",[]{EcuLoggerWindow w;w.def.id="SSM";w.def.can=false;w.def.tester=0xf0;w.def.ecu=0x10;w.adapter.incoming.push_back({true,ssmFrame(0xf0,0x10,{0xff,0xa3,0x10,0xf,0x92,0x04,0x5c,0x70,0x07,0xf3})});assert(w.connectEcu());assert(w.ecuId_=="92045C7007"&&w.calId_.empty()&&w.polling_);assert(w.adapter.sent.size()==1&&w.adapter.sent[0]==ssmFrame(0x10,0xf0,{0xbf}));w.adapter.sent.clear();w.beginPoll();auto r=ssmFrame(0xf0,0x10,{0xe8,0x1f,0x40});w.adapter.incoming.push_back({true,Bytes(r.begin(),r.begin()+3)});w.adapter.incoming.push_back({true,Bytes(r.begin()+3,r.end())});w.tick();assert(w.awaiting_);w.tick();assert(w.samples_[0].value==2000);w.stopPolling();});
 test("SSM A8 reply alone cannot identify ECU",[]{EcuLoggerWindow w;w.def.id="SSM";w.adapter.reply({0xe8,0x1f,0x40});assert(!w.connectEcu()&&!w.connected_&&!w.polling_&&w.owned_&&w.adapter.sent.size()==1);});
 test("Truncated EA cannot establish connected state",[]{EcuLoggerWindow w;w.def.id="SSM";w.adapter.reply({0xea,1,2,3,4});assert(!w.connectEcu()&&w.ecuId_.empty()&&!w.polling_&&w.adapter.sent.size()==1);});
 test("SUBUDS missing optional IDs: zeros, rejection and silence",[]{
  for(int mode=0;mode<4;++mode){
    EcuLoggerWindow w;w.def.id="SH725XX";w.def.subuds=true;
    w.def.parameters[0].byEcu["92045C7007"]={0xfff8ab2a,0xfff8ab2b};
    if(mode==3){w.adapter.reply({0x7f,9,0x12});w.adapter.reply({0x7f,9,0x12});}
    else w.calibration();
    if(mode==0){Bytes b{0x49,2,1};b.resize(20,0);w.adapter.reply(b);w.adapter.reply({0x7f,0x22,0x31});}
    else if(mode==2){for(int i=0;i<120;i++)w.adapter.empty();}
    else {w.adapter.reply({0x7f,9,0x12});w.adapter.reply({0x7f,0x22,0x31});}
    w.adapter.reply({0x50,3});w.adapter.reply({0x62,0xf1,0x82,0x92,4,0x5c,0x70,7});
    w.adapter.reply({0x6c,3});w.adapter.reply({0x6c,2,0xf3,0});
    assert(w.connectEcu()&&w.polling_&&w.vin_.empty()&&w.ecuId_=="92045C7007");
    if(mode!=3)assert(w.calId_=="LF9B200U"&&w.cvn_=="0123ABCD");
    else assert(w.calId_.empty()&&w.cvn_.empty()&&w.identityLabel.text.find("CVN")==QString::npos);
    assert(w.events.find("VIN")==QString::npos);
    w.tick();w.adapter.reply({0x62,0xf3,0,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.samples_[0].value==2000);
    w.stopPolling();
  }
 });
 test("SSM optional CAL timeout still allows an A8 sample",[]{
    EcuLoggerWindow w;w.def.id="SSM";w.adapter.reply({0xea,0xa3,0x10,0xf,0x92,4,0x5c,0x70,7});
    assert(w.connectEcu()&&w.calId_.empty()&&w.polling_);w.tick();
    w.adapter.reply({0xe8,0x1f,0x40});w.tick();assert(w.samples_[0].valid&&w.samples_[0].value==2000);
 });
 test("SSM optional IDs do not suppress transport failures or unresolved pending",[]{
    for(bool failed:{false,true}){
        EcuLoggerWindow w;w.def.id="SSM";w.adapter.reply({0xea,0xa3,0x10,0xf,0x92,4,0x5c,0x70,7});
        if(failed)w.adapter.fail();else w.adapter.reply({0x7f,9,0x78});
        assert(!w.connectEcu()&&!w.polling_&&w.adapter.sent.size()==2);
    }
 });
 test("Explicit CAL refusal allows SSM without a CAL label",[]{EcuLoggerWindow w;w.def.id="SSM";w.adapter.reply({0xea,0xa3,0x10,0xf,0x92,0x04,0x5c,0x70,0x07});w.adapter.reply({0x7f,9,0x12});w.adapter.reply({0x7f,9,0x12});assert(w.connectEcu()&&w.ecuId_=="92045C7007"&&w.calId_.empty()&&w.polling_);w.stopPolling();});
 test("SSM malformed optional CAL does not hide CVN or block polling",[]{
    EcuLoggerWindow w;w.def.id="SSM";w.adapter.reply({0xea,0xa3,0x10,0xf,0x92,4,0x5c,0x70,7});
    w.adapter.reply({0x49,4,1,0});w.adapter.reply({0x49,6,1,1,0x23,0xab,0xcd});w.vin();
    assert(w.connectEcu()&&w.polling_&&w.calId_.empty()&&w.cvn_=="0123ABCD");
 });
 test("Bad SSM group length retries individually without publishing a partial cycle",[]{
    for(bool extra:{false,true}){
        EcuLoggerWindow w;w.def.id="SSM";auto p=w.def.parameters[0];p.addresses={8,9};w.addParameter(p);w.selected_[1]=1;
        w.ssmIdentity();assert(w.connectEcu());w.record=true;w.tick();
        w.adapter.reply(extra?Bytes{0xe8,1,2,3,4,5}:Bytes{0xe8,1,2});w.tick();
        assert(w.errors_==1&&w.singleSsm_&&w.cursor_==0&&w.polling_&&!w.rows&&!w.graphs);
        w.tick();assert(w.adapter.sent.back()==canFrame(0x7e0,{0xa8,0,0,0,14,0,0,15}));
        w.adapter.reply({0xe8,0x1f,0x40});w.tick();assert(!w.rows);
        w.tick();assert(w.adapter.sent.back()==canFrame(0x7e0,{0xa8,0,0,0,8,0,0,9}));
        w.adapter.reply({0xe8,0,8});w.tick();
        assert(w.rows==1&&w.graphs==1&&w.samples_[0].value==2000&&w.samples_[1].value==2);
    }
 });
 test("Response wait includes time between receive callbacks",[]{
    EcuLoggerWindow w;w.connectOk();w.beginPoll();now+=150;w.adapter.empty();w.tick();
    assert(w.awaiting_&&w.waitNs_>=150000000&&w.rxNs_==20000000);
    now+=42;w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();
    assert(w.waitNs_>=192000000&&w.rxNs_==21000000&&w.samples_[0].valid);
 });
 test("ECU capability bitmap and exact mapping determine pollable rows",[]{EcuLoggerWindow w;w.def.id="SSM";auto &p=w.def.parameters[0];p.ecuByte=8;p.ecuBit=7;Parameter blocked=p;blocked.id="P2";blocked.ecuBit=2;w.addParameter(blocked);Parameter match=w.def.parameters[0];match.id="E1";match.ecuByte=match.ecuBit=-1;match.ecuIds={"92045C7007","1122334455"};match.addresses={0x100,0x101};w.addParameter(match);Parameter foreign=match;foreign.id="E2";foreign.ecuIds={"C000A04007"};w.addParameter(foreign);w.selected_={1,1,1,1};w.ssmIdentity();assert(w.connectEcu());assert(w.available_[0]&&!w.available_[1]&&w.available_[2]&&!w.available_[3]&&w.cycle_==Vec<int>({0,2}));assert(w.valueRequest(1).empty()&&w.valueRequest(3).empty());assert(w.valueRequest(2)==ssmRequest({0x100,0x101}));w.stopPolling();});
 test("Legacy saved ECU selection applies only to matching ECU and available IDs",[]{EcuLoggerWindow w;w.def.id="SSM";Parameter p=w.def.parameters[0];p.id="E1";p.ecuIds={"92045C7007"};w.addParameter(p);p.id="E2";p.ecuIds={"C000A04007"};w.addParameter(p);savedEcu="92045C7007";savedProtocol="SSM";savedIds={};savedIds.insert("E1");savedIds.insert("E2");w.ssmIdentity();assert(w.connectEcu()&&w.cycle_==Vec<int>({1}));w.stopPolling();});
 test("Explicit operator selection overrides legacy preset",[]{EcuLoggerWindow w;w.def.id="SSM";Parameter p=w.def.parameters[0];p.id="E1";p.ecuIds={"92045C7007"};w.addParameter(p);savedEcu="92045C7007";savedProtocol="SSM";savedIds.insert("E1");w.selectionEdited_=true;w.ssmIdentity();assert(w.connectEcu()&&w.cycle_==Vec<int>({0}));w.stopPolling();});
 test("No matching ECU mapping never sends a parameter request",[]{EcuLoggerWindow w;w.def.id="SSM";w.def.parameters[0].ecuIds={"C000A04007"};w.ssmIdentity();assert(!w.connectEcu()&&!w.connected_&&!w.polling_&&w.adapter.sent.size()==4&&!w.available_[0]);});
 test("Restart revalidates last ECU availability",[]{EcuLoggerWindow w;w.def.id="SSM";Parameter p=w.def.parameters[0];p.id="E1";p.ecuIds={"92045C7007"};w.addParameter(p);w.ssmIdentity();assert(w.connectEcu()&&w.available_[1]);w.stopPolling();w.disconnectEcu();assert(w.available_[1]&&w.ecuId_.empty()&&w.identityLabel.text.empty()&&w.identityLabel.tooltip.empty());w.adapter.reply({0xea,0xa3,0x10,0xf,0xc0,0x00,0xa0,0x40,0x07});w.adapter.reply({0x49,4,1,'L','F','9','D','0','0','0','d'});w.adapter.reply({0x7f,9,0x12});assert(w.connectEcu()&&w.cvn_.empty()&&w.vin_.empty()&&w.ecuId_=="C000A04007"&&!w.available_[1]&&w.cycle_==Vec<int>({0}));w.stopPolling();});
 test("OBD Connect starts polling after supported bitmap only",[]{EcuLoggerWindow w;w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();assert(w.connectEcu()&&w.polling_&&w.timer.active&&w.ecuId_.empty()&&w.adapter.sent.size()==3&&w.cvn_=="0123ABCD");w.stopPolling();});
 test("Reset button remains enabled during polling and Pending",[]{EcuLoggerWindow w;w.connectOk();const int transitions=w.resetButton.transitions;w.beginPoll();assert(w.resetButton.enabled);w.adapter.reply({0x7f,1,0x78});w.tick();assert(w.resetButton.enabled);w.adapter.empty();w.tick();assert(w.resetButton.enabled);w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();for(int i=0;i<20;++i){w.tick();assert(w.resetButton.enabled);w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(w.resetButton.enabled);}w.stopPolling();assert(w.resetButton.enabled&&w.resetButton.transitions==transitions);});
 test("Reset only extrema while an exchange and CSV are active",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();w.tick();w.adapter.reply({0x41,0xc,0x0f,0xa0});w.tick();w.tick();w.record=true;w.skipCsvCycle_=false;const int sent=w.adapter.sent.size(),rows=w.rows,updates=w.currentLabel.updates,cursor=w.cursor_,reads=w.adapter.reads;const auto status=w.statusText_;assert(w.currentLabel.text=="1000"&&w.minLabel.text=="Min: 1000"&&w.maxLabel.text=="Max: 2000");w.resetData();auto &sample=w.samples_[0];assert(sample.valid&&sample.value==1000&&!sample.seen&&sample.minimum==0&&sample.maximum==0);assert(w.currentLabel.text=="1000"&&w.currentLabel.updates==updates&&w.minLabel.text=="Min: --"&&w.maxLabel.text=="Max: --");assert(w.owned_&&w.connected_&&w.busy_&&w.awaiting_&&w.polling_&&w.record&&w.timer.active&&w.cursor_==cursor&&w.rows==rows&&w.statusText_==status&&int(w.adapter.sent.size())==sent&&w.adapter.reads==reads&&w.adapter.releases==0&&w.selected_[0]&&w.units_[0]==0);w.adapter.reply({0x41,0xc,0x17,0x70});w.tick();assert(sample.valid&&sample.seen&&sample.value==1500&&sample.minimum==1500&&sample.maximum==1500&&w.rows==rows+1);w.stopPolling();});
 test("Reset preserves invalid state and seeds negative or positive readings only from replies",[]{EcuLoggerWindow w;w.connectOk();auto &sample=w.samples_[0];sample.valid=false;sample.seen=true;sample.value=-10;sample.minimum=-20;sample.maximum=-5;w.refreshSample(0);w.resetData();assert(!sample.valid&&!sample.seen&&sample.value==-10&&w.currentLabel.text=="--");w.def.parameters[0].conversions[0].expression="x/4-2000";w.beginPoll();w.adapter.reply({0x41,0xc,0x0f,0xa0});w.tick();assert(sample.valid&&sample.minimum==-1000&&sample.maximum==-1000);w.resetData();assert(sample.valid&&sample.value==-1000&&!sample.seen);w.tick();w.adapter.reply({0x41,0xc,0x2e,0xe0});w.tick();assert(sample.minimum==1000&&sample.maximum==1000);w.stopPolling();});
 test("Reset all selected and unselected samples without touching current",[]{EcuLoggerWindow w;w.samples_.resize(3);w.selected_={1,0,1};w.available_={true,true,false};for(int i=0;i<3;++i){auto&s=w.samples_[i];s.valid=i!=2;s.seen=true;s.value=10+i;s.minimum=-1;s.maximum=20;}w.resetData();w.resetData();for(int i=0;i<3;++i){const auto&s=w.samples_[i];assert(s.valid==(i!=2)&&s.value==10+i&&!s.seen&&s.minimum==0&&s.maximum==0);}assert(w.selected_[0]==1&&w.selected_[1]==0&&w.selected_[2]==1);});
 test("Connect and Disconnect still clear stale samples",[]{EcuLoggerWindow w;auto&s=w.samples_[0];s.valid=s.seen=true;s.value=100;s.minimum=50;s.maximum=200;w.refreshSample(0);w.connectOk();assert(!s.valid&&!s.seen&&s.value==0&&w.currentLabel.text=="--");w.beginPoll();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();w.stopPolling();w.disconnectEcu();assert(!w.owned_&&!w.connected_&&!s.valid&&!s.seen&&s.value==0&&w.currentLabel.text=="--"&&w.minLabel.text=="Min: --"&&w.maxLabel.text=="Max: --");});
 test("Reset disabled only when there are no loaded samples",[]{EcuLoggerWindow w;w.samples_.clear();w.selected_.clear();w.updateControls();assert(!w.resetButton.enabled);w.busy_=true;w.updateControls();assert(!w.resetButton.enabled);w.resetData();});
 test("Start is available before identification even for ECU-specific XML",[]{EcuLoggerWindow w;w.selected_[0]=0;w.available_[0]=false;w.updateControls();assert(w.startButton.enabled&&!w.stopButton.enabled);w.def.id="SSM";w.def.parameters[0].ecuIds={"92045C7007"};w.ssmIdentity();assert(w.connectEcu()&&w.polling_&&w.stopButton.enabled&&!w.startButton.enabled&&w.cycle_==Vec<int>({0}));w.disconnectEcu();assert(w.startButton.enabled&&w.available_[0]&&w.selected_[0]);});
 test("Stop immediately closes recording and releases idle owned adapter",[]{EcuLoggerWindow w;w.connectOk();w.startPolling();w.record=true;w.updateControls();assert(w.recordButton.text=="End log file");w.disconnectEcu();assert(!w.record&&!w.owned_&&!w.timer.active&&w.adapter.releases==1&&w.recordButton.text=="Start log file"&&w.startButton.enabled);});
 test("Stop while Pending waits through repeated Pending then releases once",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.reply({0x7f,1,0x78});w.tick();w.record=true;w.disconnectEcu();assert(w.owned_&&w.pending_&&!w.record&&w.adapter.releases==0);w.adapter.reply({0x7f,1,0x78});w.tick();assert(w.owned_&&w.adapter.releases==0&&!w.stopButton.enabled);w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(!w.owned_&&w.adapter.releases==1&&w.adapter.sent.size()==1&&w.rows==0&&!w.timer.active);});
 test("Stop while waiting then timeout releases only own transport",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.disconnectEcu();w.drain();assert(!w.owned_&&w.adapter.releases==1&&w.adapter.sent.size()==1&&w.startButton.enabled&&w.statusText_.find("No ECU response")!=QString::npos);});
 test("Stop while waiting then Receive error releases only own transport",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.disconnectEcu();w.adapter.fail();w.tick();assert(!w.owned_&&w.adapter.releases==1&&w.adapter.sent.size()==1&&w.startButton.enabled&&w.statusText_.find("Receive/transport")!=QString::npos);});
 test("Failed release remains owned and Stop can retry",[]{EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.releaseOk=false;w.disconnectEcu();w.adapter.reply({0x41,0xc,0x1f,0x40});w.tick();assert(w.owned_&&w.fault_&&!w.stopRequested_&&w.startButton.enabled&&w.startButton.text=="Retry"&&w.stopButton.enabled&&w.adapter.releases==1);w.adapter.releaseOk=true;w.disconnectEcu();assert(!w.owned_&&w.adapter.releases==2&&w.startButton.enabled);});
 test("Stop never releases another owner",[]{EcuLoggerWindow w;w.adapter.open=true;w.disconnectEcu();assert(w.adapter.open&&w.adapter.releases==0&&w.adapter.sent.empty());});
 test("Stop available after failed initialization and no polling",[]{EcuLoggerWindow w;assert(!w.connectEcu()&&w.owned_&&w.startButton.enabled&&w.startButton.text=="Retry"&&w.stopButton.enabled);w.disconnectEcu();assert(!w.owned_&&w.startButton.enabled&&w.adapter.releases==1);});
 test("Last identified ECU rows selectable while stopped and checked on restart",[]{EcuLoggerWindow w;w.def.id="SSM";Parameter p=w.def.parameters[0];p.id="E1";p.ecuIds={"92045C7007"};w.addParameter(p);w.ssmIdentity();assert(w.connectEcu()&&w.available_[1]);w.disconnectEcu();assert(w.available_[1]&&w.table.enabled);w.selectionEdited_=true;w.selected_={0,1};w.ssmIdentity();assert(w.connectEcu()&&w.cycle_==Vec<int>({1}));w.disconnectEcu();});
 test("Retry runs fresh handshake after receive failure",[]{
    EcuLoggerWindow w;w.automatic=true;w.connectOk();
    w.beginPoll();assert(w.record);w.adapter.fail();w.tick();assert(w.startButton.text=="Retry"&&!w.record&&!w.polling_);
    w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();
    assert(w.connectEcu()&&w.record&&w.polling_&&w.adapter.releases==1&&w.adapter.opens==2);
 });
 test("Retry never opens over an unreleased handle",[]{
    EcuLoggerWindow w;w.connectOk();w.beginPoll();w.adapter.fail();w.tick();w.adapter.releaseOk=false;
    assert(!w.connectEcu()&&w.owned_&&w.adapter.opens==1&&w.adapter.releases==1);
 });
 test("Explicitly empty selection cannot start polling",[]{
    EcuLoggerWindow w;w.selected_[0]=0;w.selectionEdited_=true;
    assert(!w.connectEcu()&&!w.adapter.opens);
 });
 test("Changed source cannot acquire adapter",[]{EcuLoggerWindow w;w.acquireGuard_=[&]{++w.revision_;return QString();};assert(!w.connectEcu()&&!w.adapter.opens);});
 test("Empty SUBUDS selection never opens the port",[]{
    EcuLoggerWindow w;w.subuds();w.selected_[0]=0;w.selectionEdited_=true;
    assert(!w.connectEcu()&&!w.adapter.opens&&w.adapter.sent.empty());
 });
 test("SSM combines two channels and splits one complete reply",[]{
    EcuLoggerWindow w;w.def.id="SSM";auto p=w.def.parameters[0];p.addresses={8,9};w.addParameter(p);w.selected_[1]=1;
    w.ssmIdentity();assert(w.connectEcu());w.tick();
    assert(w.adapter.sent.back()==canFrame(0x7e0,{0xa8,0,0,0,14,0,0,15,0,0,8,0,0,9}));
    w.adapter.reply({0xe8,0x1f,0x40,0,8});w.tick();
    assert(w.samples_[0].value==2000&&w.samples_[1].value==2&&w.graphs==1);w.stopPolling();
 });
 test("L02 page limits preserve channel order, offsets and DID boundaries",[]{
    for(bool mpc:{false,true}){
        SubudsPages pages;std::vector<std::vector<uint32_t>> addresses;
        const unsigned limit=mpc?110:200;
        for(unsigned i=0;i<limit;++i)addresses.push_back({i*4});
        assert(pages.build(addresses,mpc)&&pages.size()==1);
        addresses.push_back({limit*4});
        assert(pages.build(addresses,mpc)&&pages.size()==2);
        unsigned index=0;
        for(int p=0;p<2;++p){
            const auto &plan=pages.plan();assert(plan.definitions.size()<=limit/10);
            Bytes reply{0x62};
            for(const auto &frame:plan.definitions){
                reply.insert(reply.end(),{0xf3,frame[3]});
                for(unsigned j=5;j<frame.size();j+=5)reply.push_back(uint8_t(index++));
            }
            std::vector<Bytes> values;
            assert(plan.unpack(reply,values)&&int(values.size())==pages.count());
            for(unsigned j=0;j<values.size();++j)assert(values[j]==Bytes{uint8_t(index-values.size()+j)});
            pages.advance();
        }
        assert(index==limit+1&&!pages.build({{}},mpc));
    }
 });
 test("L02 two SUBUDS pages emit one CSV row only after both responses",[]{
    EcuLoggerWindow w;w.subuds();w.def.id="MPC574XR";
    for(unsigned i=1;i<=110;++i){
        auto p=w.def.parameters[0];unsigned a=0xfff8ab2a+i*4;
        p.byEcu["92045C7007"]={a,a+1};w.addParameter(p);w.selected_[i]=1;
    }
    auto install=[&]{w.adapter.reply({0x6c,3});for(int i=0;i<6;++i)w.adapter.reply({0x6c,2,0xf3,uint8_t(i)});};
    install();assert(w.connectEcu()&&w.pages_.size()==2);
    w.record=true;
    for(int page=0;page<4;++page){
        if(page)install();
        w.tick();assert(w.awaiting_&&w.adapter.sent.back()==canFrame(0x7e0,w.pages_.plan().request));
        Bytes response{0x62};
        for(int i=0;i<55+page%2;++i){
            if(i%10==0)response.insert(response.end(),{0xf3,uint8_t(i/10)});
            response.insert(response.end(),{0,uint8_t((i+page%2*55)*2)});
        }
        w.adapter.reply(response);w.tick();
        assert(w.rows==(page+1)/2&&w.graphs==w.rows&&w.polling_);
    }
    assert(w.samples_[110].value==55);w.disconnectEcu();
 });
 test("L05 repeated read refusal isolates a single SUBUDS channel without shifting CSV",[]{
    EcuLoggerWindow w;auto p=w.def.parameters[0];p.byEcu["92045C7007"]={0xfff8ab30,0xfff8ab31};
    w.addParameter(p);w.selected_[1]=1;w.subudsOk();w.record=true;
    auto install=[&]{w.adapter.reply({0x6c,3});w.adapter.reply({0x6c,2,0xf3,0});};
    w.tick();w.adapter.reply({0x7f,0x22,0x31});w.adapter.reply({0x50,3});
    w.adapter.reply({0x62,0xf1,0x82,0x92,4,0x5c,0x70,7});install();w.tick();
    w.tick();w.adapter.reply({0x7f,0x22,0x31});w.tick();
    assert(w.pages_.size()==2&&!w.rows&&w.polling_);
    install();w.tick();w.adapter.reply({0x7f,0x22,0x31});w.tick();
    assert(w.wire_==Vec<int>({1})&&!w.rows&&w.cycle_.size()==2);
    install();w.tick();w.adapter.reply({0x62,0xf3,0,0,8});w.tick();
    assert(w.polling_&&w.record&&w.rows==1&&!w.samples_[0].valid&&w.samples_[1].value==2);
    w.tick();w.adapter.reply({0x62,0xf3,0,0,12});w.tick();
    assert(w.rows==2&&w.samples_[1].value==3);w.disconnectEcu();
 });
 test("L03 absent secondary controller and missing TCU channels leave ECU polling",[]{
    for(int mode=0;mode<5;++mode){
        EcuLoggerWindow w;w.def.id="SSM";w.def.dual=true;w.def.secondaryTester=0x7e1;w.def.secondaryModule=0x7e9;
        auto p=w.def.parameters[0];p.tcu=true;if(mode==1)p.ecuIds={"1234567890"};
        w.addParameter(p);w.selected_[1]=1;w.selectionEdited_=true;w.ssmIdentity();
        if(mode==1)w.adapter.reply({0xea,0xa3,0x10,0xf,0x92,4,0x5c,0x70,8},0x7e9);
        if(mode==2)w.adapter.reply({0x7f,0xaa,0x11},0x7e9);
        if(mode==3)w.adapter.fail();
        if(mode==4)w.adapter.reply({0x7f,0xaa,0x78},0x7e9);
        if(mode>=3){assert(!w.connectEcu()&&!w.polling_&&!w.tcuOffline_);w.disconnectEcu();continue;}
        assert(w.connectEcu()&&w.polling_&&w.wire_==Vec<int>({0})&&!w.selected_[1]);
        w.tick();assert(w.adapter.sent.back()==canFrame(0x7e0,ssmRequest({14,15})));
        w.adapter.reply({0xe8,0,8});w.tick();w.disconnectEcu();
        assert(w.available_[1]&&w.selected_[1]&&!w.tcuOffline_);
    }
 });
 test("L03 OBD TCU timeout during recording preserves engine data and schema",[]{
    EcuLoggerWindow w;w.def.dual=true;w.def.secondaryTester=0x7e1;w.def.secondaryModule=0x7e9;
    auto p=w.def.parameters[0];p.tcu=true;w.addParameter(p);w.selected_[1]=1;
    w.adapter.reply({0x41,0,0,0x10,0,0});w.calibration();w.adapter.reply({0x41,0,0,0x10,0,0},0x7e9);
    assert(w.connectEcu());w.record=true;
    w.tick();w.adapter.reply({0x41,12,0,8});w.tick();w.tick();
    for(int i=0;i<150&&w.awaiting_;++i)w.tick();
    assert(w.polling_&&w.record&&w.rows==1&&w.tcuOffline_&&w.wire_==Vec<int>({0})&&w.cycle_.size()==2);
    w.tick();assert(w.adapter.sent.back()==canFrame(0x7e0,{1,12}));
    w.adapter.reply({0x41,12,0,12});w.tick();w.disconnectEcu();
 });
 test("Lost SUBUDS session revalidates ID and resumes without an empty row",[]{
    EcuLoggerWindow w;w.subudsOk();w.record=true;w.tick();
    w.adapter.reply({0x7f,0x22,0x31});w.adapter.reply({0x50,3});
    w.adapter.reply({0x62,0xf1,0x82,0x92,4,0x5c,0x70,7});
    w.adapter.reply({0x6c,3});w.adapter.reply({0x6c,2,0xf3,0});w.tick();
    assert(w.polling_&&w.record&&!w.rows&&w.errors_==1);
    w.tick();w.adapter.reply({0x62,0xf3,0,0,8});w.tick();
    assert(w.rows==1&&w.samples_[0].value==2);w.stopPolling();
 });
 test("Unknown SUBUDS ID sends no dynamic definitions",[]{
    EcuLoggerWindow w;w.subuds(false);assert(!w.connectEcu()&&!w.polling_&&w.adapter.sent.size()==5);
    assert(w.adapter.sent[3]==canFrame(0x7e0,{0x10,3})&&w.adapter.sent[4]==canFrame(0x7e0,{0x22,0xf1,0x82}));
    w.disconnectEcu();assert(!w.owned_&&w.available_[0]&&w.selected_[0]);
    w.subudsOk();w.disconnectEcu();
 });
 test("Diagnostics only filters SUBUDS without installing DIDs",[]{
    EcuLoggerWindow w;w.subuds();w.addParameter(Parameter());w.selected_[1]=1;w.diagnosticsOnly_=true;
    assert(w.connectEcu()&&!w.polling_&&w.adapter.sent.size()==5);
    assert(w.selected_[0]&&!w.selected_[1]&&!w.available_[1]);w.disconnectEcu();
 });
 test("Mixed SUBUDS selection polls only mapped channels without warning",[]{
    EcuLoggerWindow w;w.addParameter(Parameter());w.selected_[1]=1;w.selectionEdited_=true;
    w.subudsOk();
    assert(!QMessageBox::warnings&&w.selected_[0]&&!w.selected_[1]&&w.cycle_==Vec<int>({0}));
    w.disconnectEcu();
 });
 test("Unavailable explicit channel never substituted",[]{
    EcuLoggerWindow w;w.subuds();w.addParameter(Parameter());w.selected_[1]=1;w.selectionEdited_=true;
    w.selected_[0]=0;
    assert(!w.connectEcu()&&!w.polling_&&w.adapter.sent.size()==5&&!w.selected_[1]&&!w.selected_[0]);
    assert(!QMessageBox::warnings&&!w.statusText_.empty());
 });
 test("Wrong DID acknowledgement stops setup",[]{
    EcuLoggerWindow w;w.subuds();w.adapter.reply({0x6c,3});w.adapter.reply({0x6c,2,0xf3,1});
    assert(!w.connectEcu()&&!w.polling_&&w.adapter.sent.size()==7);
 });
 test("SUBUDS batch reorders two channels, handles pending and CSV",[]{
    EcuLoggerWindow w;auto p=w.def.parameters[0];p.byEcu["92045C7007"]={0xfff8ab28,0xfff8ab29};
    p.conversions[0].type.littleEndian=true;w.addParameter(p);w.selected_[1]=1;w.subudsOk();
    assert(w.vin_=="TESTABC1234567890"&&w.adapter.sent[2]==canFrame(0x7e0,{9,2}));
    assert(w.calId_=="LF9B200U"&&w.cvn_=="0123ABCD");
    assert(w.adapter.sent[0]==canFrame(0x7e0,{9,4})&&w.adapter.sent[1]==canFrame(0x7e0,{9,6}));
    assert(w.adapter.sent[5]==canFrame(0x7e0,{0x2c,3}));
    assert(w.adapter.sent[6]==canFrame(0x7e0,{0x2c,2,0xf3,0,0x14,0xff,0xf8,0xab,0x28,4}));
    w.record=true;w.tick();assert(w.adapter.sent[7]==canFrame(0x7e0,{0x22,0xf3,0}));
    w.adapter.reply({0x7f,0x22,0x78});w.tick();assert(w.awaiting_&&!w.rows);
    w.adapter.reply({0x62,0xf3,0,8,0,0x1f,0x40});w.tick();
    assert(w.samples_[0].value==2000&&w.samples_[1].value==2&&w.rows==1&&w.graphs==1&&w.timer.delay==33);
    w.tick();w.disconnectEcu();w.adapter.reply({0x62,0xf3,0,8,0,0x1f,0x40});w.drain();
    assert(w.adapter.sent.size()==9&&w.rows==1&&!w.owned_);
 });
 test("SUBUDS reads identity on 7E0 then accepts only selected 7AA polling replies",[]{
    EcuLoggerWindow w;w.def.tester=0x7a2;w.def.ecu=0x7aa;w.subuds();
    w.adapter.reply({0x6c,3},0x7aa);w.adapter.reply({0x6c,2,0xf3,0},0x7aa);
    assert(w.connectEcu()&&w.adapter.extraFilters==1&&w.adapter.sent.size()==7);
    assert(w.vin_=="TESTABC1234567890"&&w.calId_=="LF9B200U"&&w.cvn_=="0123ABCD"&&w.ecuId_=="92045C7007");
    assert(w.adapter.sent[0]==canFrame(0x7e0,{9,4})&&w.adapter.sent[1]==canFrame(0x7e0,{9,6}));
    assert(w.adapter.sent[2]==canFrame(0x7e0,{9,2})&&w.adapter.sent[3]==canFrame(0x7a2,{0x10,3}));
    assert(w.adapter.sent[4]==canFrame(0x7a2,{0x22,0xf1,0x82})&&w.adapter.sent[5]==canFrame(0x7a2,{0x2c,3}));
    w.tick();assert(w.adapter.sent[7]==canFrame(0x7a2,{0x22,0xf3,0}));
    w.adapter.reply({0x62,0xf3,0,0,4});w.tick();assert(w.awaiting_&&!w.samples_[0].valid);
    w.adapter.reply({0x62,0xf3,0,0x1f,0x40},0x7aa);w.tick();assert(w.samples_[0].value==2000);
    w.stopPolling();
 });
 test("RH850 falls back to F194 and F190 on OBD route",[]{
    EcuLoggerWindow w;w.def.id="RH850";w.def.subuds=true;w.def.tester=0x7a2;w.def.ecu=0x7aa;
    w.owned_=w.adapter.open=true;QString error;
    w.adapter.reply({0x7f,9,0x12});w.adapter.reply({0x7f,9,0x12});w.adapter.reply({0x49,2,1});
    w.adapter.reply({0x62,0xf1,0x94,'L','F','9','B','2','0','0','U'});w.vin(true);
    assert(w.readVehicleInfo(error)&&w.vin_=="TESTABC1234567890"&&w.calId_=="LF9B200U"&&w.cvn_.empty());
    assert(w.adapter.sent[3]==canFrame(0x7e0,{0x22,0xf1,0x94})&&w.adapter.sent[4]==canFrame(0x7e0,{0x22,0xf1,0x90}));
 });
 test("No VIN from either service leaves SUBUDS polling available",[]{
    EcuLoggerWindow w;w.def.id="SH725XX";w.def.subuds=true;
    w.def.parameters[0].byEcu["92045C7007"]={0xfff8ab2a,0xfff8ab2b};
    w.calibration();w.adapter.reply({0x7f,9,0x12});w.adapter.reply({0x7f,0x22,0x31});
    w.adapter.reply({0x50,3});w.adapter.reply({0x62,0xf1,0x82,0x92,4,0x5c,0x70,7});
    w.adapter.reply({0x6c,3});w.adapter.reply({0x6c,2,0xf3,0});
    assert(w.connectEcu()&&w.polling_&&w.vin_.empty()&&w.ecuId_=="92045C7007");
    w.stopPolling();
 });
 test("Late VIN reply cannot become ECU ID",[]{
    EcuLoggerWindow w;w.owned_=w.adapter.open=true;QString error;Bytes reply;
    w.vin(true);w.adapter.reply({0x62,0xf1,0x82,0x92,4,0x5c,0x70,7});
    assert(w.exchange({0x22,0xf1,0x82},0x62,0xf1,reply,error)==EcuLoggerWindow::Reply::Positive);
    assert(subudsEcuId(reply)=="92045C7007"&&w.adapter.reads==2);
 });
 test("No extra filter available leaves original SUBUDS endpoint usable",[]{
    EcuLoggerWindow w;w.adapter.filterOk=false;w.def.tester=0x7a2;w.def.ecu=0x7aa;w.subuds();
    w.adapter.reply({0x6c,3},0x7aa);w.adapter.reply({0x6c,2,0xf3,0},0x7aa);
    assert(w.connectEcu()&&w.calId_.empty()&&w.cvn_.empty()&&w.vin_.empty()&&w.adapter.extraFilters==1);
    assert(w.adapter.sent.size()==4&&w.adapter.sent[0]==canFrame(0x7a2,{0x10,3}));
    w.stopPolling();
 });
 test("Optional Mode 09 silence must not block logging, pending and adapter faults must",[]{
    EcuLoggerWindow w;w.owned_=w.adapter.open=true;QString error;
    assert(w.readVehicleInfo(error)&&error.empty()&&w.calId_.empty()&&w.cvn_.empty());
    w.adapter.reply({0x7f,9,0x78});assert(!w.readVehicleInfo(error)&&w.pending_);
    w.adapter.fail();assert(!w.readVehicleInfo(error)&&!w.timedOut_);
 });
 test("Unsupported or damaged Mode 09 never supplies guessed IDs",[]{
    EcuLoggerWindow w;w.owned_=w.adapter.open=true;QString error;
    w.adapter.reply({0x7f,9,0x12});w.adapter.reply({0x49,6,1,1});
    assert(w.readVehicleInfo(error)&&w.calId_.empty()&&w.cvn_.empty());
    assert(w.events.find("CVN")==QString::npos&&w.debugLines.find("Invalid CVN")!=QString::npos);
 });
 test("SUBUDS rejects malformed, wrong DID and negative replies without CSV",[]{
    for(const auto &reply:std::vector<Bytes>{{0x62,0xf3,0,3},{0x62,0xf3,1,3,2},{0x7f,0x22,0x31}}){
        EcuLoggerWindow w;w.subudsOk();w.record=true;w.tick();w.adapter.reply(reply);w.tick();
        assert(w.fault_&&!w.rows&&!w.graphs&&!w.polling_&&!w.record&&!w.samples_[0].seen);w.disconnectEcu();
    }
 });
 std::cout<<"PASS "<<n<<" logger ownership, initialization, response, Stop and statistics reset scenarios (Qt/adapter doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'test.cpp';src.write_text(stub+methods+cases);exe=Path(d)/('lifecycle.exe' if sys.platform=='win32' else 'lifecycle')
    flags=[] if a.no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
    subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,'-I',str(root),str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
