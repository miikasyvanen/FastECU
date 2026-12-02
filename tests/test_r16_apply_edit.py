#!/usr/bin/env python3
"""Compile production R16 transfer planning and numeric stepping against narrow Qt doubles.
Native dialog delivery, workspace font painting and real ROM definitions need the UI/manual tests.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'hexedit/rom_inspector.cpp').read_text()
header = (root / 'hexedit/rom_inspector_defs.h').read_text()
main = (root / 'mainwindow.cpp').read_text()
files = (root / 'file_actions.cpp').read_text()

def function(src, prefix):
    start = src.index(prefix)
    pos = src.index('{', start)
    depth, end = 1, pos + 1
    while depth:
        depth += (src[end] == '{') - (src[end] == '}')
        end += 1
    return src[start:end]

apply = function(source, 'void RomInspector::applyMap(')
assert 'if(wholeMap||selectionRanges.isEmpty())' in apply
assert apply.index('planCalibrationTransfer(') < apply.index('confirm.exec()') < apply.index('commitTableEdit(0,batch.patches()')
assert apply.count('commitTableEdit(') == 1
assert 'revision0!=searchImageRevisions[0]' in apply and 'revision1!=searchImageRevisions[1]' in apply
assert 'if(!axesVerified(x,y))' in apply and 'mapMismatch(original,compared,&a,&b)' in apply
edit = function(source, 'void RomInspector::editTableCell(')
assert edit.index('dialog.exec()!=QDialog::Accepted') < edit.index('model->setData(')
assert 'revision!=searchImageRevisions[side]' in edit
step = function(source, 'void RomInspector::stepTableCells(')
assert 'mapMode==2||views[mapMode]->isReadOnly()' in step and step.count('commitTableEdit(') == 1
assert step.index('batch.add(') < step.index('commitTableEdit(')
refresh = function(main, 'void MainWindow::refresh_document_views(')
assert 'const bool modified = cal->documentHistory.modified();' in refresh
assert 'font.setBold(modified);' in refresh and 'item->setFont(0, font);' in refresh
opening = function(files, 'FileActions::EcuCalDefStructure *FileActions::open_subaru_rom_file(')
assert 'if (!accepted && !readback)\n            return nullptr;' in opening
assert opening.index('return nullptr;', opening.index('if (!accepted && !readback)')) < opening.index('inspect_hitachi_checksum_profile')
workspace = function(main, 'bool MainWindow::open_calibration_file(')
assert workspace.index('if (!fileActions->open_subaru_rom_file(cal.get(), filename)) return true;') < workspace.index('ecuCalDef[index] = cal.release();')

stub = r'''
#include "hexedit/rom_inspector_core.h"
#include <cassert>
#include <iostream>
#include <iomanip>
#include <set>
using namespace rom_inspector;
using qint64=std::int64_t;
namespace Qt {enum CaseSensitivity{CaseInsensitive,CaseSensitive};}
struct QByteArray;
struct QString {
    std::string s;
    QString()=default;QString(const char*v):s(v){}QString(std::string v):s(std::move(v)){}
    bool isEmpty()const{return s.empty();}
    std::string toStdString()const{return s;}
    bool startsWith(const char *v)const{return s.rfind(v,0)==0;}
    QString trimmed()const{auto a=s.find_first_not_of(" \t\r\n"),b=s.find_last_not_of(" \t\r\n");return a==std::string::npos?QString():QString(s.substr(a,b-a+1));}
    double toDouble(bool *ok)const{try{auto t=trimmed().s;std::size_t n=0;double v=std::stod(t,&n);*ok=n==t.size();return v;}catch(...){*ok=false;return 0;}}
    static QString number(double n,char,int digits){std::ostringstream o;o<<std::setprecision(digits)<<n;return o.str();}
    static QString fromLatin1(const QByteArray &v);
    QString toUpper()const{auto v=s;for(char &c:v)c=char(std::toupper(static_cast<unsigned char>(c)));return v;}
    int compare(const QString &v,Qt::CaseSensitivity c)const{return c==Qt::CaseInsensitive?toUpper().s.compare(v.toUpper().s):s.compare(v.s);}
    friend bool operator==(const QString&a,const QString&b){return a.s==b.s;}
    friend bool operator!=(const QString&a,const QString&b){return !(a==b);}
    friend QString operator+(const QString&a,const QString&b){return a.s+b.s;}
};
#define QStringLiteral(x) QString(x)
struct RomInspector{static QString tr(const char *s){return s;}};
struct CalibrationMaps{static QString formatValue(double n,const QString&){return QString::number(n,'g',17);}};
struct QByteArray {
    std::string s;
    QByteArray()=default;QByteArray(std::string v):s(std::move(v)){}QByteArray(const char*p,int n):s(p,n){}QByteArray(int n,char c):s(n,c){}
    qint64 size()const{return qint64(s.size());}bool isEmpty()const{return s.empty();}
    const char*constData()const{return s.data();}char at(qint64 i)const{return s.at(i);}
    void append(char c){s+=c;}void append(const QByteArray &v){s+=v.s;}
    QByteArray toHex()const{std::string out;const char *hex="0123456789abcdef";for(unsigned char c:s){out+=hex[c>>4];out+=hex[c&15];}return out;}
    friend bool operator==(const QByteArray&a,const QByteArray&b){return a.s==b.s;}
};
QString QString::fromLatin1(const QByteArray &v){return v.s;}
template<class T>struct QVector:std::vector<T>{using std::vector<T>::vector;bool isEmpty()const{return this->empty();}qint64 size()const{return qint64(std::vector<T>::size());}T &last(){return this->back();}void append(const T&t){this->push_back(t);}};
using QStringList=QVector<QString>;
template<class A,class B>using QPair=std::pair<A,B>;
template<class A,class B>auto qMakePair(A a,B b){return std::make_pair(a,b);}
template<class T>using QSet=std::set<T>;
struct QHexEdit {
    QByteArray bytes=QByteArray(128,0);qint64 fail=-1;
    QByteArray dataAt(qint64 pos,qint64 n){if(pos<0||n<0||pos+n>bytes.size()||(fail>=pos&&fail<pos+n))return {};return bytes.s.substr(pos,n);}
};
'''
structs = header[header.index('struct SeriesScaling {'):header.index('using Loader =')]
cell = source[source.index('struct Cell {'):source.index('Cell valueAt(')]
impl = function(source, 'const Series &partSeries(') + '\n' + cell + '\n' + function(source, 'Cell valueAt(') + '\n' + source[source.index('enum class AxisComparison'):source.index('class MapModel :')]
cases = r'''
Series series(qint64 address,int n,int stride=1){Series s;s.declared=true;s.storage="uint8";s.expression=s.inverse="x";s.bytes=Span(address,stride,1,n);return s;}
void put(QHexEdit&v,qint64 p,unsigned char b){v.bytes.s.at(p)=char(b);}
unsigned char get(const QHexEdit&v,qint64 p){return static_cast<unsigned char>(v.bytes.at(p));}
void commit(QHexEdit &v,const PatchBatch &batch){for(const auto &p:batch.patches())v.bytes.s.replace(p.first,p.second.size(),p.second.s);}
int main(){
    int checks=0;auto check=[&](bool ok){++checks;if(!ok){std::cerr<<"failed check "<<checks<<"\n";assert(ok);}};
    QHexEdit a,b;Map m,n;m.rows=n.rows=2;m.columns=n.columns=2;
    m.data=series(4,4,2);n.data=series(30,4,2);m.x=series(14,2);n.x=series(42,2);m.y=series(18,2);n.y=series(47,2);
    for(int i=0;i<4;++i){put(a,4+i*2,10+i);put(b,30+i*2,20+i);put(a,5+i*2,0xa0+i);}
    put(a,14,1);put(a,15,2);put(b,42,3);put(b,43,4);put(a,18,8);put(a,19,9);put(b,47,10);put(b,48,11);
    auto initial=a.bytes,peer=b.bytes;QSet<qint64> full={0,1,2,3};
    check(compareAxis(m.x,&a,n.x,&b,2)==AxisComparison::Different&&compareAxis(m.y,&a,n.y,&b,2)==AxisComparison::Different);
    check(axesVerified(AxisComparison::Equal,AxisComparison::Different)&&!axesVerified(AxisComparison::Unverified,AxisComparison::Equal));
    {PatchBatch p;qint64 first=-1,other=-1;check(planCalibrationTransfer(m,n,&a,&b,full,true,p,first,other).isEmpty());
      check(a.bytes==initial&&b.bytes==peer&&first==4&&other==30);commit(a,p);
      auto expected=initial;for(int i=0;i<4;++i)expected.s[4+2*i]=peer.s[30+2*i];expected.s[14]=3;expected.s[15]=4;expected.s[18]=10;expected.s[19]=11;
      check(a.bytes==expected&&b.bytes==peer);check(compareAxis(m.x,&a,n.x,&b,2)==AxisComparison::Equal&&compareAxis(m.y,&a,n.y,&b,2)==AxisComparison::Equal);
      a.bytes=initial;}
    {PatchBatch p;qint64 first=-1,other=-1;check(!planCalibrationTransfer(m,n,&a,&b,{1},true,p,first,other).isEmpty()&&p.patches().isEmpty()&&a.bytes==initial&&b.bytes==peer);}
    {PatchBatch p;qint64 first=-1,other=-1;check(planCalibrationTransfer(m,n,&a,&b,{1},false,p,first,other).isEmpty());commit(a,p);auto expected=initial;expected.s[6]=peer.s[32];check(a.bytes==expected&&b.bytes==peer);a.bytes=initial;}
    {QHexEdit sameData=a;for(int i=0;i<4;++i)put(sameData,4+i*2,get(b,30+i*2));PatchBatch p;qint64 first=-1,other=-1;
      check(planCalibrationTransfer(m,n,&sameData,&b,full,true,p,first,other).isEmpty()&&first==14&&other==42);commit(sameData,p);check(get(sameData,14)==3&&get(sameData,19)==11);}
    {auto x=m,y=n;x.x=series(4,2,2);PatchBatch p;qint64 first=-1,other=-1;check(!planCalibrationTransfer(x,y,&a,&b,full,true,p,first,other).isEmpty()&&a.bytes==initial&&b.bytes==peer);}
    {auto x=m,y=n;x.x.bytes.mask=y.x.bytes.mask=0x0f;put(a,14,0xa1);put(b,42,0xc3);PatchBatch p;qint64 first=-1,other=-1;
      check(planCalibrationTransfer(x,y,&a,&b,full,true,p,first,other).isEmpty());commit(a,p);check(get(a,14)==0xa3&&get(b,42)==0xc3);a.bytes=initial;b.bytes=peer;}
    {b.fail=48;PatchBatch p;qint64 first=-1,other=-1;check(compareAxis(m.y,&a,n.y,&b,2)==AxisComparison::Unverified);check(!planCalibrationTransfer(m,n,&a,&b,full,true,p,first,other).isEmpty()&&a.bytes==initial&&b.bytes==peer);b.fail=-1;}
    {auto x=m,y=n;x.x={};y.x={};x.x.fixed=y.x.fixed={"low","high"};x.x.declared=y.x.declared=true;PatchBatch p;qint64 first=-1,other=-1;check(compareAxis(x.x,&a,y.x,&b,2)==AxisComparison::Equal);check(planCalibrationTransfer(x,y,&a,&b,full,true,p,first,other).isEmpty());commit(a,p);check(get(a,14)==1&&get(a,15)==2&&get(a,18)==10);a.bytes=initial;}
    {auto s=series(4,1);s.expression="x*2";s.inverse="x/2";s.minimum="0";s.maximum="40";
      check(stepCell(s,0,&a,2)==QByteArray(1,11));check(stepCell(s,0,&a,-2)==QByteArray(1,9));
      check(stepCell(s,0,&a,.25)==QByteArray(1,11));check(stepCell(s,0,&a,-.25)==QByteArray(1,9));
      check(stepCell(s,0,&a,0).isEmpty());check(stepCell(s,0,&a,std::numeric_limits<double>::infinity()).isEmpty());
      check(stepCell(s,0,&a,100)==QByteArray(1,20));put(a,4,20);check(stepCell(s,0,&a,2)==QByteArray(1,20));
      put(a,4,0);check(stepCell(s,0,&a,-2)==QByteArray(1,0));a.bytes=initial;
      s.inverse="bad";check(stepCell(s,0,&a,2).isEmpty());s.inverse="x/2";s.minimum="50";check(stepCell(s,0,&a,2).isEmpty());
      check(encodeCell(s,0,"-1",&a).isEmpty()||encodeCell(s,0,"-1",&a)==QByteArray(1,0));}
    {auto s=series(4,1);s.bytes.mask=0x0f;put(a,4,0xb7);check(stepCell(s,0,&a,1)==QByteArray(1,char(0xb8)));a.bytes=initial;}
    {auto s=series(4,1);s.storage="int8";put(a,4,0xfc);check(encodeCell(s,0,"-7",&a)==QByteArray(1,char(0xf9)));check(stepCell(s,0,&a,-1)==QByteArray(1,char(0xfb)));a.bytes=initial;}
    {auto s=series(4,1);put(a,4,255);check(stepCell(s,0,&a,1).isEmpty());a.bytes=initial;}
    check(a.bytes==initial&&b.bytes==peer);
    std::cout<<"PASS "<<checks<<" production transfer/step checks (Qt doubles); file/cancel/atomic commit wiring checked\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text('\n'.join([stub, structs, impl, cases]))
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O1','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Native Qt input, dialog and workspace font rendering NOT_RUN')
