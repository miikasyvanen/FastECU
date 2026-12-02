#!/usr/bin/env python3
"""Exercise the real Compare entry and description formatting with small UI doubles.
Native geometry, XML integration and actual Qt dialogs need the Qt smoke test.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'hexedit/rom_inspector.cpp').read_text(encoding='utf-8')
loader = (root / 'hexedit/rom_inspector_defs.cpp').read_text(encoding='utf-8')
# Confirm the production path uses the existing resolved description, not a second XML parser.
assert 'map.description=q(table.description)' in loader
assert 'for(const auto &table:cal.inspectorTables)' in loader
assert 'right->addWidget(mapWidget,1);' in source
assert source.index('right->addWidget(mapWidget,1);') < source.index('right->addWidget(mapInfo);') < source.index('right->addWidget(mapDescription);')
assert 'mapDescription->setTextFormat(Qt::PlainText);' in source
assert 'mapDescription->clear();mapDescription->hide();' in source
assert 'tableTitle->clear();tableTitle->hide();' in source
show = source.split('void RomInspector::showMap(', 1)[1].split('void RomInspector::updateModeButtons(', 1)[0]
assert 'Matching technical definitions' not in show and 'X: %4 [%5]' not in show
assert 'tableTitle->setText(gridNote);' in show  # retain nonduplicate axis safety warning
entry = source[source.index('bool RomInspector::openComparison(){'):source.index('bool RomInspector::openFile(')]
formatting = show[show.index('    QString description;'):show.index('    if(shownSide!=side')]
program = r'''
#include <cassert>
#include <iostream>
#include <string>
struct QString {
    std::string text;
    QString()=default;QString(const char*s):text(s){}QString(std::string s):text(s){}
    bool isEmpty()const{return text.empty();}
    bool operator==(const QString &other)const{return text==other.text;}
    QString &operator+=(const QString &other){text+=other.text;return *this;}
    QString arg(const QString &other)const{auto result=text;auto pos=result.find("%1");assert(pos!=std::string::npos);result.replace(pos,2,other.text);return result;}
};
#define tr(s) QString(s)
#define QStringLiteral(s) QString(s)
struct Widget {
    int items=1,index=0;bool focused=false,visible=false;QString text;
    int count()const{return items;}void setFocus(){focused=true;}void setCurrentIndex(int i){index=i;}
    void setText(const QString&s){text=s;}void setVisible(bool b){visible=b;}
};
struct Map{QString description;};
struct RomInspector {
    bool opened[2]={true,false},secondOpen=false,accept=true,choosingComparison=false;int dialogs=0,pages=0,updates=0;
    struct {bool list=true;} documents;
    Widget original,compared,tabs,label,*documentSelectors[2]={&original,&compared},*differenceTabs=&tabs,*mapDescription=&label;
    bool chooseSecondFile(){++dialogs;if(accept)secondOpen=true;return accept;}
    void selectDifferencePage(bool show){assert(show&&secondOpen);++pages;}
    void updateRomHeaders(){++updates;}void updateComparisonControls(){++updates;}void fitPanels(){++updates;}
    bool openComparison();
    void describe(int mode,const Map * const *maps){
        // FORMAT
    }
};
// ENTRY
int main(){
    for(bool primary:{false,true})for(bool secondary:{false,true})for(bool linked:{false,true})for(int count:{1,2,4})for(bool accept:{false,true}){
        RomInspector r;r.opened[0]=primary;r.opened[1]=secondary;r.documents.list=linked;r.secondOpen=primary&&secondary;r.compared.items=r.original.items=count;r.accept=accept;
        const bool pair=primary&&secondary,has=primary||secondary;
        const bool pick=has&&!pair&&linked&&count>1;
        const bool dialog=has&&!pair&&!pick;
        const bool result=has&&(pair||pick||(dialog&&accept));
        assert(r.openComparison()==result&&r.dialogs==int(dialog));
        assert(r.original.focused==(pick&&!primary)&&r.compared.focused==(pick&&primary)&&r.choosingComparison==pick&&r.updates==3*int(pick));
        assert(r.pages==int(result&&!pick)&&r.tabs.index==int(result&&!pick));
    }
    RomInspector r;Map a{"Alpha <literal>"},b{"Beta"},empty{""};const Map *maps[]={&a,&b};
    auto verify=[&](int mode,const char *expected){r.describe(mode,maps);assert(r.label.text==QString(expected));assert(r.label.visible==!QString(expected).isEmpty());};
    verify(0,"Description: Alpha <literal>");verify(1,"Description: Beta");verify(2,"Description: Original ROM: Alpha <literal>\nCompared ROM: Beta");
    maps[1]=&a;verify(2,"Description: Alpha <literal>");
    maps[1]=&empty;verify(1,"");verify(2,"Description: Original ROM: Alpha <literal>");
    maps[0]=&empty;verify(0,"");verify(2,"");
    maps[0]=nullptr;maps[1]=&b;verify(0,"");verify(1,"Description: Beta");verify(2,"Description: Compared ROM: Beta");
    maps[1]=nullptr;verify(2,"");
    std::cout<<"PASS: 48 Compare entry combinations, 12 description cases and footer wiring (production logic with doubles)\n";
}
'''.replace('// ENTRY', entry).replace('// FORMAT', formatting)
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'test.cpp'
    exe = Path(tmp) / 'test'
    cpp.write_text(program, encoding='utf-8')
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
