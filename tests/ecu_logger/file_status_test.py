#!/usr/bin/env python3
"""Exercise the actual folder-opening, CSV lifecycle, conversion-trail and
auto-reconnect-resumption methods with API doubles. Native ShellExecuteW, Qt
filesystem/GUI and hardware behavior are not tested here. The RAW -> CSV
verification trail runs through the real convertValue/logCsvVerifyRow/
appendCsvRow code, and recording resumption after a transport fault is checked
with real CSV open/append operations, not a mocked flag.
"""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--no-sanitizers',action='store_true')
a=p.parse_args()
root=Path(__file__).resolve().parents[2]

def extract(source,signature):
    start=source.index(signature)
    line_end=source.index('\n',start)
    if source[start:line_end].endswith('}'):
        return source[start:line_end]+'\n'
    return source[start:source.index('\n}',start)+2]+'\n'

settings=(root/'settings.cpp').read_text()
logger=(root/'ecu_logger_window.cpp').read_text()
methods=extract(settings,'static bool openExistingFolder(')
methods+=''.join(extract(logger,name) for name in (
    'void EcuLoggerWindow::toggleRecording(',
    'void EcuLoggerWindow::appendCsvRow(',
    'bool EcuLoggerWindow::stopRecording(',
    'int EcuLoggerWindow::convertValue(',
    'void EcuLoggerWindow::logCsvVerifyRow(',
    'QString EcuLoggerWindow::identityText(',
    'void EcuLoggerWindow::attemptReconnect('))

stub=r'''
#include <cassert>
#include <algorithm>
#include <cstdint>
#include <string>
#include <sstream>
#include <iomanip>
#include <vector>
#include <iostream>
#include <functional>
#include <set>
#include "ecu_logger_core.h"
#define emit
using namespace ecu_logger;
template<class T>T qMin(T a,T b){return std::min(a,b);}
template<class T>T qMax(T a,T b){return std::max(a,b);}
struct QByteArray:std::string{
    using std::string::string;
    QByteArray(const char*d,int n):std::string(d,n){}
    QByteArray toHex(char sep) const {
        static const char H[]="0123456789ABCDEF";
        QByteArray out;
        for(size_t i=0;i<size();++i){if(i)out+=sep;const unsigned char c=static_cast<unsigned char>((*this)[i]);out+=H[c>>4];out+=H[c&15];}
        return out;
    }
    QByteArray toUpper() const {QByteArray out;for(char c:*this)out+=(c>='a'&&c<='z'?static_cast<char>(c-32):c);return out;}
};
struct QString:std::string{
    using std::string::string;
    QString()=default;QString(const std::string&s):std::string(s){}
    bool isEmpty()const{return empty();}
    std::string toStdString()const{return *this;}
    static QString fromLatin1(const QByteArray&s){return QString(std::string(s));}
    // Replaces the lowest-numbered %N placeholder, like Qt (chains of .arg
    // substitute %1, %2, ... in order).
    QString arg(const QString&v)const{
        auto s=*this;size_t best=npos,bestLen=0;
        for(int i=1;i<=9;++i){const QString ph="%"+std::to_string(i);const size_t pos=s.find(ph);if(pos!=npos&&(best==npos||pos<best)){best=pos;bestLen=ph.size();}}
        if(best!=npos)s.replace(best,bestLen,v);
        return s;
    }
    QString arg(int v)const{return arg(QString(std::to_string(v)));}
    static QString number(double x,char f,int n){std::ostringstream s;if(f=='g')s<<std::defaultfloat;else s<<std::fixed;s<<std::setprecision(n)<<x;return s.str();}
    static QString number(int x){return QString(std::to_string(x));}
    mutable std::wstring wide;
    const wchar_t* utf16()const{wide.assign(begin(),end());return wide.c_str();}
};
#define QStringLiteral(x) QString(x)
static QString tr(const char *s){return s;}
static QString openedPath;
static int shellCalls=0,desktopCalls=0;
static bool launchOk=true,dirOk=true;
static std::set<QString> existing;
static QString portablePath(QString p){std::replace(p.begin(),p.end(),'\\','/');return p;}
template<class T>struct QSet:std::set<T>{using std::set<T>::set;bool contains(const T&v)const{return this->count(v)!=0;}};
struct QDir {
    QString path;QDir(QString p={}):path(p){}
    static bool isAbsolutePath(const QString&v){auto s=portablePath(v);return !s.empty()&&(s[0]=='/'||(s.size()>2&&s[1]==':'&&s[2]=='/'));}
    static QString toNativeSeparators(QString p){
#ifdef Q_OS_WIN
        std::replace(p.begin(),p.end(),'/','\\');
#endif
        return p;
    }
    bool mkpath(const QString&)const{return dirOk;}
    QString filePath(const QString&name)const{return path+"/"+name;}
};
struct QFileInfo{QString p;QFileInfo(const QString&v):p(v){}bool isDir()const{return existing.count(p)!=0;}};
struct QUrl{QString p;static QUrl fromLocalFile(const QString&p){return {p};}};
struct QDesktopServices{static bool openUrl(const QUrl&u){++desktopCalls;openedPath=u.p;return launchOk;}};
using INT_PTR=std::intptr_t;using LPCWSTR=const wchar_t*;
#define SW_SHOWNORMAL 1
inline void* ShellExecuteW(void* hwnd,LPCWSTR verb,LPCWSTR file,LPCWSTR args,LPCWSTR cwd,int show){
    assert(!hwnd&&std::wstring(verb)==L"open"&&!args&&!cwd&&show==SW_SHOWNORMAL);
    ++shellCalls;std::wstring s(file);openedPath=QString(s.begin(),s.end());return reinterpret_cast<void*>(static_cast<INT_PTR>(launchOk?33:31));
}
struct QIODevice{enum{WriteOnly=1,NewOnly=2,Text=4};};
struct QFileDevice{enum FileError{NoError,WriteError};};
struct QFile{
    QString name,content;bool opened=false,openOk=true,flushOk=true,closeOk=true;int flushes=0,closes=0;QFileDevice::FileError err=QFileDevice::NoError;
    void setFileName(const QString&s){name=s;}QString fileName()const{return name;}bool isOpen()const{return opened;}
    bool open(int flags){assert(flags==(QIODevice::WriteOnly|QIODevice::NewOnly|QIODevice::Text));if(!openOk)return false;opened=true;content.clear();err=QFileDevice::NoError;return true;}
    bool flush(){assert(opened);++flushes;if(!flushOk)err=QFileDevice::WriteError;return flushOk;}
    void close(){assert(opened);++closes;opened=false;err=closeOk?QFileDevice::NoError:QFileDevice::WriteError;}
    QFileDevice::FileError error()const{return err;}QString errorString()const{return "file error";}
};
struct QTextStream{
    enum Status{Ok,WriteFailed};QFile*device=nullptr;Status st=Ok;bool flushOk=true;int flushes=0;
    void setDevice(QFile *v){device=v;}void resetStatus(){st=Ok;}Status status()const{return st;}
    void flush(){assert(device&&device->opened);++flushes;if(!flushOk)st=WriteFailed;}
    QTextStream&operator<<(const QString&s){assert(device&&device->opened);device->content+=s;return *this;}
};
struct QDateTime{static int n;static QDateTime currentDateTime(){return {};}QString toString(const char*)const{return "test_"+std::to_string(++n);}};int QDateTime::n=0;
struct Clock{void start(){}int elapsed()const{return 1234;}};
struct QMessageBox{static int warnings;static void warning(void*,const QString&,const QString&){++warnings;}};int QMessageBox::warnings=0;
static QString csvQuoted(const QString&s){return "\""+s+"\"";}
static QString displayNumber(double x,int n){return QString::number(x,'f',n);}
static QByteArray array(const std::vector<std::uint8_t>&v){return v.empty()?QByteArray():QByteArray(reinterpret_cast<const char*>(v.data()),static_cast<int>(v.size()));}
template<class T>struct Vec:std::vector<T>{using std::vector<T>::vector;int size()const{return int(std::vector<T>::size());}bool isEmpty()const{return this->empty();}T value(int i)const{return i>=0&&i<int(this->size())?(*this)[i]:T();}};
struct Conversion{QString units="rpm";int decimals=0;QString expression;Storage type;Vec<std::pair<int,int>> inputs;};
struct Parameter{QString id,name="Engine Speed";int pid=-1,bit=-1;bool calculated=false;Vec<Conversion> conversions{Conversion{}};};
struct Definition{QString id,source;Vec<Parameter> parameters{Parameter{}};bool subuds=false;};
struct Serial{
    bool releaseOk=true,portOpen=false,busy=false;int releases=0;
    bool release_serial_port_checked(){++releases;return releaseOk;}
    bool is_serial_port_open(){return portOpen;}
    bool get_is_comm_busy(){return busy;}
};
struct IdLabel{QString text;void setText(const QString&s){text=s;}};
struct EcuLoggerWindow{
    struct Sample{bool valid=true;double value=1500;};
    bool owned_=true,polling_=true,awaiting_=false,skipCsvCycle_=false;
    bool busy_=false,fault_=false,stopRequested_=false,closing_=false,connected_=false;
    int cursor_=0,controls=0,infos=0,warnings=0,csvRows_=0;
    unsigned revision_=0;
    int autoReconnectAttempts_=0,autoReconnectMax_=3,schedules_=0,opens_=0;
    bool reconnectPending_=false,reconnectStabilizing_=false,recordingBeforeFault_=false;
    int reconnectStableCycles_=0;
    bool openOk_=true;
    QString port_,ecuId_,calId_,cvn_,vin_,reconnectEcuId_,reconnectCalId_,reconnectCvn_,reconnectVin_;
    std::function<QString()> acquireGuard_;
    Serial serialObj_;Serial*serial_=nullptr;
    IdLabel identityLabelObj_;IdLabel*identityLabel_=nullptr;
    QFile csv_;QTextStream csvStream_;Clock csvClock_;QString datalogDirectory_="/profile/datalogs",statusText_="Reading data";
    Definition def;Vec<int> cycle_{0},units_{0};Vec<Sample> samples_{Sample{}};Vec<Bytes> verifyRaw_;
    EcuLoggerWindow(){serial_=&serialObj_;identityLabel_=&identityLabelObj_;}
    bool recording()const{return csv_.isOpen();}const Definition*definition()const{return &def;}
    void updateControls(){++controls;}void setStatus(const QString&s){statusText_=s;}
    void LOG_I(const QString&,bool,bool){++infos;}void LOG_W(const QString&,bool,bool){++warnings;}
    QString events;
    void logEvent(const QString&s){events+=s;events+="|";}
    QString debugLines;
    void debugLog(const QString&cat,const QString&msg){debugLines+=cat;debugLines+=": ";debugLines+=msg;debugLines+="|";}
    struct DebugLog{bool opened_=false;bool isOpen()const{return opened_;}}debugLog_;
    QString definitionXmlSha()const{return QStringLiteral("stub-sha");}
    void startPolling(){polling_=true;}
    void scheduleReconnect(){++schedules_;}
    bool openAndInitialize(QString&error){++opens_;error.clear();if(openOk_){owned_=true;connected_=true;fault_=false;}return openOk_;}
    bool absoluteTime_=false;
    QString csvName(){return QStringLiteral("fastecu_logger_")+QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")+".csv";}
    QString csvTime(){return QString::number(csvClock_.elapsed()/1000.0,'f',3);}
    QString outputPath_;QString recordingPath(const QString&p){return p;}bool publishRecording(){return true;}
    void saveConsole(const QString&){}
    QString identityText(bool=false)const;
    void beginConsoleSession(){}void beginConsoleRecording(){}
    int sessionCycle_=42;
    struct Trace {bool isOpen()const{return true;}} trace_;
    void toggleRecording();void appendCsvRow();bool stopRecording(bool=false);
    int convertValue(int row,const Bytes&response,double&value,QString&error)const;
    void logCsvVerifyRow(const Definition*d,const QString&time);
    void attemptReconnect();
};
'''
cases=r'''
int main(){
 int count=0;
 auto test=[&](const char*name,std::function<void()>f){shellCalls=desktopCalls=0;launchOk=dirOk=true;openedPath.clear();existing.clear();QMessageBox::warnings=0;f();++count;std::cout<<name<<" PASS\n";};
 auto expected=[](const QString&p){
#ifdef Q_OS_WIN
    assert(shellCalls==1&&desktopCalls==0&&openedPath==QDir::toNativeSeparators(p));
#else
    assert(shellCalls==0&&desktopCalls==1&&openedPath==p);
#endif
 };
#ifdef Q_OS_WIN
 const QString root="D:/redirected Documents/FastECU";
#else
 const QString root="/redirected Documents/FastECU";
#endif
 test("System logs exact configured path",[&]{QString p=root+"/syslogs";existing.insert(p);assert(openExistingFolder(p));expected(p);});
 test("Portable profile directory with spaces",[&]{QString p=root+"/portable profile/syslogs";existing.insert(p);assert(openExistingFolder(p));expected(p);});
 test("Custom datalog directory",[&]{QString p=root+"/other location/logs";existing.insert(p);assert(openExistingFolder(p));expected(p);});
 test("Directory launch failure reported",[&]{QString p=root+"/syslogs";existing.insert(p);launchOk=false;assert(!openExistingFolder(p));expected(p);});
 test("Empty path never launches cwd",[]{assert(!openExistingFolder("")&&shellCalls==0&&desktopCalls==0);});
 test("Relative path never launches cwd",[]{existing.insert("syslogs");assert(!openExistingFolder("syslogs")&&shellCalls==0&&desktopCalls==0);});
 test("Missing directory or regular file never launches",[&]{assert(!openExistingFolder(root+"/missing")&&!openExistingFolder(root+"/file.txt")&&shellCalls==0&&desktopCalls==0);});
 test("End file log reports exact saved path and preserves polling",[]{EcuLoggerWindow w;w.toggleRecording();auto p=w.csv_.fileName();assert(w.recording()&&w.statusText_=="Recording: "+p);w.appendCsvRow();auto content=w.csv_.content;w.awaiting_=true;w.toggleRecording();assert(!w.recording()&&w.csvStream_.device==nullptr&&w.csv_.closes==1&&w.events=="Start write log file|End write log file|Save log file: "+p+"|"&&w.statusText_=="Saved to file: "+p&&w.polling_&&w.owned_&&w.awaiting_&&w.samples_[0].value==1500&&w.csv_.content==content&&w.infos==1&&w.warnings==0);assert(content=="Time (s),\"Engine Speed (rpm)\"\n1.234,1500\n");});
 test("Stream flush failure must not report Saved",[]{EcuLoggerWindow w;w.toggleRecording();w.csvStream_.flushOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.statusText_.find("CSV save failed:")==0&&w.warnings==1&&QMessageBox::warnings==1&&w.infos==0);});
 test("File flush failure must not report Saved",[]{EcuLoggerWindow w;w.toggleRecording();w.csv_.flushOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.statusText_.find("CSV save failed:")==0&&w.warnings==1&&QMessageBox::warnings==1&&w.infos==0);});
 test("Close error must not report Saved",[]{EcuLoggerWindow w;w.toggleRecording();w.csv_.closeOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.statusText_.find("CSV save failed:")==0&&w.warnings==1&&w.infos==0);});
 test("Header failure stops CSV but not acquisition",[]{EcuLoggerWindow w;w.csvStream_.flushOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.events.find("Save log file:")==std::string::npos&&w.statusText_=="Cannot write CSV header."&&QMessageBox::warnings==1&&w.infos==0);});
 test("CSV open failure has no success status",[]{EcuLoggerWindow w;w.csv_.openOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.statusText_.find("Cannot open CSV:")==0&&QMessageBox::warnings==1&&w.infos==0);});
 test("Row failure closes file and retains polling",[]{EcuLoggerWindow w;w.toggleRecording();w.csv_.flushOk=false;w.appendCsvRow();assert(!w.recording()&&w.polling_&&w.events.find("Save log file:")==std::string::npos&&w.statusText_.find("CSV write failed.")==0&&w.warnings==1&&w.infos==0);});
 test("New CSV replaces status and uses a new path",[]{EcuLoggerWindow w;w.toggleRecording();auto old=w.csv_.fileName();w.toggleRecording();w.toggleRecording();assert(w.recording()&&w.csv_.fileName()!=old&&w.statusText_=="Recording: "+w.csv_.fileName());w.toggleRecording();assert(w.statusText_=="Saved to file: "+w.csv_.fileName());});
 test("No file to finalize has no side effects",[]{EcuLoggerWindow w;assert(w.stopRecording()&&w.csv_.closes==0&&w.statusText_=="Reading data"&&w.warnings==0);});
 // Review P1-5: the verification trail runs through the real conversion code
 // and associates every recording with the definition that produced it.
 test("Commanded Lambda 41 44 7E AC reaches the CSV at three decimals",[]{
  EcuLoggerWindow w;w.def.id="OBD";
  auto &p=w.def.parameters[0];p.id="O44";p.pid=0x44;p.name="Commanded Lambda";
  auto &conversion=p.conversions[0];conversion.type.width=2;conversion.units="lambda";
  conversion.expression="x/32768";conversion.decimals=3;
  double value=0;QString error;
  assert(w.convertValue(0,{0x41,0x44,0x7e,0xac},value,error)==1&&value==0.9896240234375);
  w.samples_[0].value=value;w.toggleRecording();w.appendCsvRow();
  assert(w.csv_.content.find("1.234,0.990")!=std::string::npos);
 });
 test("RAW conversion reaches the CSV and the verification line",[]{
  EcuLoggerWindow w;w.debugLog_.opened_=true;
  w.def.id="SSM";w.def.source="/defs/test.xml";
  w.def.parameters[0].id="RPM";w.def.parameters[0].pid=0x0c;w.def.parameters[0].bit=-1;
  w.def.parameters[0].conversions[0].expression="(x)/4";
  w.def.parameters[0].conversions[0].type.width=2;
  w.toggleRecording();
  assert(w.debugLines.find("start: ")!=std::string::npos&&w.debugLines.find("/defs/test.xml")!=std::string::npos&&w.debugLines.find("stub-sha")!=std::string::npos);
  const Bytes response={0xe8,0x03,0xe8};
  double value=0;QString error;
  assert(w.convertValue(0,response,value,error)==1&&value==250);
  w.samples_[0].valid=true;w.samples_[0].value=value;
  w.verifyRaw_.resize(1);w.verifyRaw_[0]=response;
  w.appendCsvRow();
  assert(w.csvRows_==1&&w.csv_.content=="Time (s),\"Engine Speed (rpm)\"\n1.234,250\n");
  assert(w.debugLines.find("session_cycle=42")!=std::string::npos);
  assert(w.debugLines.find("row 1 t=1.234 | RPM raw=E8 03 E8 expr=(x)/4 units=rpm =250")!=std::string::npos);
 });
 test("Verification trail walks hidden calculated dependencies",[]{
  EcuLoggerWindow w;w.debugLog_.opened_=true;
  w.def.parameters.resize(3);
  w.def.parameters[0].id="PWR";w.def.parameters[0].name="Power";w.def.parameters[0].calculated=true;
  w.def.parameters[0].conversions[0].inputs={{1,0},{2,0}};
  w.def.parameters[1].id="RPM";w.def.parameters[1].bit=-1;w.def.parameters[1].conversions[0].expression="(x)/4";
  w.def.parameters[2].id="MAP";w.def.parameters[2].bit=3;
  w.cycle_={0};w.units_={0};w.csvRows_=1;
  w.samples_.resize(3);w.verifyRaw_.resize(3);
  w.samples_[0].valid=true;w.samples_[0].value=62.5;
  w.samples_[1].valid=true;w.samples_[1].value=250;w.verifyRaw_[1]={0xe8,0x03,0xe8};
  w.samples_[2].valid=false;w.verifyRaw_[2]={0x41,0x1f};
  w.logCsvVerifyRow(&w.def,"0.000");
  const QString line=w.debugLines;
  assert(line.find("row 1 t=0.000 | PWR calc units=rpm =62.5")!=std::string::npos);
  assert(line.find("dep=RPM raw=E8 03 E8 expr=(x)/4 units=rpm =250")!=std::string::npos);
  assert(line.find("dep=MAP raw=41 1F bit=3 units=rpm =--")!=std::string::npos);
 });
 // Review P1-9: recording resumption after a transport fault is verified with
 // actual CSV operations (the file stays open and keeps growing, or a new file
 // is opened), not with a mocked recording flag.
 test("Auto-reconnect resumes recording in the same CSV file",[]{
  EcuLoggerWindow w;w.acquireGuard_=[](){return QString();};
  w.toggleRecording();w.appendCsvRow();
  assert(w.recording()&&w.csvRows_==1);
  const size_t before=w.csv_.content.size();const QString file=w.csv_.fileName();
  // The pollOne transport-fault path captures the recording state, stops
  // polling and leaves the CSV open.
  w.recordingBeforeFault_=true;w.polling_=false;w.fault_=true;w.reconnectPending_=true;
  w.attemptReconnect();
  assert(w.recording()&&w.csv_.isOpen()&&w.csv_.fileName()==file&&!w.recordingBeforeFault_&&!w.fault_&&w.autoReconnectAttempts_==1&&w.opens_==1&&w.serial_->releases==1&&w.polling_);
  w.appendCsvRow();
  assert(w.csvRows_==2&&w.csv_.content.size()>before&&w.csv_.content.find(",1500\n",before)!=std::string::npos);
 });
 test("Auto-reconnect reopens CSV when the fault closed it",[]{
  EcuLoggerWindow w;w.acquireGuard_=[](){return QString();};
  w.toggleRecording();w.appendCsvRow();
  const QString file=w.csv_.fileName();
  w.recordingBeforeFault_=true;w.polling_=false;w.fault_=true;w.reconnectPending_=true;
  w.stopRecording(true);
  assert(!w.recording());
  w.attemptReconnect();
  assert(w.recording()&&w.csv_.fileName()!=file&&w.csvRows_==0&&w.statusText_.find("Recording: ")==0&&!w.recordingBeforeFault_);
  w.appendCsvRow();
  assert(w.csvRows_==1&&w.csv_.content=="Time (s),\"Engine Speed (rpm)\"\n1.234,1500\n");
 });
 std::cout<<"PASS "<<count<<" folder launch, CSV lifecycle, verification trail and reconnect resumption scenarios (API doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'fix5.cpp';src.write_text(stub+methods+cases)
    flags=[] if a.no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
    for windows in (False,True):
        exe=Path(d)/('fix5.exe' if sys.platform=='win32' else 'fix5')
        subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror','-I'+str(root),*flags,*(['-DQ_OS_WIN'] if windows else []),str(src),'-o',str(exe)],check=True)
        print('Windows API doubles' if windows else 'Non-Windows API doubles',flush=True)
        subprocess.run([str(exe)],check=True)