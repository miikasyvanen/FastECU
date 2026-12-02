#include "rom_inspector.h"
#include "qhexedit/qhexedit.h"
#include "calibration_maps.h"
#include "definition_normalized.h"
#include "table_inspector_export.h"
#include <QProgressDialog>
#include <QCryptographicHash>
#include "wrx02_layout.h"
#include "rom_compare.h"
#include "rom_checksum_profile.h"
#include <QPlainTextEdit>
#include <QTextOption>
#include <QAbstractTableModel>
#include <QAbstractListModel>
#include <QButtonGroup>
#include <QElapsedTimer>
#include <QListView>
#include <QStackedWidget>
#include <QTabWidget>
#include <QComboBox>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QFontMetrics>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QSizePolicy>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QColor>
#include <QDir>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QStyle>
#include <QApplication>
#include <QShortcut>
#include <QKeyEvent>
#include <QClipboard>
#include <QRegularExpression>
#include <QSet>
#include <QItemSelection>
#include <QMenu>
#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include "window_fit.h"
#include "user_paths.h"
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QInputDialog>
#include <QXmlStreamWriter>
#include <utility>
#include <map>
#include <array>

using namespace rom_inspector;
namespace {
QString addressText(qint64 n){return QStringLiteral("0x")+QString::number(n,16).toUpper();}
QString roleName(int part){return part==0?RomInspector::tr("Data"):part==1?RomInspector::tr("X axis"):RomInspector::tr("Y axis");}
const Series &partSeries(const Map &m,int part){return part==0?m.data:part==1?m.x:m.y;}
Offset firstMapByte(const Map &m){
    const auto &s=m.data.bytes;
    for(Offset i=0;i<s.width&&s.count>0;++i)if(s.byteMask(s.first+i))return s.first+i;
    return -1;
}
struct Cell {
    QString text,key;bool valid=false;Result<double> numeric;
    Cell()=default;
    Cell(QString t,QString k,bool v,Result<double> n={}):text(t),key(k),valid(v),numeric(n){}
};
Cell valueAt(const Series &s,qint64 i,QHexEdit *view){
    if(!s.fixed.isEmpty()){
        if(i<0||i>=s.fixed.size())return {};
        const QString text=s.fixed.at(i).trimmed();bool ok=false;const double n=text.toDouble(&ok);
        return {ok&&std::isfinite(n)&&!s.format.isEmpty()?CalibrationMaps::formatValue(n,s.format):text,ok&&std::isfinite(n)?QString::number(n==0?0:n,'g',17):text,!text.isEmpty(),ok&&std::isfinite(n)?Result<double>(n):Result<double>()};
    }
    if(i<0||i>=s.bytes.count)return {};
    const auto raw=view->dataAt(s.bytes.address(i),s.bytes.width);
    if(raw.size()!=s.bytes.width)return {RomInspector::tr("Read error"),{},false};
    const auto hex=QString::fromLatin1(raw.toHex()).toUpper();
    if(s.storage=="bloblist"){
        // Choices are matched case-insensitively, and duplicate/unknown values are not guessed.
        int found=-1;
        for(int j=0;j<s.choices.size();++j)if(s.choices.at(j).compare(hex,Qt::CaseInsensitive)==0){if(found>=0)return {hex+RomInspector::tr(" (ambiguous)"),{},false};found=j;}
        if(found>=0&&found<s.labels.size())return {s.labels.at(found)+QStringLiteral(" (")+hex+QStringLiteral(")"),s.labels.at(found),true};
        return {hex+RomInspector::tr(" (unknown state)"),{},false};
    }
    const auto number=decodeCell(s.bytes,i,reinterpret_cast<const unsigned char*>(raw.constData()),s.endian=="little",s.storage.startsWith("int"),s.storage=="float"||s.storage=="float32");
    if(!number)return {hex+RomInspector::tr(" (invalid value)"),{},false};
    if(s.expression.isEmpty())return {QString::number(*number,'g',17)+RomInspector::tr(" (raw)"),{},false};
    const auto scaledValue=scaled(s.expression.toStdString(),*number);
    if(!scaledValue)return {hex+RomInspector::tr(" (unsupported scaling)"),{},false};
    const auto text=QString::number(*scaledValue==0?0:*scaledValue,'g',17);
    return {CalibrationMaps::formatValue(*scaledValue==0?0:*scaledValue,s.format),text,true,scaledValue};
}

// Pair by a unique identity for inspection, independently of comparability.
// A different description must not prevent viewing either ROM separately.
bool sameName(const Map&a,const Map&b){return a.name==b.name&&a.category==b.category;}
int uniqueCounterpart(const Definitions &from,int index,const Definitions &to){
    const auto &map=from.maps.at(index);
    int own=0,other=-1;
    for(const auto &m:from.maps)if(sameName(m,map))++own;
    for(int i=0;i<to.maps.size();++i)if(sameName(map,to.maps.at(i))){if(other>=0)return -1;other=i;}
    if(own==1&&other>=0)return other;
    // A category change is not a missing table or a compatibility difference,
    // when the name itself identifies exactly one table in each ROM.
    own=0;other=-1;
    for(const auto &m:from.maps)if(m.name==map.name)++own;
    for(int i=0;i<to.maps.size();++i)if(map.name==to.maps.at(i).name){if(other>=0)return -1;other=i;}
    return own==1?other:-1;
}
bool sameScaling(const SeriesScaling &a,const SeriesScaling &b){
    return a.unit==b.unit&&a.storage==b.storage&&a.endian==b.endian&&
        a.expression==b.expression&&a.inverse==b.inverse&&a.labels==b.labels&&a.choices==b.choices;
}
// Prefer the Original ROM's displayed scaling, then the Compared default.
// A common XML-declared scaling establishes exact raw interpretation; no
// inferred conversion or interpolation is performed.
std::pair<const SeriesScaling *,const SeriesScaling *> commonScaling(const Series &a,const Series &b){
    if(sameScaling(a,b))return {&a,&b};
    if(!a.fixed.isEmpty()||!b.fixed.isEmpty()||a.storage=="bloblist"||b.storage=="bloblist"||
       a.storage!=b.storage||a.endian!=b.endian)return {nullptr,nullptr};
    const auto allowed=[](const Series &s,const SeriesScaling &v){
        return s.storage==v.storage&&s.endian==v.endian&&!v.expression.isEmpty()&&
            v.labels.isEmpty()&&v.choices.isEmpty();
    };
    for(const auto &v:b.alternatives)if(allowed(b,v)&&sameScaling(a,v))return {&a,&v};
    for(const auto &u:a.alternatives)if(allowed(a,u)&&sameScaling(u,b))return {&u,&b};
    for(const auto &u:a.alternatives)if(allowed(a,u))
        for(const auto &v:b.alternatives)if(allowed(b,v)&&sameScaling(u,v))return {&u,&v};
    return {nullptr,nullptr};
}
QString seriesMismatch(const Series&a,const Series&b,const QString&part,
                       Series *commonA=nullptr,Series *commonB=nullptr){
    if(a.declared!=b.declared||!sameLayout(a.bytes,b.bytes))return part+RomInspector::tr(": element layout");
    if(a.fixed!=b.fixed)return part+RomInspector::tr(": static axis values");
    if(a.storage!=b.storage||a.endian!=b.endian)return part+RomInspector::tr(": storage type or byte order");
    if(a.labels!=b.labels||a.choices!=b.choices)return part+RomInspector::tr(": selectable states");
    const auto scale=commonScaling(a,b);
    if(!scale.first)return part+RomInspector::tr(": no common XML scaling (units or expressions differ)");
    if(commonA)static_cast<SeriesScaling &>(*commonA)=*scale.first;
    if(commonB)static_cast<SeriesScaling &>(*commonB)=*scale.second;
    return {};
}
QString mapMismatch(const Map&a,const Map&b,Map *commonA=nullptr,Map *commonB=nullptr){
    if(a.name!=b.name)return RomInspector::tr("table name");
    if(a.type!=b.type||a.rows!=b.rows||a.columns!=b.columns)return RomInspector::tr("table type or dimensions");
    const auto metadata=definitionMismatch(a.definition,b.definition);
    if(!metadata.empty())return QString::fromStdString(metadata);
    if(commonA)*commonA=a;
    if(commonB)*commonB=b;
    Series *partsA[]={commonA?&commonA->data:nullptr,commonA?&commonA->x:nullptr,commonA?&commonA->y:nullptr};
    Series *partsB[]={commonB?&commonB->data:nullptr,commonB?&commonB->x:nullptr,commonB?&commonB->y:nullptr};
    for(int part=0;part<3;++part){
        const auto reason=seriesMismatch(partSeries(a,part),partSeries(b,part),roleName(part),partsA[part],partsB[part]);
        if(!reason.isEmpty())return reason;
    }
    return {};
}

// A numeric index comparison may display different, fully decoded axes.
// Unequal stored axes require an atomic whole-map transfer, never a partial one.
enum class AxisComparison { Equal, Different, Unverified };
AxisComparison compareAxis(const Series &a,QHexEdit *av,const Series &b,QHexEdit *bv,int count){
    if(!a.valid()&&!b.valid())return count==1&&!a.declared&&!b.declared?AxisComparison::Equal:AxisComparison::Unverified;
    if(!a.valid()||!b.valid()||count<1||count>16384)return AxisComparison::Unverified;
    const auto an=a.fixed.isEmpty()?a.bytes.count:a.fixed.size();
    const auto bn=b.fixed.isEmpty()?b.bytes.count:b.fixed.size();
    if(an!=count||bn!=count)return AxisComparison::Unverified;
    bool different=false;
    for(int i=0;i<count;++i){
        const auto x=valueAt(a,i,av),y=valueAt(b,i,bv);
        if(!x.valid||!y.valid||bool(x.numeric)!=bool(y.numeric)||
           (a.fixed.isEmpty()&&(!x.numeric||!y.numeric)))return AxisComparison::Unverified;
        if(x.key!=y.key)different=true;
    }
    return different?AxisComparison::Different:AxisComparison::Equal;
}
bool axesVerified(AxisComparison x,AxisComparison y){
    return x!=AxisComparison::Unverified&&y!=AxisComparison::Unverified;
}
// Encode a physical value through the definition's inverse scaling. Do not
// guess an inverse or truncate a value outside the storage representation.
QByteArray encodeCell(const Series &s,qint64 i,const QString &text,QHexEdit *view){
    if(i<0||i>=s.bytes.count||!s.fixed.isEmpty()||s.storage=="bloblist")return {};
    bool ok=false;const double physical=text.toDouble(&ok);
    if(!ok||!std::isfinite(physical)||s.expression.isEmpty())return {};
    // An explicit identity expression has a known inverse; all other scaling
    // requires an actual inverse from XML.
    const auto inverse=s.inverse.isEmpty()&&s.expression.trimmed()=="x"?QStringLiteral("x"):s.inverse;
    if(inverse.isEmpty())return {};
    const auto raw=scaled(inverse.toStdString(),physical);if(!raw)return {};
    const auto before=view->dataAt(s.bytes.address(i),s.bytes.width);if(before.size()!=s.bytes.width)return {};
    const auto bytes=encodeCellRaw(s.bytes,i,*raw,s.endian=="little",s.storage.startsWith("int"),s.storage=="float"||s.storage=="float32",reinterpret_cast<const unsigned char*>(before.constData()));
    if(!bytes)return {};
    const auto check=decodeCell(s.bytes,i,(*bytes).data(),s.endian=="little",s.storage.startsWith("int"),s.storage=="float"||s.storage=="float32");
    if(!check||!scaled(s.expression.toStdString(),*check))return {};
    return QByteArray(reinterpret_cast<const char*>((*bytes).data()),int((*bytes).size()));
}
// Respect XML increments and bounds, advancing across quantization plateaus.
// Empty result means invalid/unrepresentable; unchanged bytes mean a limit.
QByteArray stepCell(const Series &s,qint64 i,QHexEdit *view,double step){
    const auto current=valueAt(s,i,view);
    if(!current.numeric||!std::isfinite(step)||step==0)return {};
    bool minOk=false,maxOk=false;
    const double low=s.minimum.toDouble(&minOk),high=s.maximum.toDouble(&maxOk);
    if((minOk&&!std::isfinite(low))||(maxOk&&!std::isfinite(high))||(minOk&&maxOk&&low>high))return {};
    const auto before=view->dataAt(s.bytes.address(i),s.bytes.width);
    if(before.size()!=s.bytes.width)return {};
    double next=*current.numeric;
    for(int n=0;n<1000;++n){
        next+=step;
        if(!std::isfinite(next))return {};
        if(minOk)next=std::max(low,next);
        if(maxOk)next=std::min(high,next);
        if((step>0&&next<=*current.numeric)||(step<0&&next>=*current.numeric))return before;
        const auto raw=encodeCell(s,i,QString::number(next,'g',17),view);
        // Never wrap or truncate outside the represented storage range.
        if(raw.isEmpty())return {};
        const auto decoded=decodeCell(s.bytes,i,reinterpret_cast<const unsigned char*>(raw.constData()),s.endian=="little",s.storage.startsWith("int"),s.storage=="float"||s.storage=="float32");
        const auto physical=decoded?scaled(s.expression.toStdString(),*decoded):Result<double>();
        if(!physical)return {};
        if((minOk&&*physical<low)||(maxOk&&*physical>high))return before;
        if((step>0&&*physical>*current.numeric)||(step<0&&*physical<*current.numeric))return raw;
        if((minOk&&next==low)||(maxOk&&next==high))return before;
    }
    return before;
}
struct CellPatch {qint64 pos=0;QByteArray value,mask;};
CellPatch cellPatch(const Span &s,qint64 index,const QByteArray &value){
    CellPatch patch;patch.pos=s.address(index);patch.value=value;
    for(Offset i=0;i<s.width;++i)patch.mask.append(char(s.maskByte(s.cellMask(index),i)));
    return patch;
}
// Several logical cells may refer to independent bits in the same byte.
// Accumulate each byte exactly once, reject conflicting assignments, then
// commit the whole operation with the existing atomic Undo/Redo batch.
class PatchBatch {
    std::map<qint64,MaskedByteEdit> pending;
public:
    bool add(const CellPatch &patch,QHexEdit *view){
        if(patch.value.isEmpty()||patch.value.size()!=patch.mask.size())return false;
        const auto before=view->dataAt(patch.pos,patch.value.size());if(before.size()!=patch.value.size())return false;
        for(qint64 i=0;i<patch.value.size();++i){
            const auto mask=static_cast<unsigned char>(patch.mask.at(i));
            const auto value=static_cast<unsigned char>(patch.value.at(i));
            if(!mask)continue;
            if(!pending[patch.pos+i].assign(static_cast<unsigned char>(before.at(i)),value,mask))return false;
        }
        return true;
    }
    QVector<QPair<qint64,QByteArray>> patches() const {
        QVector<QPair<qint64,QByteArray>> out;
        for(const auto &entry:pending){
            const char byte=char(entry.second.value);
            if(!out.isEmpty()&&out.last().first+out.last().second.size()==entry.first)out.last().second.append(byte);
            else out.append(qMakePair(entry.first,QByteArray(1,byte)));
        }
        return out;
    }
};

// Plan all requested cells against the original snapshots. Any invalid or
// conflicting patch rejects the entire transfer before the undo batch starts.
QString planCalibrationTransfer(const Map &a,const Map &b,QHexEdit *original,QHexEdit *compared,
        const QSet<qint64> &elements,bool wholeMap,PatchBatch &batch,qint64 &firstChanged,qint64 &peerChanged){
    if(wholeMap&&qint64(elements.size())!=a.data.bytes.count)
        return RomInspector::tr("Apply blocked: incomplete whole-map transfer.");
    const auto add=[&](const Series &target,const Series &source,qint64 i){
        if(i<0||i>=target.bytes.count||i>=source.bytes.count||!valueAt(source,i,compared).numeric)return false;
        const auto raw=compared->dataAt(source.bytes.address(i),source.bytes.width);
        if(raw.size()!=target.bytes.width)return false;
        const auto patch=cellPatch(target.bytes,i,raw);
        const auto before=original->dataAt(patch.pos,patch.value.size());
        if(before.size()!=patch.value.size()||!batch.add(patch,original))return false;
        for(qint64 j=0;j<before.size();++j){
            if((static_cast<unsigned char>(before.at(j))^static_cast<unsigned char>(patch.value.at(j)))&static_cast<unsigned char>(patch.mask.at(j))){
                if(firstChanged<0||patch.pos+j<firstChanged){firstChanged=patch.pos+j;peerChanged=source.bytes.address(i)+j;}
                break;
            }
        }
        return true;
    };
    for(qint64 i:elements)if(!add(a.data,b.data,i)){
        return RomInspector::tr("Apply blocked: invalid source data or conflicting cell writes.");
    }
    // An unequal grid cannot be combined with a partially copied table.
    // Include both stored axes in the same masked patch batch; static labels
    // have no bytes and were already checked by mapMismatch.
    if(wholeMap)for(int part=1;part<3;++part){
        const auto &target=partSeries(a,part),&source=partSeries(b,part);
        for(qint64 i=0;i<target.bytes.count;++i)if(!add(target,source,i)){
            return RomInspector::tr("Apply blocked: invalid axis value or conflicting axis/data writes.");
        }
    }
    return {};
}

class MapModel : public QAbstractTableModel {
    Map map,peer;QHexEdit *view,*other=nullptr;bool deltaMode;
    std::function<bool(const CellPatch &)> commit;
    int xRow()const{return map.x.valid()?1:0;}
    int yColumn()const{return map.y.valid()?1:0;}
    bool location(int row,int col,int &part,qint64 &index)const{
        if(row<xRow()&&col<yColumn())return false;
        if(row<xRow()){part=1;index=col-yColumn();}
        else if(col<yColumn()){part=2;index=row-xRow();}
        else {part=0;index=qint64(row-xRow())*map.columns+col-yColumn();}
        return true;
    }
public:
    MapModel(const Map&m,QHexEdit*v,const Map*p,QHexEdit*w,bool delta,QObject*parent,std::function<bool(const CellPatch &)> edit={}):QAbstractTableModel(parent),map(m),view(v),deltaMode(delta),commit(std::move(edit)){if(p){peer=*p;other=w;}}
    bool locate(const QModelIndex &idx,int &part,qint64 &i) const {
        return idx.isValid()&&idx.model()==this&&location(idx.row(),idx.column(),part,i);
    }
    const Map &definition() const {return map;}
    const Map &peerDefinition() const {return peer;}
    bool hasPeer() const {return other!=nullptr;}
    Qt::ItemFlags flags(const QModelIndex &idx) const override {
        int part;qint64 i;if(!locate(idx,part,i))return Qt::NoItemFlags;
        auto f=Qt::ItemIsEnabled|Qt::ItemIsSelectable;
        const auto &s=partSeries(map,part);
        if(!deltaMode&&!view->isReadOnly()&&s.bytes.count>i&&s.storage!="bloblist"&&
           (!s.inverse.isEmpty()||s.expression.trimmed()=="x"))f|=Qt::ItemIsEditable;
        return f;
    }
    bool patchFor(const QModelIndex &idx,const QString &text,CellPatch &patch)const{
        int part;qint64 i;if(!(flags(idx)&Qt::ItemIsEditable)||!locate(idx,part,i))return false;
        const auto &s=partSeries(map,part);const auto bytes=encodeCell(s,i,text,view);
        if(bytes.isEmpty())return false;
        patch=cellPatch(s.bytes,i,bytes);return true;
    }
    bool stepFor(const QModelIndex &idx,bool increase,bool fine,bool ecuflash,CellPatch &patch)const{
        int part;qint64 i;if(!(flags(idx)&Qt::ItemIsEditable)||!locate(idx,part,i))return false;
        const auto &s=partSeries(map,part);
        bool ok=false;double step=(fine?s.fine:s.coarse).toDouble(&ok);
        if(fine&&ecuflash&&s.fine.isEmpty()){step=s.coarse.toDouble(&ok)/10.0;}
        if(!ok||!std::isfinite(step)||step<=0)return false;
        const auto bytes=stepCell(s,i,view,increase?step:-step);
        if(bytes.isEmpty())return false;
        patch=cellPatch(s.bytes,i,bytes);return true;
    }
    bool setData(const QModelIndex &idx,const QVariant &value,int role=Qt::EditRole) override {
        CellPatch patch;
        if(role!=Qt::EditRole||!patchFor(idx,value.toString(),patch))return false;
        if(view->dataAt(patch.pos,patch.value.size())==patch.value)return true;
        if(!commit||!commit(patch))return false;
        emit dataChanged(idx,idx);return true;
    }
    QString exactText(const QModelIndex &idx) const {
        int part;qint64 i;if(!locate(idx,part,i))return {};
        const auto a=valueAt(partSeries(map,part),i,view);
        if(deltaMode&&part==0){const auto d=difference(a.numeric,valueAt(peer.data,i,other).numeric);return d?QString::number(*d,'g',17):QString();}
        if(deltaMode&&part!=0&&other){
            const auto b=valueAt(partSeries(peer,part),i,other);
            if(a.valid&&b.valid&&a.key!=b.key)return a.key+QStringLiteral(" \u2192 ")+b.key;
        }
        return a.numeric?a.key:a.text;
    }
    void refreshPalette(){
        if(rowCount()>0&&columnCount()>0)
            emit dataChanged(index(0,0),index(rowCount()-1,columnCount()-1),{Qt::BackgroundRole,Qt::ForegroundRole});
    }
    void refreshValues(){
        if(rowCount()>0&&columnCount()>0)
            emit dataChanged(index(0,0),index(rowCount()-1,columnCount()-1));
    }
    int rowCount(const QModelIndex &parent=QModelIndex())const override{return parent.isValid()?0:map.rows+xRow();}
    int columnCount(const QModelIndex &parent=QModelIndex())const override{return parent.isValid()?0:map.columns+yColumn();}
    QModelIndex cell(int part,qint64 i)const{
        if(part==1&&xRow())return index(0,int(i)+yColumn());
        if(part==2&&yColumn())return index(int(i)+xRow(),0);
        if(part==0)return index(int(i/map.columns)+xRow(),int(i%map.columns)+yColumn());
        return {};
    }
    QVariant headerData(int section,Qt::Orientation o,int role)const override{
        if(role!=Qt::DisplayRole)return {};
        if(o==Qt::Horizontal&&yColumn()&&section==0)return RomInspector::tr("Y axis");
        if(o==Qt::Vertical&&xRow()&&section==0)return RomInspector::tr("X axis");
        return QString::number(section-(o==Qt::Horizontal?yColumn():xRow()));
    }
    QVariant data(const QModelIndex &idx,int role=Qt::DisplayRole)const override{
        if(!idx.isValid())return {};
        int part; qint64 i;
        if(!location(idx.row(),idx.column(),part,i)){
            if(role==Qt::BackgroundRole)return QColor(230,235,240);
            return {};
        }
        if(role==Qt::TextAlignmentRole)return int(Qt::AlignCenter);
        const auto &s=partSeries(map,part);
        if(role==Qt::ToolTipRole){
            QString t=s.name+QStringLiteral(" [")+s.unit+QStringLiteral("]");
            if(s.bytes.count>i)t+=RomInspector::tr("\nFile offset: ")+addressText(s.bytes.address(i));
            const auto firstValue=valueAt(s,i,view);
            if(firstValue.numeric)t+=RomInspector::tr("\nExact value: ")+firstValue.key;
            if(deltaMode&&other){
                const auto &second=partSeries(peer,part);
                const auto secondValue=valueAt(second,i,other);
                t+=RomInspector::tr("\nOriginal ROM: ")+(firstValue.numeric?firstValue.key:firstValue.text)+RomInspector::tr("\nCompared ROM: ")+(secondValue.numeric?secondValue.key:secondValue.text);
                const auto delta=difference(firstValue.numeric,secondValue.numeric);
                if(delta)t+=RomInspector::tr("\nExact difference: ")+QString::number(*delta,'g',17);
                if(second.bytes.count>i)t+=RomInspector::tr("\nCompared ROM offset: ")+addressText(second.bytes.address(i));
            }
            return t;
        }
        if(role==Qt::EditRole)return exactText(idx);
        if(role==Qt::DisplayRole){
            const auto a=valueAt(s,i,view);
            if(deltaMode&&part==0){
                const auto d=difference(a.numeric,valueAt(peer.data,i,other).numeric);
                if(!d)return RomInspector::tr("N/A");
                return (*d>0?QStringLiteral("+"):QString())+CalibrationMaps::formatValue(*d,s.format);
            }
            if(deltaMode&&part!=0&&other){
                const auto b=valueAt(partSeries(peer,part),i,other);
                if(a.valid&&b.valid&&a.key!=b.key)return a.text+QStringLiteral(" \u2192 ")+b.text;
            }
            return a.text;
        }
        if(role==Qt::BackgroundRole||role==Qt::ForegroundRole||role==Qt::FontRole){
            const Cell a=valueAt(s,i,view);
            bool differs=false;
            if(other){const Cell b=valueAt(partSeries(peer,part),i,other);differs=a.valid&&b.valid&&a.key!=b.key;}
            if(role==Qt::FontRole){if(differs){QFont font=QApplication::font();if(auto *widget=qobject_cast<QWidget*>(parent()))font=widget->font();font.setBold(true);return font;}return {};}
            if(deltaMode&&part==0){
                const auto d=difference(a.numeric,valueAt(peer.data,i,other).numeric);
                if(d&&*d!=0)return role==Qt::BackgroundRole?QVariant(QColor(255,220,150)):QVariant(QColor(Qt::black));
                return {};
            }
            if(part==0&&a.numeric){
                const QColor color=CalibrationMaps::rangeColor(*a.numeric,s.minimum,s.maximum);
                if(color.isValid())return role==Qt::BackgroundRole?QVariant(color):QVariant(QColor(Qt::black));
            }
            if(differs)return role==Qt::BackgroundRole?QVariant(QColor(255,220,150)):QVariant(QColor(Qt::black));
            if(part&&role==Qt::BackgroundRole)return QColor(230,235,240);
            if(part&&role==Qt::ForegroundRole)return QColor(Qt::black);
        }
        return {};
    }
};
void replaceModel(QTableView *table,QAbstractItemModel *model){
    auto *old=table->model();auto *selection=table->selectionModel();
    table->setModel(model);
    if(selection&&selection!=table->selectionModel())delete selection;
    delete old;
}
}

// Lightweight table/axis difference list. Raw bytes use a separate virtual table.
class EcuDifferenceModel : public QAbstractListModel {
    using TableChange=RomInspector::TableChange;
    std::vector<TableChange> tables;
public:
    explicit EcuDifferenceModel(QObject *parent):QAbstractListModel(parent){}
    void replace(std::vector<TableChange> t={}){
        beginResetModel();tables=std::move(t);endResetModel();
    }
    int rowCount(const QModelIndex &parent=QModelIndex())const override{
        return parent.isValid()?0:int(std::min<std::size_t>(tables.size(),std::numeric_limits<int>::max()));
    }
    const TableChange *tableAt(int row)const{
        return row>=0&&std::size_t(row)<tables.size()?&tables[std::size_t(row)]:nullptr;
    }
    QVariant data(const QModelIndex &idx,int role=Qt::DisplayRole)const override{
        if(!idx.isValid()||(role!=Qt::DisplayRole&&role!=Qt::ToolTipRole))return {};
        if(const auto *change=tableAt(idx.row())){
            const auto first=change->first>=0?addressText(change->first):RomInspector::tr("No corresponding byte");
            const auto second=change->second>=0?addressText(change->second):RomInspector::tr("No corresponding byte");
            auto label=change->name+QStringLiteral(": ")+roleName(change->part)+QStringLiteral(" — ")+first+QStringLiteral(" / ")+second;
            if(!change->reason.isEmpty())label+=QStringLiteral(" [")+change->reason+QStringLiteral("]");
            if(role==Qt::DisplayRole)return label;
            return label+QStringLiteral("\n")+change->category+RomInspector::tr("\nOriginal ROM: ")+first+RomInspector::tr("\nCompared ROM: ")+second;
        }
        return {};
    }
};

// Four columns using the same unsigned display format as both HEX panes.
// Raw byte ranges remain authoritative for TXT, counts and scan results.
class AddressDifferenceModel : public QAbstractTableModel {
    RomInspector *owner;
    DifferenceIndex index;
    bool logical=false,little=false;
    int format=0; // 0=HEX byte; 1,2,4=unsigned decimal word
    int width() const {return format?format:1;}
    enum class State { Value, Missing, Incomplete, ReadError };
    struct Word { State state; std::uint32_t value; };
    Word readWord(int side,Offset offset) const {
        const auto size=owner->comparisonSize(side);
        if(offset<0||offset>=size)return {State::Missing,0};
        if(size-offset<width())return {State::Incomplete,0};
        const auto bytes=owner->comparisonRead(side,offset,width());
        const auto value=displayUnsigned(reinterpret_cast<const unsigned char*>(bytes.constData()),bytes.size(),width(),little);
        return value?Word{State::Value,*value}:Word{State::ReadError,0};
    }
    QString wordText(const Word &word) const {
        if(word.state==State::ReadError)return RomInspector::tr("Read error");
        if(word.state!=State::Value)return QStringLiteral("--");
        return format?QString::number(qulonglong(word.value)):
            QString::number(qulonglong(word.value),16).rightJustified(2,QLatin1Char('0')).toUpper();
    }
    QString modeText() const {
        if(!format)return RomInspector::tr("HEX byte");
        const auto name=RomInspector::tr("UInt%1 (decimal)").arg(width()*8);
        return width()==1?name:name+QStringLiteral(" / ")+(little?RomInspector::tr("Little endian"):RomInspector::tr("Big endian"));
    }
public:
    explicit AddressDifferenceModel(RomInspector *inspector,QObject *parent):QAbstractTableModel(parent),owner(inspector){}
    void replace(std::vector<DifferenceRange> ranges={},bool flash=false){
        beginResetModel();index.replace(std::move(ranges));logical=flash;endResetModel();
    }
    void setDisplayFormat(int selected,bool littleEndian){
        if(selected!=0&&selected!=1&&selected!=2&&selected!=4)return;
        if(format==selected&&little==littleEndian)return;
        beginResetModel();format=selected;little=littleEndian;index.setWordWidth(width());endResetModel();
    }
    int rowCount(const QModelIndex &parent=QModelIndex())const override{
        return parent.isValid()?0:int(std::min<Offset>(index.size(),std::numeric_limits<int>::max()));
    }
    int columnCount(const QModelIndex &parent=QModelIndex())const override{return parent.isValid()?0:4;}
    std::size_t rangeCount()const{return index.rangeCount();}
    const DifferenceRange *rangeAt(std::size_t i)const{return index.rangeAt(i);}
    Result<Offset> offsetAt(int row)const{return index.offsetAt(row);}
    QVariant headerData(int section,Qt::Orientation orientation,int role=Qt::DisplayRole)const override{
        if(orientation!=Qt::Horizontal||section<0||section>=4)return {};
        if(role==Qt::ToolTipRole){
            if(section==0)return logical?RomInspector::tr("Logical Flash address (HEX)"):RomInspector::tr("File offset (HEX)");
            if(section==3)return RomInspector::tr("Compared minus Original (%1), signed decimal. -- means missing or incomplete word.").arg(modeText());
            return modeText();
        }
        if(role!=Qt::DisplayRole)return {};
        switch(section){case 0:return RomInspector::tr("Address");case 1:return RomInspector::tr("Original ROM");case 2:return RomInspector::tr("Compared ROM");default:return RomInspector::tr("Diff");}
    }
    QVariant data(const QModelIndex &idx,int role=Qt::DisplayRole)const override{
        if(!idx.isValid()||idx.column()<0||idx.column()>=4)return {};
        const auto pos=offsetAt(idx.row());if(!pos)return {};
        if(role==Qt::TextAlignmentRole)return int(Qt::AlignCenter);
        if(role==Qt::ToolTipRole){
            const auto file=[&](int side){return *pos>=owner->comparisonSize(side)?QStringLiteral("--"):addressText(owner->comparisonFileOffset(side,*pos));};
            return RomInspector::tr("Original file offset: %1\nCompared file offset: %2\n%3\nDiff: Compared − Original (decimal)\n--: missing or incomplete word").arg(file(0),file(1),modeText());
        }
        if(role!=Qt::DisplayRole)return {};
        if(idx.column()==0)return addressText(logical?wrx02_layout::flashAddress(*pos):*pos);
        if(idx.column()==1)return wordText(readWord(0,*pos));
        if(idx.column()==2)return wordText(readWord(1,*pos));
        const auto a=readWord(0,*pos),b=readWord(1,*pos);
        if(a.state==State::ReadError||b.state==State::ReadError)return RomInspector::tr("Read error");
        if(a.state!=State::Value||b.state!=State::Value)return QStringLiteral("--");
        const auto delta=unsignedDifference(a.value,b.value);
        return (delta>0?QStringLiteral("+"):QString())+QString::number(qlonglong(delta));
    }
};

RomInspector::RomInspector(QHexEdit *primary,QWidget *parent):QWidget(parent){
    views[0]=primary;views[1]=new QHexEdit;views[0]->setObjectName("rom1Hex");views[1]->setObjectName("rom2Hex");
    auto *layout=new QVBoxLayout(this);layout->setContentsMargins(4,4,4,4);
    auto *toolbar=new QHBoxLayout;layout->addLayout(toolbar);
    closeFirst=new QPushButton(tr("Close Original"));closeFirst->setObjectName("closeRom1");closeFirst->setParent(this);closeFirst->hide();
    openSecond=new QPushButton(tr("Open Compared..."));openSecond->setObjectName("openRom2");toolbar->addWidget(openSecond);
    closeSecond=new QPushButton(tr("Close Compared"));closeSecond->setObjectName("closeRom2");toolbar->addWidget(closeSecond);
    compareButton=new QPushButton(tr("Compare..."));compareButton->setObjectName("compareRomButton");toolbar->addWidget(compareButton);
    previous=new QPushButton(tr("Previous diff"));toolbar->addWidget(previous);
    next=new QPushButton(tr("Next diff"));toolbar->addWidget(next);
    cancelScan=new QPushButton(tr("Cancel scan"));toolbar->addWidget(cancelScan);
    offset=new QLineEdit;offset->setPlaceholderText(tr("Hex offset"));offset->setMaximumWidth(125);toolbar->addWidget(offset);
    auto *go=new QPushButton(tr("Go"));toolbar->addWidget(go);
    auto *displayFormat=new QComboBox;displayFormat->setObjectName("hexDisplayFormat");
    displayFormat->addItem(tr("HEX"),0);displayFormat->addItem(tr("UInt8 (DEC)"),1);
    displayFormat->addItem(tr("UInt16 (DEC)"),2);displayFormat->addItem(tr("UInt32 (DEC)"),4);
    displayFormat->setToolTip(tr("Unsigned decimal inspection; switch back to HEX for direct byte editing. Addresses remain hexadecimal."));
    toolbar->addWidget(displayFormat);
    auto *displayEndian=new QComboBox;displayEndian->setObjectName("hexDisplayEndian");
    displayEndian->addItems({tr("Big endian"),tr("Little endian")});displayEndian->setEnabled(false);toolbar->addWidget(displayEndian);
    auto updateDisplay=[this,displayFormat,displayEndian]{
        const int width=displayFormat->currentData().toInt();
        displayEndian->setEnabled(width>1);
        QScopedValueRollback<bool> guard(synchronizing,true);
        const bool little=displayEndian->currentIndex()==1;
        for(auto *view:views)view->setDisplayFormat(width,little);
        addressDifferenceModel->setDisplayFormat(width,little);
        fitPanels();
    };
    connect(displayFormat,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[updateDisplay](int){updateDisplay();});
    connect(displayEndian,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[updateDisplay](int){updateDisplay();});
    auto *tools=new QPushButton(tr("ROM Tools"));auto *toolsMenu=new QMenu(tools);tools->setMenu(toolsMenu);toolbar->addWidget(tools);toolbar->addStretch();
    tablePanelAction=toolsMenu->addAction(tr("Table Inspector"));
    tablePanelAction->setObjectName("showTableInspector");tablePanelAction->setCheckable(true);tablePanelAction->setChecked(true);
    connect(tablePanelAction,&QAction::toggled,this,[this]{updateComparisonControls();fitPanels();});
    auto *dataAction=toolsMenu->addAction(tr("Data Inspector"));dataAction->setObjectName("showDataInspector");dataAction->setCheckable(true);
    auto *checksumAction=toolsMenu->addAction(tr("Checksum..."));
    auto *structureAction=toolsMenu->addAction(tr("ROM Structure / Entropy..."));structureAction->setObjectName("showRomStructure");
    auto *searchAction=toolsMenu->addAction(tr("Find Table Candidates..."));searchAction->setObjectName("findTableCandidates");
    auto *xmlAction=toolsMenu->addAction(tr("Export Selection as XML..."));
    connect(checksumAction,&QAction::triggered,this,&RomInspector::showChecksum);
    connect(structureAction,&QAction::triggered,this,&RomInspector::showStructure);
    connect(searchAction,&QAction::triggered,this,&RomInspector::findTables);
    connect(xmlAction,&QAction::triggered,this,&RomInspector::exportSelectionXml);
    connect(toolsMenu,&QMenu::aboutToShow,this,[this,checksumAction,structureAction,searchAction,xmlAction]{
        const bool has=opened[active];for(auto *action:{checksumAction,structureAction})action->setEnabled(has);
        searchAction->setEnabled(opened[0]||opened[1]);
        xmlAction->setEnabled(has&&views[active]->selectionLength()>0);
    });
    split=new QSplitter(Qt::Horizontal);layout->addWidget(split,1);
    for(int side=0;side<2;++side){
        auto *panel=new QWidget;auto *v=new QVBoxLayout(panel);v->setContentsMargins(0,0,0,0);
        auto *header=new QWidget(panel);romHeaders[side]=header;
        auto *headerLayout=new QVBoxLayout(header);headerLayout->setContentsMargins(0,0,0,0);headerLayout->setSpacing(2);
        romHeadings[side]=new QLabel(side==0?tr("Original ROM"):tr("Compared ROM"),header);headerLayout->addWidget(romHeadings[side]);
        documentSelectors[side]=new QComboBox(header);documentSelectors[side]->setObjectName(side==0?"originalDocument":"comparedDocument");
        documentSelectors[side]->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        documentSelectors[side]->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);headerLayout->addWidget(documentSelectors[side]);
        // Standalone HEX windows have no workspace selector; show the filename instead.
        fileNames[side]=new QLabel(header);fileNames[side]->setTextFormat(Qt::PlainText);fileNames[side]->setWordWrap(true);
        fileNames[side]->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);headerLayout->addWidget(fileNames[side]);
        names[side]=new QLabel(header);names[side]->setObjectName(side==0?"originalDefinitionInfo":"comparedDefinitionInfo");
        names[side]->setTextFormat(Qt::PlainText);names[side]->setWordWrap(true);
        names[side]->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);headerLayout->addWidget(names[side]);
        v->addWidget(header);
        connect(documentSelectors[side],QOverload<int>::of(&QComboBox::activated),this,[this,side](int index){
            const bool requested=choosingComparison;
            if(!selectDocument(side,documentSelectors[side]->itemData(index).toULongLong()))updateDocumentSelectors();
            else if(requested&&secondOpen)selectDifferencePage(true);
        });
        v->addWidget(views[side],1);split->addWidget(panel);
        panels[side]=panel;
        views[side]->installEventFilter(this);views[side]->viewport()->installEventFilter(this);
        connect(views[side],&QHexEdit::currentAddressChanged,this,[this,side](qint64 a){hexAddressChanged(side,a);});
        connect(views[side],&QHexEdit::dataChanged,this,[this,side]{imageEdited(side);});
        connect(views[side],&QHexEdit::byteSelectionChanged,this,[this,side]{if(table&&!loading&&!synchronizing&&active==side)selectTableBytes(side);});
        connect(views[side]->verticalScrollBar(),&QScrollBar::valueChanged,this,[this,side](int v){syncScroll(side,v);});
    }
    rightPanel=new QWidget;rightPanel->setObjectName("romInspectorPanel");auto *rightLayout=new QVBoxLayout(rightPanel);rightLayout->setContentsMargins(4,0,0,0);
    // If a HEX pane is closed, keep its picker available in the right pane.
    unopenedPickers=new QWidget(rightPanel);auto *unopenedLayout=new QVBoxLayout(unopenedPickers);unopenedLayout->setContentsMargins(0,0,0,0);
    rightLayout->addWidget(unopenedPickers);unopenedPickers->hide();
    comparisonPages=new QWidget(rightPanel);auto *pageButtons=new QHBoxLayout(comparisonPages);pageButtons->setContentsMargins(0,0,0,0);rightLayout->addWidget(comparisonPages);
    tablePageButton=new QPushButton(tr("Table"));tablePageButton->setObjectName("tablePageButton");
    differencesPageButton=new QPushButton(tr("ECU Differences"));differencesPageButton->setObjectName("differencesPageButton");
    auto *pagesGroup=new QButtonGroup(this);pagesGroup->setExclusive(true);
    for(auto *button:{tablePageButton,differencesPageButton}){button->setCheckable(true);pagesGroup->addButton(button);pageButtons->addWidget(button);}
    pageButtons->addStretch();tablePageButton->setChecked(true);
    // This tool is independent of the comparison layout and stays modeless.
    dataPanel=new QDialog(this,Qt::Tool);dataPanel->setObjectName("dataInspectorDialog");dataPanel->setWindowTitle(tr("Data Inspector"));dataPanel->setModal(false);
    auto *dataLayout=new QVBoxLayout(dataPanel);
    dataEndian=new QComboBox;dataEndian->addItems({tr("Big endian"),tr("Little endian")});dataLayout->addWidget(dataEndian);
    dataValues=new QLabel;dataValues->setObjectName("dataInspectorValues");dataValues->setTextFormat(Qt::PlainText);dataValues->setWordWrap(true);dataValues->setTextInteractionFlags(Qt::TextSelectableByMouse);dataLayout->addWidget(dataValues);
    auto *dataClose=new QDialogButtonBox(QDialogButtonBox::Close,dataPanel);dataLayout->addWidget(dataClose);
    connect(dataClose,&QDialogButtonBox::rejected,dataPanel,&QDialog::reject);
    WindowFit::attach(dataPanel);
    connect(dataPanel,&QDialog::finished,this,[dataAction](int){QSignalBlocker blocker(dataAction);dataAction->setChecked(false);});
    connect(dataAction,&QAction::toggled,this,[this](bool enabled){if(enabled){dataPanel->show();refreshDataInspector();dataPanel->raise();}else dataPanel->close();});
    connect(dataEndian,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int){refreshDataInspector();});
    connect(this,&RomInspector::editorStateChanged,this,&RomInspector::refreshDataInspector);
    rightPages=new QStackedWidget;rightPages->setObjectName("romRightPages");rightLayout->addWidget(rightPages,1);
    auto *details=new QWidget;auto *right=new QVBoxLayout(details);right->setContentsMargins(0,0,0,0);rightPages->addWidget(details);
    matches=new QComboBox;matches->setObjectName("romMapSelector");matches->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);matches->setMinimumContentsLength(18);right->addWidget(matches);
    comparisonModes=new QWidget(details);auto *modeRow=new QHBoxLayout(comparisonModes);modeRow->setContentsMargins(0,0,0,0);right->addWidget(comparisonModes);
    const QString labels[]={tr("Original ROM"),tr("Compared ROM"),tr("Compare")};
    const QString descriptions[]={tr("Original ROM values (F2/double-click: set value; +/-: step; F10: cycle table modes)"),
                                  tr("Compared ROM values (F2/double-click: set value; +/-: step; F10: cycle table modes)"),
                                  tr("Compared minus Original (read-only; F10: cycle table modes)")};
    for(int i=0;i<3;++i){
        modeButtons[i]=new QPushButton(labels[i]);modeButtons[i]->setObjectName(QStringLiteral("mapMode%1").arg(i));
        modeButtons[i]->setToolTip(descriptions[i]);modeButtons[i]->setStatusTip(descriptions[i]);modeButtons[i]->setAccessibleDescription(descriptions[i]);
        modeButtons[i]->setCheckable(true);modeRow->addWidget(modeButtons[i]);
        connect(modeButtons[i],&QPushButton::clicked,this,[this,i]{setMapMode(i);});
    }
    applyButton=new QPushButton(tr("Apply"));applyButton->setObjectName("applyMapButton");modeRow->addWidget(applyButton);
    applyButton->setToolTip(tr("Apply (F11): copy selected data cells (or the entire table) from Compared to Original. If stored axes differ, transfer the whole table and axes together. Does not save."));
    applyButton->setStatusTip(applyButton->toolTip());applyButton->setAccessibleDescription(applyButton->toolTip());
    connect(applyButton,&QPushButton::clicked,this,&RomInspector::applyMap);
    auto *cycle=new QShortcut(QKeySequence(Qt::Key_F10),this);cycle->setContext(Qt::WindowShortcut);cycle->setAutoRepeat(false);
    connect(cycle,&QShortcut::activated,this,[this]{if(rightPages->currentIndex()==0&&secondOpen&&!editingTable())setMapMode((mapMode+1)%3);});
    auto *applyShortcut=new QShortcut(QKeySequence(Qt::Key_F11),this);applyShortcut->setContext(Qt::WindowShortcut);applyShortcut->setAutoRepeat(false);
    connect(applyShortcut,&QShortcut::activated,this,[this]{if(rightPages->currentIndex()==0&&!editingTable())applyMap();});
    mapWidget=new CalibrationMaps(details);right->addWidget(mapWidget,1);
    tableTitle=mapWidget->inspectorTitle();tableTitle->setObjectName("romMapTitle");
    mapInfo=new QLabel(tr("Select a byte to inspect its XML definition."));mapInfo->setObjectName("romMapInfo");
    mapInfo->setTextFormat(Qt::PlainText);mapInfo->setWordWrap(true);mapInfo->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);right->addWidget(mapInfo);
    mapDescription=new QLabel;mapDescription->setObjectName("romMapDescription");
    mapDescription->setTextFormat(Qt::PlainText);mapDescription->setWordWrap(true);
    mapDescription->setTextInteractionFlags(Qt::TextSelectableByMouse);mapDescription->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    right->addWidget(mapDescription);mapDescription->hide();
    table=mapWidget->inspectorTable();table->setObjectName("romMapTable");
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectItems);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(table,&QTableView::doubleClicked,this,&RomInspector::editTableCell);
    table->installEventFilter(this);table->viewport()->installEventFilter(this);
    connect(table,&QTableView::clicked,this,&RomInspector::tableCellSelected);
    auto *differences=new QWidget;auto *differenceLayout=new QVBoxLayout(differences);differenceLayout->setContentsMargins(0,0,0,0);
    differenceStatus=new QLabel;differenceStatus->setObjectName("ecuDifferenceStatus");differenceStatus->setWordWrap(true);differenceLayout->addWidget(differenceStatus);
    differenceTabs=new QTabWidget(differences);differenceTabs->setObjectName("ecuDifferenceTabs");differenceLayout->addWidget(differenceTabs,1);
    auto makeDifferenceList=[this](const char *name,const QString &label){
        auto *list=new QListView;list->setObjectName(QString::fromLatin1(name));list->setUniformItemSizes(true);list->setLayoutMode(QListView::Batched);
        list->setEditTriggers(QAbstractItemView::NoEditTriggers);list->setSelectionMode(QAbstractItemView::SingleSelection);
        differenceTabs->addTab(list,label);return list;
    };
    differenceList=makeDifferenceList("ecuDifferenceList",tr("Table differences"));
    addressDifferenceList=new QTableView;addressDifferenceList->setObjectName("addressDifferenceList");
    addressDifferenceList->setEditTriggers(QAbstractItemView::NoEditTriggers);
    addressDifferenceList->setSelectionMode(QAbstractItemView::SingleSelection);
    addressDifferenceList->setSelectionBehavior(QAbstractItemView::SelectRows);
    addressDifferenceList->setWordWrap(false);addressDifferenceList->verticalHeader()->hide();
    addressDifferenceList->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    addressDifferenceList->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    addressDifferenceList->horizontalHeader()->setStretchLastSection(true);
    differenceTabs->addTab(addressDifferenceList,tr("Address differences"));
    romInformation=new QPlainTextEdit;romInformation->setObjectName("romComparisonInformation");
    romInformation->setReadOnly(true);romInformation->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    differenceTabs->addTab(romInformation,tr("ROM information"));
    differenceModel=new EcuDifferenceModel(differenceList);differenceList->setModel(differenceModel);
    addressDifferenceModel=new AddressDifferenceModel(this,addressDifferenceList);addressDifferenceList->setModel(addressDifferenceModel);
    addressDifferenceList->setColumnWidth(0,100);addressDifferenceList->setColumnWidth(1,115);addressDifferenceList->setColumnWidth(2,115);
    summary=new QLabel(rightPanel);summary->setObjectName("romComparisonSummary");
    summary->setTextFormat(Qt::PlainText);summary->setWordWrap(true);summary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);rightLayout->addWidget(summary);
    navigationStatus=new QLabel;navigationStatus->setWordWrap(true);rightLayout->addWidget(navigationStatus);
    connect(differenceTabs,&QTabWidget::currentChanged,this,[this](int index){
        if(rightPages->currentIndex()==1)setTableNavigation(index==0);
        refreshRomInformation();
    });
    connect(rightPages,&QStackedWidget::currentChanged,this,[this](int){refreshRomInformation();});
    rightPages->addWidget(differences);rightPages->setCurrentIndex(0);
    connect(tablePageButton,&QPushButton::clicked,this,[this]{selectDifferencePage(false);});
    connect(differencesPageButton,&QPushButton::clicked,this,[this]{selectDifferencePage(true);});
    connect(differenceList,&QListView::clicked,this,[this](const QModelIndex &idx){jumpToDifference(idx.row());});
    connect(differenceList,&QListView::activated,this,[this](const QModelIndex &idx){jumpToDifference(idx.row());});
    connect(addressDifferenceList,&QTableView::clicked,this,[this](const QModelIndex &idx){jumpToAddressDifference(idx.row());});
    connect(addressDifferenceList,&QTableView::activated,this,[this](const QModelIndex &idx){jumpToAddressDifference(idx.row());});
    split->addWidget(rightPanel);split->setChildrenCollapsible(false);
    split->setStretchFactor(0,0);split->setStretchFactor(1,0);split->setStretchFactor(2,1);
    scanTimer=new QTimer(this);scanTimer->setInterval(0);connect(scanTimer,&QTimer::timeout,this,&RomInspector::scanStep);
    differenceTimer=new QTimer(this);differenceTimer->setInterval(0);connect(differenceTimer,&QTimer::timeout,this,&RomInspector::differenceStep);
    editTimer=new QTimer(this);editTimer->setSingleShot(true);editTimer->setInterval(0);
    connect(editTimer,&QTimer::timeout,this,&RomInspector::refreshAfterEdit);
    connect(openSecond,&QPushButton::clicked,this,[this]{const bool requested=choosingComparison;if(chooseSecondFile()&&requested&&secondOpen)selectDifferencePage(true);});
    connect(closeFirst,&QPushButton::clicked,this,&RomInspector::closePrimary);
    connect(closeSecond,&QPushButton::clicked,this,[this]{
        if(choosingComparison&&!secondOpen){choosingComparison=false;updateRomHeaders();updateComparisonControls();fitPanels();return;}
        closeComparison();
    });
    connect(compareButton,&QPushButton::clicked,this,[this]{
        if(!secondOpen){openComparison();return;}
        startScan(0);invalidateDifferences();selectDifferencePage(true);
    });
    connect(previous,&QPushButton::clicked,this,[this]{startScan(-1);});connect(next,&QPushButton::clicked,this,[this]{startScan(1);});
    connect(cancelScan,&QPushButton::clicked,this,[this]{stopScan(tr("Comparison cancelled."));if(differenceTimer->isActive())cancelDifferenceScan(tr("ECU Differences scan cancelled. Use Compare or reopen the page to refresh."));});
    auto jump=[this]{bool ok=false;const auto n=offset->text().trimmed().toLongLong(&ok,16);if(ok&&n>=0&&n<(logicalWrx02()?views[active]->dataSize():qMax(views[0]->dataSize(),opened[1]?views[1]->dataSize():qint64(0))))gotoOffset(n);else summary->setText(tr("Offset outside the ROM(s)."));};
    connect(go,&QPushButton::clicked,this,jump);connect(offset,&QLineEdit::returnPressed,this,jump);
    connect(matches,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int selection){showMap(selection);});
    closeComparison();updateLabel(0);openSecond->setEnabled(false);closeFirst->setEnabled(false);
    QTimer::singleShot(0,this,[this]{fitPanels();});
}
RomInspector::~RomInspector(){scanTimer->stop();differenceTimer->stop();views[0]->setComparisonPeer(nullptr);views[1]->setComparisonPeer(nullptr);}
void RomInspector::setDocuments(RomDocumentBridge bridge,quint64 initial){
    documents=std::move(bridge);
    updateRomHeaders();
    updateDocumentSelectors();
    if(!initial||!selectDocument(0,initial,false)){updatePairState();fitPanels();}
}
void RomInspector::updateDocumentSelectors(){
    if(!documents.list)return;
    const auto entries=documents.list();
    for(int side=0;side<2;++side){
        QSignalBlocker blocker(documentSelectors[side]);auto *combo=documentSelectors[side];combo->clear();
        combo->addItem(tr("Select open ROM..."),QVariant::fromValue<qulonglong>(0));
        for(const auto &entry:entries){
            if(entry.id==documentIds[1-side])continue;
            const int index=combo->count();combo->addItem(entry.name+(entry.modified?QStringLiteral(" *"):QString()),QVariant::fromValue<qulonglong>(entry.id));
            combo->setItemData(index,entry.path,Qt::ToolTipRole);
        }
        combo->setCurrentIndex(qMax(0,combo->findData(QVariant::fromValue<qulonglong>(documentIds[side]))));
        combo->setEnabled(side==0||opened[0]||opened[1]);
        combo->setToolTip(combo->currentData(Qt::ToolTipRole).toString());
    }
}
void RomInspector::updateRomHeaders(){
    const bool linked=bool(documents.list);
    bool showUnopened=false;
    for(int side=0;side<2;++side){
        const bool inPane=!panels[side]->isHidden();
        auto *header=romHeaders[side];auto *target=inPane?panels[side]:unopenedPickers;
        if(header->parentWidget()!=target){
            header->parentWidget()->layout()->removeWidget(header);
            auto *targetLayout=static_cast<QVBoxLayout*>(target->layout());
            targetLayout->insertWidget(inPane?0:targetLayout->count(),header);
        }
        documentSelectors[side]->setVisible(linked);
        fileNames[side]->setVisible(!linked&&opened[side]);
        names[side]->setVisible(opened[side]);
        const bool showPicker=linked&&choosingComparison&&!inPane;
        header->setVisible(inPane||showPicker);
        romHeadings[side]->setText(secondOpen||choosingComparison||!opened[side]?(side==0?tr("Original ROM"):tr("Compared ROM")):tr("ROM"));
        showUnopened|=showPicker;
    }
    unopenedPickers->setVisible(showUnopened);
}
void RomInspector::updateComparisonControls(){
    const bool paired=secondOpen, picking=choosingComparison&&!paired;
    openSecond->setVisible(paired||picking);
    closeFirst->setVisible(opened[0]);
    closeFirst->setText(paired?tr("Close Original"):tr("Close ROM"));
    closeSecond->setVisible(paired||picking||opened[1]);
    openSecond->setText(opened[0]?tr("Open Compared..."):tr("Open Original..."));
    closeSecond->setText(picking?tr("Cancel comparison"):(paired?tr("Close Compared"):tr("Close ROM")));
    closeSecond->setEnabled(picking||opened[1]);
    compareButton->setText(paired?tr("Compare"):tr("Compare..."));
    compareButton->setEnabled(opened[0]||opened[1]);
    previous->setVisible(paired);next->setVisible(paired);cancelScan->setVisible(paired);
    comparisonPages->setVisible(paired);comparisonModes->setVisible(paired);
    tablePanelAction->setEnabled(!paired&&!picking);
    rightPanel->setVisible(paired||picking||tablePanelAction->isChecked());
}
void RomInspector::detachDocument(int side){
    if(!documentIds[side])return;
    documentCursors[documentIds[side]]=views[side]->cursorPosition();
    resetSide(side);
}
bool RomInspector::selectDocument(int side,quint64 id,bool confirm){
    if(id==documentIds[side])return true;
    if((id&&id==documentIds[1-side])||(side==1&&!opened[0]&&!opened[1]))return false;
    if(confirm&&!confirmClose(side))return false;
    if(!id){detachDocument(side);updateDocumentSelectors();return true;}
    const auto state=documents.state(id);if(!state.id||state.bytes.isEmpty())return false;
    if(documentIds[side])documentCursors[documentIds[side]]=views[side]->cursorPosition();
    stopScan();editTimer->stop();documentIds[side]=id;definitionRevisions[side]=state.definitionRevision;documentRevisions[side]=state.revision;
    {QScopedValueRollback<bool> guard(loading,true);views[side]->setData(state.bytes);views[side]->setDocumentMode(true,[this,side](bool redo){return documentUndo(side,redo);},
        [this,side](qint64 pos,const QByteArray &bytes){
            // Revalidate shared state before writing; count only committed edits.
            if(!documentIds[side]||!documents.state||documents.state(documentIds[side]).bytes!=views[side]->data())return false;
            const bool ok=commitTableEdit(side,{qMakePair(pos,bytes)},tr("Replace bytes"));
            if(!ok)refreshDocuments();
            return ok;
        });views[side]->setDocumentBaseline(state.saved,state.modified);}
    layoutReadOnly[side]=state.readOnlyLayout;identityInvalid[side]=false;
    opened[side]=true;imageLoaded(side,state.path);
    identityInvalid[side]=!defs[side].idBytes.isEmpty()&&views[side]->dataAt(defs[side].idAddress,defs[side].idBytes.size())!=defs[side].idBytes;
    refreshEditability();
    views[side]->setCursorPosition(documentCursors.value(id,0));views[side]->ensureVisible();views[side]->setFocus();
    shownAddress=-1;selectAddress(side,views[side]->cursorPosition()/2);updateDocumentSelectors();return true;
}
void RomInspector::refreshDocuments(){
    if(!documents.state||publishing)return;
    bool changed=false;
    for(int side=0;side<2;++side){
        if(!documentIds[side])continue;
        const auto state=documents.state(documentIds[side]);
        if(!state.id){detachDocument(side);continue;}
        auto *view=views[side];const auto cursor=view->cursorPosition();const int scroll=view->verticalScrollBar()->value();
        if(view->data()!=state.bytes){invalidateTableSearch(side);QScopedValueRollback<bool> guard(loading,true);view->setData(state.bytes);view->setCursorPosition(cursor);view->verticalScrollBar()->setValue(scroll);lastSize[side]=state.bytes.size();changed=true;}
        documentRevisions[side]=state.revision;view->setDocumentBaseline(state.saved,state.modified);paths[side]=state.path;layoutReadOnly[side]=state.readOnlyLayout;
        const bool badIdentity=!defs[side].idBytes.isEmpty()&&view->dataAt(defs[side].idAddress,defs[side].idBytes.size())!=defs[side].idBytes;
        if(definitionRevisions[side]!=state.definitionRevision||badIdentity!=identityInvalid[side]){
            definitionRevisions[side]=state.definitionRevision;loadDefinitions(side);identityInvalid[side]=badIdentity;changed=true;
        }
        updateLabel(side);
    }
    updateDocumentSelectors();refreshEditability();
    if(changed){configureComparisonPeers();invalidateDifferences();stopScan();if(!keepMapAfterEdit)shownAddress=-1;editTimer->start();views[0]->viewport()->update();views[1]->viewport()->update();}
    emit editorStateChanged();
}
bool RomInspector::documentUndo(int side,bool redo){
    if(!documentIds[side]||!documents.history)return false;
    const auto address=documents.history(documentIds[side],redo);if(address<0)return false;
    refreshDocuments();active=side;views[side]->gotoByte(address);return true;
}
void RomInspector::setLoader(Loader l){stopScan();loader=std::move(l);loadDefinitions(0);if(opened[1])loadDefinitions(1);configureComparisonPeers();shownAddress=-1;selectAddress(active,views[active]->cursorPosition()/2);if(secondOpen)startScan(0);startDifferenceScan();emit editorStateChanged();}
bool RomInspector::hasRom(int side) const {return opened[side];}
void RomInspector::primaryLoaded(const QString &p){
    opened[0]=!p.isEmpty()||views[0]->dataSize()>0;
    imageLoaded(0,p);
}
void RomInspector::imageLoaded(int side,const QString &p){
    invalidateTableSearch(side);
    paths[side]=p.isEmpty()?QString():QFileInfo(p).absoluteFilePath();
    lastSize[side]=views[side]->dataSize();invalidGeometry[side]=false;
    active=side;loadDefinitions(side);shownAddress=-1;
    tableNavigation=rightPages->currentIndex()==1&&differenceTabs->currentIndex()==0;updatePairState();
    selectAddress(active,views[active]->cursorPosition()/2);
    refreshComparison();fitPanels();emit editorStateChanged();
}
void RomInspector::hexAddressChanged(int side,qint64 address){
    const bool moved=lastHexAddresses[side]!=address;
    lastHexAddresses[side]=address;
    if(loading||synchronizing||updatingTable||keepMapAfterEdit||active!=side)return;
    // A resize, repaint or overwrite can report the same cursor again. It
    // must not replace the table model (or its live cell editor) after a
    // table cell has selected a different ROM/offset under synchronization.
    if(!moved&&table&&table->model())return;
    selectAddress(side,address);refreshDataInspector();
}
bool RomInspector::imageEdited(int side){
    if(loading||!opened[side])return false;
    invalidateTableSearch(side);
    if(documentIds[side]&&documents.edit){
        QScopedValueRollback<bool> guard(publishing,true);
        const auto bytes=views[side]->data();
        if(!documents.edit(documentIds[side],bytes)){
            // No destructive reset from inside the QUndoStack indexChanged signal.
            documentRevisions[side]=std::numeric_limits<quint64>::max();
            invalidateDifferences();stopScan();editTimer->stop();
            summary->setText(tr("Edit rejected: document busy, protected identity or unsupported layout."));
            QTimer::singleShot(0,this,[this]{refreshDocuments();});
            return false;
        }
        const auto state=documents.state(documentIds[side]);
        if(!state.id||state.bytes!=bytes){
            documentRevisions[side]=std::numeric_limits<quint64>::max();
            invalidateDifferences();stopScan();editTimer->stop();
            summary->setText(tr("Edit rejected: shared ROM did not accept the requested bytes."));
            QTimer::singleShot(0,this,[this]{refreshDocuments();});
            return false;
        }
        documentRevisions[side]=state.revision;views[side]->setDocumentBaseline(state.saved,state.modified);
        if(definitionRevisions[side]!=state.definitionRevision)QTimer::singleShot(0,this,[this]{refreshDocuments();});
        updateDocumentSelectors();
    }
    invalidateDifferences();
    const auto size=views[side]->dataSize();
    if(size!=lastSize[side])invalidGeometry[side]=true;
    lastSize[side]=size;
    // Undo to the original restores the original layout. Overwrite edits keep XML.
    if(!views[side]->isModified()&&invalidGeometry[side]){
        invalidGeometry[side]=false;loadDefinitions(side);
    }else if(invalidGeometry[side]){
        indices[side].clear();clearTables();defs[side].notice=tr("XML offsets invalidated by insert/delete; undo structural edits or reopen.");
    }
    configureComparisonPeers();
    stopScan();if(secondOpen)summary->setText(tr("ROM changed; updating comparison..."));
    updateLabel(side);if(!keepMapAfterEdit)shownAddress=-1;
    // Coalesce changes within this event, without a typing/debounce delay.
    if(!editTimer->isActive())editTimer->start();
    emit editorStateChanged();
    return true;
}
void RomInspector::refreshAfterEdit(){
    // Never destroy a live table model inside its setData()/undo signal.
    for(int side=0;side<2;++side)if(opened[side]&&!documentIds[side]&&!invalidGeometry[side]){
        if(identityInvalid[side]||(!defs[side].idBytes.isEmpty()&&views[side]->dataAt(defs[side].idAddress,defs[side].idBytes.size())!=defs[side].idBytes)){
            loadDefinitions(side);identityInvalid[side]=defs[side].idBytes.isEmpty();keepMapAfterEdit=false;
        }
    }
    const bool preserve=keepMapAfterEdit&&matches->currentIndex()>=0&&!invalidGeometry[hitSide];
    keepMapAfterEdit=false;
    if(preserve){
        // Physical-value models read live HEX bytes. Reuse them after an
        // overwrite so Tab/Enter can continue editing without a model reset.
        // Delta mode still needs a fresh axis/compatibility assessment.
        if(mapMode==2)shownMode=-1;
        showMap(matches->currentIndex(),true);
    }else{
        shownMode=-1;shownAddress=-1;selectAddress(active,views[active]->cursorPosition()/2);
    }
    // Edits must not navigate or resynchronize scroll positions.
    // The visible bytes are repainted immediately by QHexEdit; count/list
    // scans continue asynchronously from the updated images.
    if(secondOpen){startScan(0);startDifferenceScan();}
    refreshRomInformation();
}
void RomInspector::refreshComparison(){
    configureComparisonPeers();
    views[0]->viewport()->update();views[1]->viewport()->update();
    if(secondOpen){syncScroll(active,views[active]->verticalScrollBar()->value());startScan(0);startDifferenceScan();}
    refreshRomInformation();
}
QString RomInspector::initialDirectory(int side) const {
    const QString p=paths[side].isEmpty()?paths[0]:paths[side];
    return p.isEmpty()?calibrationDirectory:QFileInfo(p).absolutePath();
}
void RomInspector::loadDefinitions(int side){
    // Smart results depend on the resolved XML for their source side, even
    // if the ROM bytes themselves have not changed.
    if(candidateUsesDefinitions&&candidateSide==side)invalidateTableSearch(side);
    QScopedValueRollback<bool> guard(loading,true);
    invalidateDifferences();clearTables();defs[side]=Definitions{};indices[side].clear();
    if(invalidGeometry[side])defs[side].notice=tr("XML offsets invalidated by insert/delete.");
    else if(documentIds[side]&&documents.definition)defs[side]=documents.definition(documentIds[side]);
    else if(!rawCopyMode&&loader&&views[side]->dataSize()>0)defs[side]=loader(views[side]->dataSize(),[this,side](qint64 p,qint64 n){return views[side]->dataAt(p,n);});
    for(int i=0;i<defs[side].maps.size();++i){const auto &m=defs[side].maps.at(i);indices[side].add(m.data.bytes,i,0);indices[side].add(m.x.bytes,i,1);indices[side].add(m.y.bytes,i,2);}indices[side].finish();updateLabel(side);
}
void RomInspector::updateLabel(int side){
    const auto &d=defs[side];const QString name=paths[side].isEmpty()?tr("Untitled / snapshot"):QFileInfo(paths[side]).fileName();
    fileNames[side]->setText(name+(views[side]->isModified()?QStringLiteral(" *"):QString()));
    fileNames[side]->setToolTip(paths[side]);
    const auto info=rawCopyMode?tr("Raw file / no workspace or XML binding"):layoutReadOnly[side]?tr("Legacy workspace layout (read-only)"):invalidGeometry[side]?tr("XML offsets invalidated"):d.source.isEmpty()?tr("No definition"):d.source+QStringLiteral(" / ")+d.id+tr(" / %1 tables (%2 skipped)").arg(d.maps.size()).arg(d.rejected);
    names[side]->setText(tr("%1 — %2 bytes").arg(info).arg(views[side]->dataSize()));
    names[side]->setToolTip(paths[side]+QStringLiteral("\n")+d.path+QStringLiteral("\n")+d.notice);
}
bool RomInspector::openPrimaryFile(const QString &path){return openFile(0,path);}
bool RomInspector::openSecondFile(const QString &path){
    return (opened[0]||opened[1])&&openFile(1,path);
}
bool RomInspector::chooseSecondFile(){
    const int side=opened[0]?1:0;
    const auto path=QFileDialog::getOpenFileName(this,side==0?tr("Open Original ROM"):tr("Open Compared ROM"),initialDirectory(side),tr("ROM files (*.bin *.hex);;All files (*)"));
    return !path.isEmpty()&&openFile(side,path);
}
bool RomInspector::openComparison(){
    if(!opened[0]&&!opened[1])return false;
    if(!secondOpen){
        const int missing=opened[0]?1:0;
        // Reveal the existing-workspace selector only on an explicit request.
        if(documents.list&&documentSelectors[missing]->count()>1){
            choosingComparison=true;updateRomHeaders();updateComparisonControls();fitPanels();
            documentSelectors[missing]->setFocus();
            return true;
        }
        if(!chooseSecondFile())return false;
    }
    differenceTabs->setCurrentIndex(1);
    selectDifferencePage(true);
    return true;
}
bool RomInspector::openFile(int side,const QString &path){
    if(!QFileInfo(path).isFile()||!QFileInfo(path).isReadable()){
        QMessageBox::warning(this,tr("ROM editor"),tr("Cannot read ROM %1: %2").arg(side+1).arg(path));return false;
    }
    if(documents.open){
        if(!confirmClose(side))return false;
        const quint64 id=documents.open(path);
        return id&&selectDocument(side,id,false);
    }
    if(!confirmClose(side))return false;
    auto file=std::unique_ptr<QFile>(new QFile(path));
    if(rawCopyMode){
        // Take an independent snapshot. Never read a live/padded workspace
        // image or a mutable backing file during an offline raw edit.
        if(!file->open(QIODevice::ReadOnly)||file->size()>std::numeric_limits<int>::max()){
            QMessageBox::warning(this,tr("Raw Binary Editor"),tr("Cannot open raw file: %1").arg(path));return false;
        }
        const qint64 expected=file->size();const QByteArray bytes=file->readAll();
        if(file->error()!=QFile::NoError||bytes.size()!=expected){
            QMessageBox::warning(this,tr("Raw Binary Editor"),tr("Incomplete raw file read: %1").arg(path));return false;
        }
        {QScopedValueRollback<bool> guard(loading,true);views[side]->setData(bytes);}
        backing[side].reset();opened[side]=true;imageLoaded(side,path);fitPanels();views[side]->setFocus();return true;
    }
    {QScopedValueRollback<bool> guard(loading,true);if(!views[side]->setData(*file)){
        QMessageBox::warning(this,tr("ROM editor"),tr("Cannot read ROM %1: %2").arg(side+1).arg(path));return false;
    }}
    stopScan();backing[side]=std::move(file);opened[side]=true;
    imageLoaded(side,path);fitPanels();views[side]->setFocus();return true;
}
void RomInspector::closePrimary(){closeRom(0);}
void RomInspector::closeComparison(){closeRom(1);}
void RomInspector::closeRom(int side){
    if(!confirmClose(side))return;
    if(documentIds[side])detachDocument(side);
    else resetSide(side);
    updateDocumentSelectors();
}
void RomInspector::resetSide(int side){
    invalidateTableSearch(side);
    {
    // Both linked and standalone closes use the same guarded transition.
    // Resizing/focus/scroll signals must not inspect an old or closed ROM.
    QScopedValueRollback<bool> guard(loading,true);
    stopScan();editTimer->stop();keepMapAfterEdit=false;
    opened[side]=false;documentIds[side]=0;definitionRevisions[side]=0;documentRevisions[side]=0;
    views[0]->setComparisonPeer(nullptr);views[1]->setComparisonPeer(nullptr);
    invalidateDifferences();clearTables();
    views[side]->setDocumentMode(false);views[side]->setData(QByteArray());
    backing[side].reset();paths[side].clear();defs[side]=Definitions{};indices[side].clear();
    lastSize[side]=0;invalidGeometry[side]=false;layoutReadOnly[side]=false;identityInvalid[side]=false;refreshEditability();updateLabel(side);
    active=opened[1-side]?1-side:0;hitSide=active;
    tableNavigation=false;updatePairState();fitPanels();
    if(opened[active]){
        views[active]->setFocus();
        offset->setText(QString::number(views[active]->cursorPosition()/2,16).toUpper());
    }else offset->clear();
    }
    if(opened[active]){shownAddress=-1;selectAddress(active,views[active]->cursorPosition()/2);}
    emit editorStateChanged();
}
void RomInspector::updatePairState(){
    QScopedValueRollback<bool> guard(loading,true);
    const bool wasComparing=secondOpen;
    secondOpen=opened[0]&&opened[1];choosingComparison=false;
    panels[0]->setVisible(opened[0]||!opened[1]);panels[1]->setVisible(opened[1]);
    updateRomHeaders();
    views[0]->setEnabled(opened[0]);views[1]->setEnabled(opened[1]);
    openSecond->setEnabled(opened[0]||opened[1]);closeFirst->setEnabled(opened[0]);closeSecond->setEnabled(opened[1]);
    previous->setEnabled(secondOpen);next->setEnabled(secondOpen);
    if(!secondOpen)tableNavigation=false;
    configureComparisonPeers();
    if(!secondOpen){
        mapMode=opened[1]?1:0;
        summary->clear();
    }
    updateModeButtons();differencesPageButton->setEnabled(secondOpen);updateComparisonControls();
    if(!secondOpen){selectDifferencePage(false);differenceStatus->setText(tr("Open both ROMs to calculate ECU Differences."));}
    if(wasComparing!=secondOpen)emit comparisonChanged(secondOpen);
}
bool RomInspector::confirmClose(int side){
    if(!opened[side]||!views[side]->isModified())return true;
    if(documentIds[side]){
        QMessageBox box(QMessageBox::Question,tr("Unsaved ROM"),tr("Save the modified ROM to a new file before detaching it?"),QMessageBox::NoButton,this);
        auto *save=box.addButton(QMessageBox::Save);auto *keep=box.addButton(tr("Keep changes in workspace"),QMessageBox::DestructiveRole);box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(save);box.exec();
        if(box.clickedButton()==save)return saveRom(side,true);
        return box.clickedButton()==keep;
    }
    const auto decision=QMessageBox::question(this,tr("Unsaved ROM"),
        tr("ROM %1 (%2) has unsaved changes. Save to a new file?").arg(side+1).arg(paths[side].isEmpty()?tr("Untitled"):QFileInfo(paths[side]).fileName()),
        QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
    if(decision==QMessageBox::Save)return saveRom(side,true);
    return decision==QMessageBox::Discard;
}
bool RomInspector::saveRom(int side,bool saveAs){
    if(!opened[side])return false;
    if(documentIds[side]&&documents.save){
        if(documents.state(documentIds[side]).bytes!=views[side]->data()){refreshDocuments();return false;}
        return documents.save(documentIds[side],saveAs);
    }
    QString fileName=paths[side];
    const QFileInfo original(fileName);
    if(rawCopyMode){
        const auto proposed=QDir(initialDirectory(side)).filePath(original.completeBaseName()+QStringLiteral("_raw")+
            (original.suffix().isEmpty()?QString():QStringLiteral(".")+original.suffix()));
        fileName=QFileDialog::getSaveFileName(this,tr("Save raw copy (no checksum correction)"),proposed,tr("All files (*)"));
        if(fileName.isEmpty())return false;
        if(user_paths::present(fileName)){
            QMessageBox::warning(this,tr("Raw Binary Editor"),tr("Choose a new file. Raw copy mode never overwrites an existing file."));return false;
        }
        auto *view=views[side];const auto cursor=view->cursorPosition();
        // A temporary file in the same directory is renamed only if the
        // destination does not exist. Do not truncate a source or workspace ROM.
        QTemporaryFile output(QDir(QFileInfo(fileName).absolutePath()).filePath(".fastecu-raw-XXXXXX"));
        if(!output.open()||!view->write(output)||!output.flush()){
            QMessageBox::warning(this,tr("Raw Binary Editor"),output.errorString());return false;
        }
        output.close();
        if(user_paths::present(fileName)||!output.rename(fileName)){
            QMessageBox::warning(this,tr("Raw Binary Editor"),tr("Could not create the new raw copy: %1").arg(fileName));return false;
        }
        output.setAutoRemove(false);
        // Rebase on the exact bytes just written, without checksums or XML.
        const QByteArray bytes=view->data();
        if(bytes.size()!=view->dataSize()){
            QMessageBox::warning(this,tr("Raw Binary Editor"),tr("Copy saved, but the editor could not rebase its history."));return false;
        }
        {QScopedValueRollback<bool> guard(loading,true);view->setData(bytes);}
        backing[side].reset();imageLoaded(side,fileName);view->setCursorPosition(cursor);view->ensureVisible();
        emit editorStateChanged();return true;
    }
    if(saveAs||fileName.isEmpty()){
        const QString proposed=QDir(initialDirectory(side)).filePath(original.completeBaseName().isEmpty()?QStringLiteral("ROM.bin"):original.completeBaseName()+QStringLiteral("_modified.bin"));
        fileName=QFileDialog::getSaveFileName(this,tr("Save ROM %1 As").arg(side+1),proposed,tr("ROM files (*.bin);;All files (*)"));
        if(fileName.isEmpty())return false;
    }
    const auto samePath=[](const QString &a,const QString &b){
        if(a.isEmpty()||b.isEmpty())return false;
        const QFileInfo x(a),y(b);
#ifdef Q_OS_WIN
        constexpr auto sensitivity=Qt::CaseInsensitive;
#else
        constexpr auto sensitivity=Qt::CaseSensitive;
#endif
        return x.absoluteFilePath().compare(y.absoluteFilePath(),sensitivity)==0||(!x.canonicalFilePath().isEmpty()&&x.canonicalFilePath().compare(y.canonicalFilePath(),sensitivity)==0);
    };
    if((saveAs&&samePath(fileName,paths[side]))||samePath(fileName,paths[1-side])){
        QMessageBox::warning(this,tr("Save ROM"),tr("Choose a different file name. An open source ROM must not be overwritten by Save As or by the other ROM."));return false;
    }
    auto *view=views[side];
    QSaveFile output(fileName);
    bool ok=output.open(QIODevice::WriteOnly)&&view->write(output);
    if(ok)ok=output.commit();else if(output.isOpen())output.cancelWriting();
    if(!ok){QMessageBox::warning(this,tr("Save ROM"),tr("Cannot save %1: %2").arg(fileName,output.errorString()));return false;}
    const auto cursor=view->cursorPosition();
    editTimer->stop();stopScan();
    // Rebase only after the atomic commit. Corrected bytes are shown in the editor.
    auto saved=std::unique_ptr<QFile>(new QFile(fileName));
    {QScopedValueRollback<bool> guard(loading,true);
        if(!view->setData(*saved)){
            // Keep the edited image and dirty state on reopen failure.
            QMessageBox::warning(this,tr("Save ROM"),tr("File saved but could not be reopened: %1").arg(fileName));return false;
        }
    }
    backing[side]=std::move(saved);
    const int previousSide=active;const bool invalid=invalidGeometry[side];
    imageLoaded(side,fileName);
    if(invalid){invalidGeometry[side]=true;loadDefinitions(side);startDifferenceScan();}
    view->setCursorPosition(cursor);view->ensureVisible();
    active=previousSide;shownAddress=-1;selectAddress(active,views[active]->cursorPosition()/2);
    emit editorStateChanged();return true;
}
QString RomInspector::checksumText(int side,const QByteArray &bytes) const {
    QString checksum=tr("N/A (no validated checksum profile)");
    const auto &definition=defs[side];const auto size=bytes.size();
    const bool identityOk=definition.idAddress>=0&&!definition.idBytes.isEmpty()&&
        views[side]->dataAt(definition.idAddress,definition.idBytes.size())==definition.idBytes;
    if(!definition.checksumProtocol.isEmpty()){
        const auto *profile=rom_checksum_profile::resolve(definition.xmlMake.toLower().toStdString(),
            definition.xmlFlashMethod.toStdString(),definition.memModel.toStdString(),definition.xmlChecksumModule.toStdString(),std::size_t(size));
        if(!identityOk||invalidGeometry[side])checksum=tr("N/A (ROM identity or geometry changed)");
        else if(!profile||definition.checksumProtocol!=QString::fromLatin1(profile->protocol))checksum=tr("N/A (checksum profile mismatch)");
        else{
            const auto result=rom_checksum_profile::inspect(*profile,bytes.constData(),std::size_t(size));
            using State=rom_checksum_profile::State;
            if(result.state==State::InvalidLayout)checksum=tr("N/A (checksum layout or compatibility markers invalid)");
            else{
                const auto value=QStringLiteral("0x")+QString::number(result.sum,16).rightJustified(4,QLatin1Char('0')).toUpper();
                checksum=tr("Hitachi %1 BE16 [%2, %3): %4 (expected 0x5AA5, %5)")
                    .arg(QString::fromLatin1(profile->memmodel),addressText(profile->start),addressText(size),value,result.state==State::Pass?tr("PASS"):tr("FAIL"));
            }
        }
    }else if(!definition.checksumNotice.isEmpty())checksum=definition.checksumNotice;
    else if(definition.id.isEmpty()&&!invalidGeometry[side]&&!identityInvalid[side]){
        const auto result=rom_checksum_profile::inspect(rom_checksum_profile::profiles[0],bytes.constData(),std::size_t(size));
        if(result.state!=rom_checksum_profile::State::InvalidLayout){
            const auto value=QStringLiteral("0x")+QString::number(result.sum,16).rightJustified(4,QLatin1Char('0')).toUpper();
            checksum=tr("Hitachi SH7059 BE16 [0x008000, 0x180000): %1 (expected 0x5AA5, %2)")
                .arg(value,result.state==rom_checksum_profile::State::Pass?tr("PASS"):tr("FAIL"));
        }
    }
    return checksum;
}
void RomInspector::showChecksum(){
    if(!opened[active])return;
    const auto size=views[active]->dataSize();
    if(size<=0||size>16*1024*1024){QMessageBox::information(this,tr("Checksum"),tr("Checksum inspection unavailable for this image size."));return;}
    const auto bytes=views[active]->dataAt(0,size);
    if(bytes.size()!=size){QMessageBox::warning(this,tr("Checksum"),tr("Incomplete ROM read."));return;}
    QMessageBox::information(this,tr("Checksum (read-only)"),checksumText(active,bytes)+tr("\n\nNo bytes changed. Save uses the existing workspace checksum policy."));
}
void RomInspector::refreshRomInformation(){
    if(!secondOpen){romInformation->clear();return;}
    if(rightPages->currentIndex()!=1||differenceTabs->currentWidget()!=romInformation)return;
    // Only on entry to the information tab or after a ROM changes, never on
    // cursor/scroll notifications. The old offline comparison limit applies
    // to this snapshot, not to the existing block-based HEX comparison.
    constexpr qint64 maxRomBytes=16*1024*1024;
    rom_compare::Bytes images[2];
    bool available[2]={false,false};
    QStringList text{tr("Current ROM bytes, including unsaved edits. Read-only inspection; no programming authorization.")};
    for(int side=0;side<2;++side){
        const auto size=views[side]->dataSize();
        text<<QString()<< (side==0?tr("Original ROM"):tr("Compared ROM"));
        text<<tr("Size: %1 bytes (%2)").arg(size).arg(addressText(size));
        if(size<0||size>maxRomBytes){text<<tr("ROM information unavailable: exceeds the 16 MiB inspection limit.");continue;}
        const auto bytes=views[side]->dataAt(0,size);
        if(bytes.size()!=size){text<<tr("Incomplete ROM read.");continue;}
        try{
            const auto *begin=reinterpret_cast<const std::uint8_t *>(bytes.constData());
            images[side].assign(begin,begin+bytes.size());
            const auto info=rom_compare::describe(images[side]);
            text<<tr("SHA-256: %1").arg(QString::fromStdString(info.sha256));
            const auto &definition=defs[side];
            if(!definition.xmlFlashMethod.isEmpty())text<<tr("XML flashmethod: %1").arg(definition.xmlFlashMethod);
            if(!definition.memModel.isEmpty())text<<tr("XML memmodel: %1").arg(definition.memModel);
            if(!definition.xmlChecksumModule.isEmpty())text<<tr("XML checksummodule: %1").arg(definition.xmlChecksumModule);
            if(!definition.checksumProtocol.isEmpty())text<<tr("FastECU checksum protocol: %1 (expected profile)").arg(definition.checksumProtocol);
            text<<tr("Checksum: %1").arg(checksumText(side,bytes));
            available[side]=true;
        }catch(const std::exception &){text<<tr("ROM information calculation failed.");}
    }
    if(available[0]&&available[1]){
        const auto count=rom_compare::differentByteCount(images[0],images[1]);
        text<<QString()<<(layoutReadOnly[0]||layoutReadOnly[1]?tr("Raw workspace-offset differences: %1 bytes (legacy padding may be included)."):
            tr("Raw file-offset differences: %1 bytes (including unmatched tails).")).arg(static_cast<qulonglong>(count));
        text<<tr("Result: %1").arg(count?tr("DIFFERENT"):tr("IDENTICAL"));
        if(logicalWrx02())text<<tr("This result includes all raw bytes, unlike the logical Flash comparison.");
    }
    romInformation->setPlainText(text.join(QLatin1Char('\n')));
}
void RomInspector::refreshDataInspector(){
    if(!dataPanel||!dataPanel->isVisible())return;
    if(!opened[active]){dataValues->setText(tr("No ROM open."));return;}
    auto *view=views[active];const qint64 pos=view->cursorPosition()/2;
    const auto bytes=view->dataAt(pos,qMin<qint64>(4,qMax<qint64>(0,view->dataSize()-pos)));
    const bool little=dataEndian->currentIndex()==1;
    auto show=[&](int width,bool sign,bool floating){
        if(bytes.size()<width)return QStringLiteral("N/A");
        const auto n=decode(reinterpret_cast<const unsigned char*>(bytes.constData()),width,little,sign,floating);
        return n?QString::number(*n,'g',17):QStringLiteral("N/A");
    };
    dataValues->setText(tr("%1 / %2   [%3]\nUInt8: %4   Int8: %5\nUInt16: %6   Int16: %7\nUInt32: %8   Int32: %9\nFloat32: %10")
        .arg(active==0?tr("Original ROM"):tr("Compared ROM")).arg(addressText(pos)).arg(QString::fromLatin1(bytes.toHex(' ').toUpper()))
        .arg(show(1,false,false)).arg(show(1,true,false)).arg(show(2,false,false)).arg(show(2,true,false))
        .arg(show(4,false,false)).arg(show(4,true,false)).arg(show(4,false,true)));
}
namespace {
struct RawStorage { QString name;int width;bool sign,floating; };
const RawStorage rawTypes[]={{QStringLiteral("uint8"),1,false,false},{QStringLiteral("uint16"),2,false,false},
    {QStringLiteral("uint32"),4,false,false},{QStringLiteral("int8"),1,true,false},{QStringLiteral("int16"),2,true,false},
    {QStringLiteral("int32"),4,true,false},{QStringLiteral("float"),4,false,true},
    {QStringLiteral("uint24"),3,false,false},{QStringLiteral("int24"),3,true,false}};
void addRawTypes(QComboBox *combo){for(const auto &type:rawTypes)combo->addItem(type.name);}
int descriptorXmlStorage(const Series &series){
    if(!descriptorPreviewLayout(series.bytes)||!series.fixed.isEmpty()||!series.labels.isEmpty()||!series.choices.isEmpty()||
       (series.endian!="big"&&series.endian!="little")||series.expression.isEmpty()||
       series.expression.size()>256||series.inverse.size()>256||series.unit.size()>64)return -1;
    for(int i=0;i<int(sizeof(rawTypes)/sizeof(rawTypes[0]));++i)
        if(series.storage==rawTypes[i].name&&series.bytes.width==rawTypes[i].width)return i;
    return -1;
}
// Populate the default discovery parameters consistently for preview and bulk
// export. Only unique XML matches with a supported contiguous layout may
// replace descriptor/default scaling.
ResearchTable makeResearchTable(const DescriptorMap &map,const DescriptorSearch &found,
        const DescriptorXmlMatch &match,const Definitions &defs,int typeIndex,bool little,bool denso){
    auto t=researchDescriptorTable(map,found,rawTypes[typeIndex].name.toStdString(),little,denso);
    const int definition=match.uniqueDefinedMap();
    if(definition>=0&&definition<defs.maps.size()){
        const auto &m=defs.maps.at(definition);
        bool supported=m.name.size()<=256&&m.category.size()<=256;
        for(int i=0;i<(map.rows>1?3:2);++i)if(descriptorXmlStorage(partSeries(m,i))<0)supported=false;
        if(supported){
            t.name=m.name.toStdString();t.category=m.category.isEmpty()?"Research":m.category.toStdString();t.description=m.description.toStdString();
            for(int i=0;i<(map.rows>1?3:2);++i){
                const auto &from=partSeries(m,i);auto &to=t.series[std::size_t(i)];
                to.name=from.name.isEmpty()?to.name:from.name.toStdString();to.storage=from.storage.toStdString();to.endian=from.endian.toStdString();
                to.unit=from.unit.toStdString();to.forward=from.expression.toStdString();to.inverse=from.inverse.toStdString();
                to.format=from.format.toStdString();to.minimum=from.minimum.toStdString();to.maximum=from.maximum.toStdString();
            }
            t.source="Unique resolved XML match; default scaling; purpose not independently verified";t.issue.clear();
        }else t.issue="Matched XML layout/scaling is not representable by the contiguous research exporter";
    }else if(match.status==DescriptorXmlStatus::Defined)t.issue="Multiple matching XML definitions; no scaling chosen automatically";
    researchProvenance(t,map,found);
    if(!match.maps.empty()){
        t.source+=". XML names:";
        for(int i:match.maps)if(i>=0&&i<defs.maps.size())t.source+=" ["+defs.maps.at(i).name.toStdString()+"]";
    }
    return t;
}
void writeResearchNode(QXmlStreamWriter &xml,const definition_resolver::Node &n){
    xml.writeStartElement(QString::fromStdString(n.tag));
    for(const auto &a:n.attributes)xml.writeAttribute(QString::fromStdString(a.first),QString::fromStdString(a.second));
    if(!n.text.empty())xml.writeCharacters(QString::fromStdString(n.text));
    for(const auto &child:n.children)writeResearchNode(xml,child);
    xml.writeEndElement();
}
QString descriptorXmlStatusText(DescriptorXmlStatus status){
    switch(status){
    case DescriptorXmlStatus::Defined:return RomInspector::tr("Defined");
    case DescriptorXmlStatus::Partial:return RomInspector::tr("Partial match");
    case DescriptorXmlStatus::Overlap:return RomInspector::tr("Overlap");
    case DescriptorXmlStatus::Unknown:return RomInspector::tr("Unknown");
    }
    return QString();
}
QString descriptorXmlStatusExplanation(DescriptorXmlStatus status){
    switch(status){
    case DescriptorXmlStatus::Defined:return RomInspector::tr("Data and stored axis addresses, counts and dimensions match a loaded XML definition. Descriptor geometry does not independently verify storage, scaling or purpose.");
    case DescriptorXmlStatus::Partial:return RomInspector::tr("XML data address or declared base matches, but the effective addresses, stored axes, dimensions or Denso storage differ. Review both definitions before changing anything.");
    case DescriptorXmlStatus::Overlap:return RomInspector::tr("Possible overlap with XML data storage, assuming a contiguous minimum of one byte per descriptor element. Shared axes alone do not count. Denso uses its declared data width.");
    case DescriptorXmlStatus::Unknown:return RomInspector::tr("No data match or minimum-extent overlap was found in the usable loaded XML. A larger actual storage width may still overlap an existing definition.");
    }
    return QString();
}
QDialogButtonBox *dialogButtons(QDialog &dialog,QVBoxLayout *layout){
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);return buttons;
}
void addResultRow(QTableWidget &table,int row,const QStringList &values){
    for(int i=0;i<values.size();++i)table.setItem(row,i,new QTableWidgetItem(values.at(i)));
}
void configureResults(QTableWidget &table,const QStringList &headers){
    table.setColumnCount(headers.size());table.setHorizontalHeaderLabels(headers);
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setSelectionMode(QAbstractItemView::SingleSelection);table.horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table.horizontalHeader()->setStretchLastSection(true);
}
}
void RomInspector::showStructure(){
    if(!opened[active])
        return;
    const int side=active;
    auto *view=views[side];
    const auto revision=differenceRevision;
    bool ok=false;const QString selected=QInputDialog::getItem(this,tr("ROM Structure"),tr("Block size"),
        {QStringLiteral("4 KiB"),QStringLiteral("16 KiB"),QStringLiteral("64 KiB")},1,false,&ok);if(!ok)return;
    if(!opened[side]||revision!=differenceRevision)return;
    const Offset step=selected=="4 KiB"?4096:selected=="16 KiB"?16384:65536;
    const Offset size=view->dataSize(),count=(size+step-1)/step;
    if(size>64*1024*1024||count>4096){QMessageBox::warning(this,tr("ROM Structure"),tr("Choose a larger block size (maximum 4096 blocks / 64 MiB)."));return;}
    auto *dialog=new QDialog(this,Qt::Tool);dialog->setObjectName("romStructureResults");
    dialog->setAttribute(Qt::WA_DeleteOnClose);dialog->setModal(false);
    dialog->setWindowTitle(tr("ROM Structure / Entropy — %1").arg(QFileInfo(paths[side]).fileName()));dialog->resize(760,520);
    auto *layout=new QVBoxLayout(dialog);auto *note=new QLabel(tr("%1 — Shannon entropy (0–8 bits/byte), zero/FF padding and XML-mapped bytes. Click a start/end address or activate a row to navigate. This is not code/data classification.").arg(side==0?tr("Original ROM"):tr("Compared ROM")));note->setWordWrap(true);layout->addWidget(note);
    auto *result=new QTableWidget(int(count),6,dialog);result->setObjectName("romStructureList");configureResults(*result,{tr("Start"),tr("End"),tr("Entropy"),tr("0x00"),tr("0xFF"),tr("XML mapped")});layout->addWidget(result,1);
    std::vector<Span> spans;if(!invalidGeometry[side])for(const auto &map:defs[side].maps)for(int part=0;part<3;++part)if(partSeries(map,part).bytes.count)spans.push_back(partSeries(map,part).bytes);
    for(Offset row=0;row<count;++row){const Offset pos=row*step,n=std::min(step,size-pos);const auto bytes=view->dataAt(pos,n);
        if(bytes.size()!=n){QMessageBox::warning(this,tr("ROM Structure"),tr("Incomplete ROM read."));delete dialog;return;}
        const auto stats=byteStatistics(reinterpret_cast<const unsigned char*>(bytes.constData()),n);
        std::vector<unsigned char> mask(static_cast<std::size_t>(n),0);for(const auto &span:spans)markSpan(span,pos,mask);
        const auto mapped=std::count_if(mask.begin(),mask.end(),[](unsigned char value){return value!=0;});
        auto percent=[n](Offset value){return QString::number(100.0*value/n,'f',1)+QStringLiteral("%");};
        addResultRow(*result,int(row),{addressText(pos),addressText(pos+n-1),QString::number(stats.entropy,'f',2)+QStringLiteral("  ")+QString(int(std::round(stats.entropy*3)),QChar(0x2588)),percent(stats.zeros),percent(stats.erased),spans.empty()?tr("N/A"):percent(mapped)});
        result->item(int(row),0)->setData(Qt::UserRole,QVariant::fromValue<qlonglong>(pos));
        result->item(int(row),1)->setData(Qt::UserRole,QVariant::fromValue<qlonglong>(pos+n-1));
    }
    auto navigate=[this,result,note,side,revision](int row,int column){
        if(!opened[side]||revision!=differenceRevision){note->setText(tr("ROM changed or was replaced. Open ROM Structure again to refresh the results."));result->setEnabled(false);return;}
        auto *item=result->item(row,column==1?1:0);if(!item)return;
        const auto address=item->data(Qt::UserRole).toLongLong();if(address<0||address>=views[side]->dataSize())return;
        active=side;setTableNavigation(secondOpen);
        {QScopedValueRollback<bool> guard(synchronizing,true);views[side]->gotoByteAtTop(address);}
        shownAddress=-1;selectAddress(side,address);refreshDataInspector();views[side]->setFocus();emit editorStateChanged();
    };
    connect(result,&QTableWidget::cellClicked,dialog,navigate);
    connect(result,&QTableWidget::cellActivated,dialog,navigate);
    auto *close=new QDialogButtonBox(QDialogButtonBox::Close,dialog);layout->addWidget(close);
    connect(close,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
    WindowFit::attach(dialog);dialog->show();
}
bool RomInspector::tableSearchCurrent() const {
    return candidateResults&&candidateSide>=0&&opened[candidateSide]&&candidateRevision==searchImageRevisions[candidateSide];
}
void RomInspector::clearTableSearchSession(){
    auto *dialog=candidateResults.data();
    if(candidateSide>=0)views[candidateSide]->setResearchAddress(-1);
    candidateResults.clear();candidateSide=-1;candidateLastAddress=-1;candidateUsesDefinitions=false;
    if(dialog){dialog->setObjectName(QString());dialog->close();dialog->deleteLater();}
}
void RomInspector::invalidateTableSearch(int side){
    ++searchImageRevisions[side];
    if(candidateSide!=side)return;
    // Hidden stale results cannot be resumed. A visible dialog is disabled by
    // its validity guard on editorStateChanged, without destroying live slots.
    if(candidateResults&&candidateResults->isHidden())clearTableSearchSession();
}
void RomInspector::gotoCandidateAddress(int side,qint64 address){
    auto *view=views[side];
    if(!opened[side]||address<0||address>=view->dataSize())return;
    candidateLastAddress=address;
    active=side;{QScopedValueRollback<bool> guard(synchronizing,true);view->gotoByteAtTop(address);view->setResearchAddress(address);}
    shownAddress=-1;selectAddress(side,view->cursorPosition()/2);emit editorStateChanged();
}
void RomInspector::findTables(){
    if (!opened[0] && !opened[1])
        return;
    if(tableSearchCurrent()&&candidateResults->isHidden()){
        QMessageBox choice(QMessageBox::Question,tr("Table Inspector"),
            tr("Continue the previous table search for %1 (%2), or start a new search?").arg(paths[candidateSide].isEmpty()?tr("Untitled ROM"):QFileInfo(paths[candidateSide]).fileName(),candidateSide==0?tr("Original ROM"):tr("Compared ROM")),
            QMessageBox::NoButton,this);
        choice.setObjectName("tableSearchResume");
        auto *resumeButton=choice.addButton(tr("Continue"),QMessageBox::AcceptRole);resumeButton->setObjectName("continueTableSearch");
        auto *newButton=choice.addButton(tr("New Search"),QMessageBox::DestructiveRole);newButton->setObjectName("newTableSearch");
        choice.addButton(QMessageBox::Cancel);choice.setDefaultButton(resumeButton);
        choice.exec();
        if(choice.clickedButton()==resumeButton){
            // Revalidate after the modal choice: a linked document may have changed.
            if(tableSearchCurrent()){
                candidateResults->show();candidateResults->raise();candidateResults->activateWindow();
                if(candidateLastAddress>=0)gotoCandidateAddress(candidateSide,candidateLastAddress);
                return;
            }
        }else if(choice.clickedButton()!=newButton)return;
    }
    const auto revision=differenceRevision;
    QDialog settings(this);settings.setObjectName("tableCandidateSettings");settings.setWindowTitle(tr("Find Table Candidates"));
    auto *layout=new QVBoxLayout(&settings);
    auto *info=new QLabel;info->setWordWrap(true);layout->addWidget(info);
    auto *form=new QFormLayout;layout->addLayout(form);
    auto *mode=new QComboBox;mode->setObjectName("tableSearchMode");
    mode->addItem(tr("Guided search (contiguous axes and data)"));
    mode->addItem(tr("Smart search (Hitachi SH7254R descriptor clusters)"));
    mode->addItem(tr("Smart search (Denso SH705x typed descriptors)"));form->addRow(tr("Search method"),mode);
    const QString configPath=tableSearchConfigPath.isEmpty()?QDir(user_paths::defaultRoot()).filePath(QStringLiteral("config/table_inspector.cfg")):tableSearchConfigPath;
    QSettings searchConfig(configPath,QSettings::IniFormat);
    auto *storage=new QComboBox;storage->setObjectName("tableCandidateStorage");addRawTypes(storage);storage->setCurrentIndex(1);form->addRow(tr("Storage"),storage);
    auto *endian=new QComboBox;endian->addItems({tr("Big endian"),tr("Little endian")});form->addRow(tr("Endian"),endian);
    auto *columns=new QSpinBox;columns->setObjectName("tableCandidateColumns");columns->setRange(4,128);columns->setValue(16);form->addRow(tr("X points"),columns);
    auto *rows=new QSpinBox;rows->setObjectName("tableCandidateRows");rows->setRange(1,128);rows->setValue(16);form->addRow(tr("Y points (1 = curve)"),rows);
    auto *range=new QComboBox;range->setObjectName("tableSearchRange");
    // Item data encodes the ROM and whether the current selection is used.
    for(int side=0;side<2;++side){
        if(!opened[side])continue;
        const QString name=side==0?tr("Original ROM"):tr("Compared ROM");
        range->addItem(name,side*2);
        if(views[side]->selectionLength()>0)range->addItem(tr("%1 — selected range").arg(name),side*2+1);
    }
    const int preferred=range->findData(active*2+(views[active]->selectionLength()>0?1:0));
    if(preferred>=0)range->setCurrentIndex(preferred);
    form->addRow(tr("Search range"),range);
    auto *searchStart=new QLineEdit;searchStart->setObjectName("tableSearchStart");searchStart->setMaxLength(18);
    form->addRow(tr("Start address (HEX)"),searchStart);
    auto updateStart=[this,range,searchStart]{
        const int target=range->currentData().toInt();
        searchStart->setText(addressText(target%2?views[target/2]->selectionBegin():0));
    };
    connect(range,QOverload<int>::of(&QComboBox::currentIndexChanged),&settings,[updateStart](int){updateStart();});updateStart();
    auto *smartStart=new QLineEdit;
    auto *smartEnd=new QLineEdit;
    auto *pointerFloor=new QLineEdit;
    smartStart->setObjectName("descriptorSearchStart");smartEnd->setObjectName("descriptorSearchEnd");pointerFloor->setObjectName("descriptorPointerFloor");
    for(auto *field:{smartStart,smartEnd,pointerFloor})field->setMaxLength(18);
    form->addRow(tr("Directory start (HEX)"),smartStart);form->addRow(tr("Directory end (HEX, exclusive)"),smartEnd);
    form->addRow(tr("Minimum pointer address (HEX)"),pointerFloor);
    auto *xmlFilter=new QComboBox;xmlFilter->setObjectName("descriptorXmlFilter");
    // Item order follows DescriptorXmlFilter; stable keys are stored in the profile.
    xmlFilter->addItem(tr("Show all tables"),QStringLiteral("all"));
    xmlFilter->addItem(tr("Hide fully defined tables"),QStringLiteral("hide_defined"));
    xmlFilter->addItem(tr("Show only unknown tables"),QStringLiteral("unknown_only"));
    xmlFilter->addItem(tr("Show conflicts and partial matches"),QStringLiteral("conflicts"));
    form->addRow(tr("XML definitions filter"),xmlFilter);
    auto updateMode=[=,&searchConfig](int index){
        const bool smart=index!=0,denso=index==2;
        if(smart){
            const QString group=denso?QStringLiteral("DensoSearch/"):QStringLiteral("SmartSearch/");
            smartStart->setText(searchConfig.value(group+QStringLiteral("scan_start"),addressText(denso?0:descriptorDefaultStart)).toString());
            smartEnd->setText(searchConfig.value(group+QStringLiteral("scan_end"),addressText(denso?descriptorMaxWindow:descriptorDefaultEnd)).toString());
            pointerFloor->setText(searchConfig.value(group+QStringLiteral("pointer_floor"),addressText(descriptorDefaultFloor)).toString());
            const int savedFilter=xmlFilter->findData(searchConfig.value(group+QStringLiteral("xml_filter"),QStringLiteral("hide_defined")));
            xmlFilter->setCurrentIndex(savedFilter>=0?savedFilter:int(DescriptorXmlFilter::HideDefined));
        }
        auto visible=[form](QWidget *field,bool show){field->setVisible(show);if(auto *label=form->labelForField(field))label->setVisible(show);};
        for(QWidget *field:{static_cast<QWidget*>(columns),static_cast<QWidget*>(rows),static_cast<QWidget*>(searchStart)})visible(field,!smart);
        for(auto *field:{smartStart,smartEnd,pointerFloor})visible(field,smart);
        visible(xmlFilter,smart);
        info->setText(denso?tr("Find contiguous Denso SH705x descriptor records. 32-bit big-endian pointers, float32 axes, data type marker and linear conversion. Scan bounds are independent of Hitachi; results use the same XML matching, preview and export. Results remain unverified."):smart?tr("Find contiguous SH7254R descriptor records (four known layouts, 32-bit big-endian pointers to base-zero ROM offsets, at least two records per cluster). Dimensions are discovered automatically. The directory window intersects the selected search range; pointers may refer outside that window. Results are unique referenced maps sorted by their data addresses; descriptor addresses are provenance only. Maps are compared with the loaded XML for the selected ROM after clustering. Storage and endian below are initial preview assumptions for unmatched candidates, not detected types. Results remain unverified."):
            tr("Guided search: ascending contiguous X axis, optional ascending Y axis, then nonconstant row-major data. Results are unverified candidates, not identified calibration maps. The search starts at the specified hexadecimal address and returns up to 200 candidates per page."));
    };
    connect(mode,QOverload<int>::of(&QComboBox::currentIndexChanged),&settings,updateMode);updateMode(mode->currentIndex());
    // Validate without closing the settings window, so a mistyped range can be corrected.
    auto *buttons=dialogButtons(settings,layout);
    disconnect(buttons,&QDialogButtonBox::accepted,&settings,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::accepted,&settings,[&]{
        if(range->currentIndex()<0||revision!=differenceRevision){settings.reject();return;}
        const int target=range->currentData().toInt(),side=target/2;
        const bool selectedRange=target%2!=0;
        if(!opened[side]||(selectedRange&&views[side]->selectionLength()<=0)){settings.reject();return;}
        const Offset lower=selectedRange?views[side]->selectionBegin():0;
        const Offset upper=selectedRange?lower+views[side]->selectionLength():views[side]->dataSize();
        if(mode->currentIndex()!=0){
            bool a=false,b=false,c=false;
            const Offset from=smartStart->text().trimmed().toLongLong(&a,16),to=smartEnd->text().trimmed().toLongLong(&b,16),floor=pointerFloor->text().trimmed().toLongLong(&c,16);
            const Offset begin=std::max(lower,from),end=std::min(upper,to);
            if(!a||!b||!c||from<0||to<=from||floor<0||floor>=views[side]->dataSize()||end<=begin||end-begin>descriptorMaxWindow||end-begin<12){
                QMessageBox::warning(&settings,tr("Smart search"),tr("Enter valid hexadecimal directory bounds and pointer floor. The effective range must contain at least 12 bytes and at most 8 MiB; pointers must start inside the ROM."));return;
            }
        }else{
            bool ok=false;const Offset from=searchStart->text().trimmed().toLongLong(&ok,16);
            if(!ok||from<lower||from>=upper||upper-from>8*1024*1024){QMessageBox::warning(&settings,tr("Find Table Candidates"),tr("Enter an in-range hexadecimal start address and select a range of at most 8 MiB."));return;}
        }
        settings.accept();
    });
    if(settings.exec()!=QDialog::Accepted||range->currentIndex()<0||revision!=differenceRevision)return;
    const int target=range->currentData().toInt(),side=target/2;
    const bool selectedRange=target%2!=0,smart=mode->currentIndex()!=0,denso=mode->currentIndex()==2;
    if(!opened[side]||(selectedRange&&views[side]->selectionLength()<=0))return;
    auto *view=views[side];
    const int typeIndex=storage->currentIndex(),xPoints=columns->value(),yPoints=rows->value();
    const auto type=rawTypes[typeIndex];const bool little=endian->currentIndex()==1;
    const Offset lower=selectedRange?view->selectionBegin():0;
    const Offset upper=selectedRange?lower+view->selectionLength():view->dataSize();
    bool ok=false,endOk=true,floorOk=true;
    const Offset configuredStart=(smart?smartStart:searchStart)->text().trimmed().toLongLong(&ok,16);
    const Offset configuredEnd=smart?smartEnd->text().trimmed().toLongLong(&endOk,16):upper;
    const Offset floor=smart?pointerFloor->text().trimmed().toLongLong(&floorOk,16):0;
    const Offset start=smart?std::max(lower,configuredStart):configuredStart;
    const Offset limit=std::min(upper,configuredEnd);
    // Programmatic acceptance (e.g. tests) cannot bypass the actual range guards.
    if(!ok||!endOk||!floorOk||configuredStart<0||configuredEnd<=configuredStart||floor<0||floor>=view->dataSize()||start<lower||start>=limit||limit>view->dataSize()||limit-start>descriptorMaxWindow||(smart&&limit-start<12)){
        QMessageBox::warning(this,tr("Find Table Candidates"),tr("Invalid search bounds or pointer floor."));return;
    }
    const auto bytes=view->dataAt(start,limit-start);
    if(bytes.size()!=limit-start){QMessageBox::warning(this,tr("Find Table Candidates"),tr("Incomplete ROM read."));return;}
    auto descriptorResults=std::make_shared<DescriptorSearch>();
    auto descriptorMaps=std::make_shared<std::vector<DescriptorMap>>();
    auto xmlMatches=std::make_shared<std::vector<DescriptorXmlMatch>>();
    auto visibleMaps=std::make_shared<std::vector<std::size_t>>();
    std::array<std::size_t,4> xmlCounts{};
    bool xmlAvailable=false;
    if(smart){
        *descriptorResults=denso?findDensoDescriptorClusters(reinterpret_cast<const unsigned char*>(bytes.constData()),bytes.size(),start,view->dataSize(),floor):findDescriptorClusters(reinterpret_cast<const unsigned char*>(bytes.constData()),bytes.size(),start,view->dataSize(),floor);
        *descriptorMaps=collectDescriptorMaps(*descriptorResults);
        // Match only the already resolved, identity-checked definitions for
        // the scanned side. Inherited maps and normalized RomRaider curves
        // are included; do not reparse XML or consult the comparison peer.
        const auto &definition=defs[side];
        xmlAvailable=!invalidGeometry[side]&&!identityInvalid[side]&&!definition.maps.isEmpty()&&
            (definition.idBytes.isEmpty()||view->dataAt(definition.idAddress,definition.idBytes.size())==definition.idBytes);
        DescriptorXmlIndex xmlIndex;
        if(xmlAvailable){
            for(int i=0;i<definition.maps.size();++i){
                const auto &m=definition.maps.at(i);
                xmlIndex.add(i,m.data.bytes,m.x.bytes,m.y.bytes,m.columns,m.rows,m.data.xmlAddress,m.y.declared||m.y.valid(),
                    descriptorXmlType(m.data.storage.toStdString(),m.data.endian.toStdString()),
                    descriptorXmlType(m.x.storage.toStdString(),m.x.endian.toStdString())==DescriptorStorage::Float32&&
                        (m.rows==1||descriptorXmlType(m.y.storage.toStdString(),m.y.endian.toStdString())==DescriptorStorage::Float32));
            }
        }
        xmlIndex.finish();
        const auto filter=static_cast<DescriptorXmlFilter>(xmlFilter->currentIndex());
        xmlMatches->reserve(descriptorMaps->size());
        for(std::size_t i=0;i<descriptorMaps->size();++i){
            const auto &map=(*descriptorMaps)[i];
            const auto typed=descriptorTypedMetadata(*descriptorResults,map);
            auto match=typed?xmlIndex.find(map,descriptorStorageWidth((*typed).storage),4,(*typed).storage):xmlIndex.find(map);
            if(denso&&!typed&&match.status==DescriptorXmlStatus::Defined)match.status=DescriptorXmlStatus::Partial;
            ++xmlCounts[std::size_t(match.status)];
            if(descriptorXmlVisible(match.status,filter))visibleMaps->push_back(i);
            xmlMatches->push_back(std::move(match));
        }
        // Save user-entered bounds, not bounds clipped to the current ROM or selection.
        if(searchConfig.status()==QSettings::NoError&&QDir().mkpath(QFileInfo(configPath).absolutePath())){
            searchConfig.beginGroup(denso?QStringLiteral("DensoSearch"):QStringLiteral("SmartSearch"));
            searchConfig.setValue(QStringLiteral("scan_start"),addressText(configuredStart));
            searchConfig.setValue(QStringLiteral("scan_end"),addressText(configuredEnd));
            searchConfig.setValue(QStringLiteral("pointer_floor"),addressText(floor));
            searchConfig.setValue(QStringLiteral("xml_filter"),xmlFilter->currentData());searchConfig.endGroup();searchConfig.sync();
            if(searchConfig.status()!=QSettings::NoError)QMessageBox::warning(this,tr("Smart search"),tr("Could not save the table inspector configuration."));
        }else QMessageBox::warning(this,tr("Smart search"),tr("Could not access the table inspector configuration. Search settings were not saved."));
    }
    // A configuration warning can run a nested event loop. Do not retain
    // map indices from a definition that changed while the warning was open.
    if(revision!=differenceRevision||!opened[side])return;
    // Replace the previous session only after a new search has been accepted.
    clearTableSearchSession();
    auto *dialog=new QDialog(this,Qt::Tool);candidateResults=dialog;dialog->setObjectName("tableCandidateResults");
    candidateSide=side;candidateRevision=searchImageRevisions[side];candidateUsesDefinitions=smart;
    dialog->setAttribute(Qt::WA_DeleteOnClose,false);dialog->setModal(false);
    dialog->setWindowTitle(tr("Unverified table candidates — %1").arg(QFileInfo(paths[side]).fileName()));dialog->resize(1360,760);
    auto *body=new QVBoxLayout(dialog);
    auto *note=new QLabel;note->setObjectName("tableCandidateStatus");note->setWordWrap(true);body->addWidget(note);
    auto *pageBar=new QHBoxLayout;body->addLayout(pageBar);
    auto *nextPage=new QPushButton(tr("Next page"));nextPage->setObjectName("tableCandidateNext");pageBar->addWidget(nextPage);
    auto *showTable=new QPushButton(tr("Show Table"));showTable->setObjectName("candidateShowTable");showTable->setEnabled(false);pageBar->addWidget(showTable);
    auto *exportAll=new QPushButton(tr("Export All XML..."));exportAll->setObjectName("candidateExportAllXml");
    exportAll->setToolTip(tr("Export every result page using the discovery defaults. To export temporary edits, use the individual table XML export."));pageBar->addWidget(exportAll);pageBar->addStretch();
    auto *previewSplit=new QSplitter(Qt::Horizontal);previewSplit->setObjectName("candidatePreviewSplit");previewSplit->setChildrenCollapsible(false);body->addWidget(previewSplit,1);
    auto *splitter=new QSplitter(Qt::Vertical);previewSplit->addWidget(splitter);
    auto *result=new QTableWidget(0,smart?10:4,dialog);result->setObjectName("tableCandidateList");
    QStringList candidateHeaders={tr("X axis"),tr("Y axis"),tr("Data"),tr("Shape")};
    if(smart){candidateHeaders[2]=tr("Data (map)");candidateHeaders<<tr("Descriptor(s)")<<tr("Layout")<<tr("Cluster")<<tr("Alternates")<<tr("Status")<<tr("XML Name");}
    configureResults(*result,candidateHeaders);
    if(smart){
        auto *header=result->horizontalHeader();
        header->setStretchLastSection(false);
        header->setSectionResizeMode(9,QHeaderView::Interactive);header->resizeSection(9,180);
        // The data target is the primary address. Preserve logical column
        // indices shared with Guided search; descriptor metadata comes last.
        header->moveSection(header->visualIndex(2),0);
        header->moveSection(header->visualIndex(8),4);header->moveSection(header->visualIndex(9),5);
    }
    splitter->addWidget(result);
    auto *details=new QWidget;auto *detailLayout=new QVBoxLayout(details);detailLayout->setContentsMargins(0,0,0,0);
    auto *geometry=new QGridLayout;detailLayout->addLayout(geometry);
    auto *name=new QLineEdit(tr("Research table"));name->setObjectName("candidateName");name->setMaxLength(256);
    auto *category=new QLineEdit(QStringLiteral("Research"));category->setObjectName("candidateCategory");category->setMaxLength(256);
    auto *nx=new QSpinBox;nx->setObjectName("candidateXCount");nx->setRange(2,smart?descriptorMaxPoints:128);nx->setValue(xPoints);
    auto *ny=new QSpinBox;ny->setObjectName("candidateYCount");ny->setRange(1,smart?descriptorMaxPoints:128);ny->setValue(yPoints);
    geometry->addWidget(new QLabel(tr("Name")),0,0);geometry->addWidget(name,0,1,1,3);
    geometry->addWidget(new QLabel(tr("Category")),1,0);geometry->addWidget(category,1,1,1,3);
    geometry->addWidget(new QLabel(tr("X points")),2,0);geometry->addWidget(nx,2,1);
    geometry->addWidget(new QLabel(tr("Y points")),2,2);geometry->addWidget(ny,2,3);
    struct Fields {QLineEdit *address;QComboBox *storage,*endian;QLineEdit *forward,*inverse,*units;};
    std::array<Fields,3> fields;
    const QStringList labels={tr("Series"),tr("Address (HEX)"),tr("Storage"),tr("Endian"),tr("toexpr"),tr("frexpr"),tr("Units")};
    for(int i=0;i<labels.size();++i)geometry->addWidget(new QLabel(labels.at(i)),3+i,0);
    for(int i=0;i<3;++i){
        auto &f=fields[std::size_t(i)];const QString prefix=i==0?QStringLiteral("candidateData"):i==1?QStringLiteral("candidateX"):QStringLiteral("candidateY");
        f.address=new QLineEdit;f.address->setObjectName(prefix+QStringLiteral("Address"));f.address->setMaxLength(18);
        f.storage=new QComboBox;f.storage->setObjectName(prefix+QStringLiteral("Storage"));addRawTypes(f.storage);f.storage->setCurrentIndex(typeIndex);
        f.endian=new QComboBox;f.endian->setObjectName(prefix+QStringLiteral("Endian"));f.endian->addItems({tr("Big endian"),tr("Little endian")});f.endian->setCurrentIndex(little?1:0);
        f.forward=new QLineEdit(QStringLiteral("x"));f.forward->setObjectName(prefix+QStringLiteral("Forward"));f.forward->setMaxLength(256);
        f.inverse=new QLineEdit(QStringLiteral("x"));f.inverse->setObjectName(prefix+QStringLiteral("Inverse"));f.inverse->setMaxLength(256);
        f.units=new QLineEdit(QStringLiteral("raw"));f.units->setObjectName(prefix+QStringLiteral("Units"));f.units->setMaxLength(64);
        const int column=i+1;geometry->setColumnStretch(column,1);
        geometry->addWidget(new QLabel(roleName(i)),3,column);geometry->addWidget(f.address,4,column);geometry->addWidget(f.storage,5,column);geometry->addWidget(f.endian,6,column);
        geometry->addWidget(f.forward,7,column);geometry->addWidget(f.inverse,8,column);geometry->addWidget(f.units,9,column);
    }
    auto *xmlDetails=new QLabel;xmlDetails->setObjectName("candidateXmlDetails");xmlDetails->setTextFormat(Qt::PlainText);xmlDetails->setWordWrap(true);xmlDetails->setVisible(smart);detailLayout->addWidget(xmlDetails);
    auto *explain=new QLabel(tr("Adjust addresses, sizes and formulas independently. Formulas use x and + - * / ( ). Preview is read-only. Export requires a valid inverse that reproduces every previewed raw value; this does not prove the table's purpose or the formula for other values."));
    explain->setWordWrap(true);detailLayout->addWidget(explain);
    auto *actions=new QHBoxLayout;detailLayout->addLayout(actions);
    auto *refreshPreview=new QPushButton(tr("Preview / go to data"));refreshPreview->setObjectName("candidatePreviewButton");actions->addWidget(refreshPreview);
    auto *exportXml=new QPushButton(tr("Export EcuFlash XML..."));exportXml->setObjectName("candidateExportXml");actions->addWidget(exportXml);actions->addStretch();
    auto *previewStatus=new QLabel;previewStatus->setWordWrap(true);previewStatus->setObjectName("candidatePreviewStatus");detailLayout->addWidget(previewStatus);
    auto *preview=new QTableWidget;preview->setObjectName("candidatePreview");preview->setEditTriggers(QAbstractItemView::NoEditTriggers);
    preview->setWordWrap(false);preview->setTextElideMode(Qt::ElideRight);
    auto *previewHeader=preview->horizontalHeader();
    previewHeader->setSectionResizeMode(QHeaderView::Interactive);previewHeader->setStretchLastSection(false);
    const QFontMetrics previewMetrics(previewHeader->font());
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
    previewHeader->setDefaultSectionSize(previewMetrics.horizontalAdvance(QStringLiteral("00000"))+12);
#else
    previewHeader->setDefaultSectionSize(previewMetrics.width(QStringLiteral("00000"))+12);
#endif
    previewHeader->setMinimumSectionSize(16);
    auto *detailsScroll=WindowFit::scrollable(details);splitter->addWidget(detailsScroll);splitter->setStretchFactor(0,1);splitter->setStretchFactor(1,2);
    previewSplit->addWidget(preview);previewSplit->setStretchFactor(0,1);previewSplit->setStretchFactor(1,1);previewSplit->setSizes({450,850});
    auto setPreviewVisible=[preview,showTable](bool visible){
        preview->setVisible(visible);showTable->setText(visible?RomInspector::tr("Close table"):RomInspector::tr("Show Table"));
    };
    setPreviewVisible(false);
    // Remove data and axis labels without resetting the horizontal section sizes.
    auto clearPreview=[preview]{
        preview->setRowCount(0);
        for(int c=0;c<preview->columnCount();++c)delete preview->takeHorizontalHeaderItem(c);
    };
    auto selectedRow=std::make_shared<int>(-1);
    auto pageShapes=std::make_shared<std::vector<std::pair<int,int>>>();
    auto *close=new QDialogButtonBox(QDialogButtonBox::Close,dialog);body->addWidget(close);
    connect(close,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
    connect(dialog,&QDialog::finished,this,[this,dialog,side](int){
        if(candidateResults.data()==dialog)views[side]->setResearchAddress(-1);
    });
    const QPointer<QDialog> dialogGuard(dialog);
    auto valid=[this,dialogGuard,result,note,side,nextPage,exportXml,refreshPreview,showTable,setPreviewVisible,clearPreview]{
        // A nested file dialog may outlive a retired result window. Do not
        // access the old widgets after the session has been replaced.
        if(!dialogGuard||candidateResults.data()!=dialogGuard.data()||candidateSide!=side)return false;
        if(tableSearchCurrent())return true;
        note->setText(tr("ROM or XML definitions changed. Search again to navigate safely."));result->setEnabled(false);nextPage->setEnabled(false);
        exportXml->setEnabled(false);refreshPreview->setEnabled(false);showTable->setEnabled(false);clearPreview();setPreviewVisible(false);return false;
    };
    connect(this,&RomInspector::editorStateChanged,dialog,[valid,exportAll]{if(!valid())exportAll->setEnabled(false);});
    // A snapshot of the chosen range is used only for discovery. Preview reads
    // validated live spans from the same unmodified source ROM.
    struct SeriesSpec {Offset address=0,count=0;int storage=0;bool little=false;QString forward,inverse,units;CandidatePreview decoded;};
    using Specs=std::array<SeriesSpec,3>;
    auto readSpecs=[this,view,fields,nx,ny,previewStatus,valid](Specs &specs){
        if(!valid())return false;
        const Offset counts[]={Offset(nx->value())*ny->value(),nx->value(),ny->value()>1?ny->value():0};
        for(int i=0;i<3;++i){
            auto &spec=specs[std::size_t(i)];const auto &f=fields[std::size_t(i)];spec.count=counts[i];
            if(!spec.count)continue;
            bool parsed=false;spec.address=f.address->text().trimmed().toLongLong(&parsed,16);spec.storage=f.storage->currentIndex();
            const auto &raw=rawTypes[spec.storage];spec.little=f.endian->currentIndex()==1;
            spec.forward=f.forward->text().trimmed();spec.inverse=f.inverse->text().trimmed();spec.units=f.units->text().trimmed();
            if(!parsed||!rom_inspector::span(spec.address,raw.width,1,1,spec.count,view->dataSize())){
                previewStatus->setText(tr("%1: address or dimensions outside ROM.").arg(roleName(i)));return false;
            }
            const auto data=view->dataAt(spec.address,spec.count*raw.width);
            if(data.size()!=spec.count*raw.width){previewStatus->setText(tr("Incomplete %1 read.").arg(roleName(i)));return false;}
            spec.decoded=previewCandidateSeries(reinterpret_cast<const unsigned char*>(data.constData()),data.size(),0,spec.count,raw.width,spec.little,raw.sign,raw.floating,spec.forward.toStdString(),spec.inverse.toStdString());
            if(spec.decoded.error!=CandidatePreviewError::None){previewStatus->setText(tr("%1: invalid stored value or forward formula.").arg(roleName(i)));return false;}
        }
        return true;
    };
    auto gotoData=[this,side,valid](Offset address){
        if(valid())gotoCandidateAddress(side,address);
    };
    auto renderPreview=[this,readSpecs,preview,previewStatus,nx,ny,exportXml,gotoData,clearPreview](bool navigate){
        exportXml->setEnabled(false);clearPreview();
        Specs specs;if(!readSpecs(specs))return;
        const int x=nx->value(),y=ny->value();bool reversible=true;
        for(const auto &spec:specs)if(spec.count&&!spec.decoded.reversible)reversible=false;
        preview->setRowCount(y);preview->setColumnCount(x);
        QStringList xs,ys;
        for(double value:specs[1].decoded.values)xs<<QString::number(value,'g',10);
        if(y>1)for(double value:specs[2].decoded.values)ys<<QString::number(value,'g',10);else ys<<QStringLiteral("Data");
        preview->setHorizontalHeaderLabels(xs);preview->setVerticalHeaderLabels(ys);
        for(int c=0;c<x;++c)preview->horizontalHeaderItem(c)->setToolTip(xs.at(c));
        for(int r=0;r<y;++r)preview->verticalHeaderItem(r)->setToolTip(ys.at(r));
        for(int r=0;r<y;++r)for(int c=0;c<x;++c){
            const double value=specs[0].decoded.values[std::size_t(r*x+c)];
            const auto text=QString::number(value,'g',10);auto *item=new QTableWidgetItem(text);
            item->setToolTip(text);item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);preview->setItem(r,c,item);
        }
        previewStatus->setText(reversible?tr("Preview: %1 × %2. All present values round-trip; candidate remains unverified.").arg(x).arg(y):tr("Preview available. XML export blocked: a missing or incorrect inverse formula does not reproduce the stored bytes."));
        exportXml->setEnabled(reversible);
        if(navigate)gotoData(specs[0].address);
    };
    connect(refreshPreview,&QPushButton::clicked,dialog,[valid,showTable,setPreviewVisible,renderPreview]{
        if(!valid())return;
        showTable->setEnabled(true);setPreviewVisible(true);renderPreview(true);
    });
    connect(showTable,&QPushButton::clicked,dialog,[valid,preview,setPreviewVisible,renderPreview]{
        if(!valid())return;
        if(!preview->isHidden()){setPreviewVisible(false);return;}
        setPreviewVisible(true);renderPreview(true);
    });
    // Changes to preview parameters are not ROM edits. Require a fresh preview
    // before export, rather than silently exporting the previous geometry.
    auto invalidatePreview=[clearPreview,previewStatus,exportXml]{clearPreview();exportXml->setEnabled(false);previewStatus->setText(RomInspector::tr("Parameters changed. Use Preview / go to data to inspect the adjusted table."));};
    for(const auto &f:fields){
        for(auto *line:{f.address,f.forward,f.inverse,f.units})connect(line,&QLineEdit::textChanged,dialog,[invalidatePreview]{invalidatePreview();});
        for(auto *combo:{f.storage,f.endian})connect(combo,QOverload<int>::of(&QComboBox::currentIndexChanged),dialog,[invalidatePreview](int){invalidatePreview();});
    }
    connect(nx,QOverload<int>::of(&QSpinBox::valueChanged),dialog,[invalidatePreview](int){invalidatePreview();});
    connect(ny,QOverload<int>::of(&QSpinBox::valueChanged),dialog,[fields,invalidatePreview](int count){const auto &f=fields[2];for(QWidget *w:{static_cast<QWidget*>(f.address),static_cast<QWidget*>(f.storage),static_cast<QWidget*>(f.endian),static_cast<QWidget*>(f.forward),static_cast<QWidget*>(f.inverse),static_cast<QWidget*>(f.units)})w->setEnabled(count>1);invalidatePreview();});
    // A different Smart candidate gets its own parameters. Never carry the
    // previous known table's scaling into an unrelated unknown candidate.
    auto resetSmartFields=[=]{
        name->setText(tr("Research table"));category->setText(QStringLiteral("Research"));xmlDetails->clear();
        for(const auto &f:fields){
            f.storage->setCurrentIndex(typeIndex);f.endian->setCurrentIndex(little?1:0);
            f.forward->setText(QStringLiteral("x"));f.inverse->setText(QStringLiteral("x"));f.units->setText(QStringLiteral("raw"));
        }
    };
    auto applySmartSelection=[this,side,result,fields,name,category,resetSmartFields,xmlDetails,xmlAvailable,descriptorMaps,descriptorResults,xmlMatches,typeIndex,little,denso](int row){
        resetSmartFields();
        const auto *item=result->item(row,2);if(!item)return;
        const auto index=std::size_t(item->data(Qt::UserRole+1).toULongLong());if(index>=descriptorMaps->size())return;
        const auto &map=(*descriptorMaps)[index];const auto &match=(*xmlMatches)[index];
        const auto t=makeResearchTable(map,*descriptorResults,match,defs[side],typeIndex,little,denso);
        name->setText(QString::fromStdString(t.name));category->setText(QString::fromStdString(t.category));
        for(int i=0;i<(map.rows>1?3:2);++i){
            const auto &s=t.series[std::size_t(i)];const auto &f=fields[std::size_t(i)];
            const auto index=f.storage->findText(QString::fromStdString(s.storage));if(index>=0)f.storage->setCurrentIndex(index);
            f.endian->setCurrentIndex(s.endian=="little"?1:0);
            f.forward->setText(QString::fromStdString(s.forward));f.inverse->setText(QString::fromStdString(s.inverse));f.units->setText(QString::fromStdString(s.unit));
        }
        QString note=xmlAvailable?descriptorXmlStatusExplanation(match.status):tr("No usable XML definitions for this ROM. Unknown means not assessed against XML.");
        if(denso)note+=tr(" Denso descriptor type/conversion is used when available; XML scaling takes precedence for a unique supported match.");
        if(!t.issue.empty())note+=QStringLiteral(" ")+QString::fromStdString(t.issue);
        xmlDetails->setText(note);
    };
    // Navigation follows the selected candidate, not whichever ROM has focus.
    // Selecting a row never reopens a hidden preview; activation/double-click does.
    auto navigate=[this,result,side,valid,fields,nx,ny,pageShapes,smart,renderPreview,gotoData,selectedRow,showTable,refreshPreview,preview,setPreviewVisible,invalidatePreview,applySmartSelection](int row,int /*column*/,bool open){
        if(!valid())return;
        auto *item=result->item(row,2);if(!item||!result->item(row,0)||!result->item(row,1)||row<0||std::size_t(row)>=pageShapes->size())return;
        const auto address=item->data(Qt::UserRole).toLongLong();if(address<0||address>=views[side]->dataSize())return;
        if(*selectedRow!=row){
            *selectedRow=row;invalidatePreview();const auto &shape=(*pageShapes)[std::size_t(row)];nx->setValue(shape.first);ny->setValue(shape.second);
            fields[0].address->setText(addressText(address));fields[1].address->setText(result->item(row,0)->text());
            fields[2].address->setText(shape.second>1?result->item(row,1)->text():QString());
            if(smart)applySmartSelection(row);
        }
        showTable->setEnabled(true);refreshPreview->setEnabled(true);
        if(open)setPreviewVisible(true);
        // A row always represents the referenced table. Never navigate to
        // the descriptor's pointer cells, even when its provenance column
        // receives the click. Double-click / Show Table read target bytes.
        if(!preview->isHidden()){
            // Avoid rebuilding a valid preview on duplicate click/activation signals.
            if(preview->rowCount()==0)renderPreview(false);
            // Even a failed speculative decode must not prevent navigation
            // to the referenced table. Respect a valid manually edited address.
            bool ok=false;const auto data=fields[0].address->text().trimmed().toLongLong(&ok,16);
            gotoData(ok&&data>=0&&data<views[side]->dataSize()?data:address);
        }else gotoData(address);
    };
    // Explicit double-click/Enter instead of cellActivated: some desktop
    // styles activate items on a single click, which would reopen the panel.
    connect(result,&QTableWidget::cellDoubleClicked,dialog,[navigate](int row,int column){navigate(row,column,true);});
    for(const auto key:{Qt::Key_Return,Qt::Key_Enter}){
        auto *activate=new QShortcut(QKeySequence(key),result);activate->setContext(Qt::WidgetWithChildrenShortcut);activate->setAutoRepeat(false);
        connect(activate,&QShortcut::activated,dialog,[result,navigate]{navigate(result->currentRow(),result->currentColumn(),true);});
    }
    connect(result,&QTableWidget::cellClicked,dialog,[navigate](int row,int column){navigate(row,column,false);});
    connect(result,&QTableWidget::currentCellChanged,dialog,[navigate](int row,int column,int previousRow,int){if(row>=0&&row!=previousRow)navigate(row,column,false);});
    // Guided pages resume at the next tested X start; smart pages index
    // the immutable, deduplicated map targets from complete clusters (no page-boundary split).
    auto resume=std::make_shared<Offset>(0);
    auto page=[this,view,valid,bytes,start,limit,type,little,xPoints,yPoints,smart,descriptorResults,descriptorMaps,xmlMatches,visibleMaps,xmlCounts,xmlAvailable,denso,side,result,note,nextPage,resume,previewStatus,exportXml,selectedRow,pageShapes,showTable,setPreviewVisible,clearPreview,resetSmartFields,fields,nx,ny]{
        if(!valid()||*resume<0)return;
        const Offset base=*resume;
        candidateLastAddress=-1;view->setResearchAddress(-1);
        const QSignalBlocker block(result);result->clearContents();result->setCurrentCell(-1,-1);result->clearSelection();pageShapes->clear();
        auto append=[&](int i,Offset x,Offset y,Offset data,int cols,int rows,QStringList extra=QStringList()){
            QStringList cells={addressText(x),y<0?QStringLiteral("—"):addressText(y),addressText(data),tr("%1 × %2").arg(cols).arg(rows)};
            cells.append(extra);addResultRow(*result,i,cells);pageShapes->push_back({cols,rows});
            result->item(i,2)->setData(Qt::UserRole,QVariant::fromValue<qlonglong>(data));
            result->item(i,2)->setForeground(QColor(177,91,222));
        };
        if(smart){
            const auto &found=*descriptorResults;
            const auto total=static_cast<Offset>(visibleMaps->size());
            const Offset end=std::min(base+200,total);
            result->setRowCount(int(end-base));
            for(Offset pos=base;pos<end;++pos){
                const auto index=(*visibleMaps)[std::size_t(pos)];
                const auto &map=(*descriptorMaps)[index];const auto &match=(*xmlMatches)[index];
                const auto &first=found.rows[map.references.front()];
                QStringList layouts,clusters,sources,alternates,names;
                unsigned alternateMask=0;
                for(const auto ref:map.references){
                    const auto &row=found.rows[ref];
                    const auto layout=QString::fromLatin1(descriptorLayoutName(row.candidate.layout));
                    const auto cluster=QString::number(qulonglong(row.cluster+1));
                    if(!layouts.contains(layout))layouts<<layout;
                    if(!clusters.contains(cluster))clusters<<cluster;
                    sources<<tr("%1 — %2, cluster %3").arg(addressText(row.candidate.address),layout,cluster);
                    alternateMask|=row.alternates;
                }
                for(unsigned j=0;j<6;++j)if(alternateMask&(1u<<j))alternates<<QString::fromLatin1(descriptorLayoutName(static_cast<DescriptorLayout>(j)));
                for(int definition:match.maps)names<<defs[side].maps.at(definition).name;
                const int i=int(pos-base);
                const auto source=addressText(first.candidate.address)+(map.references.size()>1?tr(" (+%1)").arg(qulonglong(map.references.size()-1)):QString());
                append(i,map.x,map.y,map.data,map.columns,map.rows,{source,layouts.join(QStringLiteral(" | ")),clusters.join(QStringLiteral(" | ")),alternates.isEmpty()?QStringLiteral("—"):alternates.join(QStringLiteral(" | ")),descriptorXmlStatusText(match.status),names.isEmpty()?QStringLiteral("—"):names.join(QStringLiteral(" | "))});
                result->item(i,2)->setData(Qt::UserRole+1,QVariant::fromValue<qulonglong>(index));
                result->item(i,2)->setToolTip(tr("Referenced table data at %1. Select to navigate; double-click to preview.").arg(addressText(map.data)));
                result->item(i,4)->setToolTip(tr("Source descriptor records (not table data):\n%1").arg(sources.join(QStringLiteral("\n"))));
                auto *status=result->item(i,8);
                status->setData(Qt::UserRole,int(match.status));status->setData(Qt::UserRole+1,match.uniqueDefinedMap());
                status->setToolTip(xmlAvailable?descriptorXmlStatusExplanation(match.status):tr("No usable XML definitions for this ROM; not assessed against XML."));
                result->item(i,9)->setToolTip(names.join(QStringLiteral("\n")));
            }
            *resume=end<total?end:-1;
            note->setText(tr("Smart search: %1 clusters / %2 descriptors / %3 unique referenced maps; %4 standalone chains excluded; %5 structural interpretations. Directory %6–%7 (exclusive). Showing %8–%9 of %10 filtered maps. XML: %11 defined, %12 partial, %13 overlap, %14 unknown. %15")
                .arg(qulonglong(found.clusters)).arg(qulonglong(found.rows.size())).arg(qulonglong(descriptorMaps->size())).arg(qulonglong(found.standalone)).arg(qulonglong(found.candidates)).arg(addressText(start)).arg(addressText(limit)).arg(total?base+1:0).arg(end).arg(total)
                .arg(qulonglong(xmlCounts[0])).arg(qulonglong(xmlCounts[1])).arg(qulonglong(xmlCounts[2])).arg(qulonglong(xmlCounts[3]))
                .arg(xmlAvailable?tr("Select a map to navigate to its data target; double-click to preview. XML geometry matches do not independently verify types or scaling."):(denso?tr("No usable XML definitions for this ROM: Unknown means not assessed against XML. Denso descriptor type and conversion are used where unambiguous."):tr("No usable XML definitions for this ROM: Unknown means not assessed against XML. Storage and endian are assumptions."))));
            resetSmartFields();for(const auto &f:fields)f.address->clear();nx->setValue(xPoints);ny->setValue(yPoints);
        }else{
            if(base>=bytes.size())return;
            const auto found=findCandidateTables(reinterpret_cast<const unsigned char*>(bytes.constData()+base),bytes.size()-base,type.width,little,type.sign,type.floating,xPoints,yPoints);
            result->setRowCount(int(found.candidates.size()));
            for(int i=0;i<int(found.candidates.size());++i){
                const auto &c=found.candidates[std::size_t(i)];
                append(i,start+base+c.x,c.y<0?-1:start+base+c.y,start+base+c.data,xPoints,yPoints);
            }
            *resume=found.nextStart<0?-1:base+found.nextStart;
            const auto end=*resume>=0?start+*resume:limit;
            note->setText(tr("%1 candidates. Searched from %2 to %3 (exclusive). %4 Select a row to navigate; Show Table or double-click to preview. No map identity or scaling has been verified.")
                .arg(found.candidates.size()).arg(addressText(start+base),addressText(end),*resume>=0?tr("More results: next start %1.").arg(addressText(start+*resume)):tr("End of range.")));
        }
        nextPage->setEnabled(*resume>=0);
        clearPreview();exportXml->setEnabled(false);previewStatus->clear();
        *selectedRow=-1;showTable->setEnabled(false);setPreviewVisible(false);
    };
    connect(nextPage,&QPushButton::clicked,dialog,page);
    // Bulk export always uses the discovery defaults (not transient edits to
    // the currently displayed candidate). Smart results already contain every
    // cluster; Guided is enumerated from the original range across all pages.
    exportAll->setEnabled(!smart||!descriptorMaps->empty());
    connect(exportAll,&QPushButton::clicked,dialog,[this,dialog,valid,view,side,smart,denso,descriptorMaps,descriptorResults,xmlMatches,visibleMaps,xmlAvailable,bytes,start,limit,type,typeIndex,little,xPoints,yPoints,previewStatus]{
        if(!valid())return;
        bool filtered=false;
        if(smart&&visibleMaps->size()!=descriptorMaps->size()){
            QMessageBox scope(QMessageBox::Question,tr("Export All XML"),
                tr("Export all %1 discovered maps, including hidden XML matches, or only the %2 maps matching the current XML filter? The export includes every page and uses discovery defaults, not temporary edits to the selected table.")
                    .arg(qulonglong(descriptorMaps->size())).arg(qulonglong(visibleMaps->size())),QMessageBox::NoButton,dialog);
            auto *all=scope.addButton(tr("All found maps"),QMessageBox::AcceptRole);
            auto *current=scope.addButton(tr("Current XML filter"),QMessageBox::ActionRole);
            scope.addButton(QMessageBox::Cancel);scope.setDefaultButton(all);scope.exec();
            if(!valid()||(scope.clickedButton()!=all&&scope.clickedButton()!=current))return;
            filtered=scope.clickedButton()==current;
        }
        const auto stem=QFileInfo(paths[side]).completeBaseName();
        const auto path=QFileDialog::getSaveFileName(dialog,tr("Save all unverified table candidates (new XML file)"),
            QDir(initialDirectory(side)).filePath((stem.isEmpty()?QStringLiteral("ROM"):stem)+QStringLiteral("_TableInspector_UNVERIFIED.xml")),
            tr("XML files (*.xml)"),nullptr,QFileDialog::DontConfirmOverwrite);
        if(path.isEmpty()||!valid())return;
        if(!path.endsWith(QStringLiteral(".xml"),Qt::CaseInsensitive)||QFileInfo::exists(path)){
            previewStatus->setText(tr("Choose a new .xml file; existing files are not overwritten by bulk export."));return;
        }
        QSaveFile file(path);if(!file.open(QIODevice::WriteOnly)){previewStatus->setText(file.errorString());return;}
        const auto imageSize=view->dataSize();const auto &definition=defs[side];
        const auto imageHash=QCryptographicHash::hash(view->data(),QCryptographicHash::Sha256).toHex();
        QXmlStreamWriter xml(&file);xml.setAutoFormatting(true);xml.writeStartDocument();xml.writeStartElement(QStringLiteral("rom"));
        // Identity comes only from a loaded definition whose bytes still
        // match the source image. Never derive it from a filename.
        if(!definition.id.isEmpty()&&definition.idAddress>=0&&!definition.idBytes.isEmpty()&&
                view->dataAt(definition.idAddress,definition.idBytes.size())==definition.idBytes){
            const bool ascii=std::all_of(definition.idBytes.cbegin(),definition.idBytes.cend(),[](char c){return c>=0x21&&c<=0x7e;});
            xml.writeStartElement(QStringLiteral("romid"));
            xml.writeTextElement(QStringLiteral("xmlid"),definition.id);
            xml.writeTextElement(QStringLiteral("internalidaddress"),QString::number(definition.idAddress,16));
            xml.writeTextElement(QStringLiteral("internalidstring"),QString::fromLatin1(ascii?definition.idBytes:definition.idBytes.toHex()));
            if(!definition.xmlMake.isEmpty())xml.writeTextElement(QStringLiteral("make"),definition.xmlMake);
            if(!definition.memModel.isEmpty())xml.writeTextElement(QStringLiteral("memmodel"),definition.memModel);
            xml.writeEndElement();
        }
        const QString method=denso?QStringLiteral("Denso"):smart?QStringLiteral("Hitachi"):QStringLiteral("Guided");
        xml.writeTextElement(QStringLiteral("notes"),QStringLiteral("UNVERIFIED Table Inspector research export. Do not install alongside an existing definition with the same CAL ID; review/merge into a separate definition. No programming metadata is exported. If romid is absent, merge after verifying identity. All table geometry and raw assumptions require review. researchcandidate nodes are NOT editable EcuFlash definitions. Method=%1; range=%2-%3 (exclusive); scope=%4; image size=%5; SHA-256=%6; XML assessed=%7. Temporary preview edits are not included.")
            .arg(method,addressText(start),addressText(limit),filtered?QStringLiteral("filtered"):QStringLiteral("all"))
            .arg(imageSize).arg(QString::fromLatin1(imageHash),smart&&xmlAvailable?QStringLiteral("yes"):QStringLiteral("no")));
        const auto count=smart?(filtered?visibleMaps->size():descriptorMaps->size()):std::size_t(bytes.size());
        QProgressDialog progress(tr("Exporting table candidates..."),tr("Cancel"),0,int(count));
        progress.setWindowModality(Qt::ApplicationModal);progress.setMinimumDuration(0);progress.setAutoClose(false);progress.setAutoReset(false);progress.setValue(0);
        std::size_t tables=0,researchOnly=0,done=0;
        std::set<std::string> usedNames;ResearchXmlScales scales;
        auto write=[&](ResearchTable table,const std::string &status){
            // Names must be unique even when several XML aliases share a name.
            if(!usedNames.insert(table.name).second){const auto name=table.name;
                for(std::size_t i=2;;++i){table.name=name+" #"+std::to_string(i);if(usedNames.insert(table.name).second)break;}}
            const auto issue=researchIssue(table,imageSize,[view](Offset a,Offset n){return view->dataAt(a,n);});
            auto node=researchXmlNode(table,status,issue);
            scales.apply(node,[&xml](const definition_resolver::Node &scale){writeResearchNode(xml,scale);});
            writeResearchNode(xml,node);
            if(issue.empty())++tables;else ++researchOnly;
            ++done;
        };
        auto keepGoing=[&](int position){progress.setValue(position);return !progress.wasCanceled()&&valid()&&!xml.hasError();};
        bool complete=true;
        if(smart){
            for(std::size_t pos=0;pos<count;++pos){
                if(!keepGoing(int(pos))){complete=false;break;}
                const auto i=filtered?(*visibleMaps)[pos]:pos;
                const auto &match=(*xmlMatches)[i];
                const char *statuses[]={"defined","partial","overlap","unknown"};
                auto t=makeResearchTable((*descriptorMaps)[i],*descriptorResults,match,defs[side],typeIndex,little,denso);
                write(std::move(t),xmlAvailable?statuses[std::size_t(match.status)]:"not_assessed");
            }
        }else{
            for(Offset base=0;base>=0&&base<bytes.size();){
                if(!keepGoing(int(base))){complete=false;break;}
                const auto found=findCandidateTables(reinterpret_cast<const unsigned char*>(bytes.constData()+base),bytes.size()-base,type.width,little,type.sign,type.floating,xPoints,yPoints);
                for(const auto &c:found.candidates){
                    if(!keepGoing(int(base+c.x))){complete=false;break;}
                    auto t=researchTable({start+base+c.data,start+base+c.x,c.y<0?-1:start+base+c.y,xPoints,yPoints,{}},type.name.toStdString(),little);
                    t.source="Guided contiguous search; storage/endian are search assumptions; raw identity scaling";
                    write(std::move(t),"not_assessed");
                }
                if(!complete)break;
                if(found.nextStart<0)break;
                if(found.nextStart==0||found.nextStart>bytes.size()-base){complete=false;break;}
                base+=found.nextStart;
            }
        }
        if(complete)complete=keepGoing(int(count));
        progress.hide();
        if(!complete||!valid()||xml.hasError()){
            file.cancelWriting();if(valid())previewStatus->setText(tr("Bulk export canceled or interrupted. No XML file was saved."));return;
        }
        xml.writeStartElement(QStringLiteral("researchsummary"));
        xml.writeAttribute(QStringLiteral("candidates"),QString::number(qulonglong(done)));
        xml.writeAttribute(QStringLiteral("tables"),QString::number(qulonglong(tables)));
        xml.writeAttribute(QStringLiteral("research_only"),QString::number(qulonglong(researchOnly)));
        xml.writeAttribute(QStringLiteral("scales"),QString::number(qulonglong(scales.size())));
        xml.writeEndElement();xml.writeEndElement();xml.writeEndDocument();
        if(QFileInfo::exists(path)){file.cancelWriting();previewStatus->setText(tr("Destination appeared during export; existing file was not overwritten."));}
        else if(xml.hasError()||!file.commit())previewStatus->setText(tr("Could not save bulk XML export."));
        else previewStatus->setText(tr("Exported %1 candidates: %2 EcuFlash tables, %3 research-only records. %4")
            .arg(qulonglong(done)).arg(qulonglong(tables)).arg(qulonglong(researchOnly)).arg(path));
    });
    connect(exportXml,&QPushButton::clicked,dialog,[this,dialog,readSpecs,name,category,nx,ny,valid,side,previewStatus]{
        Specs specs;if(!readSpecs(specs))return;
        for(const auto &spec:specs)if(spec.count&&!spec.decoded.reversible){previewStatus->setText(tr("XML export requires valid inverse formulas."));return;}
        const auto tableName=name->text().trimmed(),tableCategory=category->text().trimmed();
        if(tableName.isEmpty()||tableCategory.isEmpty()){previewStatus->setText(tr("Specify a name and category."));return;}
        const int x=nx->value(),y=ny->value();
        const auto path=QFileDialog::getSaveFileName(dialog,tr("Save unverified EcuFlash table fragment"),QDir(initialDirectory(side)).filePath(QStringLiteral("table_candidate.xml")),tr("XML files (*.xml)"));
        if(path.isEmpty()||!valid())return;
        if(!path.endsWith(QStringLiteral(".xml"),Qt::CaseInsensitive)){previewStatus->setText(tr("Choose a separate .xml file."));return;}
        if(rawCopyMode&&user_paths::present(path)){previewStatus->setText(tr("Choose a new file in raw copy mode."));return;}
        for(const auto &p:paths)if(!p.isEmpty()&&QFileInfo(path)==QFileInfo(p)){previewStatus->setText(tr("Cannot overwrite a ROM."));return;}
        if(documents.list)for(const auto &doc:documents.list())if(!doc.path.isEmpty()&&QFileInfo(path)==QFileInfo(doc.path)){previewStatus->setText(tr("Cannot overwrite an open ROM."));return;}
        QSaveFile file(path);if(!file.open(QIODevice::WriteOnly)){previewStatus->setText(file.errorString());return;}
        QXmlStreamWriter xml(&file);xml.setAutoFormatting(true);xml.writeStartDocument();xml.writeComment(QStringLiteral("Unverified research table fragment. Review the ROM identity, addresses, scaling and map purpose before use."));
        auto scale=[&xml](const SeriesSpec &s){
            xml.writeStartElement(QStringLiteral("scaling"));xml.writeAttribute(QStringLiteral("storagetype"),rawTypes[s.storage].name);
            xml.writeAttribute(QStringLiteral("endian"),s.little?QStringLiteral("little"):QStringLiteral("big"));
            xml.writeAttribute(QStringLiteral("units"),s.units);xml.writeAttribute(QStringLiteral("toexpr"),s.forward);xml.writeAttribute(QStringLiteral("frexpr"),s.inverse);
            xml.writeAttribute(QStringLiteral("format"),QStringLiteral("%0.6f"));xml.writeEndElement();
        };
        xml.writeStartElement(QStringLiteral("table"));xml.writeAttribute(QStringLiteral("name"),tableName);xml.writeAttribute(QStringLiteral("category"),tableCategory);
        xml.writeAttribute(QStringLiteral("type"),y>1?QStringLiteral("3D"):QStringLiteral("2D"));xml.writeAttribute(QStringLiteral("address"),QString::number(specs[0].address,16));scale(specs[0]);
        for(int i=1;i<3;++i){const auto &s=specs[std::size_t(i)];if(!s.count)continue;
            xml.writeStartElement(QStringLiteral("table"));xml.writeAttribute(QStringLiteral("type"),i==1?QStringLiteral("X Axis"):QStringLiteral("Y Axis"));
            xml.writeAttribute(QStringLiteral("name"),i==1?QStringLiteral("X Axis"):QStringLiteral("Y Axis"));
            xml.writeAttribute(QStringLiteral("elements"),QString::number(i==1?x:y));xml.writeAttribute(QStringLiteral("address"),QString::number(s.address,16));scale(s);xml.writeEndElement();
        }
        xml.writeEndElement();xml.writeEndDocument();
        if(xml.hasError()||!file.commit())previewStatus->setText(tr("Could not save XML fragment."));else previewStatus->setText(tr("Unverified EcuFlash XML fragment saved: %1").arg(path));
    });
    // For a curve Y is not stored. Keep the controls disabled until a surface
    // is requested by the operator.
    const auto &yf=fields[2];for(QWidget *w:{static_cast<QWidget*>(yf.address),static_cast<QWidget*>(yf.storage),static_cast<QWidget*>(yf.endian),static_cast<QWidget*>(yf.forward),static_cast<QWidget*>(yf.inverse),static_cast<QWidget*>(yf.units)})w->setEnabled(yPoints>1);
    exportXml->setEnabled(false);page();
    WindowFit::attach(dialog);dialog->show();
}
void RomInspector::exportSelectionXml(){
    if(!opened[active])
        return;
    auto *view=views[active];
    const Offset start=view->selectionBegin(),length=view->selectionLength();
    if(length<=0||length>65536){QMessageBox::warning(this,tr("Export XML"),tr("Select 1–65536 HEX bytes first."));return;}
    QDialog dialog(this);dialog.setWindowTitle(tr("Export EcuFlash table fragment"));auto *layout=new QVBoxLayout(&dialog);
    auto *note=new QLabel(tr("Export a raw, unverified table definition for %1 (%2 bytes). Specify its dimensions and axis addresses; the same raw storage is used for data and physical axes. This fragment must be reviewed and inserted into the correct EcuFlash ROM definition; it is not installed automatically.").arg(addressText(start)).arg(length));note->setWordWrap(true);layout->addWidget(note);
    auto *form=new QFormLayout;layout->addLayout(form);auto *name=new QLineEdit(tr("Research table"));form->addRow(tr("Name"),name);
    auto *storage=new QComboBox;addRawTypes(storage);form->addRow(tr("Storage"),storage);auto *endian=new QComboBox;endian->addItems({tr("Big endian"),tr("Little endian")});form->addRow(tr("Endian"),endian);
    auto *columns=new QSpinBox;columns->setRange(1,256);columns->setValue(int(std::min<Offset>(length,256)));form->addRow(tr("X size"),columns);
    auto *rows=new QSpinBox;rows->setRange(1,256);form->addRow(tr("Y size"),rows);
    auto *xAddress=new QLineEdit;form->addRow(tr("X axis hex address (blank = indices for 2D)"),xAddress);
    auto *yAddress=new QLineEdit;form->addRow(tr("Y axis hex address (required for Y > 1)"),yAddress);dialogButtons(dialog,layout);
    if(dialog.exec()!=QDialog::Accepted)return;
    const auto &type=rawTypes[storage->currentIndex()];const int x=columns->value(),y=rows->value();
    if(name->text().trimmed().isEmpty()||Offset(x)*y*type.width!=length|| (x==1&&y>1)){QMessageBox::warning(this,tr("Export XML"),tr("Name and dimensions must describe the exact selection length. For a curve, use X > 1 and Y = 1."));return;}
    auto axisAddress=[&](QLineEdit *field,int count)->Result<Offset>{
        bool ok=false;
        const auto p=field->text().trimmed().toLongLong(&ok,16);
        return ok&&rom_inspector::span(p,type.width,1,1,count,view->dataSize())?Result<Offset>(p):Result<Offset>();
    };
    const auto xa=axisAddress(xAddress,x),ya=axisAddress(yAddress,y);const bool staticX=x>1&&y==1&&xAddress->text().trimmed().isEmpty();
    if((x>1&&!staticX&&!xa)||(y>1&&!ya)){QMessageBox::warning(this,tr("Export XML"),tr("A physical axis must have an in-bounds address."));return;}
    const auto path=QFileDialog::getSaveFileName(this,tr("Save XML fragment"),QDir(initialDirectory(active)).filePath(QStringLiteral("table_fragment.xml")),tr("XML files (*.xml)"));if(path.isEmpty())return;
    if(rawCopyMode&&user_paths::present(path)){QMessageBox::warning(this,tr("Export XML"),tr("Choose a new file in raw copy mode."));return;}
    // Never overwrite a ROM file through the XML exporter.
    for(int side=0;side<2;++side)if(!paths[side].isEmpty()&&QFileInfo(path)==QFileInfo(paths[side])){QMessageBox::warning(this,tr("Export XML"),tr("Choose a separate XML file."));return;}
    if(!path.endsWith(QStringLiteral(".xml"),Qt::CaseInsensitive)){QMessageBox::warning(this,tr("Export XML"),tr("Choose a file with the .xml extension."));return;}
    QSaveFile file(path);if(!file.open(QIODevice::WriteOnly)){QMessageBox::warning(this,tr("Export XML"),file.errorString());return;}
    QXmlStreamWriter xml(&file);xml.setAutoFormatting(true);xml.writeStartDocument();xml.writeComment(QStringLiteral("Unverified raw table fragment. Review before adding to the target ROM definition."));
    auto scale=[&]{xml.writeStartElement(QStringLiteral("scaling"));xml.writeAttribute(QStringLiteral("storagetype"),type.name);xml.writeAttribute(QStringLiteral("endian"),endian->currentIndex()==1?QStringLiteral("little"):QStringLiteral("big"));xml.writeAttribute(QStringLiteral("units"),QStringLiteral("raw"));xml.writeAttribute(QStringLiteral("toexpr"),QStringLiteral("x"));xml.writeAttribute(QStringLiteral("frexpr"),QStringLiteral("x"));xml.writeAttribute(QStringLiteral("format"),type.floating?QStringLiteral("%0.6f"):QStringLiteral("%0.0f"));xml.writeEndElement();};
    auto axis=[&](bool isX,int count,const Result<Offset> &address,bool fixed){xml.writeStartElement(QStringLiteral("table"));xml.writeAttribute(QStringLiteral("type"),fixed?QStringLiteral("Static X Axis"):isX?QStringLiteral("X Axis"):QStringLiteral("Y Axis"));xml.writeAttribute(QStringLiteral("name"),fixed?QStringLiteral("Index"):isX?QStringLiteral("X Axis"):QStringLiteral("Y Axis"));xml.writeAttribute(QStringLiteral("elements"),QString::number(count));if(fixed){for(int i=0;i<count;++i)xml.writeTextElement(QStringLiteral("data"),QString::number(i));}else{xml.writeAttribute(QStringLiteral("address"),QString::number(*address,16));scale();}xml.writeEndElement();};
    xml.writeStartElement(QStringLiteral("table"));xml.writeAttribute(QStringLiteral("name"),name->text().trimmed());xml.writeAttribute(QStringLiteral("category"),QStringLiteral("Research"));xml.writeAttribute(QStringLiteral("type"),x>1&&y>1?QStringLiteral("3D"):x>1||y>1?QStringLiteral("2D"):QStringLiteral("1D"));xml.writeAttribute(QStringLiteral("address"),QString::number(start,16));scale();if(x>1)axis(true,x,xa,staticX);if(y>1)axis(false,y,ya,false);xml.writeEndElement();xml.writeEndDocument();
    if(xml.hasError()||!file.commit())QMessageBox::warning(this,tr("Export XML"),tr("Could not save the fragment."));else summary->setText(tr("Unverified XML fragment exported: %1").arg(path));
}
void RomInspector::refreshStyle(){fitPanels();}
void RomInspector::setTableFont(const QFont &font){mapWidget->setInspectorFont(font);differenceList->setFont(font);addressDifferenceList->setFont(font);}
void RomInspector::refreshTablePalette(){
    if(auto *model=static_cast<MapModel*>(table->model()))model->refreshPalette();
    table->viewport()->update();
}
void RomInspector::fitPanels(){
    const bool showOriginal=!panels[0]->isHidden(),showCompared=!panels[1]->isHidden();
    const int a=showOriginal?views[0]->preferredViewWidth():0;
    const int b=showCompared?views[1]->preferredViewWidth():0;
    const int handles=split->handleWidth()*(int(showOriginal)+int(showCompared));
    // Fit only the internal splitter. The user's restored window geometry is
    // authoritative even if horizontal scrolling is needed for full HEX rows.
    const int available=qMax(0,split->width()-handles);
    // Prioritise complete configured rows. Keep the table usable, and allow
    // horizontal scrolling when the monitor cannot fit both full HEX rows.
    if(split->widget(2)->isHidden()){
        split->setSizes({showOriginal?available:0,showCompared?available:0,0});
        return;
    }
    split->setSizes({a,b,qMax(qMax(220,split->widget(2)->minimumSizeHint().width()),available-a-b)});
}
bool RomInspector::eventFilter(QObject *object,QEvent *event){
    if(table&&(object==table||object==table->viewport())&&event->type()==QEvent::FocusIn&&table->model()&&!loading&&!synchronizing&&!updatingTable)
        activateTableSide(mapMode==2?0:mapMode);
    if(table&&(object==table||object==table->viewport())&&(event->type()==QEvent::KeyPress||event->type()==QEvent::ShortcutOverride)){
        auto *key=static_cast<QKeyEvent*>(event);
        const bool step=(key->key()==Qt::Key_Plus||key->key()==Qt::Key_Minus)&&!(key->modifiers()&(Qt::AltModifier|Qt::MetaModifier));
        const bool edit=key->key()==Qt::Key_F2&&key->modifiers()==Qt::NoModifier;
        if(step||edit){
            key->accept();
            if(event->type()==QEvent::KeyPress&&!editingTable()){
                if(edit)editTableCell(table->currentIndex());
                else stepTableCells(key->key()==Qt::Key_Plus,key->modifiers().testFlag(Qt::ControlModifier));
            }
            return true;
        }
        const bool undo=key->matches(QKeySequence::Undo),redo=key->matches(QKeySequence::Redo)||(key->key()==Qt::Key_Y&&key->modifiers()==Qt::ControlModifier);
        if(undo||redo||key->matches(QKeySequence::Copy)||key->matches(QKeySequence::Paste)){
            key->accept();
            if(event->type()==QEvent::KeyPress){
                if(undo||redo){
                    // Focus and physical edits select the corresponding ROM;
                    // Apply explicitly selects Original, even in Compared mode.
                    const int side=active;
                    QScopedValueRollback<bool> guard(synchronizing,true);
                    keepMapAfterEdit=true;
                    if(undo)views[side]->undo();else views[side]->redo();
                    if(!editTimer->isActive())keepMapAfterEdit=false;
                }else tableClipboard(key->matches(QKeySequence::Paste));
            }
            return true;
        }
    }
    if(!loading&&!synchronizing&&!updatingTable&&(event->type()==QEvent::FocusIn||event->type()==QEvent::MouseButtonPress||event->type()==QEvent::KeyPress)){
        for(int i=0;i<2;++i)if((opened[i]||(i==0&&!opened[1]))&&(object==views[i]||object==views[i]->viewport())){
            // The input event is delivered before QHexEdit moves its cursor.
            // Activate the side now; inspect only currentAddressChanged.
            const bool sideChanged=active!=i;
            active=i;
            if(sideChanged){
                QScopedValueRollback<bool> guard(updatingTable,true);
                emit editorStateChanged();
            }
            if(event->type()!=QEvent::FocusIn){
                if(hits.empty())shownAddress=-1;
                lastHexAddresses[i]=-1; // also inspect an explicit same-byte click
            }
            break;
        }
    }
    return QWidget::eventFilter(object,event);
}
void RomInspector::syncScroll(int side,int value){
    if(!secondOpen||loading||synchronizing||tableNavigation)return;
    QScopedValueRollback<bool> guard(synchronizing,true);
    if(!logicalWrx02()){views[1-side]->verticalScrollBar()->setValue(value);return;}
    const auto here=qint64(value)*views[side]->bytesPerLine();
    const auto peer=comparisonFileOffset(1-side,comparisonOffset(side,here));
    if(peer>=0)views[1-side]->verticalScrollBar()->setValue(int(peer/views[1-side]->bytesPerLine()));
}
void RomInspector::clearTables(){
    QScopedValueRollback<bool> guard(updatingTable,true);
    applyCompatible=false;applyAxes=false;applyButton->setEnabled(false);hits.clear();
    applyButton->setToolTip(tr("Select a defined table in both ROMs."));
    {QSignalBlocker blocker(matches);matches->clear();matches->hide();}
    replaceModel(table,nullptr);table->hide();tableTitle->clear();tableTitle->hide();mapWidget->setInspectorLabels({}, {}, {});mapWidget->hide();
    mapDescription->clear();mapDescription->hide();
    mapInfo->setText(tr("Select a byte to inspect its XML definition."));
    shownMap=-1;shownSide=-1;shownMode=-1;shownAddress=-1;
    updateTableComparison(-1,-1);
}
void RomInspector::selectAddress(int side,qint64 address,int preferredMap){
    if(loading||synchronizing||updatingTable||!opened[side]||(preferredMap<0&&shownAddress==address&&shownSide==side))return;
    QScopedValueRollback<bool> guard(updatingTable,true);
    shownAddress=address;hitSide=side;const auto priorSide=shownSide;const int priorMap=shownMap;
    offset->setText(QString::number(address,16).toUpper());hits=indices[side].find(address);
    // A masked first storage byte can have no occupied bits. Explicit map
    // navigation must still select that map, including overlapping definitions.
    if(preferredMap>=0&&preferredMap<defs[side].maps.size()){
        const auto &s=defs[side].maps.at(preferredMap).data.bytes;
        if(s.count>0&&s.first==address&&std::none_of(hits.begin(),hits.end(),[preferredMap](const Match &h){return h.map==preferredMap&&h.part==0;}))
            hits.emplace_back(preferredMap,0,s.logicalIndex(0));
    }
    QSignalBlocker blocker(matches);matches->clear();int chosen=0;
    for(int i=0;i<int(hits.size());++i){const auto &h=hits[i];const auto &m=defs[side].maps.at(h.map);matches->addItem(m.name+QStringLiteral(" — ")+roleName(h.part)+QStringLiteral(" [")+m.category+QStringLiteral("]"));if(preferredMap>=0?h.map==preferredMap&&h.part==0:priorSide==side&&priorMap==h.map)chosen=i;}
    if(hits.empty()){clearTables();shownSide=side;shownAddress=address;mapInfo->setText(tr("%1 / %2: No definition available.\n%3").arg(side==0?tr("Original ROM"):tr("Compared ROM")).arg(addressText(address),defs[side].notice));return;}
    matches->show();matches->setCurrentIndex(chosen);showMap(chosen);
}
void RomInspector::showMap(int selection,bool refreshValues){
    if(selection<0||selection>=int(hits.size()))return;
    QScopedValueRollback<bool> tableGuard(updatingTable,true);
    const auto h=hits[selection];const int side=hitSide,other=1-side;const Map &m=defs[side].maps.at(h.map);
    const int counterpart=secondOpen?uniqueCounterpart(defs[side],h.map,defs[other]):-1;
    const Map *peer=counterpart>=0?&defs[other].maps.at(counterpart):nullptr;
    const Map *maps[2];maps[side]=&m;maps[other]=peer;
    Map common[2];
    const QString mismatch=peer?mapMismatch(*maps[0],*maps[1],&common[0],&common[1]):QString();
    bool alternativeScaling=false;
    if(peer&&mismatch.isEmpty()){
        for(int i=0;i<2;++i){
            for(int part=0;part<3;++part)
                if(!sameScaling(partSeries(*maps[i],part),partSeries(common[i],part)))alternativeScaling=true;
            maps[i]=&common[i];
        }
    }
    const int mode=mapMode;
    updateTableComparison(side,h.map);
    updateModeButtons();
    const bool comparable=secondOpen&&peer&&mismatch.isEmpty();
    const auto xAxis=comparable?compareAxis(maps[0]->x,views[0],maps[1]->x,views[1],m.columns):AxisComparison::Unverified;
    const auto yAxis=comparable?compareAxis(maps[0]->y,views[0],maps[1]->y,views[1],m.rows):AxisComparison::Unverified;
    const bool commonAxes=xAxis==AxisComparison::Equal&&yAxis==AxisComparison::Equal;
    const bool verifiedAxes=axesVerified(xAxis,yAxis);
    applyCompatible=comparable&&m.data.storage!="bloblist"&&m.type!="Selectable"&&verifiedAxes;
    applyAxes=applyCompatible&&!commonAxes;
    applyButton->setEnabled(false);
    const auto location=[&](int i){
        return maps[i]&&maps[i]->data.bytes.count>0&&maps[i]->data.bytes.first>=0?
            addressText(maps[i]->data.bytes.first):tr("No corresponding byte");
    };
    QString information=secondOpen?tr("Original: %1 / Compared: %2").arg(location(0),location(1)):
        tr("Address: %1").arg(location(side));
    if(secondOpen&&!peer)information+=QStringLiteral("\n")+tr("No unique matching table in the other ROM.");
    else if(!mismatch.isEmpty())information+=QStringLiteral("\n")+tr("Definitions differ: %1").arg(mismatch);
    if(alternativeScaling)information+=QStringLiteral("\n")+tr("Using common XML-declared scaling for both ROMs.");
    if(comparable&&!commonAxes){
        const auto axisStatus=[this](AxisComparison result){
            return result==AxisComparison::Equal?tr("equal"):
                result==AxisComparison::Different?tr("different"):tr("not verified");
        };
        information+=QStringLiteral("\n")+(applyAxes?
            tr("X axis %1; Y axis %2. Apply copies the whole table and stored axes together."):
            tr("Apply blocked: X axis %1; Y axis %2.")).arg(axisStatus(xAxis),axisStatus(yAxis));
    }
    if(comparable&&m.data.storage=="bloblist")information+=QStringLiteral("\n")+tr("Apply blocked: non-numeric data.");
    mapInfo->setText(information);
    applyButton->setToolTip(information);
    QString description;
    if(mode==2){
        const QString original=maps[0]?maps[0]->description:QString();
        const QString compared=maps[1]?maps[1]->description:QString();
        if(original==compared)description=original;
        else{
            if(!original.isEmpty())description=tr("Original ROM: %1").arg(original);
            if(!compared.isEmpty()){
                if(!description.isEmpty())description+=QStringLiteral("\n");
                description+=tr("Compared ROM: %1").arg(compared);
            }
        }
    }else if(maps[mode])description=maps[mode]->description;
    mapDescription->setText(description.isEmpty()?QString():tr("Description: %1").arg(description));
    mapDescription->setVisible(!description.isEmpty());
    if(shownSide!=side||shownMap!=h.map||shownMode!=mode){
        // Preserve selection/scroll across view changes and in-place edits.
        const bool preserve=shownSide==side&&shownMap==h.map&&table->model();
        const auto selectionRanges=preserve?table->selectionModel()->selection():QItemSelection();
        const int currentRow=preserve?table->currentIndex().row():-1,currentCol=preserve?table->currentIndex().column():-1;
        const int vertical=table->verticalScrollBar()->value(),horizontal=table->horizontalScrollBar()->value();
        // Model indices cannot survive replacement; store coordinate ranges.
        QVector<QVector<int>> ranges;for(const auto &r:selectionRanges)ranges.append({r.top(),r.left(),r.bottom(),r.right()});
        replaceModel(table,nullptr);table->hide();shownSide=side;shownMap=h.map;shownMode=mode;
        mapWidget->setInspectorLabels({}, {}, {});
        mapWidget->show();tableTitle->show();
        if(mode==2){
            if(!maps[0]||!maps[1]){tableTitle->setText(tr("Cannot compare tables: no unique matching table in both ROMs."));return;}
            if(!mismatch.isEmpty()){
                tableTitle->setText(tr("Cannot compare tables with different definitions. Difference: %1. Technical table and axis parameters must match; addresses and descriptive XML may differ.").arg(mismatch));return;
            }
            if(maps[0]->data.storage=="bloblist"||maps[1]->data.storage=="bloblist"||maps[0]->type=="Selectable"){
                tableTitle->setText(tr("Compare unavailable: selectable values are not numeric. Choose a ROM to inspect its state."));return;
            }
            if(!verifiedAxes){
                tableTitle->setText(tr("Compare unavailable: axes are unverified or exceed the validation limit (16384 points per axis)."));return;
            }
            const auto gridNote=commonAxes?tr("Common axes; N/A = unavailable numeric value"):
                tr("Different axes: read-only index comparison, not equal operating points. Changed axis cells show Original to Compared. Apply transfers the whole table and stored axes.");
            tableTitle->setText(gridNote);
            replaceModel(table,new MapModel(*maps[0],views[0],maps[1],views[1],true,table));
        }else{
            const auto *map=maps[mode];
            if(!map){tableTitle->setText(tr("No matching table in ROM %1.").arg(mode+1));return;}
            tableTitle->clear();tableTitle->hide();
            replaceModel(table,new MapModel(*map,views[mode],mismatch.isEmpty()?maps[1-mode]:nullptr,views[1-mode],false,table,[this,mode](const CellPatch &patch){return commitTableEdit(mode,{qMakePair(patch.pos,patch.value)},tr("Edit calibration cell"));}));
        }
        const Map &displayed = *maps[mode==2?0:mode];
        auto axisLabel=[](const Series &s){return !s.valid()?QString():s.name+(s.unit.isEmpty()?QString():QStringLiteral(" (")+s.unit+QStringLiteral(")"));};
        mapWidget->setInspectorLabels(axisLabel(displayed.x),axisLabel(displayed.y),displayed.data.unit);
        table->show();mapWidget->resizeInspectorCells();
        connect(table->selectionModel(),&QItemSelectionModel::currentChanged,this,[this](const QModelIndex &current,const QModelIndex &){if(!updatingTable)tableCellSelected(current);});
        connect(table->selectionModel(),&QItemSelectionModel::selectionChanged,this,[this]{if(!updatingTable)updateApplyAvailability();});
        if(preserve){
            auto *model=table->model();auto *selectionModel=table->selectionModel();
            for(const auto &r:ranges)if(r[0]>=0&&r[1]>=0&&r[2]<model->rowCount()&&r[3]<model->columnCount())
                selectionModel->select(QItemSelection(model->index(r[0],r[1]),model->index(r[2],r[3])),QItemSelectionModel::Select);
            if(currentRow>=0&&currentCol>=0&&currentRow<model->rowCount()&&currentCol<model->columnCount())
                selectionModel->setCurrentIndex(model->index(currentRow,currentCol),QItemSelectionModel::NoUpdate);
            table->verticalScrollBar()->setValue(vertical);table->horizontalScrollBar()->setValue(horizontal);updateApplyAvailability();return;
        }
    }
    auto *model=static_cast<MapModel*>(table->model());
    if(refreshValues&&model){model->refreshValues();updateApplyAvailability();return;}
    if(model&&(mode==2||mode==side||mismatch.isEmpty())){const auto cell=model->cell(h.part,h.element);if(cell.isValid()){table->selectionModel()->setCurrentIndex(cell,QItemSelectionModel::NoUpdate);table->scrollTo(cell);}}
    updateApplyAvailability();
}
void RomInspector::updateModeButtons(){
    for(int i=0;i<3;++i){
        modeButtons[i]->setChecked(i==mapMode);
        modeButtons[i]->setEnabled(i!=mapMode&&(i==2?secondOpen:opened[i]));
    }
    if(!secondOpen)applyButton->setEnabled(false);
}
void RomInspector::setMapMode(int mode){
    if(mode<0||mode>2||mode==mapMode||(mode==2?!secondOpen:!opened[mode]))return;
    mapMode=mode;updateModeButtons();showMap(matches->currentIndex());
    if(table->model()){
        const auto *focus=QApplication::focusWidget();
        bool hexFocused=false;for(auto *view:views)if(focus&&(focus==view||view->isAncestorOf(focus)))hexFocused=true;
        if(!hexFocused)activateTableSide(mode==2?0:mode);
    }
}
void RomInspector::activateTableSide(int side){active=side;emit editorStateChanged();}
bool RomInspector::commitTableEdit(int side,QVector<QPair<qint64,QByteArray>> patches,const QString &label){
    // Batch writes must publish exactly once, independently of whether
    // QUndoStack emits indexChanged (e.g. at its one-entry document limit).
    // Suppress synchronous callbacks while the local byte batch is written.
    // Keep the live table model until setData has returned.
    QScopedValueRollback<bool> guard(synchronizing,true);
    keepMapAfterEdit=true;activateTableSide(side);
    bool changed=false,ok=false;
    {
        QScopedValueRollback<bool> mute(loading,true);
        ok=views[side]->overwriteBatch(std::move(patches),label,&changed);
    }
    const bool accepted=ok&&(!changed||imageEdited(side));
    if(!accepted||!editTimer->isActive())keepMapAfterEdit=false;
    return accepted;
}
bool RomInspector::editingTable() const {return tableDialogActive;}
void RomInspector::editTableCell(const QModelIndex &index){
    if(editingTable()||mapMode==2||!table->model())return;
    auto *model=static_cast<MapModel*>(table->model());
    if(index.model()!=model||!(model->flags(index)&Qt::ItemIsEditable))return;
    const int side=mapMode;
    const auto revision=searchImageRevisions[side],definitionRevision=definitionRevisions[side];
    QPointer<QAbstractItemModel> originalModel(model);
    const QPersistentModelIndex cell(index);
    QScopedValueRollback<bool> dialogGuard(tableDialogActive,true);
    QInputDialog dialog(this);
    dialog.setObjectName("mapCellEditor");
    dialog.setWindowTitle(tr("Set value"));dialog.setLabelText(tr("Set absolute value:"));
    dialog.setInputMode(QInputDialog::TextInput);dialog.setTextValue(model->exactText(index));
    if(auto *input=dialog.findChild<QLineEdit*>())input->selectAll();
    if(dialog.exec()!=QDialog::Accepted)return;
    // Do not commit a stale editor after a shared document change.
    if(!originalModel||originalModel.data()!=table->model()||mapMode!=side||!cell.isValid()||
       revision!=searchImageRevisions[side]||definitionRevision!=definitionRevisions[side]){
        summary->setText(tr("Edit cancelled: the ROM or table changed."));return;
    }
    if(!model->setData(cell,dialog.textValue()))summary->setText(tr("Edit rejected: invalid or non-editable value."));
}
void RomInspector::stepTableCells(bool increase,bool fine){
    if(editingTable()||mapMode==2||views[mapMode]->isReadOnly()||!table->model()||!table->selectionModel())return;
    auto *model=static_cast<MapModel*>(table->model());
    qint64 count=0;
    for(const auto &range:table->selectionModel()->selection()){
        count+=qint64(range.height())*range.width();
        if(count>65536){summary->setText(tr("Selection too large."));return;}
    }
    auto cells=table->selectionModel()->selectedIndexes();
    if(cells.isEmpty()&&table->currentIndex().isValid())cells.append(table->currentIndex());
    if(cells.isEmpty())return;
    PatchBatch batch;
    for(const auto &cell:cells){
        CellPatch patch;
        if(!model->stepFor(cell,increase,fine,defs[mapMode].source=="EcuFlash",patch)||!batch.add(patch,views[mapMode])){
            summary->setText(tr("Step rejected: missing XML increment, invalid value or non-editable cell."));return;
        }
    }
    if(!commitTableEdit(mapMode,batch.patches(),tr("Step calibration cells")))summary->setText(tr("Step rejected."));
}
void RomInspector::refreshEditability(){
    for(int side=0;side<2;++side)if(views[side]->isReadOnly()!=(readOnlyPreference||layoutReadOnly[side]))views[side]->setReadOnly(readOnlyPreference||layoutReadOnly[side]);
    updateApplyAvailability();if(table)table->viewport()->update();
}
void RomInspector::updateApplyAvailability(){
    const auto *model=static_cast<MapModel*>(table->model());
    applyButton->setEnabled(false);
    applyButton->setToolTip(mapInfo->text());
    if(!applyCompatible||!model||!model->hasPeer()||!secondOpen)return;
    if(views[0]->isReadOnly()){applyButton->setToolTip(tr("Apply blocked: Original ROM is read-only."));return;}
    const auto &a=model->definition().data.bytes,&b=model->peerDefinition().data.bytes;
    if(!sameLayout(a,b)||a.count<=0){applyButton->setToolTip(tr("Apply blocked: incompatible data layout."));return;}
    if(applyAxes){
        applyButton->setToolTip(mapInfo->text()+QStringLiteral("\n")+tr("F11: transfer all data and stored axes (confirmation required). Shared axes may affect other maps."));
        applyButton->setEnabled(a.count<=65536);
        return;
    }
    applyButton->setToolTip(tr("Apply (F11) copies differing data cells from Compared to Original; select differing cells or clear the selection."));
    const auto ranges=table->selectionModel()->selection();
    if(ranges.isEmpty()){
        if(a.count>65536)return;
        // Bound UI work; large strided maps can still be applied by selecting cells.
        if(a.end()-a.first>4*blockSize){applyButton->setEnabled(true);return;}
        const int side=mapMode==2?0:mapMode;
        Offset relative=0;
        const auto read=[this,side](int p,Offset off,Offset n){return views[p==0?side:1-side]->dataAt(off,n);};
        while(relative<a.end()-a.first){const auto r=seriesDifferenceBlock(read,a,b,relative);if(!r.ok)return;if(r.count){applyButton->setEnabled(true);return;}}
    }else{
        qint64 total=0;for(const auto &r:ranges){total+=qint64(r.height())*r.width();if(total>65536)return;}
        const int side=mapMode==2?0:mapMode;
        for(const auto &idx:table->selectionModel()->selectedIndexes()){
            int part;qint64 i;if(!model->locate(idx,part,i)||part!=0||i<0||i>=a.count)continue;
            const auto left=views[side]->dataAt(a.address(i),a.width),right=views[1-side]->dataAt(b.address(i),b.width);
            if(left.size()==a.width&&right.size()==b.width&&cellDiffers(a,i,reinterpret_cast<const unsigned char*>(left.constData()),reinterpret_cast<const unsigned char*>(right.constData()))){applyButton->setEnabled(true);return;}
        }
    }
}
void RomInspector::selectTableBytes(int side){
    if(updatingTable||!table->model()||!table->selectionModel()||side!=hitSide)return;
    auto *model=static_cast<MapModel*>(table->model());
    const auto &m=(mapMode==2?0:mapMode)==side?model->definition():model->peerDefinition();
    if((mapMode==2?0:mapMode)!=side&&!model->hasPeer())return;
    QScopedValueRollback<bool> guard(updatingTable,true);
    auto *selection=table->selectionModel();selection->clearSelection();
    const auto begin=views[side]->selectionBegin(),len=views[side]->selectionLength();
    if(len>0&&len<=65536){
        const auto end=begin+len;
        QItemSelection cells;
        for(int part=0;part<3;++part){const auto &s=partSeries(m,part).bytes;if(s.count<=0||s.end()<=begin||s.first>=end)continue;
            if(!s.bits.empty()){
                for(Offset i=0;i<s.count;++i){const auto idx=model->cell(part,i);if(idx.isValid())cells.select(idx,idx);}
                continue;
            }
            Offset lo=0,hi=s.physicalCount();
            while(lo<hi){const Offset mid=lo+(hi-lo)/2;if(s.physicalAddress(mid)+s.width<=begin)lo=mid+1;else hi=mid;}
            for(Offset i=lo;i<s.physicalCount()&&s.physicalAddress(i)<end;++i){
                const auto pos=s.physicalAddress(i);bool occupied=false;
                for(Offset p=std::max<Offset>(pos,begin);p<std::min<Offset>(end,pos+s.width);++p)
                    if(s.byteMask(p)){occupied=true;break;}
                if(occupied){const auto idx=model->cell(part,s.logicalIndex(i));if(idx.isValid())cells.select(idx,idx);}
            }
        }
        selection->select(cells,QItemSelectionModel::Select);
    }
    updateApplyAvailability();
}
void RomInspector::tableCellSelected(const QModelIndex &index){
    auto *model=static_cast<MapModel*>(table->model());int part;qint64 i;
    if(!model||!model->locate(index,part,i))return;
    const int side=mapMode==2?0:mapMode;
    if(secondOpen)setTableNavigation(true);
    QScopedValueRollback<bool> guard(synchronizing,true);
    const auto &s=partSeries(model->definition(),part);
    if(i<s.bytes.count)views[side]->selectBytes(s.bytes.address(i),s.bytes.width);
    if(model->hasPeer()){
        const auto &p=partSeries(model->peerDefinition(),part);
        if(i<p.bytes.count)views[1-side]->selectBytes(p.bytes.address(i),p.bytes.width);
    }
    activateTableSide(side);
}
void RomInspector::applyMap(){
    if(rightPages->currentIndex()!=0||editingTable())return;
    if(!secondOpen||matches->currentIndex()<0){summary->setText(tr("Apply blocked: select a table in two ROMs."));return;}
    if(views[0]->isReadOnly()||invalidGeometry[0]||invalidGeometry[1]){summary->setText(tr("Apply blocked: ROM is read-only or table geometry is invalid."));return;}
    const int selection=matches->currentIndex();if(selection>=int(hits.size()))return;
    const int own=hits[selection].map,peer=uniqueCounterpart(defs[hitSide],own,defs[1-hitSide]);
    if(peer<0){summary->setText(tr("Apply blocked: no unique matching table."));return;}
    const Map &original=defs[0].maps.at(hitSide==0?own:peer),&compared=defs[1].maps.at(hitSide==1?own:peer);
    Map a,b;
    // Recheck at the moment of the write, not only when the button was drawn.
    const auto mismatch=mapMismatch(original,compared,&a,&b);
    if(!mismatch.isEmpty()){summary->setText(tr("Apply blocked: %1").arg(mismatch));return;}
    if(a.data.storage=="bloblist"||a.type=="Selectable"){summary->setText(tr("Apply blocked: selectable states are not numeric tables."));return;}
    const auto x=compareAxis(a.x,views[0],b.x,views[1],a.columns),y=compareAxis(a.y,views[0],b.y,views[1],a.rows);
    if(!axesVerified(x,y)){summary->setText(tr("Apply blocked: calibration axes cannot be verified."));return;}
    const bool wholeMap=x==AxisComparison::Different||y==AxisComparison::Different;
    auto *model=static_cast<MapModel*>(table->model());if(!model||!model->hasPeer()||!table->isVisible())return;
    const auto selectionRanges=table->selectionModel()->selection();
    QSet<qint64> elements;
    constexpr qint64 limit=65536;
    if(wholeMap||selectionRanges.isEmpty()){
        if(a.data.bytes.count>limit){summary->setText(wholeMap?tr("Apply blocked: whole table exceeds the transfer limit."):tr("Select at most %1 cells per Apply.").arg(limit));return;}
        for(qint64 i=0;i<a.data.bytes.count;++i)elements.insert(i);
    }else{
        qint64 count=0;for(const auto &r:selectionRanges){count+=qint64(r.height())*r.width();if(count>limit){summary->setText(tr("Selection too large."));return;}}
        for(const auto &idx:table->selectionModel()->selectedIndexes()){int part;qint64 i;if(model->locate(idx,part,i)&&part==0)elements.insert(i);}
    }
    if(elements.isEmpty()){summary->setText(tr("Select data cells, not axis headers."));return;}
    PatchBatch batch;
    qint64 firstChanged=-1,peerChanged=-1;
    const auto error=planCalibrationTransfer(a,b,views[0],views[1],elements,wholeMap,batch,firstChanged,peerChanged);
    if(!error.isEmpty()){summary->setText(error);return;}
    if(wholeMap&&firstChanged>=0){
        const auto revision0=searchImageRevisions[0],revision1=searchImageRevisions[1];
        const auto def0=definitionRevisions[0],def1=definitionRevisions[1];
        QPointer<QAbstractItemModel> originalModel(model);
        QScopedValueRollback<bool> guard(tableDialogActive,true);
        QMessageBox confirm(QMessageBox::Question,tr("Apply calibration"),
            tr("Axis values differ. Copy all data cells and stored X/Y axes from Compared to Original, regardless of the selection? Shared axes may also change other maps. The file is not saved."),
            QMessageBox::Ok|QMessageBox::Cancel,this);
        confirm.setObjectName("applyAxesConfirmation");confirm.setDefaultButton(QMessageBox::Cancel);
        if(confirm.exec()!=QMessageBox::Ok)return;
        if(!originalModel||originalModel.data()!=table->model()||!secondOpen||views[0]->isReadOnly()||
           revision0!=searchImageRevisions[0]||revision1!=searchImageRevisions[1]||
           def0!=definitionRevisions[0]||def1!=definitionRevisions[1]){
            summary->setText(tr("Apply cancelled: a ROM or table changed."));return;
        }
    }
    if(firstChanged<0){updateApplyAvailability();return;}
    if(!commitTableEdit(0,batch.patches(),tr("Apply compared calibration"))){summary->setText(tr("Apply rejected."));return;}
    // The Original may have been scrolled elsewhere while the user was
    // inspecting Compared. Show the actual committed byte and its peer.
    setTableNavigation(true);
    {
        QScopedValueRollback<bool> guard(synchronizing,true);
        views[0]->gotoByteAtTop(firstChanged);
        views[1]->gotoByteAtTop(peerChanged);
    }
    offset->setText(QString::number(firstChanged,16).toUpper());
    refreshDataInspector();updateApplyAvailability();
    views[0]->viewport()->update();views[1]->viewport()->update();
    summary->setText((wholeMap?tr("Applied %1 data cells and stored axes from Compared to Original (not saved)."):tr("Applied %1 data cells from Compared to Original (not saved).")).arg(elements.size()));
}
bool RomInspector::tableClipboard(bool paste){
    auto *model=static_cast<MapModel*>(table->model());if(!model||!table->selectionModel())return false;
    const auto ranges=table->selectionModel()->selection();
    QModelIndex current=table->currentIndex();
    if(!paste){
        if(ranges.size()>1){summary->setText(tr("Copy a rectangular selection."));return false;}
        if(ranges.isEmpty()&&!current.isValid())return false;
        const int top=ranges.isEmpty()?current.row():ranges.first().top(),left=ranges.isEmpty()?current.column():ranges.first().left();
        const int bottom=ranges.isEmpty()?top:ranges.first().bottom(),right=ranges.isEmpty()?left:ranges.first().right();
        if(qint64(bottom-top+1)*(right-left+1)>65536)return false;
        QStringList rows;for(int r=top;r<=bottom;++r){QStringList cells;for(int c=left;c<=right;++c)cells<<model->exactText(model->index(r,c));rows<<cells.join('\t');}
        QApplication::clipboard()->setText(rows.join('\n'));return true;
    }
    if(mapMode==2||views[mapMode]->isReadOnly())return false;
    if(ranges.size()>1||(!current.isValid()&&ranges.isEmpty()))return false;
    const int row=ranges.isEmpty()?current.row():ranges.first().top(),col=ranges.isEmpty()?current.column():ranges.first().left();
    QString text=QApplication::clipboard()->text();if(text.size()>4*1024*1024)return false;
    text.replace(QStringLiteral("\r\n"),QStringLiteral("\n"));while(text.endsWith('\n'))text.chop(1);
    const auto rows=text.split('\n');const int columns=rows.first().split('\t').size();
    if(rows.size()>model->rowCount()-row||columns>model->columnCount()-col||qint64(rows.size())*columns>65536){summary->setText(tr("Clipboard does not fit the table."));return false;}
    PatchBatch batch;
    for(int r=0;r<rows.size();++r){const auto cells=rows.at(r).split('\t');if(cells.size()!=columns)return false;
        for(int c=0;c<columns;++c){CellPatch patch;if(!model->patchFor(model->index(row+r,col+c),cells.at(c),patch)||!batch.add(patch,views[mapMode])){summary->setText(tr("Paste rejected: invalid or non-editable cell."));return false;}}}
    return commitTableEdit(mapMode,batch.patches(),tr("Paste calibration cells"));
}
// Enable logical comparison only for two identified, unchanged-layout wrx02
// documents. Unknown ROMs always retain the existing raw-file comparison.
bool RomInspector::logicalWrx02() const {
    if(rawCopyMode||!secondOpen||invalidGeometry[0]||invalidGeometry[1])return false;
    for(int side=0;side<2;++side){
        const auto &d=defs[side];
        if(!definition_resolver::wrx02Method(d.flashMethod.toStdString())||
           !wrx02_layout::validSize(views[side]->dataSize())||d.idAddress<0||d.idBytes.isEmpty()||
           views[side]->dataAt(d.idAddress,d.idBytes.size())!=d.idBytes)return false;
    }
    return true;
}
void RomInspector::updateTableComparison(int side,int map){
    if(!tableNavigation)return;
    std::vector<SeriesPair> pairs[2];
    if(secondOpen&&side>=0&&side<2&&map>=0&&map<defs[side].maps.size()&&!invalidGeometry[0]&&!invalidGeometry[1]){
        const int other=1-side,peer=uniqueCounterpart(defs[side],map,defs[other]);
        const auto &m=defs[side].maps.at(map);
        if(peer>=0){
            const auto &n=defs[other].maps.at(peer);
            if(mapMismatch(m,n).isEmpty())for(int part=0;part<3;++part){
                const auto &a=partSeries(m,part).bytes,&b=partSeries(n,part).bytes;
                if(a.count>0&&sameLayout(a,b)&&a.first>=0&&b.first>=0&&a.end()<=views[side]->dataSize()&&b.end()<=views[other]->dataSize()){
                    pairs[side].emplace_back(a,b);pairs[other].emplace_back(b,a);
                }
            }
        }
    }
    for(int i=0;i<2;++i)views[i]->setTableComparisonPeer(views[1-i],pairs[i]);
}
void RomInspector::configureComparisonPeers(){
    const bool logical=logicalWrx02();
    if(tableNavigation)updateTableComparison(shownSide,shownMap);
    else for(int side=0;side<2;++side)views[side]->setComparisonPeer(secondOpen?views[1-side]:nullptr,logical);
    navigationStatus->setVisible(secondOpen);
    navigationStatus->setText(tableNavigation?tr("HEX navigation: table offsets (independent scrolling; matched table bytes highlighted)."):
        logical?tr("HEX navigation: logical Flash addresses."):tr("HEX navigation: matching file offsets."));
}
void RomInspector::setTableNavigation(bool enabled){
    enabled=enabled&&secondOpen;
    if(tableNavigation==enabled)return;
    tableNavigation=enabled;configureComparisonPeers();
    if(!enabled&&secondOpen&&!loading){
        const auto address=comparisonOffset(active,views[active]->cursorPosition()/2);
        const auto peer=comparisonFileOffset(1-active,address);
        {
            QScopedValueRollback<bool> guard(synchronizing,true);
            if(peer>=0&&peer<views[1-active]->dataSize())views[1-active]->gotoByte(peer);
        }
        syncScroll(active,views[active]->verticalScrollBar()->value());
    }
}
qint64 RomInspector::comparisonSize(int side) const {return logicalWrx02()?wrx02_layout::compactSize:views[side]->dataSize();}
qint64 RomInspector::comparisonOffset(int side,qint64 file) const {return logicalWrx02()?wrx02_layout::denseOffset(views[side]->dataSize(),file):file;}
qint64 RomInspector::comparisonFileOffset(int side,qint64 offset) const {return logicalWrx02()?wrx02_layout::fileOffset(views[side]->dataSize(),offset):offset;}
QByteArray RomInspector::comparisonRead(int side,qint64 offset,qint64 length) const {
    const auto read=[this,side](Offset p,Offset n){return n?views[side]->dataAt(p,n):QByteArray();};
    return logicalWrx02()?wrx02_layout::readDense(read,views[side]->dataSize(),offset,length):read(offset,length);
}
void RomInspector::gotoComparisonOffset(qint64 address){
    if(address<0||!secondOpen)return;
    setTableNavigation(false);
    if(rightPages->currentIndex()==1)differenceTabs->setCurrentIndex(1);
    const qint64 first=comparisonFileOffset(0,address),second=comparisonFileOffset(1,address);
    {
        QScopedValueRollback<bool> guard(synchronizing,true);
        for(int side=0;side<2;++side){
            const auto file=side==0?first:second;
            if(file>=0&&file<views[side]->dataSize())views[side]->gotoByte(file);
            else if(views[side]->dataSize()>0)views[side]->gotoByte(views[side]->dataSize()-1);
        }
    }
    if((active==0?first:second)<0||(active==0?first:second)>=views[active]->dataSize())active=1-active;
    syncScroll(active,views[active]->verticalScrollBar()->value());
    shownAddress=-1;selectAddress(active,views[active]->cursorPosition()/2);views[active]->setFocus();
    emit editorStateChanged();
}
void RomInspector::startScan(int direction){
    if(!secondOpen)
        return;
    if(direction!=0){setTableNavigation(false);if(rightPages->currentIndex()==1)differenceTabs->setCurrentIndex(1);}
    stopScan();
    scanDirection=direction;
    scanCount=0;
    scanFirst=-1;
    const qint64 max=qMax(comparisonSize(0),comparisonSize(1));
    qint64 here=comparisonOffset(active,views[active]->cursorPosition()/2);
    if(here<0)here=wrx02_layout::ramStart-(direction>0?1:0);
    scanPosition=direction==0?0:direction>0?qMin(max,here+1):qMin(max,here);
    cancelScan->setEnabled(true);summary->setText(direction==0?tr("Comparing images..."):tr("Searching for a differing byte..."));scanTimer->start();
}
void RomInspector::scanStep(){
    if(!secondOpen){stopScan();return;}
    const qint64 a=comparisonSize(0),b=comparisonSize(1),total=qMax(a,b);
    const bool logical=logicalWrx02();
    const auto label=[logical](Offset p){return addressText(logical?wrx02_layout::flashAddress(p):p);};
    // Limit each event-loop slice, including on slow storage.
    for(int i=0;i<16;++i){
        if((scanDirection<0&&scanPosition<=0)||(scanDirection>=0&&scanPosition>=total)){
            const QString text=scanDirection==0?(logical?tr("Compared %1 logical Flash byte positions: %2 different; RAM omitted.").arg(total).arg(scanCount):tr("Compared %1 byte positions: %2 different; %3 / %4 bytes.").arg(total).arg(scanCount).arg(a).arg(b))+(scanFirst<0?QString():tr(" First difference: %1.").arg(label(scanFirst))):tr("No further differences in this direction.");
            stopScan(text);return;
        }
        const qint64 pos=scanDirection<0?qMax<qint64>(0,scanPosition-blockSize):scanPosition;
        const qint64 len=scanDirection<0?scanPosition-pos:qMin<qint64>(blockSize,total-pos);
        const auto r=block([this](int side,Offset off,Offset n){return comparisonRead(side,off,n);},a,b,pos,len);
        if(!r.ok){stopScan(tr("Comparison failed: incomplete file read at %1.").arg(addressText(pos)));return;}
        if(scanDirection&&r.count){const qint64 found=scanDirection>0?r.first:r.last;stopScan(tr("Difference at %1.").arg(label(found)));gotoComparisonOffset(found);return;}
        scanCount+=r.count;if(scanFirst<0&&r.count)scanFirst=r.first;scanPosition=scanDirection<0?pos:pos+len;
    }
    if(scanDirection==0)summary->setText(tr("Comparing: %1 / %2 bytes...").arg(scanPosition).arg(total));
}
void RomInspector::stopScan(const QString &text){scanTimer->stop();cancelScan->setEnabled(differenceTimer&&differenceTimer->isActive());if(!text.isEmpty())summary->setText(text);}
void RomInspector::gotoOffset(qint64 address){
    if(address<0)return;
    setTableNavigation(false);
    if(rightPages->currentIndex()==1)differenceTabs->setCurrentIndex(1);
    if(logicalWrx02()){
        QScopedValueRollback<bool> guard(synchronizing,true);
        if(address>=views[active]->dataSize())return;
        views[active]->gotoByte(address);
        const auto peer=comparisonFileOffset(1-active,comparisonOffset(active,address));
        if(peer>=0)views[1-active]->gotoByte(peer);
    }else{
        QScopedValueRollback<bool> guard(synchronizing,true);
        for(int i=0;i<2;++i)if(opened[i]&&address<views[i]->dataSize())views[i]->gotoByte(address);
        if(opened[1-active]&&address>=views[active]->dataSize())active=1-active;
    }
    syncScroll(active,views[active]->verticalScrollBar()->value());shownAddress=-1;selectAddress(active,address);views[active]->setFocus();
}

void RomInspector::selectDifferencePage(bool differences){
    const bool show=differences&&secondOpen;
    if(!show&&rightPages->currentIndex()==1&&differenceTabs->currentIndex()==0&&shownMap>=0)summary->setText(QString());
    rightPages->setCurrentIndex(show?1:0);tablePageButton->setChecked(!show);differencesPageButton->setChecked(show);
    if(show){setTableNavigation(differenceTabs->currentIndex()==0);startDifferenceScan();}
}
void RomInspector::invalidateDifferences(){
    ++differenceRevision;exportPending=false;
    for(auto *view:views)view->setResearchAddress(-1);
    differenceTimer->stop();differencesDirty=true;
    differenceModel->replace();addressDifferenceModel->replace();tableChanges.clear();rawChanges.clear();
    differenceMap=0;differencePart=-1;differencePeer=-1;differenceRelative=0;differenceRawPosition=0;differenceMismatch.clear();
    differenceStatus->setText(secondOpen?tr("ECU Differences will be calculated for the current ROMs."):tr("Open both ROMs to calculate ECU Differences."));
    cancelScan->setEnabled(scanTimer->isActive());
}
void RomInspector::cancelDifferenceScan(const QString &message){
    invalidateDifferences();differenceStatus->setText(message);
}
void RomInspector::startDifferenceScan(){
    if(!secondOpen||rightPages->currentIndex()!=1||!differencesDirty||differenceTimer->isActive()||editTimer->isActive())return;
    differenceMap=0;
    differencePart=-1;differencePeer=-1;differenceRelative=0;differenceRawPosition=0;
    tableChanges.clear();rawChanges.clear();differenceModel->replace();addressDifferenceModel->replace();
    differenceStatus->setText(tr("Scanning table and raw differences..."));cancelScan->setEnabled(true);differenceTimer->start();
}
void RomInspector::differenceStep(){
    if(!secondOpen){invalidateDifferences();return;}
    const auto read=[this](int side,Offset off,Offset n){return n?views[side]->dataAt(off,n):QByteArray();};
    const auto logicalRead=[this](int side,Offset off,Offset n){return comparisonRead(side,off,n);};
    const bool logical=logicalWrx02();
    const int originalCount=invalidGeometry[0]||invalidGeometry[1]?0:int(defs[0].maps.size());
    const int comparedCount=invalidGeometry[0]||invalidGeometry[1]?0:int(defs[1].maps.size());
    const int mapCount=originalCount+comparedCount;
    QElapsedTimer budget;budget.start();
    // Tables are paired by XML identity, never by file offset. Incompatible
    // or missing maps are inspection rows, not asserted calibration differences.
    for(int work=0;work<32&&budget.elapsed()<8;++work){
        if(differenceMap<originalCount){
            const auto &m=defs[0].maps.at(differenceMap);
            if(differencePart<0){
                differencePeer=uniqueCounterpart(defs[0],differenceMap,defs[1]);
                differenceMismatch=differencePeer<0?tr("No unique counterpart"):mapMismatch(m,defs[1].maps.at(differencePeer));
                if(!differenceMismatch.isEmpty()){
                    const Offset peer=differencePeer>=0?firstMapByte(defs[1].maps.at(differencePeer)):-1;
                    tableChanges.push_back({differenceMap,differencePeer,0,firstMapByte(m),peer,m.name,m.category,tr("Not comparable: %1").arg(differenceMismatch),false});
                    ++differenceMap;continue;
                }
                differencePart=0;differenceRelative=0;
            }
            const auto &a=partSeries(m,differencePart).bytes;
            const auto &b=partSeries(defs[1].maps.at(differencePeer),differencePart).bytes;
            if(a.count>0){
                const auto r=seriesDifferenceBlock(read,a,b,differenceRelative);
                if(!r.ok){cancelDifferenceScan(tr("ECU Differences failed: incomplete table read at %1.").arg(addressText(a.first)));return;}
                if(!r.count&&differenceRelative<a.end()-a.first)continue;
                if(r.count)tableChanges.push_back({differenceMap,differencePeer,differencePart,r.first,b.first+(r.first-a.first),m.name,m.category,{},true});
            }
            differenceRelative=0;
            if(++differencePart==3){++differenceMap;differencePart=-1;}
            continue;
        }
        if(differenceMap<mapCount){
            const int index=differenceMap++-originalCount;
            const auto &m=defs[1].maps.at(index);
            if(uniqueCounterpart(defs[1],index,defs[0])<0)
                tableChanges.push_back({-1,index,0,-1,firstMapByte(m),m.name,m.category,tr("No unique Original ROM counterpart"),false});
            continue;
        }
        // Independent, exhaustive byte/address comparison. Do not mask bytes
        // merely because they also belong to a table or bit field.
        const qint64 a=comparisonSize(0),b=comparisonSize(1),total=qMax(a,b);
        if(differenceRawPosition<total){
            const Offset length=std::min(blockSize,Offset(total)-differenceRawPosition);
            const auto r=uncoveredDifferenceBlock(logicalRead,a,b,differenceRawPosition,length,{},rawChanges);
            if(!r.ok){cancelDifferenceScan(tr("ECU Differences failed: incomplete ROM read at %1.").arg(addressText(differenceRawPosition)));return;}
            differenceRawPosition+=length;continue;
        }
        std::sort(tableChanges.begin(),tableChanges.end(),[](const TableChange &x,const TableChange &y){
            if(x.changed!=y.changed)return x.changed>y.changed;
            if((x.first<0)!=(y.first<0))return x.first>=0;
            return x.first<y.first||(x.first==y.first&&(x.second<y.second||(x.second==y.second&&(x.map<y.map||(x.map==y.map&&x.part<y.part)))));
        });
        if(logical)wrx02_layout::splitAtFlashGap(rawChanges);
        const auto changed=std::count_if(tableChanges.begin(),tableChanges.end(),[](const TableChange &x){return x.changed;});
        const auto unavailable=tableChanges.size()-std::size_t(changed),ranges=rawChanges.size();
        differenceTimer->stop();differencesDirty=false;
        differenceModel->replace(std::move(tableChanges));addressDifferenceModel->replace(std::move(rawChanges),logical);
        if(changed||unavailable||ranges){
            differenceStatus->setText(tr("%1 changed stored table/axis entries; %2 not comparable; %3 address ranges.").arg(qlonglong(changed)).arg(qulonglong(unavailable)).arg(qulonglong(ranges))+(logical?tr(" Logical Flash addresses; RAM omitted."):QString()));
        }else differenceStatus->setText(logical?tr("No logical Flash differences found; RAM omitted."):tr("No differences found."));
        if(!originalCount||!comparedCount)differenceStatus->setText(differenceStatus->text()+tr(" Table coverage incomplete: definitions unavailable or invalidated."));
        cancelScan->setEnabled(scanTimer->isActive());
        if(exportPending){
            exportPending=false;
            saveDifferenceReportDialog();
        }
        return;
    }
    if(differenceMap<mapCount)differenceStatus->setText(tr("Scanning tables: %1 / %2...").arg(differenceMap).arg(mapCount));
    else differenceStatus->setText(tr("Scanning raw ranges: %1 / %2 bytes...").arg(qlonglong(differenceRawPosition)).arg(qMax(comparisonSize(0),comparisonSize(1))));
}
void RomInspector::requestDifferenceExport(){
    if(!secondOpen)return;
    if(differencesDirty||editTimer->isActive()){
        // Finish the same asynchronous scan used by the visible list. Never
        // export a partial result. Editing/closing/reselecting cancels the request.
        exportPending=true;
        selectDifferencePage(true);
        return;
    }
    saveDifferenceReportDialog();
}
void RomInspector::saveDifferenceReportDialog(){
    if(!secondOpen||differencesDirty||editTimer->isActive())return;
    const auto revision=differenceRevision;
    const auto base=QFileInfo(paths[0]).completeBaseName();
    const auto peer=QFileInfo(paths[1]).completeBaseName();
    const auto name=(base.isEmpty()?QStringLiteral("original"):base)+QStringLiteral("_vs_")+
                    (peer.isEmpty()?QStringLiteral("compared"):peer)+QStringLiteral("_ecu_differences.txt");
    QFileDialog dialog(this,tr("Save ECU Differences to TXT"),initialDirectory(0),tr("Text files (*.txt)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setDefaultSuffix(QStringLiteral("txt"));
    dialog.selectFile(name);
    if(dialog.exec()!=QDialog::Accepted||dialog.selectedFiles().isEmpty())return;
    const auto path=dialog.selectedFiles().first();
    if(revision!=differenceRevision||differencesDirty||!secondOpen){
        QMessageBox::warning(this,tr("Save ECU Differences to TXT"),tr("The ROM comparison changed. Run the export again."));return;
    }
    QString error;
    if(!writeDifferenceReport(path,error))QMessageBox::warning(this,tr("Save ECU Differences to TXT"),error);
    else QMessageBox::information(this,tr("Save ECU Differences to TXT"),tr("ECU differences saved to %1.").arg(path));
}
bool RomInspector::writeDifferenceReport(const QString &path,QString &error) const {
    error.clear();
    if(!secondOpen||differencesDirty||editTimer->isActive()){
        error=tr("Complete the ECU Differences scan before exporting.");return false;
    }
    for(int side=0;side<2;++side)if(documentIds[side]&&documents.state(documentIds[side]).bytes!=views[side]->data()){
        error=tr("The workspace document changed. Refresh the comparison before exporting.");return false;
    }
    if(!path.endsWith(QStringLiteral(".txt"),Qt::CaseInsensitive)){
        error=tr("Choose a separate file with the .txt extension.");return false;
    }
    if(rawCopyMode&&user_paths::present(path)){error=tr("Choose a new file in raw copy mode.");return false;}
    const QFileInfo target(path);
    const auto samePath=[&](const QString &source){
        if(source.isEmpty())return false;
        const QFileInfo input(source);
#ifdef Q_OS_WIN
        constexpr auto sensitivity=Qt::CaseInsensitive;
#else
        constexpr auto sensitivity=Qt::CaseSensitive;
#endif
        return target.absoluteFilePath().compare(input.absoluteFilePath(),sensitivity)==0||
               (!target.canonicalFilePath().isEmpty()&&target.canonicalFilePath().compare(input.canonicalFilePath(),sensitivity)==0);
    };
    for(int side=0;side<2;++side)if(samePath(paths[side])){
        error=tr("A report must not overwrite an open ROM.");return false;
    }
    if(documents.list)for(const auto &entry:documents.list())if(samePath(entry.path)){
        error=tr("A report must not overwrite an open ROM.");return false;
    }
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)){error=file.errorString();return false;}
    const auto write=[&](const QString &text){const auto bytes=text.toUtf8();return file.write(bytes)==bytes.size();};
    const auto field=[](QString text){return text.replace(QLatin1Char('\t'),QLatin1Char(' ')).replace(QLatin1Char('\r'),QLatin1Char(' ')).replace(QLatin1Char('\n'),QLatin1Char(' '));};
    const auto addr=[](Offset value){return value<0?QStringLiteral("--"):addressText(value);};
    const bool logical=logicalWrx02();
    qint64 changed=0,unavailable=0,bytes=0;
    for(int row=0;row<differenceModel->rowCount();++row)if(const auto *entry=differenceModel->tableAt(row)){
        if(entry->changed)++changed;else ++unavailable;
    }
    for(std::size_t row=0;row<addressDifferenceModel->rangeCount();++row)if(const auto *range=addressDifferenceModel->rangeAt(row))bytes+=range->end-range->first;
    QString header=QStringLiteral("FastECU - ECU Differences\nCurrent ROM bytes (including unsaved edits).\n\n");
    for(int side=0;side<2;++side){
        const auto name=paths[side].isEmpty()?QStringLiteral("Untitled / snapshot"):QFileInfo(paths[side]).fileName();
        header+=(side==0?QStringLiteral("Original ROM: "):QStringLiteral("Compared ROM: "))+field(name)+QLatin1Char('\n');
        header+=QStringLiteral("Size: %1 bytes; definition: %2 / %3; tables: %4; skipped: %5; modified: %6\n")
                .arg(views[side]->dataSize()).arg(field(defs[side].source),field(defs[side].id))
                .arg(defs[side].maps.size()).arg(defs[side].rejected).arg(views[side]->isModified()?QStringLiteral("yes"):QStringLiteral("no"));
    }
    header+=logical?QStringLiteral("\nAddress comparison: logical Flash (RAM omitted); file offsets refer to each image.\n"):
        (layoutReadOnly[0]||layoutReadOnly[1])?QStringLiteral("\nAddress comparison: workspace offsets; legacy padded ROM offsets may differ from the original file.\n"):
                    QStringLiteral("\nAddress comparison: physical file offsets (including unmatched tails).\n");
    header+=QStringLiteral("Changed stored table/axis entries: %1\nNot comparable: %2\nAddress ranges: %3\nDifferent byte positions: %4\n")
            .arg(changed).arg(unavailable).arg(qulonglong(addressDifferenceModel->rangeCount())).arg(bytes);
    if(invalidGeometry[0]||invalidGeometry[1]||defs[0].maps.isEmpty()||defs[1].maps.isEmpty()||defs[0].rejected||defs[1].rejected)
        header+=QStringLiteral("Table coverage incomplete: definitions unavailable, invalidated or skipped.\n");
    bool ok=write(header);
    const auto tableRows=[&](bool comparable){
        if(!write(comparable?QStringLiteral("\n[Changed tables and axes]\nOffsets are the first differing stored bytes of the paired table/axis.\n"):QStringLiteral("\n[Not comparable - not confirmed changes]\nOffsets are table starts where available.\n")))return false;
        if(!write(QStringLiteral("Category\tTable\tPart\tOriginal file offset\tCompared file offset\tReason\n")))return false;
        for(int row=0;row<differenceModel->rowCount();++row){
            const auto *entry=differenceModel->tableAt(row);
            if(!entry||entry->changed!=comparable)continue;
            const QString line=QStringList{field(entry->category),field(entry->name),roleName(entry->part),addr(entry->first),addr(entry->second),field(entry->reason)}.join(QLatin1Char('\t'))+QLatin1Char('\n');
            if(!write(line))return false;
        }
        return true;
    };
    ok=ok&&tableRows(true)&&tableRows(false)&&write(QStringLiteral("\n[Address differences]\nAll differing byte positions, including table bytes. -- means absent in that ROM.\nAddress\tOriginal file offset\tCompared file offset\tOriginal byte\tCompared byte\n"));
    const auto read=[this](int side,Offset pos,Offset n){return n?comparisonRead(side,pos,n):QByteArray();};
    const auto displayAddress=[logical](Offset pos){return logical?wrx02_layout::flashAddress(pos):pos;};
    const auto fileOffset=[this](int side,Offset pos){return comparisonFileOffset(side,pos);};
    const auto writeBlock=[&](const std::string &text){const auto size=static_cast<qint64>(text.size());return file.write(text.data(),size)==size;};
    for(std::size_t row=0;ok&&row<addressDifferenceModel->rangeCount();++row){
        const auto *range=addressDifferenceModel->rangeAt(row);
        ok=range&&writeDifferenceRange(read,comparisonSize(0),comparisonSize(1),*range,displayAddress,fileOffset,writeBlock);
    }
    if(!ok){file.cancelWriting();error=tr("The ECU differences report could not be written completely.");return false;}
    if(!file.commit()){error=file.errorString();return false;}
    return true;
}
void RomInspector::selectMapPair(int ownMap,int peerMap,qint64 original,qint64 compared){
    // No same-offset jump, no scrollbar coupling, and no fabricated peer.
    setTableNavigation(true);
    active=ownMap>=0?0:1;
    const qint64 addresses[2]={original,compared};
    {
        QScopedValueRollback<bool> guard(synchronizing,true);
        for(int side=0;side<2;++side){
            auto *view=views[side];
            const qint64 address=addresses[side];
            if(address<0||address>=view->dataSize())continue;
            view->gotoByteAtTop(address);
        }
        views[active]->setFocus();
    }
    const int map=active==0?ownMap:peerMap;
    shownAddress=-1;selectAddress(active,addresses[active],map);
    if(ownMap<0||peerMap<0)setMapMode(active);
    emit editorStateChanged();
}
void RomInspector::jumpToDifference(int row){
    if(!secondOpen||differencesDirty)return;
    const auto *change=differenceModel->tableAt(row);if(!change)return;
    // The list retains the first changed byte for each data/axis entry, but
    // selecting any entry opens the corresponding table at its stored start.
    const auto start=[this](int side,int index)->qint64{
        if(index<0||index>=defs[side].maps.size())return -1;
        const auto &s=defs[side].maps.at(index).data.bytes;
        return s.count>0&&s.first>=0&&s.first<views[side]->dataSize()?s.first:-1;
    };
    const qint64 original=start(0,change->map),compared=start(1,change->peer);
    selectMapPair(change->map,change->peer,original,compared);
    summary->setText(tr("Table %1 — Original: %2 / Compared: %3").arg(change->name,original>=0?addressText(original):tr("No corresponding byte"),compared>=0?addressText(compared):tr("No corresponding byte")));
}
void RomInspector::jumpToAddressDifference(int row){
    if(!secondOpen||differencesDirty)return;
    const auto pos=addressDifferenceModel->offsetAt(row);if(!pos)return;
    const Offset address=*pos;
    active=0;gotoComparisonOffset(address);
    const auto location=addressText(logicalWrx02()?wrx02_layout::flashAddress(address):address);
    if(address>=comparisonSize(0))summary->setText(tr("Address difference at %1: only in Compared ROM.").arg(location));
    else if(address>=comparisonSize(1))summary->setText(tr("Address difference at %1: only in Original ROM.").arg(location));
    else summary->setText(tr("Address difference at %1.").arg(location));
}
