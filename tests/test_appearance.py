#!/usr/bin/env python3
"""Exercise real palette/preference logic with narrow C++ doubles.
Qt UI, platform palette events and native QSettings persistence require the
separate hex_editor_test.pro smoke test.
"""
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
read = lambda p: (root / p).read_text()
appearance = read('appearance.h')
colors = read('hexedit/hex_colors.h')
options = read('hexedit/optionsdialog.cpp')
editor = read('hexedit/hexedit.cpp')


def function(src, prefix):
    start = src.index(prefix)
    pos = src.index('{', start)
    depth = 1
    end = pos + 1
    while depth:
        depth += (src[end] == '{') - (src[end] == '}')
        end += 1
    return src[start:end]


# Both configuration formats and the real preview/commit/cancel wiring.
cfg = ET.parse(root / 'config/fastecu.cfg')
assert cfg.find(".//setting[@name='theme']/value").get('data') == 'system'
assert cfg.find(".//setting[@name='table_palette']/value").get('data') == 'default'
ui = ET.parse(root / 'hexedit/optionsdialog.ui')
assert ui.find(".//widget[@name='gbTableArea']") is not None
assert ui.find(".//widget[@name='pbTableFont']") is not None
assert 'setOrganizationName(QStringLiteral("FastECU"))' in read('main.cpp')
assert 'setApplicationName(QStringLiteral("FastECU"))' in read('main.cpp')
assert 'applyPreferences(optionsDialog->preferences())' in editor
assert '&QDialog::rejected, this, &HexEdit::readSettings' in editor
assert '&QDialog::accepted, this, &HexEdit::optionsAccepted' in editor
assert 'inspector->setTableFont(settings.tableFont)' in editor
assert 'QSignalBlocker blockFirst(first), blockSecond(second)' in editor
assert 'if (!preferences().save())' in options
assert 'overrides.clear();' in options
assert 'appearance::applyTheme(configValues->theme)' in read('mainwindow.cpp')
assert 'appearance::setTablePalette(configValues->table_palette)' in read('menu_actions.cpp')
assert 'map->refreshMapPalette' in read('menu_actions.cpp')
assert 'editor->refreshTablePalette()' in read('menu_actions.cpp')
settings=read('settings.cpp')
assert 'setFlow(QListView::TopToBottom)' in settings and 'setWrapping(false)' in settings
assert 'setFixedWidth(112)' in settings
assert 'document_index(window->objectName().section' in read('menu_actions.cpp')
assert 'WindowFit::wrapCentral(&w)' in read('main.cpp') and 'WindowFit::attach(&w)' in read('main.cpp')
assert 'WindowFit::scrollable(content)' in read('dataterminal.cpp') and 'WindowFit::attach(this)' in read('dataterminal.cpp')
assert 'adjust();' in function(read('hexedit/qhexedit/qhexedit.cpp'), 'void QHexEdit::setFont(')

stub = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
#include <string>
#include <variant>
#include <vector>
template<class T> T qBound(T a,T v,T b){return std::max(a,std::min(v,b));}
int qRound(double v){return int(std::lround(v));}
struct QString {
    std::string s;
    QString()=default;
    QString(const char *v):s(v){}
    bool operator==(const QString &o) const{return s==o.s;}
    bool operator<(const QString &o) const{return s<o.s;}
    bool endsWith(const QString &o) const{return s.size()>=o.s.size()&&s.compare(s.size()-o.s.size(),o.s.size(),o.s)==0;}
    double toDouble(bool *ok)const{try{size_t n;double v=std::stod(s,&n);*ok=n==s.size();return v;}catch(...){*ok=false;return 0;}}
};
#define QStringLiteral(s) QString(s)
using QStringList=std::vector<QString>;
struct QColor {
    bool valid=false,hsv=false; double a=0,b=0,c=0;
    QColor()=default;
    QColor(int r,int g,int b_):valid(true),a(r),b(g),c(b_){}
    static QColor fromHsvF(double h,double s,double v){QColor x;x.valid=x.hsv=true;x.a=h;x.b=s;x.c=v;return x;}
    bool isValid()const{return valid;}
    bool operator==(const QColor &o)const{return valid==o.valid&&hsv==o.hsv&&std::abs(a-o.a)<1e-9&&std::abs(b-o.b)<1e-9&&std::abs(c-o.c)<1e-9;}
};
struct QPalette {
    enum Role{Highlight,AlternateBase,Text};
    QColor color(Role r)const{return QColor(int(r)+10,int(r)+20,int(r)+30);}
};
struct QFont {
    int points=-1;std::string familyName;bool bold=false;
    QFont()=default; QFont(const char*f,int p):points(p),familyName(f){}
    void setPointSize(int p){points=p;} void setBold(bool b){bold=b;}
    int pointSize()const{return points;} int pixelSize()const{return -1;}
};
template<class K,class V>struct QHash {
    std::map<K,V> m;
    void insert(const K&k,const V&v){m[k]=v;}
    bool contains(const K&k)const{return m.count(k)!=0;}
    V value(const K&k,V fallback=V())const{auto it=m.find(k);return it==m.end()?fallback:it->second;}
    void clear(){m.clear();}
};
struct QVariant {
    std::variant<std::monostate,int,bool,QColor,QFont> v;
    QVariant()=default;
    template<class T> QVariant(T x):v(x){}
    template<class T>T value()const{auto p=std::get_if<T>(&v);return p?*p:T();}
    int toInt()const{return value<int>();} bool toBool()const{return value<bool>();}
};
struct QSettings {
    enum Status{NoError,AccessError};
    static std::map<QString,QVariant> store; static Status state;
    QVariant value(const QString&k,QVariant d=QVariant())const{auto it=store.find(k);return it==store.end()?d:it->second;}
    void setValue(const QString&k,const QVariant&v){store[k]=v;}
    void remove(const QString&k){store.erase(k);}
    void sync(){} Status status()const{return state;}
};
std::map<QString,QVariant> QSettings::store;
QSettings::Status QSettings::state=QSettings::NoError;
'''
implementation = 'namespace appearance {\n' + '\n'.join(function(appearance, sig) for sig in (
    'inline QString themeName(', 'inline QString tablePaletteName(',
    'inline QColor rangeColor(double value, double', 'inline QColor rangeColor(double value, const QString')) + '\n}\n'
implementation += 'namespace hex_colors {\n' + '\n'.join(function(colors, sig) for sig in ('inline QStringList keys(', 'inline QColor themeDefault(')) + '\n}\n'
implementation += read('hexedit/optionsdialog.h').split('struct HexEditorPreferences',1)[1].split('class OptionsDialog',1)[0].join(('struct HexEditorPreferences',''))
implementation += '\n'.join(function(options, sig) for sig in ('QFont HexEditorPreferences::defaultFont(', 'QFont HexEditorPreferences::defaultTableFont(', 'HexEditorPreferences HexEditorPreferences::load(', 'bool HexEditorPreferences::save(', 'QColor HexEditorPreferences::color('))
cases = r'''
int main(){
    using appearance::rangeColor;
    assert(appearance::themeName("dark")=="dark");
    assert(appearance::themeName("light")=="light");
    assert(appearance::themeName("invalid")=="system");
    assert(appearance::tablePaletteName("clouds")=="clouds");
    assert(appearance::tablePaletteName("invalid")=="default");
    assert(rangeColor(0,0,10,true)==QColor(86,185,255));
    assert(rangeColor(5,0,10,true)==QColor(171,220,255));
    assert(rangeColor(10,0,10,true)==QColor(255,255,255));
    assert(rangeColor(-5,0,10,true)==QColor(86,185,255));
    assert(rangeColor(15,0,10,true)==QColor(255,255,255));
    assert(rangeColor(0,0,10,false)==QColor::fromHsvF(0,0.85,0.85));
    assert(rangeColor(5,0,10,false)==QColor::fromHsvF(105.0/360,0.85,0.85));
    assert(rangeColor(10,0,10,false)==QColor::fromHsvF(210.0/360,0.85,0.85));
    assert(rangeColor(2,2,2,false)==QColor::fromHsvF(0,0.85,0.85));
    assert(!rangeColor(2,2,2,true).isValid());
    assert(!rangeColor(2,3,2,false).isValid());
    assert(!rangeColor(std::numeric_limits<double>::infinity(),0,10,true).isValid());
    assert(!rangeColor(2,"bad","10",true).isValid());
    assert(rangeColor(5,"0","10",true)==QColor(171,220,255));
    auto p=HexEditorPreferences::load();
    assert(p.bytesPerLine==16&&p.tableFont.pointSize()==9&&p.font.pointSize()==10);
    assert(p.addressArea&&p.asciiArea&&p.barArea&&p.highlighting&&p.overwriteMode&&!p.readOnly);
    QSettings s;
    s.setValue("BytesPerLine",0);s.setValue("TableFontSize",0);s.setValue("AddressAreaWidth",0);
    p=HexEditorPreferences::load();assert(p.bytesPerLine==16&&p.tableFont.pointSize()==9&&p.addressWidth==1);
    s.setValue("BytesPerLine",99);s.setValue("TableFontSize",99);s.setValue("AddressAreaWidth",99);
    p=HexEditorPreferences::load();assert(p.bytesPerLine==32&&p.tableFont.pointSize()==24&&p.addressWidth==8);
    p.bytesPerLine=8;p.tableFont=QFont("TableFamily",7);p.tableFont.setBold(true);p.font=QFont("test",11);p.readOnly=true;
    p.colors.insert("HexFontColor",QColor(3,4,5));p.colors.insert("BarFontColor",QColor(6,7,8));
    assert(p.save());auto saved=HexEditorPreferences::load();
    assert(saved.bytesPerLine==8&&saved.tableFont.pointSize()==7&&saved.tableFont.familyName=="TableFamily"&&saved.tableFont.bold&&saved.font.pointSize()==11&&saved.readOnly);
    QPalette palette;
    assert(saved.color("HexFontColor",palette)==QColor(3,4,5));
    assert(saved.color("BarFontColor",palette)==QColor(6,7,8));
    assert(saved.color("AddressFontColor",palette)==palette.color(QPalette::Text));
    assert(saved.color("AddressAreaColor",palette)==palette.color(QPalette::AlternateBase));
    assert(saved.color("SelectionColor",palette)==palette.color(QPalette::Highlight));
    assert(saved.color("HighlightingColor",palette)==QColor(139,225,188));
    assert(s.store.count("TableFontSize")==0&&s.store.count("TableFont")==1);
    saved.colors.insert("HighlightingColor",QColor(17,201,93));assert(saved.save());saved=HexEditorPreferences::load();
    assert(saved.color("HighlightingColor",palette)==QColor(17,201,93));
    saved.colors.clear();assert(saved.save());saved=HexEditorPreferences::load();
    assert(!saved.colors.contains("HexFontColor")&&!saved.colors.contains("BarFontColor"));
    assert(saved.color("HexFontColor",palette)==palette.color(QPalette::Text));
    assert(saved.color("HighlightingColor",palette)==QColor(139,225,188));
    assert(saved.bytesPerLine==8&&saved.tableFont.pointSize()==7);
    QSettings::state=QSettings::AccessError;assert(!saved.save());
    std::cout<<"PASS palette bounds, defaults, preference roundtrip, color reset and save failure (C++ doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'appearance_test.cpp'
    exe = Path(tmp) / 'appearance_test'
    cpp.write_text(stub + implementation + cases)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS configuration and source wiring; native Qt appearance/preview NOT RUN')
