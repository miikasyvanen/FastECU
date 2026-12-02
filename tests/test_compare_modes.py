#!/usr/bin/env python3
"""Exercise actual comparison scan/navigation and axis validation with C++ widget doubles.
Native model, signal delivery and painting require hex_editor_test.pro.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'hexedit/rom_inspector.cpp').read_text()
header = (root / 'hexedit/rom_inspector_defs.h').read_text()

def function(prefix):
    start = source.index(prefix)
    pos = source.index('{', start)
    depth, end = 1, pos + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

maps = header[header.index('struct SeriesScaling {'):header.index('using Loader =')].replace('QVector<Map>', 'List<Map>')
helpers = '\n'.join(function(n) for n in ('const Series &partSeries(', 'Offset firstMapByte(', 'bool sameName(', 'int uniqueCounterpart(', 'bool sameScaling(', 'std::pair<const SeriesScaling *,const SeriesScaling *> commonScaling(', 'QString seriesMismatch(', 'QString mapMismatch('))
axis = source[source.index('enum class AxisComparison'):source.index('// Encode a physical value')]
methods = '\n'.join(function('void RomInspector::'+n+'(') for n in ('invalidateDifferences','startDifferenceScan','cancelDifferenceScan','differenceStep','updateTableComparison','configureComparisonPeers','setTableNavigation','syncScroll','selectAddress','selectMapPair','jumpToDifference','jumpToAddressDifference','gotoComparisonOffset','selectDifferencePage'))
methods += '\n' + '\n'.join(function('qint64 RomInspector::'+n+'(') for n in ('comparisonSize','comparisonOffset','comparisonFileOffset'))
methods += '\n' + function('QByteArray RomInspector::comparisonRead(')
# The production display path must distinguish verified unequal axes from missing/invalid axes.
show = function('void RomInspector::showMap(')
assert 'if(!verifiedAxes)' in show and 'commonAxes?tr(' in show
assert 'applyCompatible=comparable&&m.data.storage!="bloblist"&&m.type!="Selectable"&&verifiedAxes;' in show
assert 'applyAxes=applyCompatible&&!commonAxes;' in show
assert 'if(!equalAxis(' not in show
assert 'new MapModel(*maps[0],views[0],maps[1],views[1],true,table)' in show
assert 'compareAxis(a.x' in function('void RomInspector::applyMap(')
assert 'if(wholeMap||selectionRanges.isEmpty())' in function('void RomInspector::applyMap(')
assert 'if(!axesVerified(x,y))' in function('void RomInspector::applyMap(')
assert 'planCalibrationTransfer(a,b,views[0],views[1],elements,wholeMap' in function('void RomInspector::applyMap(')
assert 'mapWidget->setInspectorLabels({}, {}, {});' in show
assert 'gotoOffset(' not in function('void RomInspector::selectMapPair(')
assert 'uncoveredDifferenceBlock(logicalRead,a,b,differenceRawPosition,length,{},rawChanges)' in methods
assert 'mappedRawDifferenceBlock(' not in function('void RomInspector::differenceStep(')
assert 'differenceModel->replace();addressDifferenceModel->replace();' in methods

stub = r'''
#include "hexedit/rom_inspector_core.h"
#include "wrx02_layout.h"
#include <cassert>
#include <iostream>
#include <algorithm>
#include <vector>
using namespace rom_inspector;
using qint64=std::int64_t;using qlonglong=long long;using qulonglong=unsigned long long;
#define emit
struct QString {
    std::string s;
    QString()=default;QString(const char*v):s(v){}QString(std::string v):s(std::move(v)){}
    bool isEmpty()const{return s.empty();}void clear(){s.clear();}
    static QString number(qint64 v,int){return std::to_string(v);}QString toUpper()const{return *this;}
    std::string toStdString()const{return s;}static QString fromStdString(const std::string&v){return v;}
    template<class T>QString arg(T)const{return *this;}
    template<class T,class... U>QString arg(T,U...)const{return *this;}
    friend bool operator==(const QString&a,const QString&b){return a.s==b.s;}
    friend bool operator!=(const QString&a,const QString&b){return !(a==b);}
    friend QString operator+(const QString&a,const QString&b){return a.s+b.s;}
};
template<class T>struct List:std::vector<T>{using std::vector<T>::vector;bool isEmpty()const{return this->empty();}int size()const{return int(std::vector<T>::size());}};
using QStringList=List<QString>;
using QByteArray=std::vector<unsigned char>;
#define tr(s) QString(s)
#define QStringLiteral(s) QString(s)
QString addressText(qint64 n){return std::to_string(n);}QString roleName(int p){return p==0?"Data":p==1?"X":"Y";}
template<class T>T qMax(T a,T b){return std::max(a,b);}
template<class T>struct QScopedValueRollback {T &ref,old;QScopedValueRollback(T&r,T v):ref(r),old(r){r=v;}~QScopedValueRollback(){ref=old;}};
struct QElapsedTimer{void start(){}int elapsed()const{return 0;}};
struct Widget {bool enabled=true,visible=true,checked=false;int index=0;QString t;
    void setText(QString s){t=s;}QString text()const{return t;}void setEnabled(bool b){enabled=b;}void setVisible(bool b){visible=b;}void setChecked(bool b){checked=b;}void setCurrentIndex(int i){index=i;}int currentIndex()const{return index;}void clear(){index=-1;}void show(){visible=true;}void hide(){visible=false;}void addItem(const QString&){} };
struct QSignalBlocker{explicit QSignalBlocker(Widget*){}};
struct Timer {bool running=false;void start(){running=true;}void stop(){running=false;}bool isActive()const{return running;}};
struct QHexEdit {QByteArray bytes;QHexEdit*peer=nullptr;bool logical=false;std::vector<SeriesPair> pairs;bool *guard=nullptr;bool badRead=false;int gotos=0; qint64 cursor=0;Widget scroll;
    void setResearchAddress(qint64){}
    qint64 dataSize()const{return bytes.size();}qint64 cursorPosition()const{return cursor*2;}int bytesPerLine()const{return 16;}
    Widget *verticalScrollBar(){return &scroll;}void setComparisonPeer(QHexEdit*p,bool l=false){peer=p;logical=l;pairs.clear();}
    void setTableComparisonPeer(QHexEdit*p,const std::vector<SeriesPair>&v){pairs=v;peer=v.empty()?nullptr:p;logical=false;}
    std::vector<unsigned char> highlights(qint64 start,qint64 count){return visibleTableDifferences(dataAt(start,count),start,pairs,[this](Offset p,Offset n){return peer?peer->dataAt(p,n):QByteArray();});}
    QByteArray dataAt(qint64 off,qint64 n){if(badRead||off<0||n<0||off+n>dataSize())return {};return {bytes.begin()+off,bytes.begin()+off+n};}
    void gotoByte(qint64 p){assert(*guard);assert(p>=0&&p<dataSize());cursor=p;scroll.index=std::max(0,int(p/16)-3);++gotos;}void gotoByteAtTop(qint64 p){gotoByte(p);scroll.setValue(int(p/16));}void setFocus(){}
};
// Add the scrollbar-specific interface used by the production methods.
'''
stub = stub.replace('int currentIndex()const{return index;}', 'int currentIndex()const{return index;}int value()const{return index;}void setValue(int i){index=i;}')
helpers = helpers.replace('RomInspector::tr(', 'tr(')
# Actual axis classification is tested using decoded cell doubles; the production
# numeric decoder and scaling are exercised, independently of QString rendering.
value_at = r'''
struct Cell {QString key;bool valid=false;Result<double> numeric;};
Cell valueAt(const Series&s,qint64 i,QHexEdit*v){
    if(!s.fixed.isEmpty())return {s.fixed.at(i),!s.fixed.at(i).isEmpty(),{}};
    const auto raw=v->dataAt(s.bytes.address(i),s.bytes.width);if(qint64(raw.size())!=s.bytes.width)return {};
    const auto n=decodeCell(s.bytes,i,raw.data(),s.endian=="little",s.storage.s.rfind("int",0)==0,s.storage=="float");
    if(!n)return {};
    const auto value=scaled(s.expression.s,*n);if(!value)return {};
    std::ostringstream key;key.precision(17);key<<*value;return {key.str(),true,value};
}
'''
inspector = r'''
struct TableChange {int map,peer,part;Offset first,second;QString name,category,reason;bool changed;};
struct DifferenceModel {
    std::vector<TableChange> tables;std::vector<DifferenceRange> ranges;bool logical=false;
    void replace(std::vector<TableChange>t={},std::vector<DifferenceRange>r={},bool l=false){tables=std::move(t);ranges=std::move(r);logical=l;}
    const TableChange *tableAt(int i)const{return i>=0&&std::size_t(i)<tables.size()?&tables[i]:nullptr;}
    void replace(std::vector<DifferenceRange> r,bool l){replace({},std::move(r),l);}
    Result<Offset> offsetAt(int i)const{DifferenceIndex index;index.replace(ranges);return index.offsetAt(i);}
};
struct RomInspector {
    bool secondOpen=true,loading=false,synchronizing=false,updatingTable=false,tableNavigation=false,differencesDirty=true,invalidGeometry[2]={false,false},logical=false;
    int active=0,mode=0,differenceMap=0,differencePart=-1,differencePeer=-1;
    int shownSide=-1,shownMap=-1,hitSide=0;bool opened[2]={true,true};
    qint64 shownAddress=-1;Offset differenceRelative=0,differenceRawPosition=0;QString differenceMismatch;
    Definitions defs[2];AddressIndex indices[2];std::vector<Match> hits;
    std::vector<TableChange> tableChanges;std::vector<DifferenceRange> rawChanges;
    QHexEdit a,b,*views[2]={&a,&b};
    Widget status,nav,pages,tabs,tablePage,diffPage,cancel,select,summaryWidget,offsetWidget,mapInfoWidget;
    Widget *differenceStatus=&status,*navigationStatus=&nav,*rightPages=&pages,*differenceTabs=&tabs,*tablePageButton=&tablePage,*differencesPageButton=&diffPage,*cancelScan=&cancel,*matches=&select,*summary=&summaryWidget,*offset=&offsetWidget,*mapInfo=&mapInfoWidget;
    Timer scan,difference,edit,*scanTimer=&scan,*differenceTimer=&difference,*editTimer=&edit;
    DifferenceModel maps,addresses,*differenceModel=&maps,*addressDifferenceModel=&addresses;
    int signals=0,exports=0;bool failed=false,exportPending=false;
    std::uint64_t differenceRevision=0;
    void saveDifferenceReportDialog(){assert(!differencesDirty&&!differenceTimer->isActive());++exports;}
    RomInspector(){a.guard=b.guard=&synchronizing;pages.index=1;a.bytes.resize(128);b.bytes.resize(128);}
    bool logicalWrx02()const{return logical;}
    void editorStateChanged(){++signals;}
    void selectAddress(int side,qint64 p,int preferred=-1);
    void clearTables(){hits.clear();shownMap=-1;shownSide=-1;shownAddress=-1;updateTableComparison(-1,-1);}
    void showMap(int i){assert(updatingTable&&i>=0&&i<int(hits.size()));shownSide=hitSide;shownMap=hits[i].map;updateTableComparison(shownSide,shownMap);}
    void setMapMode(int i){mode=i;}
    void index(){for(int i=0;i<2;++i){indices[i].clear();for(int j=0;j<defs[i].maps.size();++j)for(int p=0;p<3;++p)indices[i].add(partSeries(defs[i].maps[j],p).bytes,j,p);indices[i].finish();}}
    void run(){configureComparisonPeers();startDifferenceScan();int limit=10000;while(differenceTimer->isActive()&&--limit)differenceStep();assert(limit);}
    void invalidateDifferences();void startDifferenceScan();void cancelDifferenceScan(const QString&);void differenceStep();
    void updateTableComparison(int,int);void configureComparisonPeers();void setTableNavigation(bool);void syncScroll(int,int);void selectMapPair(int,int,qint64,qint64);
    void jumpToDifference(int);void jumpToAddressDifference(int);void gotoComparisonOffset(qint64);void selectDifferencePage(bool);
    qint64 comparisonSize(int)const;qint64 comparisonOffset(int,qint64)const;qint64 comparisonFileOffset(int,qint64)const;QByteArray comparisonRead(int,qint64,qint64)const;
};
Map mapAt(const char*name,Offset data,Offset axis=-1){
    Map m;m.name=name;m.category="Test";m.type=axis<0?"1D":"2D";m.columns=axis<0?1:2;m.rows=1;m.definition={{"technical","same"}};
    m.data.declared=true;m.data.storage="uint8";m.data.expression=m.data.inverse="x";m.data.bytes=Span(data,1,1,m.columns);
    if(axis>=0){m.x.declared=true;m.x.storage="uint8";m.x.expression=m.x.inverse="x";m.x.bytes=Span(axis,1,1,2);}
    return m;
}
'''
cases = r'''
int main(){
    int checks=0;
    // Real scan method, independently shifted Data and X offsets.
    for(int delta:{1,8,27,64})for(bool axisChanged:{false,true})for(bool dataChanged:{false,true}){
        RomInspector r;
        auto x=mapAt("Relocated",4,12),y=mapAt("Relocated",4+delta,12+delta);
        r.defs[0].maps={x};r.defs[1].maps={y};r.index();
        r.a.bytes[4]=10;r.a.bytes[5]=20;r.b.bytes[4+delta]=10;r.b.bytes[5+delta]=20+int(dataChanged);
        r.a.bytes[12]=1;r.a.bytes[13]=2;r.b.bytes[12+delta]=1;r.b.bytes[13+delta]=2+int(axisChanged);
        assert(compareAxis(x.x,&r.a,y.x,&r.b,2)==(axisChanged?AxisComparison::Different:AxisComparison::Equal));++checks;
        r.run();assert(!r.differencesDirty&&r.maps.tables.size()==std::size_t(dataChanged+axisChanged));++checks;
        for(int i=0;i<int(r.maps.tables.size());++i){auto c=r.maps.tables[i];assert(c.changed&&c.first+delta==c.second);r.jumpToDifference(i);
            assert(r.a.cursor==4&&r.b.cursor==4+delta&&r.tableNavigation&&r.a.peer==&r.b&&r.b.peer==&r.a&&r.shownMap==0);++checks;
            assert(r.a.scroll.index==4/16&&r.b.scroll.index==(4+delta)/16);++checks;
            const auto left=r.a.highlights(0,128),right=r.b.highlights(0,128);
            for(int j=0;j<128;++j){assert(bool(left[j])==((j==5&&dataChanged)||(j==13&&axisChanged)));assert(bool(right[j])==((j==5+delta&&dataChanged)||(j==13+delta&&axisChanged)));++checks;}
            assert(r.a.highlights(5,1)[0]==int(dataChanged));++checks;
            const int old=r.b.scroll.index;r.syncScroll(0,20);assert(r.b.scroll.index==old);++checks;
        }
        // Every raw changed byte is included independently of map coverage.
        std::vector<DifferenceRange> expected;
        for(Offset i=0;i<128;){if(r.a.bytes[i]==r.b.bytes[i]){++i;continue;}const Offset begin=i;while(i<128&&r.a.bytes[i]!=r.b.bytes[i])++i;expected.push_back({begin,i});}
        assert(expected.size()==r.addresses.ranges.size());for(std::size_t i=0;i<expected.size();++i){assert(expected[i].first==r.addresses.ranges[i].first&&expected[i].end==r.addresses.ranges[i].end);++checks;}
        if(!expected.empty()){r.jumpToAddressDifference(0);assert(!r.tableNavigation&&r.a.peer==&r.b&&r.b.peer==&r.a&&r.a.cursor==expected[0].first&&r.b.cursor==expected[0].first);++checks;}
        r.invalidateDifferences();assert(r.maps.tables.empty()&&r.addresses.ranges.empty()&&r.differencesDirty);++checks;
    }
    {RomInspector r;auto x=mapAt("Same name",4),y=mapAt("Same name",80);y.data.expression="x*2";
        r.defs[0].maps={x,mapAt("Original only",20)};r.defs[1].maps={y,mapAt("Compared only",90)};r.index();r.run();
        assert(r.maps.tables.size()==3);for(const auto &c:r.maps.tables)assert(!c.changed&&!c.reason.isEmpty());++checks;
        r.jumpToDifference(0);assert(r.a.cursor==4&&r.b.cursor==80&&!r.a.peer&&!r.b.peer);++checks;
        r.jumpToDifference(1);assert(r.a.cursor==20&&r.b.cursor==80&&r.mode==0&&!r.a.peer&&!r.b.peer);++checks;
        r.jumpToDifference(2);assert(r.a.cursor==20&&r.b.cursor==90&&r.active==1&&r.mode==1&&!r.a.peer&&!r.b.peer);++checks;
        r.invalidGeometry[0]=true;r.invalidateDifferences();r.run();assert(r.maps.tables.empty());++checks;}
    {RomInspector r;auto x=mapAt("Masked",4),y=mapAt("Masked",80);x.data.bytes=Span(4,2,2,1);y.data.bytes=Span(80,2,2,1);x.data.bytes.mask=y.data.bytes.mask=0xff;
        r.defs[0].maps={x};r.defs[1].maps={y};r.index();r.a.bytes[4]=255;r.b.bytes[80]=128;r.run();
        assert(r.maps.tables.empty()&&!r.addresses.ranges.empty()&&firstMapByte(x)==5);++checks;
        r.b.bytes[81]=1;r.invalidateDifferences();r.run();assert(r.maps.tables.size()==1&&r.maps.tables[0].first==5&&r.maps.tables[0].second==81);++checks;
        r.jumpToDifference(0);assert(r.a.cursor==4&&r.b.cursor==80&&r.shownMap==0);++checks;
        assert((r.a.highlights(4,2)==std::vector<unsigned char>{0,1})&&(r.b.highlights(80,2)==std::vector<unsigned char>{0,1}));++checks;
        r.b.badRead=true;assert((r.a.highlights(4,2)==std::vector<unsigned char>{0,0}));++checks;
        r.b.badRead=false;r.b.bytes[81]=0;assert((r.a.highlights(4,2)==std::vector<unsigned char>{0,0}));++checks;
        r.updateTableComparison(-1,-1);assert(!r.a.peer&&!r.b.peer&&r.a.pairs.empty()&&r.b.pairs.empty());++checks;}
    {RomInspector r;auto x=mapAt("Relocated",4,12),y=mapAt("Relocated",80,112);
        r.defs[0].maps={x,mapAt("Alias",4,20)};r.defs[1].maps={y,mapAt("Alias",92,100)};r.index();
        r.b.bytes[113]=1;r.b.bytes[93]=2;r.run();assert(r.maps.tables.size()==2);++checks;
        for(int i=0;i<2;++i){const auto c=r.maps.tables[i];r.jumpToDifference(i);
            assert(r.a.cursor==4&&r.b.cursor==r.defs[1].maps[c.peer].data.bytes.first&&r.shownMap==c.map);++checks;
            assert(r.a.pairs[0].second.first==r.b.cursor);++checks;}
        r.updateTableComparison(-1,-1);assert(r.a.pairs.empty()&&r.b.pairs.empty());++checks;
    }
    // Physical row padding, strides and masks are excluded; multiple spans
    // (including shared axis/data addresses) combine without losing highlights.
    {RomInspector r;auto x=mapAt("Padded",4),y=mapAt("Padded",80);
        x.columns=y.columns=2;x.rows=y.rows=2;x.type=y.type="3D";
        x.data.bytes=*layoutSpan(4,1,1,2,2,2,2,true,true,true,0x0f,false,{},128);
        y.data.bytes=x.data.bytes;y.data.bytes.first=80;
        r.defs[0].maps={x};r.defs[1].maps={y};r.index();
        for(int i=4;i<x.data.bytes.end();++i)r.a.bytes[i]=0xf0;
        for(int i=80;i<y.data.bytes.end();++i)r.b.bytes[i]=0x81;
        r.run();r.jumpToDifference(0);assert(r.a.cursor==4&&r.b.cursor==80);++checks;
        auto h=r.a.highlights(0,128);for(int i=0;i<128;++i){assert(bool(h[i])==bool(x.data.bytes.byteMask(i)));++checks;}
        r.setTableNavigation(false);assert(r.a.pairs.empty()&&r.b.pairs.empty()&&r.a.peer==&r.b);++checks;
    }
    {RomInspector r;r.a.bytes.resize(0x28000);r.b.bytes.resize(0x30000);r.logical=true;std::fill(r.b.bytes.begin()+0x20000,r.b.bytes.begin()+0x28000,0xff);
        r.defs[0].maps={mapAt("WRX",0x21000)};r.defs[1].maps={mapAt("WRX",0x29000)};r.index();r.run();assert(r.maps.tables.empty()&&r.addresses.ranges.empty());++checks;
        r.b.bytes[0x29000]=1;r.invalidateDifferences();r.run();assert(r.maps.tables.size()==1&&r.addresses.ranges.size()==1&&r.addresses.logical);++checks;
        r.jumpToDifference(0);assert(r.a.cursor==0x21000&&r.b.cursor==0x29000);++checks;
        r.jumpToAddressDifference(0);assert(r.a.cursor==0x21000&&r.b.cursor==0x29000&&!r.tableNavigation);++checks;}
    {RomInspector r;r.b.bytes.resize(140);r.run();assert(r.addresses.ranges.size()==1&&r.addresses.ranges[0].first==128);r.jumpToAddressDifference(0);assert(r.a.cursor==127&&r.b.cursor==128&&r.active==1);++checks;}
    {RomInspector r;auto x=mapAt("Axis",4,12),y=mapAt("Axis",80,90);assert(compareAxis(x.x,&r.a,y.x,&r.b,2)==AxisComparison::Equal);++checks;
        r.b.bytes[90]=1;assert(compareAxis(x.x,&r.a,y.x,&r.b,2)==AxisComparison::Different);++checks;
        r.b.badRead=true;assert(compareAxis(x.x,&r.a,y.x,&r.b,2)==AxisComparison::Unverified);++checks;
        r.b.badRead=false;assert(compareAxis(x.x,&r.a,y.x,&r.b,1)==AxisComparison::Unverified);++checks;
        assert(compareAxis(x.x,&r.a,y.x,&r.b,16385)==AxisComparison::Unverified);++checks;
        assert(compareAxis(Series{},&r.a,Series{},&r.b,1)==AxisComparison::Equal&&compareAxis(Series{},&r.a,Series{},&r.b,2)==AxisComparison::Unverified);
        assert(axesVerified(AxisComparison::Equal,AxisComparison::Different)&&!axesVerified(AxisComparison::Different,AxisComparison::Unverified));++checks;}
    // Distinct XML defaults may describe identical bytes through an explicit
    // common alternative. Never guess a unit conversion or permit changed geometry.
    {RomInspector r;auto x=mapAt("Cross XML",4,12),y=mapAt("Cross XML",80,90);
        x.data.unit=x.x.unit="degrees C";x.data.expression=x.x.expression="x-50";x.data.inverse=x.x.inverse="x+50";
        y.data.unit=y.x.unit="degrees F";y.data.expression=y.x.expression="(x-50)*1.8+32";y.data.inverse=y.x.inverse="(x-32)/1.8+50";
        assert(!mapMismatch(x,y).isEmpty());++checks;
        y.data.alternatives.push_back(static_cast<const SeriesScaling&>(x.data));
        y.x.alternatives.push_back(static_cast<const SeriesScaling&>(x.x));
        Map a,b;assert(mapMismatch(x,y,&a,&b).isEmpty()&&sameScaling(a.data,b.data)&&sameScaling(a.x,b.x));++checks;
        assert(a.data.bytes.first==4&&b.data.bytes.first==80&&b.data.unit=="degrees C"&&y.data.unit=="degrees F");++checks;
        assert(mapMismatch(y,x).isEmpty());++checks;
        r.a.bytes[12]=r.b.bytes[90]=50;r.a.bytes[13]=r.b.bytes[91]=60;
        assert(compareAxis(a.x,&r.a,b.x,&r.b,2)==AxisComparison::Equal);++checks;
        r.b.bytes[91]=61;assert(compareAxis(a.x,&r.a,b.x,&r.b,2)==AxisComparison::Different);++checks;
        r.b.bytes[91]=60;r.b.bytes[81]=1;r.defs[0].maps={x};r.defs[1].maps={y};r.index();r.run();
        assert(r.maps.tables.size()==1&&r.maps.tables.front().changed);++checks;
        r.jumpToDifference(0);assert(r.a.scroll.index==0&&r.b.scroll.index==5);++checks;
        auto invalid=y;invalid.data.alternatives.front().endian="little";assert(!mapMismatch(x,invalid).isEmpty());++checks;
        invalid=y;invalid.data.storage="int8";assert(!mapMismatch(x,invalid).isEmpty());++checks;
        invalid=y;invalid.data.bytes.mask=0x0f;assert(!mapMismatch(x,invalid).isEmpty());++checks;
        invalid=y;invalid.data.alternatives.front().inverse="x+49";assert(!mapMismatch(x,invalid).isEmpty());++checks;
        invalid=y;invalid.x.alternatives.clear();assert(!mapMismatch(x,invalid).isEmpty());++checks;
        invalid=y;invalid.definition[0].second="other";assert(!mapMismatch(x,invalid).isEmpty());++checks;
        invalid=y;invalid.x.fixed={"10","20"};assert(!mapMismatch(x,invalid).isEmpty());++checks;
        // Both sides may offer an explicitly identical third scaling.
        auto u=x.data,v=y.data;u.unit="C";v.unit="F";u.alternatives.clear();v.alternatives.clear();
        SeriesScaling common=u;common.unit="K";common.expression="x+223.15";common.inverse="x-223.15";
        u.alternatives.push_back(common);v.alternatives.push_back(common);
        assert(commonScaling(u,v).first&&commonScaling(u,v).first->unit=="K");++checks;
    }
    {RomInspector r;r.exportPending=true;r.run();assert(r.exports==1&&!r.exportPending&&!r.differencesDirty);++checks;
        r.exportPending=true;r.invalidateDifferences();assert(!r.exportPending&&r.differenceRevision==1);r.run();assert(r.exports==1);++checks;
        r.invalidateDifferences();r.exportPending=true;r.b.badRead=true;r.run();assert(r.exports==1&&!r.exportPending&&r.differencesDirty);++checks;}
    {RomInspector r;r.defs[0].maps={mapAt("Fail",4)};r.defs[1].maps={mapAt("Fail",80)};r.b.badRead=true;r.run();assert(r.differencesDirty&&r.maps.tables.empty()&&r.addresses.ranges.empty());++checks;}
    {RomInspector r;r.defs[0].maps={mapAt("Guard",4)};r.index();
        r.updatingTable=true;r.selectAddress(0,4);assert(r.shownMap==-1&&r.shownAddress==-1&&r.hits.empty()&&r.updatingTable);++checks;
        r.updatingTable=false;r.selectAddress(0,4);assert(r.shownMap==0&&r.shownAddress==4&&!r.updatingTable);++checks;}
    std::cout<<"PASS "<<checks<<" comparison-mode checks (production scans, jumps, axis verdict; C++ doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text('\n'.join([stub,maps,helpers,value_at,axis,inspector,methods,cases]))
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O1','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Native Qt integration NOT_RUN')
