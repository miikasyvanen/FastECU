#!/usr/bin/env python3
"""Exercise the shared production journal with a minimal QByteArray double.
Native Qt event delivery, editor signals, and dialogs are not tested here.
"""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
stub=r'''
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
program=r'''
#include "rom_document_history.h"
#include <cassert>
#include <iostream>
#include <random>
int main(){
    RomDocumentHistory original,compared;int count=0;
    auto check=[&](bool condition){assert(condition);++count;};
    original.initialize("0123456789");compared.initialize("abcdefghij");
    check(!original.modified()&&!original.canUndo()&&!original.canRedo());
    check(!original.record("0123456789"));
    check(original.record("01X3456789")&&original.changedFirst==2&&original.changedEnd==3);
    check(original.record("01X3Y5Z789")&&original.changedFirst==4&&original.changedEnd==7);
    check(compared.record("aBCdefghij")&&compared.modified());
    check(original.undo()&&original.current=="01X3456789");
    check(original.undo()&&original.current=="0123456789"&&!original.modified());
    check(!original.undo()&&compared.current=="aBCdefghij");
    check(original.redo()&&original.current=="01X3456789");
    check(original.redo()&&original.current=="01X3Y5Z789"&&!original.canRedo());
    original.markSaved();check(!original.modified());
    check(original.undo()&&original.modified());
    check(original.redo()&&!original.modified());
    check(original.undo()&&original.record("01X3Q56789")&&!original.canRedo());
    check(original.undo()&&original.redo()&&original.current=="01X3Q56789");
    check(compared.undo()&&!compared.modified());
    check(original.record("01X3Q56789more")&&original.changedFirst==10);
    check(original.undo()&&original.current=="01X3Q56789");
    check(original.redo()&&original.current=="01X3Q56789more");
    check(original.record("012")&&original.undo()&&original.current=="01X3Q56789more");
    original.initialize("fresh");check(!original.canUndo()&&!original.modified());
    original.initialize("acquired",false);
    check(original.modified()&&!original.canUndo());
    check(original.record("edited")&&original.undo()&&original.modified());
    original.markSaved();check(!original.modified());
    check(original.redo()&&original.modified());
    check(original.undo()&&!original.modified());
    std::mt19937 rng(17003);
    original.initialize("1234");
    std::vector<std::string> versions={"1234"};std::string saved="1234";
    std::size_t cursor=0;
    for(int i=0;i<2000;++i){
        const auto previous=versions[cursor];
        auto rev=original.revision;
        switch(rng()%5){
        case 0:case 1:{
            QByteArray next; next.s=previous;
            const auto pos=rng()%(next.s.size()+1);
            next.s.replace(pos,rng()%4,std::string(rng()%4,char('A'+rng()%26)));
            const bool changed=next.s!=previous;
            check(original.record(next)==changed);
            if(changed){versions.resize(cursor+1);versions.push_back(next.s);++cursor;
                check(original.changedFirst>=0&&original.changedEnd>=original.changedFirst);
                auto start=std::size_t(original.changedFirst),end=std::size_t(original.changedEnd);
                check(previous.substr(0,start)==next.s.substr(0,start));
                if(end<=previous.size()&&end<=next.s.size()&&previous.size()==next.s.size())check(previous.substr(end)==next.s.substr(end));
            }else check(original.revision==rev);
            break;}
        case 2:{bool ok=cursor>0;check(original.undo()==ok);if(ok)--cursor;break;}
        case 3:{bool ok=cursor+1<versions.size();check(original.redo()==ok);if(ok)++cursor;break;}
        case 4:original.markSaved();saved=versions[cursor];break;
        }
        check(original.current.s==versions[cursor]);
        check(original.modified()==(versions[cursor]!=saved));
        check(original.canUndo()==(cursor>0));
        check(original.canRedo()==(cursor+1<versions.size()));
    }
    std::cout<<"PASS "<<count<<" journal assertions (including 2000 randomized operations) (C++ QByteArray double)\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'QByteArray').write_text(stub);(d/'test.cpp').write_text(program)
    exe=d/'test'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(d),'-I',str(root),str(d/'test.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
