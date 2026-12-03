#!/usr/bin/env python3
"""Exercise production ROM Structure navigation and saved-byte map flags.
C++ doubles model scrollbars/tree state; native Qt rendering is separate.
"""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
inspector=(root/'hexedit/rom_inspector.cpp').read_text()
widget=(root/'hexedit/qhexedit/qhexedit.cpp').read_text()
tree=(root/'calibration_treewidget.cpp').read_text()
main=(root/'mainwindow.cpp').read_text()
def method(source,signature):
    start=source.index(signature);opening=source.index('{',start);depth,end=1,opening+1
    while depth:
        depth+=(source[end]=='{')-(source[end]=='}');end+=1
    return source[start:end]
structure=method(inspector,'void RomInspector::showStructure(')
assert 'dialog->setModal(false)' in structure and 'dialog->setAttribute(Qt::WA_DeleteOnClose)' in structure
assert 'dialog->show();' in structure and 'dialog.exec()' not in structure and 'dialog.accept()' not in structure
assert 'result,&QTableWidget::cellClicked' in structure and 'result,&QTableWidget::cellActivated' in structure
assert 'if(!opened[side]||revision!=differenceRevision)return;' in structure
assert 'WindowFit::attach(dialog)' in structure
assert 'refreshModifiedMaps(calDataTree, ecuCalDef);' in method(tree,'QTreeWidget *CalibrationTreeWidget::buildCalibrationDataTree(')
refresh=method(main,'void MainWindow::refresh_document_views(')
assert 'if (selected_document() == index)' in refresh and 'CalibrationTreeWidget::refreshModifiedMaps(ui->calibrationDataTreeWidget, cal)' in refresh
assert refresh.index('CalibrationTreeWidget::refreshModifiedMaps')<refresh.index('emit romDocumentsChanged()')
assert 'cal->documentHistory.markSaved();' in method(main,'bool MainWindow::save_document(')
assert 'refresh_document_views(index, changed);' in method(main,'bool MainWindow::save_document(')
assert 'refresh_document_views(index, true);' in method(main,'qint64 MainWindow::document_history(')
nav=structure[structure.index('    auto navigate='):structure.index('    connect(result,&QTableWidget::cellClicked')]
# Reuse the journal double (not the journal implementation itself).
journal_test=(root/'tests/test_rom_document_history.py').read_text()
stub=journal_test.split("stub=r'''",1)[1].split("'''",1)[0]
stub=stub.replace('char at(qint64 i)const{return s.at(i);}','char at(qint64 i)const{return s.at(i);}\n    const char *constData()const{return s.data();}')
program=r'''
#include "rom_document_history.h"
#include "definition_normalized.h"
#include <cassert>
#include <iostream>
#include <set>
#include <random>
#include <limits>
using namespace rom_inspector;
using qlonglong=long long;
#define emit
struct QString:std::string{using std::string::string;QString()=default;QString(const std::string &v):std::string(v){}static QString fromStdString(const std::string&s){return s;}int toInt(bool*ok)const{try{std::size_t n=0;int x=std::stoi(*this,&n);*ok=n==size();return x;}catch(...){*ok=false;return 0;}}};
#define tr(s) QString(s)
struct QStringList:std::vector<QString>{using std::vector<QString>::vector;int size()const{return int(std::vector<QString>::size());}};
template<class T>struct QSet:std::set<T>{bool contains(const T &v)const{return this->count(v)!=0;}};
struct QFont{bool b=false;bool bold()const{return b;}void setBold(bool v){b=v;}};
struct QTreeWidgetItem{QString text1;QFont f;std::vector<QTreeWidgetItem*> children;bool expanded=true,selected=true,checked=true;int calls=0;
    explicit QTreeWidgetItem(QString index={}):text1(index){}int childCount()const{return int(children.size());}QTreeWidgetItem*child(int n){return children.at(n);}QString text(int c)const{assert(c==1);return text1;}QFont font(int c)const{assert(c==0);return f;}void setFont(int c,const QFont&v){assert(c==0);f=v;++calls;}};
struct QTreeWidget{std::vector<QTreeWidgetItem*> tops;bool blocked=false;int topLevelItemCount()const{return int(tops.size());}QTreeWidgetItem*topLevelItem(int i){return tops.at(i);}};
struct QSignalBlocker{QTreeWidget*t;bool previous;explicit QSignalBlocker(QTreeWidget*tree):t(tree),previous(tree->blocked){t->blocked=true;}~QSignalBlocker(){t->blocked=previous;}};
struct FileActions{struct EcuCalDefStructure{RomDocumentHistory documentHistory;QByteArray FullRomData;QStringList NameList;std::vector<definition_resolver::Table> inspectorTables;bool inspectorIdentityValid(const QByteArray&b)const{return b.size()>=2&&b.mid(0,2)==QByteArray("ID");}};};
struct CalibrationTreeWidget{static void refreshModifiedMaps(QTreeWidget*,const FileActions::EcuCalDefStructure*);};
struct Scroll{int value=0,limit=249;int maximum()const{return limit;}void setValue(int n){value=std::max(0,std::min(limit,n));}};
struct Viewport{int paints=0;void update(){++paints;}};
struct QHexEdit{qint64 cursor=0,size=4096;int _bytesPerLine=16;Scroll scroll;Viewport vp;bool focused=false;
    qint64 dataSize()const{return size;}qint64 cursorPosition()const{return cursor;}
    void gotoByte(qint64 a){cursor=2*a;scroll.setValue(std::max(0,int(a/_bytesPerLine)-6));}
    Scroll*verticalScrollBar(){return &scroll;}Viewport*viewport(){return &vp;}void setFocus(){focused=true;}void gotoByteAtTop(qint64);};
namespace Qt{enum{UserRole};}
struct Item{qint64 address;Item data(int role)const{assert(role==Qt::UserRole);return *this;}qint64 toLongLong()const{return address;}};
struct ResultTable{bool enabled=true;Item cells[4][2]={{{16},{31}},{{128},{143}},{{4090},{4095}},{{-1},{4096}}};Item*item(int row,int col){return row>=0&&row<4?&cells[row][col]:nullptr;}void setEnabled(bool v){enabled=v;}};
struct Label{QString text;void setText(QString s){text=s;}};
template<class T>struct QScopedValueRollback{T&ref,old;QScopedValueRollback(T&r,T x):ref(r),old(r){ref=x;}~QScopedValueRollback(){ref=old;}};
struct RomInspector{QHexEdit a,b,*views[2]={&a,&b};bool opened[2]={true,true},synchronizing=false,secondOpen=true,tableNavigation=false;unsigned differenceRevision=5;int active=0,selected=0,signals=0,inspections=0;qint64 shownAddress=99;
    void setTableNavigation(bool v){tableNavigation=v;}void selectAddress(int side,qint64 p){assert(!synchronizing&&side==active&&p==views[side]->cursor/2&&shownAddress==-1);++selected;}
    void refreshDataInspector(){++inspections;}void editorStateChanged(){++signals;}
    void test(int side){ResultTable list;Label label;auto *result=&list;auto *note=&label;const auto revision=differenceRevision;
    // NAV
    for(int row:{0,1,2,1,0})for(int column:{0,1}){
        active=1-side;navigate(row,column);auto addr=list.cells[row][column].address;
        assert(active==side&&views[side]->cursor==2*addr&&list.enabled&&views[side]->scroll.value==std::min(int(addr/16),views[side]->scroll.limit));
        assert(views[1-side]->cursor==0&&views[side]->vp.paints>0&&views[side]->focused&&tableNavigation==secondOpen);
    }
    assert(selected==10&&inspections==10&&signals==10);
    for(int row:{-1,3,100})for(int col:{0,1})navigate(row,col);
    assert(signals==10&&list.enabled);++differenceRevision;navigate(0,0);assert(!list.enabled&&signals==10&&!label.text.empty());
    differenceRevision=revision;opened[side]=false;list.enabled=true;navigate(1,1);assert(!list.enabled&&signals==10);
    }
};
'''.replace('// NAV',nav)
program+='\n'+method(widget,'void QHexEdit::gotoByteAtTop(')+'\n'+method(tree,'void CalibrationTreeWidget::refreshModifiedMaps(')+'\n'
program+=r'''
int main(){
    int checks=0;
    for(int side:{0,1})for(bool paired:{false,true}){RomInspector r;r.secondOpen=paired;r.test(side);++checks;}
    QHexEdit view;view.gotoByteAtTop(128);assert(view.scroll.value==8&&view.cursor==256);++checks;
    view.gotoByteAtTop(4095);assert(view.scroll.value==view.scroll.maximum()&&view.cursor==8190);++checks;
    view.gotoByteAtTop(-1);view.gotoByteAtTop(4096);assert(view.cursor==8190);++checks;
    FileActions::EcuCalDefStructure cal;cal.FullRomData.s=std::string(256,0);cal.FullRomData.s.replace(0,2,"ID");
    cal.documentHistory.initialize(cal.FullRomData);cal.NameList={"A","B","C","missing"};
    for(int i=0;i<3;++i){definition_resolver::Table m;m.name=cal.NameList.at(i);m.data.layout=i==0?Span(32,2,1,3):i==1?Span(34,1,1,1):Span(80,1,1,1);if(i<2)m.x.layout=Span(60,1,1,2);cal.inspectorTables.push_back(m);}
    // Rich-only tables must not shift the legacy tree's indices.
    definition_resolver::Table rich;rich.name="rich only";rich.data.layout=Span(34,1,1,1);cal.inspectorTables.insert(cal.inspectorTables.begin(),rich);
    QTreeWidget tree;QTreeWidgetItem folder,other,info,a("0"),b("1"),c("2"),unknown("3"),label;
    folder.children={&a,&b};other.children={&c,&unknown};info.children={&label};tree.tops={&info,&folder,&other};
    auto verify=[&](bool A,bool B,bool C){CalibrationTreeWidget::refreshModifiedMaps(&tree,&cal);assert(a.f.b==A&&b.f.b==B&&c.f.b==C&&!unknown.f.b&&folder.f.b==(A||B)&&other.f.b==C&&!info.f.b&&!label.f.b);assert(!tree.blocked&&folder.expanded&&a.selected&&a.checked);++checks;};
    auto edit=[&](int p,char v){cal.FullRomData.s.at(p)=v;cal.documentHistory.record(cal.FullRomData);};
    auto undo=[&]{assert(cal.documentHistory.undo());cal.FullRomData=cal.documentHistory.current;};
    auto redo=[&]{assert(cal.documentHistory.redo());cal.FullRomData=cal.documentHistory.current;};
    verify(false,false,false);edit(33,1);verify(false,false,false);edit(34,2);verify(true,true,false);
    edit(60,3);verify(true,true,false);edit(80,4);verify(true,true,true);undo();verify(true,true,false);redo();verify(true,true,true);
    cal.documentHistory.markSaved();verify(false,false,false);undo();verify(false,false,true);redo();verify(false,false,false);
    edit(34,0);verify(true,true,false);edit(34,2);verify(false,false,false);
    edit(60,0);verify(true,true,false);edit(0,'!');verify(false,false,false);undo();verify(true,true,false);
    // Exact masks, sparse geometry, static axes, and holes. Compare all bytes
    // against an independent byte-footprint oracle for each constructed span.
    std::mt19937 rng(40504);std::vector<unsigned char> saved(256,0),current=saved;
    for(int k=0;k<2000;++k){
        Span s(8+(rng()%16),4,2,6);s.columns=3;s.rows=2;s.padding=2;s.flipX=k&1;s.flipY=k&2;s.swapXY=false;s.little=k&4;
        s.mask=k&8?0x0ff0:0;
        std::fill(current.begin(),current.end(),0);const int offset=int(rng()%100),bit=int(rng()%8);current[offset]=static_cast<unsigned char>(1u<<bit);
        bool expected=false;for(int physical=0;physical<6;++physical){int pos=int(s.first)+(physical+2*(physical/3))*4;for(int j=0;j<2;++j){unsigned char mask=s.mask?(s.little?(j==0?0xf0:0x0f):(j==0?0x0f:0xf0)):0xff;if(offset==pos+j&&(current[offset]&mask))expected=true;}}
        assert(spanModified(s,current.data(),saved.data(),current.size())==expected);++checks;
    }
    Span bits(8,1,1,2);bits.bits={1,4};current=saved;current[8]=2;assert(!spanModified(bits,current.data(),saved.data(),256));++checks;
    current[8]=4;assert(spanModified(bits,current.data(),saved.data(),256));++checks;
    assert(!spanModified({},current.data(),saved.data(),256)&&!spanModified(Span(255,1,1,2),current.data(),saved.data(),256));++checks;
    std::cout<<"PASS "<<checks<<" structure-navigation, exact dirty-map/folder and randomized geometry checks (production methods, doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as d:
    d=Path(d);(d/'QByteArray').write_text(stub);(d/'test.cpp').write_text(program)
    exe=d/'test'
    subprocess.run(['g++','-std=c++17','-O1','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(d),'-I',str(root),str(d/'test.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Native Qt tree, window, scroll and paint NOT_RUN')
