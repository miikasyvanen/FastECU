#!/usr/bin/env python3
"""Exercise production session lifecycle and resume branches with minimal Qt doubles.
Actual widget/scroll/preview retention is covered by the separate native Qt test.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'hexedit/rom_inspector.cpp').read_text()
editor = (root / 'hexedit/hexedit.cpp').read_text()
methods = source[source.index('bool RomInspector::tableSearchCurrent()'):source.index('void RomInspector::findTables(){')]
definition_hook = source[source.index("    if(candidateUsesDefinitions&&candidateSide==side)invalidateTableSearch(side);"):source.index("    QScopedValueRollback",source.index("void RomInspector::loadDefinitions(int side)"))]
assert "if(candidateUsesDefinitions&&candidateSide==side)invalidateTableSearch(side);" in definition_hook
resume = source[source.index('void RomInspector::findTables(){'):source.index('    const auto revision=differenceRevision;', source.index('void RomInspector::findTables(){'))] + '    ++settingsShown;\n}\n'
close = editor[editor.index('void HexEdit::closeEvent('):editor.index('void HexEdit::dragEnterEvent(')]
assert close.index('inspector->clearTableSearchSession();') > close.index('event->ignore();')
assert close.index('inspector->clearTableSearchSession();') < close.index('event->accept();')
for hook in ('void RomInspector::imageLoaded(', 'void RomInspector::resetSide(', 'bool RomInspector::imageEdited('):
    start = source.index(hook)
    assert 'invalidateTableSearch(side);' in source[start:source.index('\n}', start)]
assert 'if(view->data()!=state.bytes){invalidateTableSearch(side);' in source
assert 'dialog->setAttribute(Qt::WA_DeleteOnClose,false)' in source
assert 'candidateLastAddress=-1;view->setResearchAddress(-1);' in source

cpp = r'''
#include <cassert>
#include <cstdint>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
using qint64=std::int64_t;
#define emit
struct QString:std::string {
    using std::string::string;
    QString()=default;
    QString(std::string s):std::string(std::move(s)){}
    bool isEmpty()const{return empty();}
    QString arg(const QString&,const QString&)const{return *this;}
};
struct QFileInfo {QString path;explicit QFileInfo(QString p):path(std::move(p)){}QString fileName()const{return path;}};
struct QDialog {
    bool hidden=true,retired=false;int shown=0,raised=0,activated=0,closed=0;
    QString name="tableCandidateResults";
    bool isHidden()const{return hidden;}
    void show(){hidden=false;++shown;}
    void raise(){++raised;}
    void activateWindow(){++activated;}
    void close(){hidden=true;++closed;}
    void setObjectName(QString s){name=std::move(s);}
    void deleteLater(){retired=true;}
};
template<class T>struct QPointer {
    T *p=nullptr;
    explicit operator bool()const{return p!=nullptr;}
    T *data()const{return p;}
    T *operator->()const{return p;}
    void clear(){p=nullptr;}
};
struct QPushButton {void setObjectName(const char*){}};
struct QMessageBox {
    enum Option{Question,NoButton,AcceptRole,DestructiveRole,Cancel};
    enum Outcome{Continue,NewSearch,Cancelled,Closed};
    static Outcome answer;static int prompts;static std::function<void()> duringExec;
    QPushButton yes,no,cancel,*clicked=nullptr;
    QMessageBox(Option,const QString&,const QString&,Option,void*){++prompts;}
    void setObjectName(const char*){}
    QPushButton *addButton(const QString&,Option role){return role==AcceptRole?&yes:&no;}
    QPushButton *addButton(Option){return &cancel;}
    void setDefaultButton(QPushButton*){}
    int exec(){if(duringExec)duringExec();clicked=answer==Continue?&yes:answer==NewSearch?&no:answer==Cancelled?&cancel:nullptr;return 0;}
    QPushButton *clickedButton(){return clicked;}
};
QMessageBox::Outcome QMessageBox::answer=QMessageBox::Continue;
int QMessageBox::prompts=0;
std::function<void()> QMessageBox::duringExec;
template<class T>struct QScopedValueRollback{T &ref,saved;QScopedValueRollback(T &r,T v):ref(r),saved(r){r=v;}~QScopedValueRollback(){ref=saved;}};
struct View {qint64 research=-1,cursor=0;void setResearchAddress(qint64 a){research=a;}qint64 dataSize()const{return 128;}void gotoByteAtTop(qint64 a){cursor=2*a;}qint64 cursorPosition()const{return cursor;}};
struct RomInspector {
    static QString tr(const char *s){return s;}
    bool opened[2]={true,true},synchronizing=false,candidateUsesDefinitions=false;
    unsigned searchImageRevisions[2]={1,2},candidateRevision=0;
    int candidateSide=-1,active=0,settingsShown=0,nav=0,updates=0;
    qint64 candidateLastAddress=-1,shownAddress=99;
    QPointer<QDialog> candidateResults;QString paths[2]={"first.bin","second.bin"};
    View a,b,*views[2]={&a,&b};
    bool tableSearchCurrent()const;
    void clearTableSearchSession();void invalidateTableSearch(int);void gotoCandidateAddress(int,qint64);void findTables();
    void selectAddress(int side,qint64 addr){assert(side==active&&addr==views[side]->cursor/2&&shownAddress==-1&&!synchronizing);++nav;}
    void editorStateChanged(){++updates;}
    void install(QDialog &d,int side,qint64 addr,bool smart=false){candidateResults.p=&d;candidateSide=side;candidateRevision=searchImageRevisions[side];candidateLastAddress=addr;candidateUsesDefinitions=smart;}
    void reloadDefinitions(int side){
// DEFINITION_HOOK
    }
};
// METHODS
// RESUME
int main(){
    int scenarios=0;
    for(int side:{0,1}){
        RomInspector r;
        QMessageBox::prompts=0;
        r.findTables();assert(r.settingsShown==1&&QMessageBox::prompts==0);++scenarios;
        QDialog dlg;r.install(dlg,side,37);
        assert(r.tableSearchCurrent());
        for(auto answer:{QMessageBox::Cancelled,QMessageBox::Closed}){
            QMessageBox::answer=answer;r.findTables();assert(dlg.hidden&&r.settingsShown==1&&r.nav==0&&r.candidateResults.data()==&dlg);++scenarios;
        }
        QMessageBox::answer=QMessageBox::NewSearch;r.findTables();assert(r.settingsShown==2&&dlg.hidden&&r.tableSearchCurrent());++scenarios;
        r.invalidateTableSearch(1-side);assert(r.tableSearchCurrent());
        QMessageBox::answer=QMessageBox::Continue;r.findTables();assert(!dlg.hidden&&dlg.shown==1&&dlg.raised==1&&dlg.activated==1&&r.settingsShown==2&&r.active==side&&r.nav==1&&r.views[side]->research==37&&r.views[1-side]->research==-1);++scenarios;
        const int before=QMessageBox::prompts;r.findTables();assert(r.settingsShown==3&&QMessageBox::prompts==before&&r.tableSearchCurrent());++scenarios;
        dlg.close();r.views[side]->setResearchAddress(-1);r.candidateLastAddress=-1;r.findTables();assert(!dlg.hidden&&r.nav==1&&r.views[side]->research==-1);++scenarios;
        r.invalidateTableSearch(side);assert(!r.tableSearchCurrent()&&!dlg.retired);r.findTables();assert(r.settingsShown==4);++scenarios;
        r.clearTableSearchSession();assert(dlg.retired&&dlg.hidden&&dlg.name.empty()&&!r.candidateResults&&r.candidateSide==-1&&r.candidateLastAddress==-1);r.clearTableSearchSession();++scenarios;
        QDialog hidden;r.install(hidden,side,20);r.invalidateTableSearch(side);assert(hidden.retired&&!r.candidateResults&&!r.tableSearchCurrent());++scenarios;
        QDialog changed;r.install(changed,side,20);QMessageBox::duringExec=[&]{r.invalidateTableSearch(side);};r.findTables();QMessageBox::duringExec={};assert(changed.retired&&r.settingsShown==5&&r.nav==1);++scenarios;
        QDialog closed;r.install(closed,side,20);r.opened[side]=false;assert(!r.tableSearchCurrent());r.clearTableSearchSession();assert(closed.retired);++scenarios;
        r.opened[1-side]=false;const int n=r.settingsShown;r.findTables();assert(r.settingsShown==n);++scenarios;
    }
    for(int side:{0,1}){
        RomInspector r;
        QDialog guided;r.install(guided,side,10);r.reloadDefinitions(side);assert(r.tableSearchCurrent()&&!guided.retired);++scenarios;
        r.clearTableSearchSession();
        QDialog smart;r.install(smart,side,10,true);r.reloadDefinitions(1-side);assert(r.tableSearchCurrent()&&!smart.retired);++scenarios;
        r.reloadDefinitions(side);assert(!r.tableSearchCurrent()&&smart.retired&&!r.candidateUsesDefinitions);++scenarios;
        QDialog visible;r.install(visible,side,10,true);visible.show();r.reloadDefinitions(side);assert(!r.tableSearchCurrent()&&!visible.retired);++scenarios;
        r.clearTableSearchSession();
    }
    std::cout<<"PASS "<<scenarios<<" session lifecycle/choice scenarios (production methods, Qt doubles, both ROM sides)\n";
}
'''.replace('// METHODS', methods).replace('// RESUME', resume).replace('// DEFINITION_HOOK', definition_hook)
with tempfile.TemporaryDirectory() as tmp:
    cpp_path = Path(tmp) / 'session.cpp'
    executable = Path(tmp) / 'session'
    cpp_path.write_text(cpp)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', str(cpp_path), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print('PASS: lifecycle hooks, editor close ordering, and retained dialog ownership (static); native widget tests NOT_RUN')
