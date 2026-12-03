#!/usr/bin/env python3
"""Exercise the actual prewrite save block with document/QSaveFile doubles."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from source_support import decode_source

CPP=r'''
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
using QString=std::string;
using QByteArray=std::string;
#define emit
namespace Qt {enum {CaseInsensitive};}
namespace QIODevice {enum {WriteOnly};}
struct Suffix {std::string b;int compare(const char *v,int)const {std::string x=b;for(char &c:x)if(c>='A'&&c<='Z')c=char(c+32);return x.compare(v);}};
struct PathString : std::string {using std::string::string;PathString()=default;PathString(const std::string&s):std::string(s){}bool isEmpty()const{return empty();}};
#define QString PathString
struct Storage {QString path="image.BIN";std::string bytes="saved original";bool present=true;int failure=0,opens=0,writes=0,commits=0;} disk;
struct QFileInfo {QString path;explicit QFileInfo(QString p):path(p){}bool isFile()const{return disk.present&&path==disk.path;}Suffix suffix()const{auto p=path.find_last_of('.');return {p==std::string::npos?std::string():path.substr(p+1)};}};
struct QSaveFile {QString path;std::string staged;explicit QSaveFile(QString p):path(p){}bool open(int){assert(path==disk.path);++disk.opens;return disk.failure!=1;}
 size_t write(const QByteArray &v){++disk.writes;staged=v;return disk.failure==2?v.size()-1:v.size();}
 bool commit(){++disk.commits;if(disk.failure==3)return false;disk.bytes=staged;return true;}QString errorString()const{return "simulated I/O failure";}};
struct History {bool dirty=false;int records=0,marks=0;std::string bytes;bool modified()const{return dirty;}bool record(const QByteArray &s){++records;bool changed=bytes!=s;bytes=s;return changed;}void markSaved(){++marks;dirty=false;}};
struct Cal {QByteArray FullRomData="corrected data";QString FullFileName="image.BIN";History documentHistory;};
struct ProtocolName:std::string {using std::string::string;std::string toStdString()const{return *this;}};
struct Config {ProtocolName flash_protocol_selected_protocol_name="hitachi";};
namespace rom_checksum_profile {bool knownMethod(const std::string &v){return v=="hitachi";}}
struct MainWindow;
struct QMessageBox {static void warning(MainWindow*,const QString&,const QString&){};};
struct MainWindow {
 Cal cal;Cal* ecuCalDef[1]={&cal};Cal *corrected=&cal;Config cfg;Config *configValues=&cfg;
 int rom_number=0,refreshes=0,errors=0,infos=0;bool refreshedChanged=false;
 QString cmd_type="write";QByteArray fullRomDataTmp="uncorrected data";
 QString tr(const char *s){return s;}
 void LOG_E(const QString&,bool,bool){++errors;}void LOG_I(const QString&,bool,bool){++infos;}
 void refresh_document_views(int index,bool changed){assert(index==0);++refreshes;refreshedChanged=changed;}
 int save_block();
};
'''
CASES=r'''
int main(){int n=0;
 {disk=Storage{};MainWindow w;w.cal.documentHistory.bytes=w.fullRomDataTmp;assert(w.save_block()==1);assert(disk.bytes==w.cal.FullRomData&&disk.commits==1&&w.cal.FullFileName==disk.path);assert(w.fullRomDataTmp==w.cal.FullRomData&&w.cal.documentHistory.marks==1&&w.refreshes==1&&w.refreshedChanged);++n;}
 {disk=Storage{};MainWindow w;w.cal.FullRomData=w.fullRomDataTmp;assert(w.save_block()==1&&disk.opens==0&&w.refreshes==0);++n;}
 {disk=Storage{};MainWindow w;w.cal.FullRomData=w.fullRomDataTmp;w.cal.documentHistory.dirty=true;assert(w.save_block()==1&&disk.bytes==w.fullRomDataTmp&&w.cal.documentHistory.marks==1);++n;}
 for(int fail:{1,2,3}){disk=Storage{};disk.failure=fail;MainWindow w;w.cal.documentHistory.dirty=true;auto previous=disk.bytes;assert(w.save_block()==0&&w.cal.FullRomData==w.fullRomDataTmp&&disk.bytes==previous&&w.cal.documentHistory.dirty&&w.cal.documentHistory.marks==0&&w.refreshes==0&&w.errors==1);++n;}
 for(const char *path:{"","image.hex","missing.bin"}){disk=Storage{};MainWindow w;w.cal.FullFileName=path;if(w.cal.FullFileName=="image.hex")disk.path="image.hex";assert(w.save_block()==0&&disk.opens==0&&w.cal.FullRomData==w.fullRomDataTmp&&w.errors==1);++n;}
 {disk=Storage{};disk.present=false;MainWindow w;assert(w.save_block()==0&&disk.opens==0&&w.cal.FullRomData==w.fullRomDataTmp);++n;}
 {disk=Storage{};MainWindow w;w.cmd_type="test_write";assert(w.save_block()==1&&disk.opens==0);++n;}
 {disk=Storage{};MainWindow w;w.cfg.flash_protocol_selected_protocol_name="other";assert(w.save_block()==1&&disk.opens==0);++n;}
 std::cout<<"PASS "<<n<<" prewrite save/rollback decisions (QSaveFile and document doubles)\n";
}
'''

def run(root, no_sanitizers):
 s=decode_source((root/'mainwindow.cpp').read_bytes())
 a=s.index('                // Hitachi prewrite update v2:')
 b=s.index('\n                }\n            }\n        }',a)+len('\n                }')
 block=s[a:b]
 assert 'QSaveFile file(path);' in block and 'fullRomDataTmp = cal->FullRomData;' in block
 # QString and QByteArray are minimal std::string-derived doubles.
 with tempfile.TemporaryDirectory() as td:
  t=Path(td);src=t/'test.cpp';exe=t/'test.exe';src.write_text(CPP+'\nint MainWindow::save_block(){\n'+block+'\nreturn 1;\n}\n'+CASES)
  flags=[] if no_sanitizers else ['-fsanitize=undefined','-fno-sanitize-recover=all']
  subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,str(src),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)

if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('source_root',type=Path);p.add_argument('--no-sanitizers',action='store_true');a=p.parse_args();run(a.source_root.resolve(),a.no_sanitizers)
