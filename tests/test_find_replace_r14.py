#!/usr/bin/env python3
"""Compile production Find/Replace and replacement guard with deterministic doubles.
Not a native Qt widget or driver test. No ECU operations are exercised.
"""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[1]
widget=(root/'hexedit/qhexedit/qhexedit.cpp').read_text()
dialog=(root/'hexedit/searchdialog.cpp').read_text()
chunks=(root/'hexedit/qhexedit/chunks.cpp').read_text()
def extract(s,signature):
    start=s.index(signature)
    return s[start:s.index('\n}',start)+2]
stub=r'''
#include <cassert>
#include <cstdint>
#include <string>
#include <functional>
#include <deque>
#include <iostream>
#include <algorithm>
using qint64=std::int64_t;
struct QByteArray{
    std::string value;
    QByteArray()=default;QByteArray(const char*s):value(s){}QByteArray(std::string s):value(s){}
    qint64 size()const{return value.size();}qint64 length()const{return size();}bool isEmpty()const{return value.empty();}
    bool operator==(const QByteArray&x)const{return value==x.value;}bool operator!=(const QByteArray&x)const{return !(*this==x);}
    int indexOf(const QByteArray&x)const{auto p=value.find(x.value);return p==std::string::npos?-1:int(p);}
    int lastIndexOf(const QByteArray&x)const{auto p=value.rfind(x.value);return p==std::string::npos?-1:int(p);}
    static QByteArray fromHex(const QByteArray&x){QByteArray r;for(std::size_t i=0;i+1<x.value.size();i+=2)r.value+=char(std::stoi(x.value.substr(i,2),nullptr,16));return r;}
};
struct QString{
    std::string value;QString()=default;QString(const char*s):value(s){}
    QByteArray toUtf8()const{return QByteArray(value);}QByteArray toLatin1()const{return toUtf8();}
    QString arg(qint64 n)const{auto x=*this;auto p=x.value.find("%1");if(p!=std::string::npos)x.value.replace(p,2,std::to_string(n));return x;}
};
struct QMessageBox{
    enum {Yes=1,No=2,Cancel=4};static int warnings,questions;static std::deque<int> answers;static QString message;static std::function<void()> during;
    static int question(void*,QString,QString,int){++questions;if(during)during();if(answers.empty())return Yes;int n=answers.front();answers.pop_front();return n;}
    static void warning(void*,QString,QString){++warnings;}static void information(void*,QString,QString m){message=m;}
    static void reset(){warnings=questions=0;message=QString();answers.clear();during=nullptr;}
};
int QMessageBox::warnings=0;int QMessageBox::questions=0;std::deque<int> QMessageBox::answers;QString QMessageBox::message;std::function<void()> QMessageBox::during;
struct CheckBox{bool value=false;bool isChecked()const{return value;}};
struct Combo{int index=1;QString text;int currentIndex()const{return index;}QString currentText()const{return text;}};
struct Ui{CheckBox *cbPrompt,*cbBackwards;Combo *cbFindFormat,*cbFind,*cbReplaceFormat,*cbReplace;};
constexpr int BUFFER_SIZE=4;
struct Chunks{
    std::string bytes; qint64 _size=0;void set(std::string s){bytes=s;_size=bytes.size();}
    QByteArray data(qint64 pos,qint64 count){if(pos<0||pos>_size)return {};return QByteArray(bytes.substr(std::size_t(pos),std::size_t(count)));}
    qint64 indexOf(const QByteArray&,qint64);qint64 lastIndexOf(const QByteArray&,qint64);
};
struct Undo{Chunks*c;int writes=0;explicit Undo(Chunks* value):c(value){}void overwrite(qint64 pos,qint64 len,const QByteArray &v){++writes;auto s=c->bytes;s.replace(std::size_t(pos),std::size_t(len),v.value);c->set(s);}};
struct QHexEdit{
    bool _documentMode=true,readOnly=false;Chunks chunks,*_chunks=&chunks;Undo undo{&chunks};Undo*_undoStack=&undo;
    qint64 cursor=0,selBegin=0,selEnd=0;std::function<bool(qint64,const QByteArray&)> _documentReplaceMatch;
    bool isReadOnly()const{return readOnly;}bool documentMode()const{return _documentMode;}void refresh(){}void ensureVisible(){}
    qint64 dataSize()const{return chunks._size;}QByteArray dataAt(qint64 p,qint64 n){return chunks.data(p,n);}
    qint64 cursorPosition()const{return cursor;}qint64 selectionLength()const{return selEnd-selBegin;}qint64 selectionBegin()const{return selBegin;}
    void setCursorPosition(qint64 n){cursor=std::max<qint64>(0,std::min<qint64>(n,dataSize()?dataSize()*2-1:0));}
    void resetSelection(qint64 n){selBegin=selEnd=n/2;}void setSelection(qint64 n){selEnd=n/2;}
    qint64 indexOf(const QByteArray&,qint64);qint64 lastIndexOf(const QByteArray&,qint64);
    void replace(qint64,qint64,const QByteArray&);bool replaceMatch(qint64,const QByteArray&,const QByteArray&);
};
struct SearchDialog{
    QHexEdit *_hexEdit;Ui *ui;QByteArray _findBa;QString tr(const char*s){return QString(s);}
    qint64 findFrom(qint64);qint64 findNext();qint64 replacementStart();void on_pbFind_clicked();
    bool replacementAllowed(const QByteArray&);void on_pbReplace_clicked();void on_pbReplaceAll_clicked();QByteArray getContent(int,const QString&);int replaceOccurrence(qint64,const QByteArray&);
};
struct Fixture{
    QHexEdit view;CheckBox prompt,back;Combo findFormat,find,replaceFormat,replacement;Ui ui{&prompt,&back,&findFormat,&find,&replaceFormat,&replacement};SearchDialog dlg{&view,&ui,{}};int commits=0;bool accept=true;
    Fixture(const char*image,const char*before,const char*after,bool linked=true){QMessageBox::reset();view._documentMode=linked;view.chunks.set(image);find.text=QString(before);replacement.text=QString(after);view._documentReplaceMatch=[&](qint64 p,const QByteArray&b){if(!accept)return false;++commits;view.replace(p,b.size(),b);return true;};}
    void count(int n){assert(QMessageBox::message.value==std::to_string(n)+" occurrences replaced.");}
};
'''
main=r'''
int main(){int tests=0;
    for(bool prompt:{false,true}){Fixture f("ABAB","AB","X");f.prompt.value=prompt;f.dlg.on_pbReplaceAll_clicked();assert(f.view.chunks.bytes=="ABAB"&&f.commits==0&&f.view.undo.writes==0&&QMessageBox::warnings==1&&QMessageBox::questions==0);++tests;}
    {Fixture f("ABAB","AB","XY");f.dlg.on_pbReplaceAll_clicked();f.count(2);assert(f.commits==2&&f.view.chunks.bytes=="XYXY");++tests;}
    {Fixture f("ABAB","AB","XY");f.accept=false;f.dlg.on_pbReplaceAll_clicked();f.count(0);assert(f.view.chunks.bytes=="ABAB"&&QMessageBox::warnings==1);++tests;}
    {Fixture f("ABAB","AB","XY");f.prompt.value=true;QMessageBox::during=[&]{f.view.chunks.set("ZBAB");};f.dlg.on_pbReplaceAll_clicked();f.count(0);assert(f.commits==0&&f.view.chunks.bytes=="ZBAB");++tests;}
    {Fixture f("ABAB","AB","XY");f.prompt.value=true;QMessageBox::answers={QMessageBox::No,QMessageBox::Yes};f.dlg.on_pbReplaceAll_clicked();f.count(1);assert(f.view.chunks.bytes=="ABXY");++tests;}
    {Fixture f("ABAB","AB","AB");f.dlg.on_pbReplaceAll_clicked();f.count(0);assert(f.commits==0);++tests;}
    {Fixture f("ABAB","","XY");f.dlg.on_pbReplaceAll_clicked();assert(f.commits==0);++tests;}
    {Fixture f("ABAB","AB","XY");f.view.readOnly=true;f.dlg.on_pbReplace_clicked();assert(f.commits==0&&QMessageBox::warnings==1);++tests;}
    for(const char*after:{"X","ABAB",""}){Fixture f("ABAB","AB",after,false);f.dlg.on_pbReplaceAll_clicked();f.count(2);assert(f.view.chunks.bytes==std::string(after)+after);++tests;}
    for(const char*after:{"X","ABAB",""}){Fixture f("ABAB","AB",after,false);f.back.value=true;f.view.cursor=8;f.dlg.on_pbReplaceAll_clicked();f.count(2);assert(f.view.chunks.bytes==std::string(after)+after);++tests;}
    {Fixture f("ABAB","AB","XY");f.dlg.on_pbFind_clicked();f.dlg.on_pbReplace_clicked();assert(f.view.chunks.bytes=="XYAB"&&f.commits==1);++tests;}
    {Fixture f("ABAB","AB","XY");f.view.cursor=8;f.back.value=true;f.dlg.on_pbFind_clicked();assert(f.view.selectionBegin()==2);f.dlg.on_pbFind_clicked();assert(f.view.selectionBegin()==0);assert(f.dlg.findNext()<0);++tests;}
    {Fixture f("ABAB","AB","XY",false);assert(!f.view.replaceMatch(-1,"AB","X")&&!f.view.replaceMatch(4,"AB","X")&&!f.view.replaceMatch(0,"XX","X")&&f.view.undo.writes==0);++tests;}
    std::cout<<tests<<" Find/Replace regression scenarios PASS (Qt/undo doubles)\n";
}
'''
methods=[extract(chunks,'qint64 Chunks::'+n+'(') for n in ('indexOf','lastIndexOf')]
methods += [extract(widget,s) for s in ('qint64 QHexEdit::indexOf(', 'qint64 QHexEdit::lastIndexOf(', 'void QHexEdit::replace(qint64 pos, qint64 len,', 'bool QHexEdit::replaceMatch(')]
methods += [extract(dialog,s) for s in ('qint64 SearchDialog::findFrom(', 'qint64 SearchDialog::findNext(', 'qint64 SearchDialog::replacementStart(', 'void SearchDialog::on_pbFind_clicked(', 'bool SearchDialog::replacementAllowed(', 'void SearchDialog::on_pbReplace_clicked(', 'void SearchDialog::on_pbReplaceAll_clicked(', 'QByteArray SearchDialog::getContent(', 'int SearchDialog::replaceOccurrence(')]
with tempfile.TemporaryDirectory() as d:
    p=Path(d);(p/'test.cpp').write_text(stub+'\n'+'\n'.join(methods)+'\n'+main)
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(p/'test.cpp'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
