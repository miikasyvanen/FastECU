#!/usr/bin/env python3
"""Exercise production table commit/cursor/refresh control flow with C++ doubles.
The real delegate, event delivery and widget geometry require hex_editor_test.pro.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'hexedit/rom_inspector.cpp').read_text()


def method(signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


implementation = '\n'.join(method('void RomInspector::' + name + '(') for name in (
    'hexAddressChanged', 'refreshAfterEdit'))
implementation += '\n' + method('bool RomInspector::commitTableEdit(')
implementation += '\n' + method('void RomInspector::activateTableSide(')
implementation += '\n' + method('bool setData(const QModelIndex').replace('bool setData(', 'bool MapModel::setData(', 1).replace('int role=Qt::EditRole) override', 'int role)')
assert 'commitTableEdit(mode,{qMakePair(patch.pos,patch.value)}' in source
assert 'commitTableEdit(mapMode,batch.patches()' in source
assert 'commitTableEdit(0,batch.patches()' in source
assert 'if(refreshValues&&model){model->refreshValues();updateApplyAvailability();return;}' in source
assert 'table->setEditTriggers(QAbstractItemView::NoEditTriggers);' in source
assert 'connect(table,&QTableView::doubleClicked,this,&RomInspector::editTableCell);' in source
assert 'if(!model->setData(cell,dialog.textValue()))' in source
assert 'if(!deltaMode&&!view->isReadOnly()' in source
assert 'if(mapMode==2||views[mapMode]->isReadOnly())return false;' in source
assert 'if(!keepMapAfterEdit)shownAddress=-1' in method('void RomInspector::refreshDocuments(')
assert 'if(!keepMapAfterEdit)shownAddress=-1' in method('bool RomInspector::imageEdited(')

stub = r'''
#include <cassert>
#include <cstdint>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>
using qint64=std::int64_t;
struct QByteArray:std::string{using std::string::string;QByteArray()=default;QByteArray(const std::string &v):std::string(v){}bool isEmpty()const{return empty();}};
using QString=std::string;
template<class T>using QVector=std::vector<T>;
template<class A,class B>using QPair=std::pair<A,B>;
template<class T>struct QScopedValueRollback{T&v,old;QScopedValueRollback(T&r,T x):v(r),old(r){v=x;}~QScopedValueRollback(){v=old;}};
#define emit
namespace Qt{enum{EditRole=1,DisplayRole=0};}
struct QModelIndex{};
struct QVariant{QString text;QString toString()const{return text;}};
struct CellPatch{qint64 pos=0;QByteArray value,mask;};
struct Timer{bool running=false;bool isActive()const{return running;}};
struct MatchPicker{int idx=0;int currentIndex()const{return idx;}};
struct Table{int generation=1;bool available=true;int*model(){return available?&generation:nullptr;}};
struct QHexEdit{
    QByteArray bytes="abcdefgh";qint64 cursor=0;
    bool fail=false;
    std::function<void()> changed;
    qint64 cursorPosition()const{return cursor*2;}
    QByteArray dataAt(qint64 p,qint64 n){return bytes.substr(p,n);}
    bool overwriteBatch(QVector<QPair<qint64,QByteArray>> patches,const QString&,bool *didChange){
        *didChange=false;
        if(fail)return false;
        for(const auto&p:patches)if(dataAt(p.first,p.second.size())!=p.second){bytes.replace(p.first,p.second.size(),p.second);*didChange=true;}
        if(*didChange&&changed)changed();
        return true;
    }
};
struct RomInspector{
    QHexEdit first,second,*views[2]={&first,&second};
    bool loading=false,synchronizing=false,updatingTable=false,keepMapAfterEdit=false,secondOpen=true,invalidGeometry[2]={false,false};
    bool opened[2]={true,true},identityInvalid[2]={false,false};
    int documentIds[2]={1,2};struct Definition{QByteArray idBytes; qint64 idAddress=0;}defs[2];
    int reloads=0;void loadDefinitions(int side){++reloads;defs[side].idBytes=views[side]->dataAt(0,1);}
    int active=0,hitSide=0,mapMode=0,shownMode=0;
    qint64 lastHexAddresses[2]={-1,-1},shownAddress=4;
    Timer timer,*editTimer=&timer;
    MatchPicker picker,*matches=&picker;
    Table t,*table=&t;
    int selects=0,inspections=0,signals=0,refreshes=0,scans=0,diffs=0,publishes=0;
    bool reject=false;
    bool imageEdited(int side){assert(side==active);if(loading)return false;++publishes;if(reject)return false;timer.running=true;editorStateChanged();return true;}
    void selectAddress(int side,qint64 addr){assert(side==active);++selects;shownAddress=addr;++t.generation;}
    void refreshDataInspector(){++inspections;}
    void editorStateChanged(){++signals;}
    void showMap(int selection,bool refresh){assert(selection==0&&refresh);++refreshes;if(shownMode!=mapMode){++t.generation;shownMode=mapMode;}}
    void startScan(int direction){assert(direction==0);++scans;}
    void startDifferenceScan(){++diffs;}
    void refreshRomInformation(){}
    void hexAddressChanged(int,qint64);void refreshAfterEdit();void activateTableSide(int);
    bool commitTableEdit(int,QVector<QPair<qint64,QByteArray>>,const QString&);
};
struct MapModel{
    QHexEdit*view;std::function<bool(const CellPatch&)>commit;bool editable=true,emitted=false;
    bool patchFor(const QModelIndex&,const QString&text,CellPatch&patch){if(!editable||text.size()!=1)return false;patch={2,text,""};return true;}
    bool setData(const QModelIndex&,const QVariant&,int role=Qt::EditRole);
    void dataChanged(const QModelIndex&,const QModelIndex&){emitted=true;}
};
'''
cases = r'''
int main(){
    int checks=0;
    for(int side:{0,1})for(bool priorGuard:{false,true})for(bool moveDuringWrite:{false,true})for(bool signalEmitted:{false,true}){
        RomInspector r;r.mapMode=r.shownMode=side;r.active=1-side;
        r.views[side]->cursor=2;r.lastHexAddresses[side]=2;
        auto *target=r.views[side];auto *other=r.views[1-side];
        const auto untouched=other->bytes;const int generation=r.t.generation;
        r.synchronizing=priorGuard;
        if(signalEmitted)target->changed=[&]{
            // QHexEdit adjusts and emits the cursor before imageEdited starts
            // the queued refresh. This is synchronous inside setData.
            assert(r.loading&&r.synchronizing&&r.keepMapAfterEdit&&r.active==side);
            if(moveDuringWrite)target->cursor=3;
            r.hexAddressChanged(side,target->cursor);
            assert(r.selects==0&&r.t.generation==generation);
            assert(!r.imageEdited(side)&&r.publishes==0);
        };
        MapModel m{target,[&](const CellPatch&p){return r.commitTableEdit(side,{{p.pos,p.value}},"Edit");}};
        assert(m.setData({}, {"X"})&&m.emitted&&target->bytes=="abXdefgh"&&other->bytes==untouched);
        assert(r.synchronizing==priorGuard&&r.keepMapAfterEdit&&r.t.generation==generation&&r.signals==2&&r.publishes==1&&!r.loading);++checks;
        r.synchronizing=false;r.hexAddressChanged(side,target->cursor);
        assert(r.t.generation==generation&&r.selects==0);++checks;
        r.timer.running=false;r.refreshAfterEdit();
        assert(!r.keepMapAfterEdit&&r.refreshes==1&&r.t.generation==generation&&r.scans==1&&r.diffs==1);++checks;
        r.hexAddressChanged(side,target->cursor);
        assert(r.selects==0&&r.t.generation==generation);++checks;
        r.hexAddressChanged(side,target->cursor+1);
        assert(r.selects==1&&r.inspections==1&&r.t.generation==generation+1);++checks;
    }
    for(int side:{0,1}){
        RomInspector r;auto *target=r.views[side];target->fail=true;
        MapModel m{target,[&](const CellPatch&p){return r.commitTableEdit(side,{{p.pos,p.value}},"Edit");}};
        assert(!m.setData({}, {"X"})&&!m.emitted&&!r.keepMapAfterEdit&&!r.synchronizing&&target->bytes=="abcdefgh");++checks;
        m.editable=false;assert(!m.setData({}, {"X"})&&r.signals==1);++checks;
        m.editable=true;assert(!m.setData({}, {"bad"})&&!m.setData({}, {"X"},Qt::DisplayRole));++checks;
        assert(m.setData({}, {"c"})&&!m.emitted&&r.signals==1);++checks;
    }
    for(int side:{0,1}){
        RomInspector r;
        assert(r.commitTableEdit(side,{{2,"X"}},"Edit")&&r.publishes==1);++checks;
        assert(r.commitTableEdit(side,{{2,"Y"}},"Edit")&&r.publishes==2);++checks;
        assert(r.commitTableEdit(side,{{2,"Y"}},"No-op")&&r.publishes==2);++checks;
        r.timer.running=false;r.reject=true;
        assert(!r.commitTableEdit(side,{{2,"Z"}},"Rejected")&&r.publishes==3&&!r.keepMapAfterEdit&&!r.loading);++checks;
    }
    // Delta needs a full rebuild; missing map or invalid geometry falls
    // back to the active HEX address rather than preserving stale metadata.
    {RomInspector r;r.mapMode=r.shownMode=2;r.keepMapAfterEdit=true;r.refreshAfterEdit();assert(r.t.generation==2&&r.refreshes==1&&!r.keepMapAfterEdit);++checks;}
    for(bool invalid:{false,true}){RomInspector r;r.keepMapAfterEdit=true;if(invalid)r.invalidGeometry[0]=true;else r.picker.idx=-1;
        r.refreshAfterEdit();assert(r.selects==1&&r.refreshes==0&&!r.keepMapAfterEdit);++checks;}
    {RomInspector r;r.updatingTable=true;r.hexAddressChanged(0,7);assert(r.selects==0&&r.lastHexAddresses[0]==7);++checks;}
    {RomInspector r;r.lastHexAddresses[0]=0;r.t.available=false;r.hexAddressChanged(0,0);assert(r.selects==1);++checks;}
    {RomInspector r;r.documentIds[0]=0;r.defs[0].idBytes="z";r.refreshAfterEdit();assert(r.reloads==1);++checks;}
    std::cout<<"PASS "<<checks<<" table commit, passive/moved cursor, refresh and rejection checks (production methods, C++ doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp)/'table_edit.cpp', Path(tmp)/'table_edit'
    cpp.write_text(stub + implementation + cases)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O1','-fsanitize=undefined','-fno-sanitize-recover=all',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Native Qt delegate/keyboard and geometry NOT_RUN')
