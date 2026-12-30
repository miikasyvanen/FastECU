#include "ecu_logger_graph.h"
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

using namespace ecu_logger;

class LoggerGraph::Canvas : public QWidget {
    LoggerGraph *graph_;
    int cursor_=-1,anchor_=-1;
    double start_=0,span_=0;
    double seconds(int x) const {
        return start_+span_*qBound(0.,double(x-8)/qMax(1,width()-16),1.);
    }
public:
    explicit Canvas(LoggerGraph *graph):QWidget(graph),graph_(graph){
        setMinimumSize(250,200);
        setMouseTracking(true);
    }
    void mousePressEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton)anchor_=cursor_=e->pos().x();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        cursor_=e->pos().x();update();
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
        anchor_=-1;update();
    }
    void leaveEvent(QEvent *) override {cursor_=-1;update();}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(),QColor("#171e27"));
        p.setPen(Qt::white);
        const auto &data=graph_->visibleData();
        std::vector<int> channels;
        for(int i=0;i<graph_->channels_->count();++i)
            if(graph_->channels_->item(i)->checkState()==Qt::Checked)channels.push_back(i);
        if(data.empty()||channels.empty()||int(channels.size())>(height()-25)/60){
            p.drawText(rect(),Qt::AlignCenter,data.empty()?tr("Waiting for data"):
                tr("Select 1 to %1 channels").arg((height()-25)/60));
            return;
        }
        std::size_t first=0,last=data.size()-1;
        if(graph_->zoomTo_>graph_->zoomFrom_&&graph_->zoomTo_>data.front().seconds){
            first=nearest(data,graph_->zoomFrom_);last=nearest(data,graph_->zoomTo_);
        }
        start_=data[first].seconds;
        span_=qMax(0.001,data[last].seconds-start_);
        const auto at=cursor_<0?last:qBound(first,nearest(data,seconds(cursor_)),last);
        const int w=width()-16,h=(height()-25)/int(channels.size());
        const auto x=[&](std::size_t i){return 8+w*(data[i].seconds-start_)/span_;};
        const auto number=[](double n){return std::isfinite(n)?QString::number(n,'g',6):QStringLiteral("--");};
        const QColor colors[]={QColor("#59d6ce"),QColor("#ffd166"),QColor("#95b6ff"),QColor("#ff97aa")};
        int band=0;
        for(int c:channels){
            const int y=band*h;
            ChannelStats stats;
            for(auto i=first;i<=last;++i)stats.add(data[i].values[c]);
            p.setPen(QColor("#405063"));
            p.drawLine(8,y+h-3,width()-8,y+h-3);
            p.setPen(colors[band++%4]);
            const auto label=graph_->channels_->item(c)->text()+"   "+number(data[at].values[c]);
            p.drawText(8,y+16,p.fontMetrics().elidedText(label,Qt::ElideMiddle,w));
            if(!stats.count)continue;
            p.drawText(8,y+33,tr("Min %1   Max %2   Avg %3").arg(number(stats.low),number(stats.high),number(stats.mean)));
            // Reduce dense files to per-pixel extrema. Keep spikes and break lines at missing cells.
            int column=-1,low=0,high=0,previous=0;
            for(auto i=first;i<=last;++i){
                const double v=data[i].values[c];
                if(!std::isfinite(v)){column=-1;continue;}
                const int px=qRound(x(i));
                const double fraction=stats.high==stats.low?0.5:(stats.high-v)/(stats.high-stats.low);
                const int py=y+38+qRound(fraction*(h-45));
                if(px!=column){
                    if(column>=0)p.drawLine(column,previous,px,py);
                    else p.drawPoint(px,py);
                    column=px;low=high=py;
                }else if(py<low||py>high){
                    low=qMin(low,py);high=qMax(high,py);p.drawLine(px,low,px,high);
                }
                previous=py;
            }
        }
        if(anchor_>=0)p.fillRect(QRect(anchor_,0,cursor_-anchor_,height()-25).normalized(),QColor(90,160,230,60));
        p.setPen(QColor("#ccd8e5"));
        p.drawLine(qRound(x(at)),0,qRound(x(at)),height()-25);
        p.drawText(8,height()-6,QString::number(start_,'f',3)+" s");
        p.drawText(QRect(8,height()-24,w,24),Qt::AlignCenter,QString::number(data[at].seconds,'f',3)+" s");
        p.drawText(QRect(8,height()-24,w,24),Qt::AlignRight|Qt::AlignVCenter,QString::number(data[last].seconds,'f',3)+" s");
    }
};

LoggerGraph::LoggerGraph(bool live,QWidget *parent):QWidget(parent)
{
    auto *layout=new QVBoxLayout(this);
    auto *tools=new QHBoxLayout;
    if(live){
        auto *pause=new QCheckBox(tr("Pause graph"),this);
        tools->addWidget(pause);
        connect(pause,&QCheckBox::toggled,this,[this](bool on){
            paused_=on;
            if(on)snapshot_=data_;
            else{snapshot_.clear();fullRange();}
            canvas_->update();
        });
        auto *timer=new QTimer(this);
        connect(timer,&QTimer::timeout,this,[this]{
            if(dirty_&&!paused_&&isVisible()){canvas_->update();dirty_=false;}
        });
        timer->start(100);
    }
    auto *reset=new QPushButton(tr("Full range"),this);
    connect(reset,&QPushButton::clicked,this,[this]{fullRange();});
    tools->addWidget(reset);
    tools->addWidget(new QLabel(tr("Drag to zoom"),this));
    tools->addStretch();
    layout->addLayout(tools);
    canvas_=new Canvas(this);
    layout->addWidget(canvas_,1);
    channels_=new QListWidget(this);
    channels_->setMaximumHeight(96);
    layout->addWidget(channels_);
    connect(channels_,&QListWidget::itemChanged,this,[this]{canvas_->update();});
}
void LoggerGraph::fullRange()
{
    zoomFrom_=zoomTo_=0;canvas_->update();
}
void LoggerGraph::reset(const QStringList &names,History points)
{
    if(auto *pause=findChild<QCheckBox*>())pause->setChecked(false);
    data_=std::move(points);snapshot_.clear();
    channels_->clear();
    for(const auto &name:names){
        auto *item=new QListWidgetItem(name,channels_);
        item->setCheckState(channels_->count()<=2?Qt::Checked:Qt::Unchecked);
    }
    fullRange();
}
void LoggerGraph::append(LogPoint point)
{
    appendLive(data_,std::move(point));dirty_=true;
}
