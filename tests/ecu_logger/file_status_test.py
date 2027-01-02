#!/usr/bin/env python3
"""Exercise the actual folder-opening, CSV lifecycle, conversion-trail,
debug-log/RAW-trace lifecycle and auto-reconnect-resumption methods with API
doubles. Native ShellExecuteW, Qt filesystem/GUI and hardware behavior are not
tested here. The RAW -> CSV verification trail runs through the real
convertValue/convertValueAt/logCsvVerifyRow/appendCsvRow code, the debug log
and RAW trace through the real debugLog/logBuildBanner/openDebugLog/traceRow
code with an injectable in-memory DebugLog (the real Qt-free class from
ecu_logger_debuglog.h), and recording resumption after a transport fault is
checked with real CSV open/append operations, not a mocked flag.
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
    'int EcuLoggerWindow::convertValueAt(',
    'void EcuLoggerWindow::logCsvVerifyRow(',
    'QString EcuLoggerWindow::identityText(',
    'void EcuLoggerWindow::attemptReconnect(',
    'void EcuLoggerWindow::debugLog(',
    'void EcuLoggerWindow::logBuildBanner(',
    'void EcuLoggerWindow::openDebugLog(',
    'void EcuLoggerWindow::traceRow(',
    'void EcuLoggerWindow::closeDebugLog(',
    'void EcuLoggerWindow::captureSession(',
    'void EcuLoggerWindow::showStoppedRate(',
    'void EcuLoggerWindow::updateStats('))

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
#include <map>
#include <utility>
#include <cstddef>
#include "ecu_logger_core.h"
#include "ecu_logger_debuglog.h"
#define emit
using namespace ecu_logger;
template<class T>T qMin(T a,T b){return std::min(a,b);}
template<class T>T qMax(T a,T b){return std::max(a,b);}
struct QByteArray:std::string{
    using std::string::string;
    QByteArray(const char*d,int n):std::string(d,n){}
    int size()const{return int(std::string::size());}
    bool isEmpty()const{return empty();}
    QByteArray toHex(char sep=' ') const {
        static const char H[]="0123456789ABCDEF";
        QByteArray out;
        for(int i=0;i<size();++i){if(i)out+=sep;const unsigned char c=static_cast<unsigned char>((*this)[i]);out+=H[c>>4];out+=H[c&15];}
        return out;
    }
    QByteArray toUpper() const {QByteArray out;for(char c:*this)out+=(c>='a'&&c<='z'?static_cast<char>(c-32):c);return out;}
    std::string toStdString()const{return *this;}
    static QByteArray number(double x,char f,int n){std::ostringstream o;if(f=='g')o<<std::defaultfloat;else o<<std::fixed;o<<std::setprecision(n)<<x;const std::string v=o.str();return QByteArray(v.data(),int(v.size()));}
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
    QString arg(double v,int fieldWidth,char f,int precision)const{
        (void)fieldWidth;
        std::ostringstream o;if(f=='g')o<<std::defaultfloat;else o<<std::fixed;
        o<<std::setprecision(precision)<<v;const std::string sv=o.str();
        return arg(QString(sv.data(),int(sv.size())));
    }
    QByteArray toUtf8()const{return QByteArray(begin(),end());}
    static QString fromStdString(const std::string&s){return QString(s);}
    static QString number(double x,char f,int n){std::ostringstream s;if(f=='g')s<<std::defaultfloat;else s<<std::fixed;s<<std::setprecision(n)<<x;return s.str();}
    static QString number(int x){return QString(std::to_string(x));}
    mutable std::wstring wide;
    const wchar_t* utf16()const{wide.assign(begin(),end());return wide.c_str();}
};
// Exact-match overloads: without them a QString+const char* expression is
// ambiguous between these and the std::string operators reached by derived-
// to-base conversion.
inline QString operator+(const QString&a,const QString&b){return QString(std::string(a)+std::string(b));}
inline QString operator+(const QString&a,const char*b){return QString(std::string(a)+std::string(b));}
inline QString operator+(const char*a,const QString&b){return QString(std::string(a)+std::string(b));}
#define QStringLiteral(x) QString(x)
static QString tr(const char *s){return s;}
using qint64=long long;
static constexpr qint64 traceMinFreeBytes=64*1024*1024;
template<class A,class B>using QPair=std::pair<A,B>;
template<class A,class B>std::pair<A,B> qMakePair(A a,B b){return std::make_pair(a,b);}
struct QStringList{std::vector<QString> v;QStringList&operator<<(const QString&s){v.push_back(s);return *this;}
    QString join(const QString&sep)const{QString out;for(size_t i=0;i<v.size();++i){if(i)out+=sep;out+=v[i];}return out;}};
struct QCoreApplication{static QString applicationVersion(){return QStringLiteral("test-version");}};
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
    QString name,content;bool opened=false,openOk=true,flushOk=true,closeOk=true;int flushes=0,closes=0;
    bool shortWrite=false;QFileDevice::FileError err=QFileDevice::NoError;
    void setFileName(const QString&s){name=s;}QString fileName()const{return name;}bool isOpen()const{return opened;}
    bool open(int flags){assert(flags&QIODevice::NewOnly);if(!openOk)return false;opened=true;content.clear();err=QFileDevice::NoError;return true;}
    int write(const QByteArray&d){if(shortWrite)return 0;assert(opened);content+=d;return int(d.size());}
    int write(const char*d,int n){if(shortWrite)return 0;assert(opened);content.append(d,n);return n;}
    bool flush(){assert(opened);++flushes;if(!flushOk)err=QFileDevice::WriteError;return flushOk;}
    void close(){if(!opened)return;++closes;opened=false;err=closeOk?QFileDevice::NoError:QFileDevice::WriteError;}
    QFileDevice::FileError error()const{return err;}QString errorString()const{return "file error";}
};
struct QFileInfo{QString p;QFileInfo(const QString&v):p(v){}QFileInfo(const QFile&f):p(f.fileName()){}
    QString absolutePath()const{return p;}bool isDir()const{return existing.count(p)!=0;}};
struct QStorageInfo{static qint64 freeBytes;QStorageInfo(const QString&){}qint64 bytesAvailable()const{return freeBytes;}};
qint64 QStorageInfo::freeBytes=1024*1024*1024;
struct QTextStream{
    enum Status{Ok,WriteFailed};QFile*device=nullptr;Status st=Ok;bool flushOk=true;int flushes=0;
    void setDevice(QFile *v){device=v;}void resetStatus(){st=Ok;}Status status()const{return st;}
    void flush(){assert(device&&device->opened);++flushes;if(!flushOk)st=WriteFailed;}
    QTextStream&operator<<(const QString&s){assert(device&&device->opened);device->content+=s;return *this;}
};
struct QDateTime{static int n;static QDateTime currentDateTime(){return {};}QString toString(const char*)const{return "test_"+std::to_string(++n);}};int QDateTime::n=0;
struct Clock{void start(){}bool isValid()const{return false;}qint64 restart(){return 0;}int elapsed()const{return 1234;}};
struct QMessageBox{static int warnings;static void warning(void*,const QString&,const QString&){++warnings;}};int QMessageBox::warnings=0;
static QString csvQuoted(const QString&s){return "\""+s+"\"";}
static QString displayNumber(double x,int n){return QString::number(x,'f',n);}
static QByteArray array(const std::vector<std::uint8_t>&v){return v.empty()?QByteArray():QByteArray(reinterpret_cast<const char*>(v.data()),static_cast<int>(v.size()));}
template<class T>struct Vec:std::vector<T>{using std::vector<T>::vector;int size()const{return int(std::vector<T>::size());}bool isEmpty()const{return this->empty();}T value(int i)const{return i>=0&&i<int(this->size())?(*this)[i]:T();}};
struct Conversion{QString units="rpm";int decimals=0;QString expression;Storage type;Vec<std::pair<int,int>> inputs;};
struct Parameter{QString id,name="Engine Speed";int pid=-1,bit=-1;bool calculated=false;Vec<Conversion> conversions{Conversion{}};};
struct Definition{bool tcu=false;QString id,source;Vec<Parameter> parameters{Parameter{}};bool subuds=false;};
struct Serial{
    bool releaseOk=true,portOpen=false,busy=false;int releases=0;
    bool release_serial_port_checked(){++releases;return releaseOk;}
    bool is_serial_port_open(){return portOpen;}
    bool get_is_comm_busy(){return busy;}
};
struct IdLabel{QString text;void setText(const QString&s){text=s;}};
// In-memory DebugLog backend: the real Qt-free DebugLog class over map-based
// Ops, so rotation/rename/remove failures are injectable without a filesystem.
static std::map<std::string,std::string> memFiles;
static bool memSinkFailWrite=false,memRenameFail=false;
struct MemSink:DebugLogSink{
    std::string path;
    bool open(const std::string&p,bool){path=p;memFiles[p].clear();return true;}
    bool write(const std::string&l){if(memSinkFailWrite)return false;memFiles[path]+=l+"\n";return true;}
    bool close(){return true;}
};
static DebugLog::Ops debugLogQtOps(){
    DebugLog::Ops ops;
    ops.createSink=[] { return static_cast<DebugLogSink*>(new MemSink()); };
    ops.rename=[](const std::string&from,const std::string&to){
        auto it=memFiles.find(from);if(it==memFiles.end())return 1;if(memRenameFail)return -1;
        memFiles[to]=it->second;memFiles.erase(it);return 0;};
    ops.remove=[](const std::string&p){return memFiles.erase(p)>0;};
    return ops;
}
struct EcuLoggerWindow{
    struct Sample{bool valid=true;double value=1500;};
    bool owned_=true,polling_=true,awaiting_=false,skipCsvCycle_=false;
    bool busy_=false,fault_=false,stopRequested_=false,closing_=false,connected_=false;
    int cursor_=0,controls=0,infos=0,warnings=0,csvRows_=0;
    QString xml_,transport_;bool debugLogEnabled_=true;
    bool ringFailedReported_=false;std::size_t ringDroppedReported_=0;
    bool pendingVerify_=false,bannerBuilding_=false;
    int cycles_=0,errors_=0,reqs_=0,slowCycles_=0;qint64 statsCycleNs_=0;Clock statsClock_;
    int debugCycles_=0;Clock debugStatsClock_;void showStoppedRate();
    Vec<int> traceOrder_,wire_{0};
    struct Session{bool saving()const{return false;}bool failed()const{return false;}
        bool append(const QByteArray&,QByteArray*time){*time=QByteArray("45.678");return true;}}session_;
    IdLabel saveSessionObj_,metricsObj_;IdLabel*saveSession_=nullptr;IdLabel*metrics_=nullptr;
    unsigned revision_=0;
    int autoReconnectAttempts_=0,autoReconnectMax_=3,schedules_=0,opens_=0;
    bool reconnectPending_=false,reconnectStabilizing_=false,recordingBeforeFault_=false;
    int reconnectStableCycles_=0;
    bool openOk_=true;
    bool stopStream(){return true;}
    bool tcuOffline_=false;
    QString tcuId_,reconnectTcuId_,port_,ecuId_,calId_,cvn_,vin_,reconnectEcuId_,reconnectCalId_,reconnectCvn_,reconnectVin_;
    std::function<QString()> acquireGuard_;
    Serial serialObj_;Serial*serial_=nullptr;
    IdLabel identityLabelObj_;IdLabel*identityLabel_=nullptr;
    QFile csv_;QTextStream csvStream_;Clock csvClock_;QString datalogDirectory_="/profile/datalogs",statusText_="Reading data";
    Definition def;Vec<int> cycle_{0},units_{0};Vec<Sample> samples_{Sample{}};Vec<Bytes> verifyRaw_;
    EcuLoggerWindow(){serial_=&serialObj_;identityLabel_=&identityLabelObj_;
        saveSession_=&saveSessionObj_;metrics_=&metricsObj_;}
    bool recording()const{return csv_.isOpen();}const Definition*definition()const{return &def;}
    void updateControls(){++controls;}void setStatus(const QString&s){statusText_=s;}
    void LOG_I(const QString&,bool,bool){++infos;}void LOG_W(const QString&,bool,bool){++warnings;}
    QString events;
    void logEvent(const QString&s){events+=s;events+="|";}
    // Ring text: every in-memory ring file content, joined in path order.
    QString debugLines()const{QString out;for(const auto&kv:memFiles)out+=kv.second;return out;}
    QString definitionXmlSha()const{return QStringLiteral("stub-sha");}
    void startPolling(){polling_=true;}
    void scheduleReconnect(){++schedules_;}
    bool openAndInitialize(QString&error){++opens_;error.clear();if(openOk_){owned_=true;connected_=true;fault_=false;}return openOk_;}
    bool absoluteTime_=false;
    QString csvName(){return QStringLiteral("fastecu_logger_")+QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")+".csv";}
    QString csvTime(){return QString::number(csvClock_.elapsed()/1000.0,'f',3);}
    QString outputPath_;QString recordingPath(const QString&p){return p;}bool publishRecording(){return true;}
    void saveConsole(const QString&){}
    QString identityText()const;
    void beginConsoleSession(){}void beginConsoleRecording(){}
    int sessionCycle_=42;
    DebugLog debugLog_;QFile trace_;
    void toggleRecording();void appendCsvRow(const QString&time);bool stopRecording(bool=false);
    int convertValue(int row,const Bytes&response,double&value,QString&error)const;
    int convertValueAt(int row,int unit,const Bytes&response,double&value,QString&error)const;
    void logCsvVerifyRow(const Definition*d,const QString&time);
    void attemptReconnect();
    void disconnectEcu(){owned_=false;connected_=false;fault_=false;polling_=false;reconnectPending_=false;reconnectStabilizing_=false;}
    void debugLog(const QString&category,const QString&message);
    void logBuildBanner();void openDebugLog();void traceRow(const QString&time);
    void closeDebugLog();void captureSession(const QString&csvStamp);void updateStats(bool cycle);
};
'''
cases=r'''
static int countOcc(const QString&hay,const QString&needle){size_t n=0,pos=0;while((pos=hay.find(needle,pos))!=std::string::npos){++n;pos+=needle.size();}return int(n);}
int main(){
 int count=0;
 auto test=[&](const char*name,std::function<void()>f){shellCalls=desktopCalls=0;launchOk=dirOk=true;openedPath.clear();existing.clear();QMessageBox::warnings=0;
  memFiles.clear();memSinkFailWrite=false;memRenameFail=false;QStorageInfo::freeBytes=1024*1024*1024;
  f();++count;std::cout<<name<<" PASS\n";};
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
 test("End file log reports exact saved path and preserves polling",[]{EcuLoggerWindow w;w.toggleRecording();auto p=w.csv_.fileName();assert(w.recording()&&w.statusText_=="Recording: "+p);w.appendCsvRow(w.csvTime());auto content=w.csv_.content;w.awaiting_=true;w.toggleRecording();assert(!w.recording()&&w.csvStream_.device==nullptr&&w.csv_.closes==1&&w.events=="Start write log file|End write log file|Save log file: "+p+"|"&&w.statusText_=="Saved to file: "+p&&w.polling_&&w.owned_&&w.awaiting_&&w.samples_[0].value==1500&&w.csv_.content==content&&w.infos==1&&w.warnings==0);assert(content=="Time (s),\"Engine Speed (rpm)\"\n1.234,1500\n");});
 test("Stream flush failure must not report Saved",[]{EcuLoggerWindow w;w.toggleRecording();w.csvStream_.flushOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.statusText_.find("CSV save failed:")==0&&w.warnings==1&&QMessageBox::warnings==1&&w.infos==0);});
 test("File flush failure must not report Saved",[]{EcuLoggerWindow w;w.toggleRecording();w.csv_.flushOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.statusText_.find("CSV save failed:")==0&&w.warnings==1&&QMessageBox::warnings==1&&w.infos==0);});
 test("Close error must not report Saved",[]{EcuLoggerWindow w;w.toggleRecording();w.csv_.closeOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.statusText_.find("CSV save failed:")==0&&w.warnings==1&&w.infos==0);});
 test("Header failure stops CSV but not acquisition",[]{EcuLoggerWindow w;w.csvStream_.flushOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.events.find("Save log file:")==std::string::npos&&w.statusText_=="Cannot write CSV header."&&QMessageBox::warnings==1&&w.infos==0);});
 test("CSV open failure has no success status",[]{EcuLoggerWindow w;w.csv_.openOk=false;w.toggleRecording();assert(!w.recording()&&w.polling_&&w.statusText_.find("Cannot open CSV:")==0&&QMessageBox::warnings==1&&w.infos==0);});
 test("Row failure closes file and retains polling",[]{EcuLoggerWindow w;w.toggleRecording();w.csv_.flushOk=false;w.appendCsvRow(w.csvTime());assert(!w.recording()&&w.polling_&&w.events.find("Save log file:")==std::string::npos&&w.statusText_.find("CSV write failed.")==0&&w.warnings==1&&w.infos==0);});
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
  w.samples_[0].value=value;w.toggleRecording();w.appendCsvRow(w.csvTime());
  assert(w.csv_.content.find("1.234,0.990")!=std::string::npos);
 });
 test("RAW conversion reaches the CSV and the verification line",[]{
  EcuLoggerWindow w;assert(w.debugLog_.open("/log/raw.log",1024*1024,1,debugLogQtOps()));
  w.trace_.setFileName("/log/raw.trace");assert(w.trace_.open(QIODevice::WriteOnly|QIODevice::NewOnly));
  w.def.id="SSM";w.def.source="/defs/test.xml";
  w.def.parameters[0].id="RPM";w.def.parameters[0].pid=0x0c;w.def.parameters[0].bit=-1;
  w.def.parameters[0].conversions[0].expression="(x)/4";
  w.def.parameters[0].conversions[0].type.width=2;
  w.toggleRecording();
  assert(w.debugLines().find("start: ")!=std::string::npos&&w.debugLines().find("/defs/test.xml")!=std::string::npos&&w.debugLines().find("stub-sha")!=std::string::npos);
  const Bytes response={0xe8,0x03,0xe8};
  double value=0;QString error;
  assert(w.convertValue(0,response,value,error)==1&&value==250);
  w.samples_[0].valid=true;w.samples_[0].value=value;
  w.verifyRaw_.resize(1);w.verifyRaw_[0]=response;
  w.appendCsvRow(w.csvTime());
  assert(w.csvRows_==1&&w.csv_.content=="Time (s),\"Engine Speed (rpm)\"\n1.234,250\n");
  assert(w.debugLines().find("session_cycle=42")!=std::string::npos);
  assert(w.debugLines().find("row 1 t=1.234 | RPM raw=E8 03 E8 expr=(x)/4 units=rpm =250")!=std::string::npos);
 });
 test("Verification trail walks hidden calculated dependencies",[]{
  EcuLoggerWindow w;assert(w.debugLog_.open("/log/walk.log",1024*1024,1,debugLogQtOps()));
  w.def.parameters.resize(3);
  w.def.parameters[0].id="PWR";w.def.parameters[0].name="Power";w.def.parameters[0].calculated=true;
  w.def.parameters[0].conversions[0].inputs={{1,0},{2,0}};
  w.def.parameters[1].id="RPM";w.def.parameters[1].bit=-1;w.def.parameters[1].conversions[0].expression="(x)/4";w.def.parameters[1].conversions[0].type.width=2;
  w.def.parameters[2].id="MAP";w.def.parameters[2].bit=3;
  w.cycle_={0};w.units_={0};w.csvRows_=1;
  w.samples_.resize(3);w.verifyRaw_.resize(3);
  w.samples_[0].valid=true;w.samples_[0].value=62.5;
  w.samples_[1].valid=true;w.samples_[1].value=250;w.verifyRaw_[1]={0xe8,0x03,0xe8};
  w.samples_[2].valid=false;
  w.logCsvVerifyRow(&w.def,"0.000");
  const QString line=w.debugLines();
  assert(line.find("row 1 t=0.000 | PWR calc units=rpm =62.5")!=std::string::npos);
  assert(line.find("dep=RPM raw=E8 03 E8 expr=(x)/4 units=rpm =250")!=std::string::npos);
  assert(line.find("dep=MAP raw= bit=3 units=rpm =--")!=std::string::npos);
 });
 // Review P1-9: recording resumption after a transport fault is verified with
 // actual CSV operations (the file stays open and keeps growing, or a new file
 // is opened), not with a mocked recording flag.
 test("Auto-reconnect resumes recording in the same CSV file",[]{
  EcuLoggerWindow w;w.acquireGuard_=[](){return QString();};
  w.toggleRecording();w.appendCsvRow(w.csvTime());
  assert(w.recording()&&w.csvRows_==1);
  const size_t before=w.csv_.content.size();const QString file=w.csv_.fileName();
  // The pollOne transport-fault path captures the recording state, stops
  // polling and leaves the CSV open.
  w.recordingBeforeFault_=true;w.polling_=false;w.fault_=true;w.reconnectPending_=true;
  w.attemptReconnect();
  assert(w.recording()&&w.csv_.isOpen()&&w.csv_.fileName()==file&&!w.recordingBeforeFault_&&!w.fault_&&w.autoReconnectAttempts_==1&&w.opens_==1&&w.serial_->releases==1&&w.polling_);
  w.appendCsvRow(w.csvTime());
  assert(w.csvRows_==2&&w.csv_.content.size()>before&&w.csv_.content.find(",1500\n",before)!=std::string::npos);
 });
 test("Auto-reconnect reopens CSV when the fault closed it",[]{
  EcuLoggerWindow w;w.acquireGuard_=[](){return QString();};
  w.toggleRecording();w.appendCsvRow(w.csvTime());
  const QString file=w.csv_.fileName();
  w.recordingBeforeFault_=true;w.polling_=false;w.fault_=true;w.reconnectPending_=true;
  w.stopRecording(true);
  assert(!w.recording());
  w.attemptReconnect();
  assert(w.recording()&&w.csv_.fileName()!=file&&w.csvRows_==0&&w.statusText_.find("Recording: ")==0&&!w.recordingBeforeFault_);
  w.appendCsvRow(w.csvTime());
  assert(w.csvRows_==1&&w.csv_.content=="Time (s),\"Engine Speed (rpm)\"\n1.234,1500\n");
 });
 // Review R10: a calculated dependency references the (row, unit) pair, which
 // can differ from the unit displayed for that channel. The trail recomputes
 // the referenced value from the stored RAW response instead of reusing the
 // displayed sample, and the same pair is never walked twice.
 test("Verification trail recomputes a dependency with its own unit (R10)",[]{
  EcuLoggerWindow w;assert(w.debugLog_.open("/log/r10.log",1024*1024,1,debugLogQtOps()));
  w.def.parameters.resize(3);
  w.def.parameters[0].id="PWR";w.def.parameters[0].calculated=true;
  w.def.parameters[0].conversions[0].inputs={{1,1}};
  w.def.parameters[1].id="RPM";w.def.parameters[1].bit=-1;
  w.def.parameters[1].conversions.resize(2);
  w.def.parameters[1].conversions[0].expression="(x)/4";w.def.parameters[1].conversions[0].type.width=2;w.def.parameters[1].conversions[0].units="rpm";
  w.def.parameters[1].conversions[1].expression="(x)/2";w.def.parameters[1].conversions[1].type.width=2;w.def.parameters[1].conversions[1].units="pct";
  w.def.parameters[2].id="PWR2";w.def.parameters[2].calculated=true;
  w.def.parameters[2].conversions[0].inputs={{1,1}};
  w.cycle_={0,1,2};w.units_={0,0,0};w.csvRows_=1;
  w.samples_.resize(3);w.verifyRaw_.resize(3);
  w.samples_[0].valid=true;w.samples_[0].value=125;
  w.samples_[1].valid=true;w.samples_[1].value=250;w.verifyRaw_[1]={0xe8,0x03,0xe8};
  w.samples_[2].valid=true;w.samples_[2].value=126;
  w.logCsvVerifyRow(&w.def,"0.000");
  const QString line=w.debugLines();
  // The displayed RPM row keeps its own unit value...
  assert(line.find("| RPM raw=E8 03 E8 expr=(x)/4 units=rpm =250")!=std::string::npos);
  // ...while the dependency is recomputed with the referenced unit (1000/2).
  assert(line.find("dep=RPM raw=E8 03 E8 expr=(x)/2 units=pct =500")!=std::string::npos);
  // Both calculated channels reference the same pair: walked exactly once.
  assert(countOcc(line,"dep=RPM")==1);
 });
 // Review R13: the ring log and the RAW trace are independent files with
 // independent failure handling; ring data loss must be reported once.
 test("Ring write failure notifies once and never stops the RAW trace (R13)",[]{
  EcuLoggerWindow w;
  assert(w.debugLog_.open("/log/r13a.log",1024*1024,1,debugLogQtOps()));
  w.trace_.setFileName("/log/r13a.trace");assert(w.trace_.open(QIODevice::WriteOnly|QIODevice::NewOnly));
  memSinkFailWrite=true;
  w.debugLog("poll","first");
  assert(w.debugLog_.failed()&&w.trace_.isOpen()&&w.trace_.content.find("poll: first")!=std::string::npos);
  assert(w.events.find("Debug log write failed.")!=std::string::npos);
  w.debugLog("poll","second");
  // The notice is latched (exactly once), the failing ring keeps neither
  // record, and the independent trace has both.
  assert(countOcc(w.events,"Debug log write failed.")==1);
  assert(w.debugLog_.isOpen()&&w.debugLines().find("poll: second")==std::string::npos);
  assert(w.trace_.content.find("poll: second")!=std::string::npos);
 });
 test("Failed ring rotation drops the record, notifies once and leaves the trace running (R13)",[]{
  EcuLoggerWindow w;
  assert(w.debugLog_.open("/log/r13b.log",16,2,debugLogQtOps()));
  w.trace_.setFileName("/log/r13b.trace");assert(w.trace_.open(QIODevice::WriteOnly|QIODevice::NewOnly));
  memRenameFail=true;
  // The first record exceeds the tiny cap: rotation fails, the record is
  // dropped, both latches notify once and the ring closes itself.
  w.debugLog("poll","oversize-record-that-exceeds-the-cap");
  assert(w.debugLog_.failed()&&!w.debugLog_.isOpen()&&w.debugLog_.dropped()==1&&w.debugLog_.rotations()==0);
  assert(w.events.find("Debug log write failed.")!=std::string::npos);
  assert(w.events.find("1 record(s) dropped")!=std::string::npos);
  assert(w.trace_.isOpen()&&w.trace_.content.find("poll: oversize-record")!=std::string::npos);
  // Later records: the closed ring is left alone, the trace keeps writing.
  w.debugLog("poll","later");
  assert(w.debugLog_.dropped()==1&&w.trace_.content.find("poll: later")!=std::string::npos);
  assert(countOcc(w.events,"1 record(s) dropped")==1);
 });
 test("Ring rotation re-emits the banner with the session identity (tail)",[]{
  EcuLoggerWindow w;w.def.source="/defs/rot.xml";
  assert(w.debugLog_.open("/log/rot.log",900,2,debugLogQtOps()));
  for(int i=0;i<60;++i)w.debugLog("poll",QString("line-%1").arg(i));
  assert(w.debugLog_.rotations()>=1);
  const QString fresh=QString::fromStdString(memFiles["/log/rot.log"]);
  const QString moved=QString::fromStdString(memFiles["/log/rot.log.1"]);
  assert(fresh.find("Session: /log/rot.log")!=std::string::npos);
  assert(fresh.find("XML: /defs/rot.xml")!=std::string::npos);
  assert(fresh.find("Git commit: unavailable")!=std::string::npos);
  assert(fresh.find("definition XML SHA-256: stub-sha")!=std::string::npos);
  assert(moved.find("poll: line-")!=std::string::npos);
 });
 test("Trace failure closes only the trace and keeps the ring (R13)",[]{
  EcuLoggerWindow w;
  assert(w.debugLog_.open("/log/r13d.log",1024*1024,1,debugLogQtOps()));
  w.trace_.setFileName("/log/r13d.trace");assert(w.trace_.open(QIODevice::WriteOnly|QIODevice::NewOnly));
  w.trace_.shortWrite=true;
  w.debugLog("poll","x");
  assert(!w.trace_.isOpen()&&w.events.find("Debug trace write failed.")!=std::string::npos);
  assert(w.debugLog_.isOpen()&&w.debugLines().find("poll: x")!=std::string::npos);
  // The ring keeps accepting records after the trace gave up.
  w.debugLog("poll","y");
  assert(w.debugLog_.isOpen()&&w.debugLines().find("poll: y")!=std::string::npos);
 });
 test("Closed ring and trace swallow log calls without side effects",[]{
  EcuLoggerWindow w;
  w.debugLog("poll","ignored");
  assert(w.events.empty()&&memFiles.empty());
 });
 // Review R14: the RAW trace keeps a 64 MiB disk reserve for the CSV.
 test("Low free space blocks the RAW trace at open; ring unaffected (R14)",[]{
  EcuLoggerWindow w;
  QStorageInfo::freeBytes=10*1024*1024;
  w.openDebugLog();
  assert(w.debugLog_.isOpen()&&!w.trace_.isOpen());
  assert(w.events.find("RAW trace not started: less than 64 MiB free")!=std::string::npos);
  assert(w.debugLines().find("Session: ")!=std::string::npos);
 });
 test("Open debug log arms the detailed anchor; the first CSV row fires it (S02/R09/R14)",[]{
  EcuLoggerWindow w;
  w.toggleRecording();
  // Stale values from a cycle before the trace opened - the anchor must not
  // use them (review S02).
  w.samples_[0].valid=true;w.samples_[0].value=999;
  w.verifyRaw_.resize(1);w.verifyRaw_[0]={0x00};
  w.openDebugLog();
  assert(w.debugLog_.isOpen()&&w.trace_.isOpen()&&w.trace_.fileName().find(".trace")!=std::string::npos);
  assert(w.events.find("Debug log: ")!=std::string::npos);
  // Review S02: no detailed record at open time - no RAW of the current cycle
  // exists yet, and emitting one would capture empty RAW and stale samples.
  assert(w.debugLines().find("session_cycle=")==std::string::npos);
  // The cycle captured after the trace opened carries fresh RAW and value.
  // (openDebugLog cleared the previous capture.)
  w.verifyRaw_.resize(1);w.verifyRaw_[0]={0x41,0xc,0x1f,0x40};
  w.samples_[0].value=1500;
  // The first CSV row written after the trace opened carries the anchor.
  w.appendCsvRow(w.csvTime());
  assert(w.debugLines().find("session_cycle=42")!=std::string::npos);
  assert(w.debugLines().find("row 1 t=1.234")!=std::string::npos);
  assert(w.debugLines().find("raw=41 0C 1F 40")!=std::string::npos);
  assert(w.debugLines().find("=1500")!=std::string::npos);
  assert(w.debugLines().find("=999")==std::string::npos);
  // It fires exactly once per trace.
  w.appendCsvRow(w.csvTime());
  assert(countOcc(w.debugLines(),"session_cycle=")==1);
 });
 // Review S03: the ring log and the RAW trace close independently.
 test("closeDebugLog closes a trace-only capture, a ring and a no-op (S03)",[]{
  EcuLoggerWindow w;
  // A ring whose rotation failed closed itself; the healthy trace kept going.
  assert(w.debugLog_.open("/log/s03a.log",16,2,debugLogQtOps()));
  w.trace_.setFileName("/log/s03a.trace");assert(w.trace_.open(QIODevice::WriteOnly|QIODevice::NewOnly));
  memRenameFail=true;
  w.debugLog("poll","record-that-fills-the-tiny-ring");
  assert(!w.debugLog_.isOpen()&&w.trace_.isOpen());
  memRenameFail=false;
  w.closeDebugLog();
  assert(!w.trace_.isOpen()&&!w.debugLog_.isOpen());
  // Ring-only state closes normally.
  assert(w.debugLog_.open("/log/s03b.log",1024*1024,1,debugLogQtOps()));
  w.closeDebugLog();
  assert(!w.debugLog_.isOpen()&&w.debugLines().find("Debug capture stopped.")!=std::string::npos);
  // Both closed: a no-op without events.
  const size_t ev=w.events.size();
  w.closeDebugLog();
  assert(w.events.size()==ev);
 });
 // Review S05: the rotation banner must never recurse into its own emission.
 test("The rotation banner cannot recurse into itself (S05)",[]{
  EcuLoggerWindow w;w.def.source="/defs/s05.xml";
  // A cap smaller than any banner line: every banner write would trigger
  // another rotation. The re-entrancy guard bounds the chain; the loop ends.
  assert(w.debugLog_.open("/log/s05.log",40,2,debugLogQtOps()));
  w.debugLog("poll",QString(200,'x'));
  assert(w.debugLog_.rotations()>=1&&w.debugLog_.rotations()<20);
  assert(w.debugLog_.isOpen());
  w.debugLog("poll","after");
  assert(w.debugLog_.isOpen());
 });
 test("Mid-cycle trace survives ring loss and anchors the first complete row",[]{
  EcuLoggerWindow w;w.toggleRecording();w.openDebugLog();
  w.debugLog_.close();
  w.wire_={0,1};w.verifyRaw_.resize(2);w.verifyRaw_[1]={0x12};
  w.appendCsvRow(w.csvTime());
  assert(w.csvRows_==1&&w.pendingVerify_&&w.trace_.content.find("session_cycle=")==std::string::npos);
  w.openDebugLog();
  assert(w.trace_.isOpen()&&!w.debugLog_.isOpen()&&w.verifyRaw_.size()==2);
  w.verifyRaw_[0]={0x41,0xc,0x1f,0x40};w.samples_[0].valid=true;
  w.appendCsvRow(w.csvTime());
  assert(!w.pendingVerify_&&w.trace_.content.find("raw=41 0C 1F 40")!=std::string::npos);
  const auto saved=w.trace_.content;
  w.appendCsvRow(w.csvTime());assert(w.csvRows_==3&&saved==w.trace_.content);
 });
 // Review S07: the cycle number stays primary; both stamps when they differ;
 // cycles without a CSV row are marked.
 test("Trace rows carry both stamps when they differ and mark skipped rows (S07/R09)",[]{
  EcuLoggerWindow w;
  assert(w.debugLog_.open("/log/s07.log",1024*1024,1,debugLogQtOps()));
  w.trace_.setFileName("/log/s07.trace");assert(w.trace_.open(QIODevice::WriteOnly|QIODevice::NewOnly));
  w.traceOrder_={0};w.verifyRaw_.resize(1);w.verifyRaw_[0]={0x41,0xc,0x1f,0x40};
  w.cycle_={0};w.units_={0};w.samples_[0].valid=true;w.samples_[0].value=1500;
  // Recording: CSV stamp 1.234 vs session clock 45.678 -> both stamps.
  w.toggleRecording();
  w.sessionCycle_=0;
  w.captureSession("1.234");
  assert(w.trace_.content.find("row 1 t=1.234 st=45.678 ")!=std::string::npos);
  // A cycle whose CSV row was skipped is marked.
  w.skipCsvCycle_=true;w.sessionCycle_=1;
  w.captureSession("1.244");
  assert(w.trace_.content.find("row 2 t=1.244 st=45.678 nocsv ")!=std::string::npos);
  // Without a recording the session clock stamps the row alone.
  w.toggleRecording();
  w.skipCsvCycle_=false;w.sessionCycle_=2;
  w.captureSession(QString());
  assert(w.trace_.content.find("row 3 t=45.678 ")!=std::string::npos);
 });
 // Review S08: ms/cycle is the accumulated duration of completed cycles.
 test("ms/cycle uses the accumulated duration of completed cycles (S08)",[]{
  EcuLoggerWindow w;
  // updateStats(true) counts the cycle it completes: seeded with 1 completed
  // cycle of 3 ms total, this call makes it 2 cycles over 3 ms.
  w.cycles_=1;w.reqs_=5;w.errors_=1;w.slowCycles_=0;w.statsCycleNs_=3000000;
  w.updateStats(true);
  // 5 requests over the 1234 ms stub window -> 4.1 Hz; 3 ms of cycle time
  // over 2 cycles -> 1.5 ms/cycle (not the 617 ms the window length would
  // suggest after a mid-window reset).
  assert(w.metrics_->text=="4.1 Hz | 1.5 ms/cycle | Errors: 1");
  w.showStoppedRate();
  assert(w.metrics_->text=="0.0 Hz | -- ms/cycle | Errors: 1");
  assert(w.cycles_==0&&w.reqs_==0&&w.statsCycleNs_==0);
 });
 test("Trace disk check runs every 64 rows, not every row (R14)",[]{
  EcuLoggerWindow w;
  w.trace_.setFileName("/log/tr.trace");assert(w.trace_.open(QIODevice::WriteOnly|QIODevice::NewOnly));
  w.traceOrder_={0};w.wire_={0};w.verifyRaw_.resize(1);w.verifyRaw_[0]={0x41,0xc,0x1f,0x40};
  QStorageInfo::freeBytes=1024*1024*1024;
  w.sessionCycle_=1;w.traceRow("0.001");
  assert(w.trace_.isOpen()&&w.trace_.content.find("row 1 t=0.001")!=std::string::npos);
  // The reserve drops below 64 MiB: rows that are not a multiple of 64 keep
  // running, the 64th row performs the check and stops the trace.
  QStorageInfo::freeBytes=10*1024*1024;
  w.sessionCycle_=2;w.traceRow("0.002");
  assert(w.trace_.isOpen());
  w.sessionCycle_=64;w.traceRow("0.064");
  assert(!w.trace_.isOpen()&&w.events.find("RAW trace stopped to reserve disk space for CSV. Less than 64 MiB free.")!=std::string::npos);
 });
 std::cout<<"PASS "<<count<<" folder launch, CSV lifecycle, verification trail, debug log/RAW trace lifecycle and reconnect resumption scenarios (API doubles)\n";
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