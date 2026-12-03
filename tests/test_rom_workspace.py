#!/usr/bin/env python3
"""Compile selected production workspace functions against deterministic Qt/I/O doubles.
Not a native Qt GUI, filesystem, or checksum algorithm test.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
main = (root / 'mainwindow.cpp').read_text()
actions = (root / 'file_actions.cpp').read_text()
menu = (root / 'menu_actions.cpp').read_text()

def function(source, signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start)+2]

stub = r'''
#pragma once
#include <string>
#include <algorithm>
#include <cstdint>
using qint64=std::int64_t;using quint64=std::uint64_t;
template<class T>T qMin(T a,T b){return std::min(a,b);}
template<class T>T qMax(T a,T b){return std::max(a,b);}
struct QByteArray{
    std::string s; QByteArray()=default;QByteArray(const char*p):s(p){}
    qint64 size()const{return qint64(s.size());}char at(qint64 i)const{return s.at(i);}
    QByteArray mid(qint64 p,qint64 n)const{QByteArray b;b.s=s.substr(p,n);return b;}
    void replace(qint64 p,qint64 n,const QByteArray &v){s.replace(p,n,v.s);}
    bool operator==(const QByteArray&b)const{return s==b.s;}
    bool operator!=(const QByteArray&b)const{return !(*this==b);}
};
'''
program = r'''
#include "rom_document_history.h"
#include <cassert>
#include <iostream>
#include <map>
#include <limits>
#include <stdexcept>
namespace Qt {enum CaseSensitivity{CaseInsensitive,CaseSensitive};}
struct QStringList;
struct QString:std::string {
    using std::string::string;
    QString()=default; QString(const std::string &s):std::string(s){}
    bool isEmpty()const{return empty();}
    QString trimmed()const{auto a=find_first_not_of(" \t"),b=find_last_not_of(" \t");return a==npos?QString():QString(substr(a,b-a+1));}
    bool startsWith(const QString &s)const{return compare(0,s.size(),s)==0;}
    bool endsWith(const QString &s,Qt::CaseSensitivity c)const{
        if(size()<s.size())return false;
        auto a=substr(size()-s.size()),b=std::string(s);
        if(c==Qt::CaseInsensitive){for(auto &x:a)x=char(std::tolower(static_cast<unsigned char>(x)));for(auto &x:b)x=char(std::tolower(static_cast<unsigned char>(x)));}return a==b;
    }
    QString arg(const QString &s)const{QString v=*this;auto p=v.find("%1");if(p!=npos)v.replace(p,2,s);return v;}
    quint64 toULongLong(bool *ok=nullptr,int base=10)const{try{size_t n=0;if(empty()||front()=='-')throw std::invalid_argument("bad");auto v=std::stoull(*this,&n,base);if(n!=size())throw std::invalid_argument("bad");if(ok)*ok=true;return v;}catch(...){if(ok)*ok=false;return 0;}}
    unsigned toUInt()const{return unsigned(toULongLong());}
    QStringList split(char c)const;
};
struct QStringList:std::vector<QString>{using std::vector<QString>::vector;QString value(int i)const{return i>=0&&size_t(i)<size()?at(i):QString();}};
QStringList QString::split(char c)const{QStringList out;size_t p=0;while(true){auto n=find(c,p);out.push_back(substr(p,n-p));if(n==npos)return out;p=n+1;}}
struct QFileInfo{QString p;explicit QFileInfo(QString s):p(s){} QString canonicalFilePath()const{return p=="/alias.bin"?QString("/a.bin"):p;}QString absoluteFilePath()const{return p;}QString fileName()const{return p.substr(p.find_last_of('/')+1);}};
struct QDir{QString p;explicit QDir(QString s):p(s){}QString filePath(const QString& s)const{return p+"/"+s;}static QString cleanPath(QString p){return p;}};
template<class T>struct QScopedValueRollback{T&v;T old;QScopedValueRollback(T&v,T next):v(v),old(v){v=next;}~QScopedValueRollback(){v=old;}};
struct QFileDialog{static QString next;static QString getSaveFileName(void*,QString,QString,QString){return next;}};QString QFileDialog::next;
struct QMessageBox{enum StandardButton{Save=1,Cancel=2,Discard=4};static StandardButton choice;static int warnings;static StandardButton question(void*,QString,QString,int,StandardButton){return choice;}static void warning(void*,QString,QString){++warnings;}};
QMessageBox::StandardButton QMessageBox::choice=QMessageBox::Cancel;int QMessageBox::warnings=0;
struct QIODevice{enum{WriteOnly};};
struct QSaveFile{static int fail;static std::map<QString,QByteArray> files;QString path;QByteArray pending;explicit QSaveFile(QString p):path(p){}bool open(int){return fail!=1;}qint64 write(QByteArray data){pending=data;return fail==2?-1:data.size();}bool commit(){if(fail==3)return false;files[path]=pending;return true;}QString errorString(){return "I/O failure";}};
int QSaveFile::fail=0;std::map<QString,QByteArray> QSaveFile::files;
struct FileActions{
    enum{FlashMethod=0};
    struct EcuCalDefStructure{
        QByteArray FullRomData;RomDocumentHistory documentHistory;quint64 documentId=0;
        QString FullFileName,FileName,McuType;QStringList RomInfo,TypeList,AddressList,StartPosList,IntervalList,StorageTypeList,XSizeList,YSizeList,SelectionsValueList,XScaleTypeList,XScaleAddressList,XScaleStartPosList,XScaleIntervalList,XScaleStorageTypeList,YScaleAddressList,YScaleStartPosList,YScaleIntervalList,YScaleStorageTypeList;
    };
    int calls=0,mode=0;
    bool checksum_document(EcuCalDefStructure &cal){++calls;if(mode==1)return false;if(mode==2)cal.FullRomData="wrong-size";else if(mode==3)cal.FullRomData.s[0]='C';return true;}
};
struct Config {QString calibration_files_directory="/",flash_protocol_selected_protocol_name="method",flash_protocol_selected_mcu="mcu";};
struct MainWindow{
    FileActions::EcuCalDefStructure *ecuCalDef[100]={};int ecuCalDefIndex=0,selection=-1,refreshes=0;quint64 nextDocumentId=1;bool documentDialogActive=false;
    FileActions fa;FileActions *fileActions=&fa;Config cfg;Config *configValues=&cfg;
    QString tr(const char *s){return s;}
    int document_index(quint64)const;bool document_capacity_available()const;void initialize_document(int,bool);void record_rom_edit(int);qint64 document_history(int,bool);bool save_document(int,bool,const QByteArray * = nullptr);bool confirm_document_close(int);
    void select_document(int i){selection=i;}void refresh_document_views(int i,bool){assert(ecuCalDef[i]->FullRomData==ecuCalDef[i]->documentHistory.current);++refreshes;}
};
'''
for signature in ('QString documentPath(', 'bool sameDocumentPath(', 'int MainWindow::document_index(', 'bool MainWindow::document_capacity_available(', 'void MainWindow::initialize_document(', 'void MainWindow::record_rom_edit(', 'qint64 MainWindow::document_history(', 'bool MainWindow::save_document(', 'bool MainWindow::confirm_document_close('):
    program += '\n'+function(main, signature)+'\n'
for signature in ('static bool rom_range_may_overlap(', 'static int rom_storage_width(', 'static bool rom_map_may_overlap('):
    program += '\n'+function(actions, signature)+'\n'
program += r'''
int main(){
    int count=0;auto check=[&](bool ok){++count;if(!ok){std::cerr<<"Failed check "<<count<<"\n";assert(ok);}};
    MainWindow w;FileActions::EcuCalDefStructure a,b,c;
    w.ecuCalDef[0]=&a;w.ecuCalDef[1]=&b;w.ecuCalDef[2]=&c;w.ecuCalDefIndex=3;
    a.FullRomData="1234";a.FullFileName="/a.bin";a.FileName="a.bin";a.RomInfo={"method"};a.McuType="mcu";
    b.FullRomData="abcd";b.FullFileName="/b.bin";c.FullRomData="read";c.FileName="read.bin";
    w.initialize_document(0,true);w.initialize_document(1,true);w.initialize_document(2,false);
    check(a.documentId!=b.documentId&&b.documentId!=c.documentId);check(c.documentHistory.modified());check(w.document_index(c.documentId)==2&&w.document_index(0)==-1);
    auto oldId=b.documentId;w.ecuCalDef[1]=&c;w.ecuCalDefIndex=2;check(w.document_index(oldId)==-1&&w.document_index(c.documentId)==1);
    w.ecuCalDefIndex=100;check(!w.document_capacity_available());w.ecuCalDefIndex=2;check(w.document_capacity_available());
    a.FullRomData="1X34";w.record_rom_edit(0);check(a.documentHistory.modified());check(w.document_history(0,false)==1&&a.FullRomData=="1234");check(w.document_history(0,true)==1&&a.FullRomData=="1X34");check(c.FullRomData=="read");
    QSaveFile::files["/a.bin"]="1234";const auto revision=a.documentHistory.revision;
    QFileDialog::next="";check(!w.save_document(0,true));check(a.documentHistory.revision==revision);
    w.fa.mode=1;check(!w.save_document(0,false));check(a.FullRomData=="1X34"&&a.FullFileName=="/a.bin"&&QSaveFile::files["/a.bin"]=="1234");
    w.fa.mode=2;check(!w.save_document(0,false));check(a.FullRomData=="1X34"&&a.documentHistory.revision==revision);
    w.fa.mode=3;for(int fail=1;fail<=3;++fail){QSaveFile::fail=fail;QFileDialog::next="/new.bin";check(!w.save_document(0,true));check(a.FullFileName=="/a.bin"&&a.FullRomData=="1X34"&&a.documentHistory.revision==revision&&!QSaveFile::files.count("/new.bin")&&!w.documentDialogActive);}
    QSaveFile::fail=0;check(w.save_document(0,true));check(a.FullFileName=="/new.bin"&&a.FileName=="new.bin"&&a.FullRomData=="CX34"&&!a.documentHistory.modified()&&QSaveFile::files["/new.bin"]=="CX34");
    check(w.document_history(0,false)==0&&a.FullRomData=="1X34"&&a.documentHistory.modified());check(w.document_history(0,true)==0&&!a.documentHistory.modified());
    c.FullFileName="/a.bin";QFileDialog::next="/alias.bin";int calls=w.fa.calls;check(!w.save_document(0,true)&&w.fa.calls==calls);
    // Global transport changes cannot influence a local Save; dispatch belongs to the document.
    a.McuType="other";w.cfg.flash_protocol_selected_mcu="unrelated";w.cfg.flash_protocol_selected_protocol_name="unrelated";w.fa.mode=0;QMessageBox::choice=QMessageBox::Cancel;check(w.save_document(0,false)&&w.fa.calls==calls+1);
    w.select_document(0);w.fa.mode=1;QMessageBox::choice=QMessageBox::Save;check(!w.confirm_document_close(1)&&w.selection==0);w.fa.mode=0;
    c.FullFileName="";QMessageBox::choice=QMessageBox::Cancel;check(!w.confirm_document_close(1));QMessageBox::choice=QMessageBox::Discard;check(w.confirm_document_close(1)&&c.documentHistory.modified());
    QMessageBox::choice=QMessageBox::Save;QFileDialog::next="";check(!w.confirm_document_close(1)&&c.FullFileName.isEmpty());
    w.fa.mode=0;QFileDialog::next="/read.BIN";check(w.confirm_document_close(1)&&c.FullFileName=="/read.BIN"&&!c.documentHistory.modified());
    // Initial readback export does not call the editor checksum routine, even when it would fail.
    const QByteArray raw("read"); const int rawCalls=w.fa.calls;
    w.fa.mode=1; QFileDialog::next="/raw.bin";
    check(w.save_document(1,true,&raw)&&QSaveFile::files["/raw.bin"]=="read"&&w.fa.calls==rawCalls);
    check(c.FullFileName=="/raw.bin"&&!c.documentHistory.modified());
    // A padded/normalized editor document must not be marked saved against the shorter raw file.
    c.FullRomData="padded"; c.FullFileName=""; c.FileName="padded.bin"; w.initialize_document(1,false);
    QFileDialog::next="/unpadded.bin"; check(w.save_document(1,true,&raw)&&QSaveFile::files["/unpadded.bin"]=="read");
    check(c.FullRomData=="padded"&&c.FullFileName.isEmpty()&&c.documentHistory.modified()&&w.fa.calls==rawCalls);
    QFileDialog::next=""; check(!w.save_document(1,true,&raw)&&c.FullFileName.isEmpty());
    w.fa.mode=0;
    check(!w.documentDialogActive);w.documentDialogActive=true;check(!w.save_document(0,false)&&w.document_history(0,false)==-1);
    check(rom_range_may_overlap("10","1","1",4,2,16,17,100));check(!rom_range_may_overlap("10","1","1",4,2,24,25,100));check(!rom_range_may_overlap("10","1","1",4,2,15,16,100));
    check(rom_range_may_overlap("10","2","3",2,2,24,25,100));check(!rom_range_may_overlap("10","2","3",2,2,26,27,100));
    check(rom_range_may_overlap("10","0","1",4,2,90,91,100));check(rom_range_may_overlap("FFFFFFFFFFFFFFFF","1","1",4,2,90,91,100));check(rom_range_may_overlap("10","1","FFFFFFFFFFFFFFFF",4,2,90,91,100));check(rom_range_may_overlap("10","1","1",~quint64(0),2,90,91,100));check(rom_range_may_overlap("oops","1","1",1,1,90,91,100));check(rom_storage_width("float")==4&&rom_storage_width("uint24")==3&&rom_storage_width("unknown")==0);
    FileActions::EcuCalDefStructure m;m.FullRomData.s.resize(128);m.RomInfo={"method"};m.TypeList={"3D"};m.AddressList={"10"};m.StartPosList={"1"};m.IntervalList={"1"};m.StorageTypeList={"uint16"};m.XSizeList={"2"};m.YSizeList={"2"};m.XScaleTypeList={"X Axis"};m.XScaleAddressList={"30"};m.XScaleStartPosList={"1"};m.XScaleIntervalList={"1"};m.XScaleStorageTypeList={"uint8"};m.YScaleAddressList={"40"};m.YScaleStartPosList={"1"};m.YScaleIntervalList={"1"};m.YScaleStorageTypeList={"uint8"};
    check(rom_map_may_overlap(&m,0,17,18));check(rom_map_may_overlap(&m,0,48,49));check(rom_map_may_overlap(&m,0,65,66));check(!rom_map_may_overlap(&m,0,80,81));m.XScaleTypeList={"Static X Axis"};check(!rom_map_may_overlap(&m,0,48,49));m.RomInfo={"wrx02"};check(rom_map_may_overlap(&m,0,80,81));m.RomInfo={"method"};m.TypeList={"Switch"};check(rom_map_may_overlap(&m,0,80,81));m.TypeList={"Selectable"};m.StorageTypeList={"bloblist"};m.SelectionsValueList={"112233,445566"};check(rom_map_may_overlap(&m,0,18,19));check(!rom_map_may_overlap(&m,0,19,20));
    std::cout<<"PASS "<<count<<" production workspace assertions (Qt/I/O doubles)\n";
}
'''
# Verify integration wiring separately from behavioral tests.
assert menu.count('record_rom_edit(t.rom_number);') == 4
assert 'cal->documentHistory.markSaved();' in main
save_document = function(main, 'bool MainWindow::save_document(')
assert save_document.index('!file.commit()') < save_document.index('cal->documentHistory.markSaved();')
assert 'close_document_maps(index);' in function(main,'void MainWindow::close_calibration()')
assert 'refresh_calibration_values(ecuCalDef);' in actions
assert 'if (!rom_map_may_overlap(ecuCalDef, i, first, end)) continue;' in actions
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'QByteArray').write_text(stub);(d/'test.cpp').write_text(program)
    exe=d/'test'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(d),'-I',str(root),str(d/'test.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
