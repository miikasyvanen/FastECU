#!/usr/bin/env python3
"""Exercise production ROM-close transitions with narrow widget doubles.
Actual splitter geometry, focus and painting require hex_editor_test.pro/Qt.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'hexedit/rom_inspector.cpp').read_text()


def method(name):
    start = source.index('void RomInspector::' + name + '(')
    opening = source.index('{', start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


# The actual close, model/scan reset and sizing code is compiled unchanged.
implementation = '\n'.join(method(name) for name in (
    'detachDocument', 'closeRom', 'resetSide', 'updatePairState', 'updateRomHeaders', 'updateComparisonControls',
    'clearTables', 'invalidateDifferences', 'stopScan', 'selectDifferencePage',
    'updateModeButtons', 'configureComparisonPeers', 'fitPanels'))
assert 'new QComboBox(header)' in source
assert 'headerLayout->addWidget(documentSelectors[side])' in source
assert 'v->addWidget(header)' in source
assert 'rightLayout->addWidget(summary)' in source
assert 'if(!state.id){detachDocument(side);continue;}' in source
assert 'shownAddress==address&&shownSide==side' in source

stub = r'''
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>
using qint64=std::int64_t;
using quint64=std::uint64_t;
#define emit
struct QString {
    std::string s;
    QString()=default; QString(const char *v):s(v){} QString(std::string v):s(v){}
    static QString number(qint64 n,int){return std::to_string(n);}
    QString toUpper()const{return *this;} void clear(){s.clear();}
    bool isEmpty()const{return s.empty();}
};
#define tr(s) QString(s)
struct QByteArray {};
template<class T>T qMin(T a,T b){return std::min(a,b);}
template<class T>T qMax(T a,T b){return std::max(a,b);}
template<class T>struct QScopedValueRollback {T &ref,old;QScopedValueRollback(T &r,T v):ref(r),old(r){r=v;}~QScopedValueRollback(){ref=old;}};
struct Geometry {int width()const{return 2000;}int center()const{return 0;}bool contains(int)const{return true;}};
struct Hint {int width()const{return 220;}};
struct Widget;
struct QVBoxLayout {
    Widget *owner=nullptr;std::vector<Widget*> widgets;
    int count()const{return int(widgets.size());}
    void removeWidget(Widget *w){widgets.erase(std::remove(widgets.begin(),widgets.end(),w),widgets.end());}
    void insertWidget(int i,Widget *w);
};
struct Widget {
    bool hidden=false,enabled=true,checked=false,model=true,axes=true,blocked=false;
    int items=5,index=1,w=1400;QString text="stale",tooltip;
    Widget *parent=nullptr;QVBoxLayout box;
    Widget(){box.owner=this;}
    Widget *parentWidget(){return parent;}
    QVBoxLayout *layout(){return &box;}
    void setVisible(bool b){hidden=!b;}void hide(){hidden=true;}bool isHidden()const{return hidden;}
    void setEnabled(bool b){enabled=b;}void setChecked(bool b){checked=b;}bool isChecked()const{return checked;}
    void setToolTip(const QString &s){tooltip=s;}
    void setText(const QString &s){text=s;}void clear(){items=0;text.clear();}
    void setInspectorLabels(const QString&,const QString&,const QString&){axes=false;}
    void setCurrentIndex(int i){index=i;} int currentIndex()const{return index;}
    int width()const{return w;}int height()const{return 700;}
    bool isMaximized()const{return true;}bool isFullScreen()const{return false;}
    Geometry frameGeometry()const{return {};}Hint minimumSizeHint()const{return {};}
    void resize(int n,int){w=n;}
};
void QVBoxLayout::insertWidget(int i,Widget *w){assert(i>=0&&i<=count());widgets.insert(widgets.begin()+i,w);w->parent=owner;}
using QWidget=Widget;
struct QScreen {Geometry geometry()const{return {};}Geometry availableGeometry()const{return {};}};
struct QGuiApplication {static std::vector<QScreen*> screens(){return {};}static QScreen *primaryScreen(){return nullptr;}};
struct Split:Widget {Widget right;std::vector<int> sizes;int handleWidth()const{return 5;}Widget *widget(int i){assert(i==2);return &right;}void setSizes(std::initializer_list<int> n){sizes=n;}};
struct QSignalBlocker {Widget *p;bool old;explicit QSignalBlocker(Widget *w):p(w),old(w->blocked){p->blocked=true;}~QSignalBlocker(){p->blocked=old;}};
void replaceModel(Widget *w,std::nullptr_t){w->model=false;}
struct Timer {bool running=true;void stop(){running=false;}bool isActive()const{return running;}};
struct DifferenceModel {int rows=6;void replace(){rows=0;}};
struct View:Widget {
    int bytes=128;bool documentMode=true;View *peer=nullptr;bool logical=true;
    qint64 cursor=34;bool *loading=nullptr;
    void setDocumentMode(bool b){assert(*loading);documentMode=b;}
    void setData(QByteArray){assert(*loading);bytes=0;cursor=0;}
    void setFocus(){assert(*loading);}
    void setComparisonPeer(View *p,bool l=false){peer=p;logical=l;}
    void setResearchAddress(qint64){}
    qint64 cursorPosition()const{return cursor;}int preferredViewWidth()const{return 500;}
};
struct Definitions {bool present=false;};
struct RomInspector {
    bool choosingComparison=false;
    bool loading=false,updatingTable=false,opened[2]={true,true},secondOpen=true,keepMapAfterEdit=true,applyCompatible=true,applyAxes=true;
    bool layoutReadOnly[2]={true,true},identityInvalid[2]={true,true};
    void refreshEditability(){}
    bool invalidGeometry[2]={true,true},differencesDirty=false,allowClose=true,tableNavigation=true;
    bool exportPending=true;quint64 differenceRevision=0;
    int active=1,hitSide=1,mapMode=2,shownMap=4,shownSide=1,shownMode=2;
    qint64 shownAddress=99,lastSize[2]={128,128};
    quint64 documentIds[2]={1,2},definitionRevisions[2]={3,4},documentRevisions[2]={5,6};
    QString paths[2]={"original","compared"};Definitions defs[2]={{true},{true}};
    std::vector<int> indices[2]={{1},{2}},hits={3},tableChanges={1},rawChanges={2};
    std::map<quint64,qint64> documentCursors;
    std::unique_ptr<int> backing[2];
    int differenceMap=2,differencePart=1,differencePeer=3;QString differenceMismatch="stale";
    qint64 differenceRelative=10,differenceRawPosition=20;
    View a,b;View *views[2]={&a,&b};
    Widget p[2],*panels[2]={&p[0],&p[1]},modes[3],*modeButtons[3]={&modes[0],&modes[1],&modes[2]};
    Widget headings[2],*romHeadings[2]={&headings[0],&headings[1]};
    Widget headers[2],selectors[2],files[2],info[2],unopened;
    Widget *romHeaders[2]={&headers[0],&headers[1]},*documentSelectors[2]={&selectors[0],&selectors[1]},*fileNames[2]={&files[0],&files[1]},*names[2]={&info[0],&info[1]},*unopenedPickers=&unopened;
    struct {bool list=true;} documents;
    Widget descriptionWidget,*mapDescription=&descriptionWidget;
    Widget w[15],*applyButton=&w[0],*matches=&w[1],*table=&w[2],*tableTitle=&w[3],*mapWidget=&w[4],*mapInfo=&w[5],*offset=&w[6],*openSecond=&w[7],*closeFirst=&w[8],*closeSecond=&w[9],*compareButton=&w[10],*previous=&w[11],*next=&w[12],*summary=&w[13],*differencesPageButton=&w[14];
    Widget status,page,tablePage,cancel,top,nav,tabs,*differenceStatus=&status,*rightPages=&page,*tablePageButton=&tablePage,*cancelScan=&cancel,*navigationStatus=&nav,*differenceTabs=&tabs;
    Timer scan,edit,difference,*scanTimer=&scan,*editTimer=&edit,*differenceTimer=&difference;
    DifferenceModel model,addresses,*differenceModel=&model,*addressDifferenceModel=&addresses;Split splitter,*split=&splitter;
    Widget pagesControl,modesControl,tableAction,*comparisonPages=&pagesControl,*comparisonModes=&modesControl,*tablePanelAction=&tableAction,*rightPanel=&splitter.right;
    int confirmations=0,selectorUpdates=0,signals=0,inspections=0,searchInvalidations[2]={0,0};
    void invalidateTableSearch(int side){++searchInvalidations[side];}
    RomInspector(){tableAction.checked=true;a.loading=b.loading=&loading;a.peer=&b;b.peer=&a;backing[0].reset(new int(1));backing[1].reset(new int(2));
        for(int i=0;i<2;++i)p[i].box.insertWidget(0,&headers[i]);}
    bool confirmClose(int){++confirmations;return allowClose;}
    void updateDocumentSelectors(){++selectorUpdates;}
    void selectAddress(int side,qint64 address){assert(!loading&&opened[side]&&active==side);shownAddress=address;shownSide=side;++inspections;}
    void updateLabel(int){}
    void editorStateChanged(){++signals;}
    void comparisonChanged(bool b){assert(!b);}
    bool logicalWrx02(){return false;}
    void updateTableComparison(int,int){if(tableNavigation){a.setComparisonPeer(nullptr);b.setComparisonPeer(nullptr);}}
    void startDifferenceScan(){assert(false);}
    void setTableNavigation(bool){assert(false);}
    QWidget *window(){return &top;}
    void detachDocument(int);void closeRom(int);void resetSide(int);void updatePairState();void updateRomHeaders();void updateComparisonControls();void clearTables();void invalidateDifferences();void stopScan(const QString& text=QString());void selectDifferencePage(bool);void updateModeButtons();void configureComparisonPeers();void fitPanels();
};
'''
cases = r'''
int main(){
    int checks=0;
    for(int side:{0,1})for(bool linked:{false,true})for(int mode:{0,1,2})for(int active:{0,1})for(bool pending:{false,true}){
        RomInspector r;r.mapMode=mode;r.active=active;r.scan.running=r.edit.running=r.difference.running=pending;
        r.documents.list=linked;r.updateRomHeaders();
        if(!linked){r.documentIds[0]=r.documentIds[1]=0;r.a.documentMode=r.b.documentMode=false;}
        else{r.backing[0].reset();r.backing[1].reset();}
        const int other=1-side;const auto survivor=r.views[other]->cursorPosition();
        const auto id=r.documentIds[other];const auto backing=r.backing[other].get();
        r.allowClose=false;r.closeRom(side);
        assert(r.secondOpen&&r.opened[side]&&r.views[side]->bytes==128&&r.table->model&&r.differenceModel->rows==6&&r.addressDifferenceModel->rows==6&&r.signals==0&&r.selectorUpdates==0);
        assert(r.scan.running==pending&&r.edit.running==pending&&r.difference.running==pending&&!r.searchInvalidations[0]&&!r.searchInvalidations[1]);
        ++checks;
        r.allowClose=true;r.closeRom(side);
        assert(!r.loading&&!r.secondOpen&&!r.opened[side]&&r.opened[other]&&r.active==other&&r.hitSide==other&&r.mapMode==other);
        assert(r.panels[side]->hidden&&!r.panels[other]->hidden&&r.splitter.sizes.at(side)==0&&r.splitter.sizes.at(other)==500&&r.splitter.sizes.at(2)==895);
        assert(r.romHeaders[side]->parentWidget()==r.unopenedPickers&&r.romHeaders[other]->parentWidget()==r.panels[other]);
        assert(r.unopenedPickers->hidden&&r.documentSelectors[side]->hidden==!linked&&r.romHeaders[side]->hidden&&r.names[side]->hidden);
        assert(r.fileNames[other]->hidden==linked&&!r.names[other]->hidden&&r.documentSelectors[other]->hidden==!linked);
        assert(!r.views[side]->enabled&&r.views[other]->enabled&&r.views[side]->bytes==0&&r.views[other]->bytes==128&&r.views[other]->cursorPosition()==survivor);
        assert(!r.views[side]->peer&&!r.views[other]->peer&&!r.views[side]->logical&&!r.views[other]->logical);
        assert(!r.documentIds[side]&&!r.definitionRevisions[side]&&!r.documentRevisions[side]&&r.documentIds[other]==id&&r.backing[other].get()==backing&&!r.backing[side]);
        assert(r.paths[side].isEmpty()&&!r.defs[side].present&&r.defs[other].present&&r.indices[side].empty()&&!r.indices[other].empty());
        assert(!r.scan.running&&!r.edit.running&&!r.difference.running&&!r.cancelScan->enabled&&!r.keepMapAfterEdit&&r.differencesDirty);
        assert(r.tableChanges.empty()&&r.rawChanges.empty()&&!r.differenceModel->rows&&!r.addressDifferenceModel->rows&&!r.tableNavigation&&r.navigationStatus->hidden&&r.differenceMap==0&&r.differencePart==-1&&r.differencePeer==-1&&r.differenceRelative==0&&r.differenceRawPosition==0&&r.differenceMismatch.isEmpty());
        assert(!r.table->model&&r.table->hidden&&r.tableTitle->text.isEmpty()&&r.matches->items==0&&r.matches->hidden&&r.hits.empty()&&r.mapWidget->hidden&&!r.mapWidget->axes&&r.mapDescription->hidden&&r.mapDescription->text.isEmpty()&&!r.applyCompatible&&!r.applyAxes&&!r.applyButton->enabled&&!r.updatingTable&&!r.applyButton->tooltip.isEmpty());
        assert(r.shownAddress==survivor/2&&r.shownSide==other&&r.shownMap==-1&&r.shownMode==-1&&r.inspections==1);
        assert(!r.differencesPageButton->enabled&&r.rightPages->index==0&&r.tablePageButton->checked&&!r.differencesPageButton->checked&&r.modeButtons[other]->checked&&!r.modeButtons[other]->enabled&&!r.modeButtons[2]->enabled);
        assert(r.selectorUpdates==1&&r.signals==1&&r.confirmations==2&&r.searchInvalidations[side]==1&&r.searchInvalidations[other]==0);
        assert(r.comparisonPages->hidden&&r.comparisonModes->hidden&&!r.compareButton->hidden&&r.compareButton->enabled&&r.tablePanelAction->enabled&&!r.rightPanel->hidden);
        assert(r.closeSecond->hidden==!r.opened[1]);
        r.tablePanelAction->setChecked(false);r.updateComparisonControls();r.fitPanels();assert(r.rightPanel->hidden&&r.splitter.sizes.at(2)==0&&r.splitter.sizes.at(other)==1395);
        r.choosingComparison=true;r.updateRomHeaders();r.updateComparisonControls();assert(r.unopenedPickers->hidden==!linked&&!r.rightPanel->hidden&&r.openSecond->enabled&&!r.openSecond->hidden);
        r.choosingComparison=false;r.updateRomHeaders();r.updateComparisonControls();
        if(linked)assert(r.documentCursors.at(quint64(side+1))==34);
        ++checks;
        r.closeRom(other);
        assert(!r.opened[0]&&!r.opened[1]&&!r.secondOpen&&r.active==0&&!r.panels[0]->hidden&&r.panels[1]->hidden&&!r.openSecond->enabled&&r.offset->text.isEmpty());
        ++checks;
    }
    for(bool linked:{false,true})for(int side:{0,1}){RomInspector r;r.documents.list=linked;
        r.panels[side]->hide();r.opened[side]=false;r.updateRomHeaders();
        assert(r.romHeaders[side]->parentWidget()==r.unopenedPickers&&r.unopenedPickers->hidden);
        r.choosingComparison=true;r.updateRomHeaders();assert(r.unopenedPickers->hidden==!linked);r.choosingComparison=false;
        r.panels[side]->setVisible(true);r.opened[side]=true;r.updateRomHeaders();
        assert(r.romHeaders[side]->parentWidget()==r.panels[side]&&r.panels[side]->box.widgets.front()==r.romHeaders[side]&&r.unopenedPickers->hidden&&r.unopenedPickers->box.count()==0);
        assert(r.names[side]->hidden==false&&r.documentSelectors[side]->hidden==!linked&&r.fileNames[side]->hidden==linked);++checks;}
    for(int side:{0,1}){RomInspector r;r.allowClose=false;r.detachDocument(side);assert(r.confirmations==0&&!r.opened[side]&&!r.table->model&&r.differenceModel->rows==0&&!r.secondOpen);++checks;}
    std::cout<<"PASS "<<checks<<" ROM close/cancel/detach/visibility and state-reset scenarios (production methods, C++ widget doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'close_test.cpp'
    exe = Path(tmp) / 'close_test'
    cpp.write_text(stub + implementation + cases)
    subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('Native Qt layout, focus and rendering: NOT_RUN (see tests/hex_editor_test.pro)')
