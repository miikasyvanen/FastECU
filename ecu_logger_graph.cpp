#include "ecu_logger_graph.h"
#include <QAbstractScrollArea>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

using namespace ecu_logger;

namespace {
QString number(double n){
    return std::isfinite(n)?QString::number(n,'g',6):QStringLiteral("--");
}
const QColor paletteLines[]={
    QColor("#6fffe9"),QColor("#ffe066"),QColor("#b9d8ff"),QColor("#ffabb9"),QColor("#baff88"),
    QColor("#e6bcff"),QColor("#ffbd81"),QColor("#82e9ff"),QColor("#ffffff"),QColor("#ffacf0")
};
}

// Paint only the visible bands. A viewport keeps painter coordinates small
// even for a log with hundreds of selected channels.
class LoggerGraph::Canvas : public QAbstractScrollArea {
    LoggerGraph *graph_;
    int cursor_=-1,anchor_=-1,bandHeight_=0;
    double start_=0,span_=0;
    int lineHeight() const {return fontMetrics().height()+4;}
    int plotHeight() const {return qMax(1,viewport()->height()-lineHeight()-6);}
    int bands() const {
        return graph_->bandOffsets_.size();
    }
    double seconds(int x) const {
        return start_+span_*qBound(0.,double(x-8)/qMax(1,viewport()->width()-16),1.);
    }
public:
    explicit Canvas(LoggerGraph *graph):QAbstractScrollArea(graph),graph_(graph){
        setMinimumSize(250,200);
        setMouseTracking(true);
        setFrameStyle(QFrame::NoFrame);
        verticalScrollBar()->setSingleStep(48);
    }
    void relayout(){
        const int count=bands();
        const int traces=graph_->maxTraces_;
        bandHeight_=qMax(150+(qMax(1,traces)-1)*lineHeight(),plotHeight()/qMax(1,count));
        verticalScrollBar()->setPageStep(plotHeight());
        verticalScrollBar()->setRange(0,qMax(0,count*bandHeight_-plotHeight()));
        viewport()->update();
    }
    void resetView(){
        anchor_=cursor_=-1;
        start_=span_=0;
        verticalScrollBar()->setValue(0);
        relayout();
    }
protected:
    void resizeEvent(QResizeEvent *e) override {
        QAbstractScrollArea::resizeEvent(e);
        relayout();
    }
    void scrollContentsBy(int,int) override {viewport()->update();}
    void mousePressEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton)anchor_=cursor_=e->pos().x();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        cursor_=e->pos().x();viewport()->update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(anchor_<0)return;
        const int end=e->pos().x();
        const auto &data=graph_->visibleData();
        if(std::abs(end-anchor_)>5&&span_>0&&!data.empty()){
            const auto first=nearest(data,seconds(qMin(anchor_,end)));
            const auto last=nearest(data,seconds(qMax(anchor_,end)));
            if(data[first].seconds<data[last].seconds){
                graph_->zoomFrom_=data[first].seconds;
                graph_->zoomTo_=data[last].seconds;
            }
        }
        anchor_=-1;viewport()->update();
    }
    void leaveEvent(QEvent *) override {cursor_=-1;viewport()->update();}
    void paintEvent(QPaintEvent *) override {
        QPainter p(viewport());
        const QRect area=viewport()->rect();
        p.fillRect(area,QColor("#171e27"));
        p.setPen(Qt::white);
        const auto &data=graph_->visibleData();
        const auto &channels=graph_->selected_;
        if(data.empty()||channels.isEmpty()||!bandHeight_){
            p.drawText(area,Qt::AlignCenter,data.empty()?tr("Waiting for data"):tr("Select channels to plot"));
            return;
        }
        std::size_t first=0,last=data.size()-1;
        if(graph_->zoomTo_>graph_->zoomFrom_&&graph_->zoomTo_>data.front().seconds){
            first=nearest(data,graph_->zoomFrom_);last=nearest(data,graph_->zoomTo_);
        }
        start_=data[first].seconds;
        span_=qMax(0.001,data[last].seconds-start_);
        const auto at=cursor_<0?last:qBound(first,nearest(data,seconds(cursor_)),last);
        const int w=area.width()-16,h=plotHeight(),offset=verticalScrollBar()->value();
        const auto x=[&](std::size_t i){return 8+w*(data[i].seconds-start_)/span_;};
        p.save();
        p.setClipRect(0,0,area.width(),h);
        for(int band=offset/bandHeight_;band<bands();++band){
            const int y=band*bandHeight_-offset;
            if(y>=h)break;
            const int start=graph_->bandOffsets_[band];
            const int n=graph_->bandOffsets_.value(band+1,int(channels.size()))-start;
            const int top=y+n*lineHeight()+6,bottom=y+bandHeight_-10;
            p.setPen(QColor("#324254"));
            for(int j=0;j<=4;++j){
                const int gy=top+(bottom-top)*j/4;
                p.drawLine(8,gy,w+8,gy);
                const int gx=8+w*j/4;
                p.drawLine(gx,top,gx,bottom);
            }
            for(int j=0;j<n;++j){
                const int c=channels[start+j];
                ChannelStats stats;
                for(auto i=first;i<=last;++i)stats.add(data[i].values[c]);
                const bool fixed=graph_->limits_.contains(c);
                const auto bounds=graph_->limits_.value(c,qMakePair(stats.low,stats.high));
                const auto low=bounds.first,high=bounds.second;
                const auto color=paletteLines[(start+j)%10];
                p.setPen(color);
                const int row=y+j*lineHeight()+2;
                const QString detail=stats.count?
                    tr("%1 %2 … %3  |  Avg %4").arg(fixed?tr("Y"):tr("Auto"),number(low),number(high),number(stats.mean)):tr("No data");
                const QString current=number(data[at].values[c]);
                const int cw=qMin(w/3,p.fontMetrics().horizontalAdvance(current)+12);
                const int detailWidth=qMin(w*2/3-cw,p.fontMetrics().horizontalAdvance(detail)+8);
                p.drawText(QRect(8,row,w-detailWidth-cw,lineHeight()),Qt::AlignVCenter|Qt::AlignLeft,
                    p.fontMetrics().elidedText(graph_->names_[c],Qt::ElideMiddle,qMax(1,w-detailWidth-cw)));
                p.drawText(QRect(8+w-detailWidth-cw,row,cw,lineHeight()),Qt::AlignCenter,current);
                p.drawText(QRect(8+w-detailWidth,row,detailWidth,lineHeight()),Qt::AlignVCenter|Qt::AlignRight,
                    p.fontMetrics().elidedText(detail,Qt::ElideRight,detailWidth));
                if(!stats.count)continue;
                // Keep per-pixel extrema and gaps. Clip manually scaled traces
                // instead of displaying a plateau outside the requested range.
                p.save();
                p.setPen(QPen(color,2));
                p.setClipRect(QRect(8,top,w+1,bottom-top+1),Qt::IntersectClip);
                int column=-1,minPixel=0,maxPixel=0,previous=0;
                for(auto i=first;i<=last;++i){
                    const double v=data[i].values[c];
                    if(!std::isfinite(v)){column=-1;continue;}
                    const int px=qRound(x(i));
                    const double fraction=high==low?0.5:(high-v)/(high-low);
                    const int py=top+qRound(qBound(-2.,fraction,3.)*(bottom-top));
                    if(px!=column){
                        if(column>=0)p.drawLine(column,previous,px,py);
                        else p.drawPoint(px,py);
                        column=px;minPixel=maxPixel=py;
                    }else if(py<minPixel||py>maxPixel){
                        minPixel=qMin(minPixel,py);maxPixel=qMax(maxPixel,py);
                        p.drawLine(px,minPixel,px,maxPixel);
                    }
                    previous=py;
                }
                p.restore();
            }
        }
        if(anchor_>=0)p.fillRect(QRect(anchor_,0,cursor_-anchor_,h).normalized(),QColor(90,160,230,60));
        p.setPen(QColor("#ccd8e5"));
        p.drawLine(qRound(x(at)),0,qRound(x(at)),h);
        p.restore();
        p.setPen(QColor("#ccd8e5"));
        const QRect axis(8,h,w,area.height()-h);
        p.drawText(axis,Qt::AlignLeft|Qt::AlignVCenter,QString::number(start_,'f',3)+" s");
        if(cursor_>=0)p.drawText(axis,Qt::AlignCenter,QString::number(data[at].seconds,'f',3)+" s");
        p.drawText(axis,Qt::AlignRight|Qt::AlignVCenter,QString::number(data[last].seconds,'f',3)+" s");
    }
};

LoggerGraph::LoggerGraph(bool live,QWidget *parent,QSettings *profile):QWidget(parent),profile_(profile)
{
    auto *layout=new QVBoxLayout(this);
    layout->setContentsMargins(4,4,4,4);
    auto *tools=new QHBoxLayout;
    if(live){
        pause_=new QCheckBox(tr("Pause graph"),this);
        tools->addWidget(pause_);
        connect(pause_,&QCheckBox::toggled,this,[this](bool on){
            paused_=on;
            if(on)snapshot_=data_;
            else{snapshot_.clear();fullRange();}
            canvas_->viewport()->update();
        });
        auto *timer=new QTimer(this);
        connect(timer,&QTimer::timeout,this,[this]{
            if(dirty_&&!paused_&&isVisible()){canvas_->viewport()->update();dirty_=false;}
        });
        timer->start(100);
    }else{
        tools->addWidget(new QLabel(tr("Traces per plot"),this));
        groupSize_=new QSpinBox(this);
        groupSize_->setObjectName("tracesPerPlot");
        groupSize_->setRange(1,10);
        groupSize_->setSpecialValueText(tr("Separate"));
        groupSize_->setMinimumWidth(115);
        groupSize_->setToolTip(tr("Overlay consecutive checked channels on the same time axis, up to 10 per plot."));
        tools->addWidget(groupSize_);
        connect(groupSize_,QOverload<int>::of(&QSpinBox::valueChanged),this,[this](int value){
            if(profile_)profile_->setValue("graph/traces",value);
            syncSelection(false);canvas_->resetView();
        });
    }
    auto *reset=new QPushButton(tr("Full range"),this);
    connect(reset,&QPushButton::clicked,this,[this]{fullRange();});
    tools->addWidget(reset);
    tools->addWidget(new QLabel(tr("Drag to zoom"),this));
    tools->addStretch();
    layout->addLayout(tools);
    channels_=new QListWidget(this);
    channels_->setObjectName("graphChannels");
    canvas_=new Canvas(this);
    canvas_->setObjectName("plotArea");
    if(!live){
        labelSize_=new QSpinBox(this);
        labelSize_->setObjectName("graphLabelSize");
        labelSize_->setRange(8,28);
        labelSize_->setSuffix(tr(" pt"));
        auto *label=new QLabel(tr("Label size"),this);
        label->setBuddy(labelSize_);
        tools->insertWidget(2,label);
        tools->insertWidget(3,labelSize_);
        const int standard=qMax(10,font().pointSize());
        labelSize_->setValue(profile_?profile_->value("graph/labelSize",standard).toInt():standard);
        const auto apply=[this](int points){
            auto face=canvas_->font();
            face.setPointSize(points);
            canvas_->setFont(face);
            channels_->setFont(face);
            canvas_->relayout();
        };
        apply(labelSize_->value());
        connect(labelSize_,QOverload<int>::of(&QSpinBox::valueChanged),this,[this,apply](int points){
            apply(points);
            if(profile_)profile_->setValue("graph/labelSize",points);
        });
    }
    if(live){
        layout->addWidget(canvas_,1);
        channels_->setMaximumHeight(96);
        layout->addWidget(channels_);
    }else{
        auto *split=new QSplitter(Qt::Horizontal,this);
        auto *left=new QWidget;
        auto *box=new QVBoxLayout(left);
        box->setContentsMargins(0,0,2,0);
        search_=new QLineEdit;
        search_->setClearButtonEnabled(true);
        search_->setObjectName("channelSearch");
        search_->setPlaceholderText(tr("Search parameters"));
        box->addWidget(search_);
        sort_=new QComboBox;
        sort_->setObjectName("channelSort");
        sort_->addItems({tr("File order"),tr("Name A–Z"),tr("Name Z–A")});
        box->addWidget(sort_);
        auto *buttons=new QHBoxLayout;
        auto *all=new QPushButton(tr("Select All"));
        auto *none=new QPushButton(tr("Unselect All"));
        all->setObjectName("selectAllChannels");none->setObjectName("unselectAllChannels");
        buttons->addWidget(all);buttons->addWidget(none);
        box->addLayout(buttons);
        box->addWidget(channels_,1);
        summary_=new QLabel;
        box->addWidget(summary_);
        auto *scale=new QPushButton(tr("Y scale for selected row…"));
        scale->setObjectName("editScale");
        box->addWidget(scale);
        split->addWidget(left);split->addWidget(canvas_);
        split->setCollapsible(0,false);split->setCollapsible(1,false);
        split->setStretchFactor(1,1);
        split->setSizes({290,810});
        layout->addWidget(split,1);
        connect(search_,&QLineEdit::textChanged,this,[this]{filter();});
        connect(sort_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int index){
            if(profile_)profile_->setValue("graph/sort",index);
            sortChannels();
        });
        connect(all,&QPushButton::clicked,this,[this]{setVisibleChecks(true);});
        connect(none,&QPushButton::clicked,this,[this]{setVisibleChecks(false);});
        connect(scale,&QPushButton::clicked,this,[this]{editScale();});
        connect(channels_,&QListWidget::itemDoubleClicked,this,[this]{editScale();});
    }
    connect(channels_,&QListWidget::itemChanged,this,[this]{syncSelection(true);});
}

int LoggerGraph::groupSize() const {return groupSize_?groupSize_->value():1;}

void LoggerGraph::refreshSettings()
{
    if(!profile_||!groupSize_)return;
    profile_->sync();
    const int traces=qBound(1,profile_->value("graph/traces",groupSize_->value()).toInt(),10);
    if(traces!=groupSize_->value())groupSize_->setValue(traces);
    const int order=qBound(0,profile_->value("graph/sort",sort_->currentIndex()).toInt(),2);
    if(order!=sort_->currentIndex())sort_->setCurrentIndex(order);
    if(labelSize_)labelSize_->setValue(profile_->value("graph/labelSize",labelSize_->value()).toInt());
}

void LoggerGraph::filter()
{
    if(!search_)return;
    const auto text=search_->text().trimmed();
    int shown=0;
    for(int i=0;i<channels_->count();++i){
        auto *item=channels_->item(i);
        const bool match=item->text().contains(text,Qt::CaseInsensitive);
        item->setHidden(!match);
        if(match)++shown;
    }
    if(channels_->currentItem()&&channels_->currentItem()->isHidden()){
        for(int i=0;i<channels_->count();++i)
            if(!channels_->item(i)->isHidden()){channels_->setCurrentRow(i);break;}
    }
    summary_->setText(tr("%1 / %2 shown   ·   %3 checked").arg(shown).arg(channels_->count()).arg(selected_.size()));
}

void LoggerGraph::setVisibleChecks(bool checked)
{
    QSignalBlocker block(channels_);
    for(int i=0;i<channels_->count();++i){
        auto *item=channels_->item(i);
        if(!item->isHidden())item->setCheckState(checked?Qt::Checked:Qt::Unchecked);
    }
    syncSelection(true);
}

void LoggerGraph::sortChannels()
{
    QSignalBlocker block(channels_);
    const int column=channels_->currentItem()?channels_->currentItem()->data(Qt::UserRole).toInt():-1;
    QVector<QListWidgetItem*> items;
    while(channels_->count())items.append(channels_->takeItem(0));
    const int mode=sort_?sort_->currentIndex():0;
    std::sort(items.begin(),items.end(),[mode](QListWidgetItem *a,QListWidgetItem *b){
        const int order=QString::compare(a->text(),b->text(),Qt::CaseInsensitive);
        if(mode&&order)return mode==1?order<0:order>0;
        return a->data(Qt::UserRole).toInt()<b->data(Qt::UserRole).toInt();
    });
    for(auto *item:items){
        channels_->addItem(item);
        if(item->data(Qt::UserRole).toInt()==column)channels_->setCurrentItem(item);
    }
    syncSelection(false);
}

void LoggerGraph::syncSelection(bool save)
{
    selected_.clear();
    QStringList checked;
    for(int i=0;i<channels_->count();++i){
        const auto *item=channels_->item(i);
        if(item->checkState()!=Qt::Checked)continue;
        const int c=item->data(Qt::UserRole).toInt();
        selected_.append(c);
        checked.append(keys_[c]);
    }
    if(save&&liveSelectionChanged&&!names_.isEmpty())liveSelectionChanged(selected_);
    if(save&&profile_&&!names_.isEmpty())profile_->setValue("graph/checked",checked);
    bandOffsets_.clear();
    maxTraces_=1;
    if(liveGroups_.isEmpty()){
        maxTraces_=qMin(groupSize(),int(selected_.size()));
        for(int i=0;i<selected_.size();i+=groupSize())bandOffsets_.append(i);
    }else{
        const auto order=selected_;
        QSet<int> remaining;
        for(int col:order)remaining.insert(col);
        selected_.clear();
        for(const auto &group:liveGroups_){
            const int offset=selected_.size();
            for(int col:group)if(remaining.remove(col))selected_.append(col);
            if(offset==selected_.size())continue;
            bandOffsets_.append(offset);
            maxTraces_=qMax(maxTraces_,int(selected_.size())-offset);
        }
        for(int col:order)if(remaining.contains(col)){
            bandOffsets_.append(selected_.size());selected_.append(col);
        }
    }
    filter();
    canvas_->relayout();
}

void LoggerGraph::editScale()
{
    auto *item=channels_->currentItem();
    if(!item||item->isHidden())return;
    const int c=item->data(Qt::UserRole).toInt();
    ChannelStats stats;
    for(const auto &row:data_)stats.add(row.values[c]);
    const auto range=limits_.value(c,qMakePair(stats.low,stats.high>stats.low?stats.high:stats.low+1));
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Y scale — %1").arg(names_[c]));
    auto *form=new QFormLayout(&dialog);
    auto *automatic=new QCheckBox(tr("Automatic min / max"));
    automatic->setChecked(!limits_.contains(c));
    auto *lo=new QLineEdit(QString::number(range.first,'g',15));
    auto *hi=new QLineEdit(QString::number(range.second,'g',15));
    lo->setObjectName("yMinimum");hi->setObjectName("yMaximum");
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    form->addRow(automatic);form->addRow(tr("Minimum"),lo);form->addRow(tr("Maximum"),hi);
    form->addRow(buttons);
    const auto validate=[=]{
        const bool automaticY=automatic->isChecked();
        lo->setDisabled(automaticY);hi->setDisabled(automaticY);
        bool a=false,b=false;
        const double lower=lo->text().toDouble(&a),upper=hi->text().toDouble(&b);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(automaticY||
            (a&&b&&lower<upper&&std::isfinite(upper-lower)));
    };
    connect(automatic,&QCheckBox::toggled,&dialog,validate);
    connect(lo,&QLineEdit::textChanged,&dialog,validate);
    connect(hi,&QLineEdit::textChanged,&dialog,validate);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    validate();
    const QString key=keys_[c];
    if(dialog.exec()!=QDialog::Accepted||keys_.value(c)!=key)return;
    const QString path="scale/"+QString::fromLatin1(key.toUtf8().toHex());
    if(automatic->isChecked()){
        limits_.remove(c);
        if(profile_)profile_->remove(path);
    }else{
        const auto bounds=qMakePair(lo->text().toDouble(),hi->text().toDouble());
        limits_.insert(c,bounds);
        if(profile_)profile_->setValue(path,QVariantList{bounds.first,bounds.second});
    }
    canvas_->viewport()->update();
}

void LoggerGraph::fullRange()
{
    zoomFrom_=zoomTo_=0;canvas_->viewport()->update();
}

void LoggerGraph::setLiveLayout(const QVector<QVector<int>> &groups,const QSet<int> &checked,
                                const QMap<int,QPair<double,double>> &limits)
{
    if(!pause_)return;
    liveGroups_=groups;limits_=limits;
    QSignalBlocker block(channels_);
    for(int i=0;i<channels_->count();++i){
        auto *item=channels_->item(i);
        item->setCheckState(checked.contains(item->data(Qt::UserRole).toInt())?Qt::Checked:Qt::Unchecked);
    }
    syncSelection(false);
}

void LoggerGraph::reset(const QStringList &names,History points)
{
    liveSelectionChanged={};
    if(pause_)pause_->setChecked(false);
    data_=std::move(points);snapshot_.clear();
    QSignalBlocker block(channels_);
    liveGroups_.clear();channels_->clear();names_=names;keys_.clear();limits_.clear();
    if(search_)search_->clear();
    if(profile_){
        profile_->sync();
        groupSize_->setValue(profile_->value("graph/traces",1).toInt());
        sort_->setCurrentIndex(qBound(0,profile_->value("graph/sort",0).toInt(),2));
    }
    const bool saved=profile_&&profile_->contains("graph/checked");
    const auto checked=saved?profile_->value("graph/checked").toStringList():QStringList();
    QMap<QString,int> occurrences;
    for(int c=0;c<names.size();++c){
        const QString name=names[c].simplified().toCaseFolded();
        const QString key=QString::number(++occurrences[name])+":"+name;
        keys_.append(key);
        auto *item=new QListWidgetItem(names[c],channels_);
        item->setToolTip(names[c]);
        item->setData(Qt::UserRole,c);
        item->setCheckState((saved?checked.contains(key):c<2)?Qt::Checked:Qt::Unchecked);
        if(profile_){
            const auto pair=profile_->value("scale/"+QString::fromLatin1(key.toUtf8().toHex())).toList();
            if(pair.size()==2){
                const double lo=pair[0].toDouble(),hi=pair[1].toDouble();
                if(lo<hi&&std::isfinite(hi-lo))limits_.insert(c,qMakePair(lo,hi));
            }
        }
    }
    sortChannels();
    if(!names.isEmpty()){
        if(!saved&&profile_)syncSelection(true);
        int row=0;
        while(row<channels_->count()&&channels_->item(row)->checkState()!=Qt::Checked)++row;
        channels_->setCurrentRow(row<channels_->count()?row:0);
        channels_->scrollToItem(channels_->currentItem(),QAbstractItemView::PositionAtTop);
    }
    fullRange();canvas_->resetView();
}

void LoggerGraph::append(LogPoint point)
{
    appendLive(data_,std::move(point));dirty_=true;
}
