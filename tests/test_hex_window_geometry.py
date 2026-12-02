#!/usr/bin/env python3
"""Run actual window geometry persistence/close methods with narrow Qt doubles.
Qt's serialization, real window manager and splitter layout need the native test.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'hexedit/hexedit.cpp').read_text()
inspector = (root / 'hexedit/rom_inspector.cpp').read_text()
main = (root / 'mainwindow.cpp').read_text()
entry = (root / 'main.cpp').read_text()
assert entry.index('QCoreApplication::setOrganizationName(QStringLiteral("FastECU"))') < entry.index('MainWindow w(')
assert entry.index('QCoreApplication::setApplicationName(QStringLiteral("FastECU"))') < entry.index('MainWindow w(')

def method(text, signature):
    start = text.index(signature)
    opening = text.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

ctor = method(source, 'HexEdit::HexEdit(')
assert ctor.index('updateEditorState();') < ctor.index('restoreWindowGeometry();') < ctor.index('show();')
assert 'restoreWindowGeometry();' not in method(source, 'void HexEdit::readSettings(')
assert 'resize(' not in method(inspector, 'void RomInspector::fitPanels(')
assert 'inspector->synchronizesScroll()' in method(source, 'void HexEdit::applyPreferences(')
close = method(main, 'void MainWindow::closeEvent(')
assert close.index('confirm_document_close(i)') < close.index('editor->saveWindowGeometry();') < close.index('editor->hide();')

stub = r'''
#include <cassert>
#include <map>
#include <string>
#include <iostream>
struct QPoint{int x,y;QPoint(int a=0,int b=0):x(a),y(b){}bool operator==(QPoint p)const{return x==p.x&&y==p.y;}};
struct QSize{int w,h;QSize(int a=0,int b=0):w(a),h(b){}bool operator==(QSize p)const{return w==p.w&&h==p.h;}};
struct QByteArray{QPoint pos;QSize size;bool max=false,valid=false;};
struct QVariant{QPoint p;QSize s;QByteArray b;QVariant()=default;QVariant(QPoint v):p(v){}QVariant(QSize v):s(v){}QVariant(QByteArray v):b(v){}
    QPoint toPoint()const{return p;}QSize toSize()const{return s;}QByteArray toByteArray()const{return b;}};
struct QSettings{static std::map<std::string,QVariant> store;static int syncs;QVariant value(const char*k,QVariant d={}){auto i=store.find(k);return i==store.end()?d:i->second;}
    enum Status{NoError,AccessError};Status status()const{return NoError;}
    void setValue(const char*k,QVariant v){store[k]=v;}void sync(){++syncs;}};
inline std::ostream &qWarning(){return std::cerr;}
std::map<std::string,QVariant> QSettings::store;int QSettings::syncs=0;
struct QCloseEvent{bool accepted=false,ignored=false;void accept(){accepted=true;}void ignore(){ignored=true;}};
struct Inspector{bool allowed[2]={true,true};int cleared=0;bool confirmClose(int side){return allowed[side];}void clearTableSearchSession(){++cleared;}};
struct HexEdit{QPoint pos;QSize size;bool max=false;Inspector i,*inspector=&i;
    bool restoreGeometry(QByteArray b){if(!b.valid)return false;pos=b.pos;size=b.size;max=b.max;return true;}
    QByteArray saveGeometry(){return {pos,size,max,true};}void move(QPoint p){pos=p;}void resize(QSize s){size=s;}
    void restoreWindowGeometry();void saveWindowGeometry();void closeEvent(QCloseEvent*);
};
'''
implementation = '\n'.join(method(source, 'void HexEdit::'+name+'(') for name in ('restoreWindowGeometry','saveWindowGeometry','closeEvent'))
cases = r'''
int main(){
    int checks=0;
    HexEdit e;e.restoreWindowGeometry();assert(e.pos==QPoint(200,200)&&e.size==QSize(1200,650));++checks;
    QSettings s;s.setValue("pos",QPoint(80,90));s.setValue("size",QSize(1010,710));e.restoreWindowGeometry();assert(e.pos==QPoint(80,90)&&e.size==QSize(1010,710));++checks;
    for(bool max:{false,true})for(int w:{820,1280,1900}){
        e.pos=QPoint(47,64);e.size=QSize(w,500);e.max=max;
        QCloseEvent ev;const int cleared=e.i.cleared;e.closeEvent(&ev);assert(ev.accepted&&!ev.ignored&&e.i.cleared==cleared+1);++checks;
        HexEdit next;next.restoreWindowGeometry();assert(next.pos==e.pos&&next.size==e.size&&next.max==max);++checks;
        for(int side:{0,1}){next.i.allowed[side]=false;next.pos=QPoint(9,8);next.size=QSize(1,2);QCloseEvent cancel;const int syncs=QSettings::syncs;next.closeEvent(&cancel);
            assert(cancel.ignored&&!cancel.accepted&&QSettings::syncs==syncs&&next.i.cleared==0);HexEdit saved;saved.restoreWindowGeometry();assert(saved.pos==e.pos&&saved.size==e.size&&saved.max==e.max);next.i.allowed[side]=true;++checks;}
    }
    e.max=false;e.pos=QPoint(25,35);e.size=QSize(900,600);e.saveWindowGeometry();HexEdit next;next.restoreWindowGeometry();assert(!next.max&&next.size==e.size&&next.pos==e.pos);++checks;
    s.setValue("HexEditor/geometry",QByteArray{});next.restoreWindowGeometry();assert(next.pos==QPoint(80,90)&&next.size==QSize(1010,710));++checks;
    std::cout<<"PASS "<<checks<<" window persistence/close scenarios (production methods, Qt doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp)/'geometry.cpp', Path(tmp)/'geometry'
    cpp.write_text(stub+implementation+cases)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O1','-fsanitize=undefined',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Native Qt geometry serialization and rendering NOT_RUN')
