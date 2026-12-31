#!/usr/bin/env python3
"""Exercise the actual folder-opening and CSV finalization methods with API doubles.
Native ShellExecuteW, Qt filesystem/GUI and hardware behavior are not tested here.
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
methods+=''.join(extract(logger,name) for name in ('void EcuLoggerWindow::toggleRecording(', 'void EcuLoggerWindow::appendCsvRow(', 'bool EcuLoggerWindow::stopRecording('))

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
#define emit
struct QString:std::string{
    using std::string::string;
    QString()=default;QString(const std::string&s):std::string(s){}
    bool isEmpty()const{return empty();}
    QString arg(const QString&v)const{auto s=*this;auto p=s.find("%1");if(p!=npos)s.replace(p,2,v);return s;}
    static QString number(double x,char,int n){std::ostringstream s;s<<std::fixed<<std::setprecision(n)<<x;return s.str();}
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
template<class T>struct Vec:std::vector<T>{using std::vector<T>::vector;bool isEmpty()const{return this->empty();}};
struct Conversion{QString units="rpm";int decimals=0;};
struct Parameter{QString name="Engine Speed";Vec<Conversion> conversions{Conversion{}};};
struct Definition{Vec<Parameter> parameters{Parameter{}};};
struct EcuLoggerWindow{
    struct Sample{bool valid=true;double value=1500;};
    bool owned_=true,polling_=true,awaiting_=false,skipCsvCycle_=false;
    int cursor_=0,controls=0,infos=0,warnings=0,csvRows_=0;
    QFile csv_;QTextStream csvStream_;Clock csvClock_;QString datalogDirectory_="/profile/datalogs",statusText_="Reading data";
    Definition def;Vec<int> cycle_{0},units_{0};Vec<Sample> samples_{Sample{}};
    bool recording()const{return csv_.isOpen();}const Definition*definition()const{return &def;}
    void updateControls(){++controls;}void setStatus(const QString&s){statusText_=s;}
    void LOG_I(const QString&,bool,bool){++infos;}void LOG_W(const QString&,bool,bool){++warnings;}
    QString events;
    void logEvent(const QString&s){events+=s;events+="|";}
    void debugLog(const QString&,const QString&){}
    struct DebugLog{bool isOpen()const{return false;}}debugLog_;
    void logCsvVerifyRow(const Definition*,const QString&){}
    bool absoluteTime_=false;
    QString csvName(){return QStringLiteral("fastecu_logger_")+QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")+".csv";}
    QString csvTime(){return QString::number(csvClock_.elapsed()/1000.0,'f',3);}
    QString outputPath_;QString recordingPath(const QString &p){return p;}bool publishRecording(){return true;}
    void saveConsole(const QString&){}
    void toggleRecording();void appendCsvRow();bool stopRecording(bool=false);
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
 std::cout<<"PASS "<<count<<" folder launch and CSV lifecycle scenarios (API doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'fix5.cpp';src.write_text(stub+methods+cases)
    flags=[] if a.no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
    for windows in (False,True):
        exe=Path(d)/('fix5.exe' if sys.platform=='win32' else 'fix5')
        subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,*(['-DQ_OS_WIN'] if windows else []),str(src),'-o',str(exe)],check=True)
        print('Windows API doubles' if windows else 'Non-Windows API doubles',flush=True)
        subprocess.run([str(exe)],check=True)
