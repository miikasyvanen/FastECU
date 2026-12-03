#!/usr/bin/env python3
"""Preserve single-ROM tools and exercise actual candidate navigation callbacks."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
inspector=(root/'hexedit/rom_inspector.cpp').read_text()
editor=(root/'hexedit/hexedit.cpp').read_text()
for action in ('openAct','saveAct','saveAsAct','saveReadable','saveSelectionReadable','undoAct','redoAct','findAct','findNextAct','optionsAct','aboutAct','aboutQtAct','exitAct'):
    assert 'addAction('+action+')' in editor,action
for tool,method in [('checksumAction','showChecksum'),('structureAction','showStructure'),('searchAction','findTables'),('xmlAction','exportSelectionXml')]:
    assert 'connect('+tool+',&QAction::triggered,this,&RomInspector::'+method+')' in inspector
assert 'searchAction->setEnabled(opened[0]||opened[1])' in inspector
assert 'xmlAction->setEnabled(has&&views[active]->selectionLength()>0)' in inspector
assert 'dataPanel=new QDialog(this,Qt::Tool)' in inspector and 'dataPanel->setModal(false)' in inspector
assert 'dataPanel,&QDialog::finished' in inspector and 'dataAction->setChecked(false)' in inspector
assert 'rightLayout->addWidget(dataPanel)' not in inspector
assert 'comparisonPages->setVisible(paired);comparisonModes->setVisible(paired)' in inspector
assert 'rightPanel->setVisible(paired||picking||tablePanelAction->isChecked())' in inspector
search=inspector.split('void RomInspector::findTables(){',1)[1].split('void RomInspector::exportSelectionXml',1)[0]
assert 'dialog->setAttribute(Qt::WA_DeleteOnClose,false)' in search and 'dialog->setModal(false)' in search
assert 'dialog->show();' in search and 'dialog->exec()' not in search
assert 'result,&QTableWidget::cellClicked' in search and 'result,&QTableWidget::cellActivated' not in search
assert 'Qt::Key_Return,Qt::Key_Enter' in search and 'Qt::WidgetWithChildrenShortcut' in search
assert 'result,&QTableWidget::cellDoubleClicked' in search and 'result,&QTableWidget::currentCellChanged' in search
assert 'previewSplit=new QSplitter(Qt::Horizontal)' in search and 'previewSplit->addWidget(splitter)' in search and 'previewSplit->addWidget(preview)' in search
assert 'previewHeader->setSectionResizeMode(QHeaderView::Interactive)' in search
assert 'previewHeader->setStretchLastSection(false)' in search
assert 'previewMetrics.horizontalAdvance(QStringLiteral("00000"))+12' in search
assert 'previewMetrics.width(QStringLiteral("00000"))+12' in search
assert 'preview->setColumnCount(0)' not in search and 'preview->resizeColumnsToContents()' not in search
assert 'item->setToolTip(text)' in search and 'preview->horizontalHeaderItem(c)->setToolTip(xs.at(c))' in search
assert 'const QSignalBlocker block(result)' in search and '*selectedRow=-1;showTable->setEnabled(false);setPreviewVisible(false)' in search

def between(start,end):
    return search[search.index(start):search.index(end,search.index(start))]

visibility=between('    auto setPreviewVisible=', '    setPreviewVisible(false);')
clear=between('    auto clearPreview=', '    auto selectedRow=')
valid=between('    const QPointer<QDialog> dialogGuard(dialog);', '    connect(this,&RomInspector::editorStateChanged')
goto=between('    auto gotoData=', '    auto renderPreview=')
methods=inspector[inspector.index('void RomInspector::gotoCandidateAddress('):inspector.index('void RomInspector::findTables(){')].replace('void RomInspector::gotoCandidateAddress','void gotoCandidateAddress')
navigate=between('    auto navigate=', '    // Explicit double-click/Enter')
invalidate=between('    auto invalidatePreview=', '    for(const auto &f:fields)')
def clicked(name):
    callback=between('    connect('+name+',&QPushButton::clicked,dialog,','    });')
    return 'auto '+name+'Click='+callback.split('dialog,',1)[1]+'    };'

program=r''' 
#include <cassert>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <array>
#include <vector>
#include <memory>
using qint64=std::int64_t;using Offset=qint64;
struct QString:std::string{
    using std::string::string;QString()=default;QString(std::string s):std::string(std::move(s)){}
    QString trimmed()const{return *this;}
    qint64 toLongLong(bool *ok,int base)const{try{std::size_t n=0;auto v=std::stoll(*this,&n,base);*ok=n==size();return v;}catch(...){*ok=false;return 0;}}
};
namespace Qt {enum {UserRole};}
using QDialog=int;
template<class T>struct QPointer{T *p;explicit QPointer(T *v):p(v){}explicit operator bool()const{return p;}T *data()const{return p;}};
#define emit
template<class T> struct QScopedValueRollback{T &ref,saved;QScopedValueRollback(T &r,T v):ref(r),saved(r){r=v;}~QScopedValueRollback(){ref=saved;}};
QString addressText(qint64 n){std::ostringstream s;s<<"0x"<<std::hex<<n;return s.str();}
struct Item{qint64 value;Item data(int){return *this;}qint64 toLongLong(){return value;}QString text(){return addressText(value);}};
struct Widget{bool enabled=true,visible=true;void setEnabled(bool v){enabled=v;}void setVisible(bool v){visible=v;}bool isHidden()const{return !visible;}};
struct List:Widget{std::vector<std::array<Item,5>> items{{{{1},{-1},{12},{0},{64}}},{{{20},{22},{40},{0},{76}}},{{{0},{-1},{-1},{0},{88}}},{{{0},{-1},{128},{0},{100}}}};Item *item(int row,int col){assert(col>=0&&col<5);return row>=0&&row<int(items.size())?&items[row][col]:nullptr;}};
struct Label:Widget{QString value;void setText(QString s){value=s;}QString text()const{return value;}};
struct Preview:Widget{int rows=0;void setRowCount(int n){rows=n;}int rowCount()const{return rows;}int columnCount()const{return 4;}Item *takeHorizontalHeaderItem(int){return nullptr;}};
struct Spin{int n=0;void setValue(int v){n=v;}};
struct View{qint64 cursor=0,research=-1,top=-1; qint64 dataSize(){return 128;}void gotoByteAtTop(qint64 p){cursor=2*p;top=p;}qint64 cursorPosition(){return cursor;}void setResearchAddress(qint64 p){research=p;}};
struct RomInspector{
 static QString tr(const char *s){return s;}
 bool opened[2]={true,true},synchronizing=false;unsigned searchImageRevisions[2]={8,9},candidateRevision=0;
 int candidateSide=-1;Offset candidateLastAddress=-1;struct Pointer{void *p=nullptr;void *data(){return p;}} candidateResults;
 bool tableSearchCurrent(){return candidateResults.data()&&candidateSide>=0&&opened[candidateSide]&&candidateRevision==searchImageRevisions[candidateSide];}
 // METHODS
 int active=1;View a,b,*views[2]={&a,&b};qint64 shownAddress=99;int inspected=0,updates=0;
 void selectAddress(int side,qint64 address){assert(!synchronizing&&side==active&&address==views[side]->cursor/2&&shownAddress==-1);++inspected;}
 void editorStateChanged(){++updates;}
 void test(int side,bool smart){List list;Label label,status;auto *result=&list;auto *note=&label;auto *previewStatus=&status;int dialogStorage=0;auto *dialog=&dialogStorage;candidateResults.p=dialog;candidateSide=side;const auto revision=searchImageRevisions[side];candidateRevision=revision;auto *view=views[side];
 Widget next,exportButton,refresh;Label toggle;auto *nextPage=&next,*exportXml=&exportButton,*refreshPreview=&refresh;auto *showTable=&toggle;
 Preview p;auto *preview=&p;
 Spin cols,rows;auto *nx=&cols,*ny=&rows;auto pageShapes=std::make_shared<std::vector<std::pair<int,int>>>(4,std::make_pair(4,1));if(smart)(*pageShapes)[1]={129,2};
 Label addr[3];struct Field{Label*address;};std::array<Field,3> fields{{{&addr[0]},{&addr[1]},{&addr[2]}}};
 auto selectedRow=std::make_shared<int>(-1);int renders=0;
 // VISIBILITY
 // CLEAR
 setPreviewVisible(false);showTable->setEnabled(false);exportXml->setEnabled(false);
 // VALID
 // GOTO
 auto renderPreview=[&](bool navigate){++renders;preview->setRowCount(1);exportXml->setEnabled(true);bool ok=false;auto data=addr[0].text().toLongLong(&ok,16);assert(ok);if(navigate)gotoData(data);};
 // INVALIDATE
 int smartSelections=0;auto applySmartSelection=[&](int row){assert(smart&&row==*selectedRow);++smartSelections;};
 // NAVIGATION
 // TOGGLE
 // REFRESH
 auto at=[&](qint64 pos){assert(active==side&&view->cursorPosition()/2==pos&&view->top==pos&&view->research==pos&&result->enabled&&views[1-side]->cursorPosition()==0);};
 assert(preview->isHidden()&&toggle.value=="Show Table"&&!toggle.enabled);
 active=1-side;navigate(0,2,false);at(12);assert(preview->isHidden()&&renders==0&&toggle.enabled&&nx->n==4&&ny->n==1);
 showTableClick();at(12);assert(!preview->isHidden()&&renders==1&&toggle.value=="Close table"&&exportXml->enabled);
 showTableClick();assert(preview->isHidden()&&renders==1&&toggle.value=="Show Table"&&exportXml->enabled);
 navigate(1,smart?4:2,false);at(40);assert(preview->isHidden()&&renders==1&&!exportXml->enabled);
 if(smart)assert(nx->n==129&&ny->n==2&&addr[2].value=="0x16");else assert(nx->n==4&&ny->n==1&&addr[2].value.empty());
 navigate(1,smart?4:2,true);at(40);assert(!preview->isHidden()&&renders==2);
 navigate(1,2,true);at(40);assert(renders==2); // duplicate activation only navigates
 addr[0].setText("0x18");invalidatePreview();assert(!exportXml->enabled&&preview->rowCount()==0);
 refreshPreviewClick();at(24);assert(renders==3&&exportXml->enabled);
 showTableClick();showTableClick();at(24);assert(renders==4&&addr[0].value=="0x18");
 navigate(0,2,false);at(12);assert(!preview->isHidden()&&renders==5&&*selectedRow==0);assert(smartSelections==(smart?3:0));
 const int before=inspected;for(int row:{-1,2,3,100}){navigate(row,2,true);assert(inspected==before&&renders==5&&result->enabled);}
 ++searchImageRevisions[1-side];showTableClick();assert(preview->isHidden()&&result->enabled&&inspected==before);
 ++searchImageRevisions[side];showTableClick();assert(!result->enabled&&!nextPage->enabled&&!exportXml->enabled&&!refreshPreview->enabled&&!toggle.enabled&&preview->rows==0&&preview->isHidden()&&inspected==before&&!note->value.empty());
 searchImageRevisions[side]=revision;result->enabled=true;opened[side]=false;navigate(0,2,true);assert(!result->enabled&&inspected==before&&preview->isHidden());
 }
};
int main(){for(int side:{0,1})for(bool smart:{false,true}){RomInspector r;r.test(side,smart);}std::cout<<"PASS candidate selection, toggle, double activation, manual parameters, invalid/stale/closed scenarios on both ROM sides and both search modes (production callbacks)\n";}
'''.replace('// METHODS',methods).replace('// VISIBILITY',visibility).replace('// CLEAR',clear).replace('// VALID',valid).replace('// GOTO',goto).replace('// INVALIDATE',invalidate).replace('// NAVIGATION',navigate).replace('// TOGGLE',clicked('showTable')).replace('// REFRESH',clicked('refreshPreview'))
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'test.cpp';exe=Path(d)/'test';cpp.write_text(program)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS: legacy actions, compact interactive columns, horizontal preview and modeless dialog wiring (static); native Qt NOT_RUN')
