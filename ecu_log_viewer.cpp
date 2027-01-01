#include "ecu_log_viewer.h"
#include "app_settings.h"
#include "ecu_logger_graph.h"
#include "ecu_log_grid.h"
#include <QDir>
#include <QSettings>
#include <QAbstractTableModel>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QMenuBar>
#include <QLabel>
#include <QMimeData>
#include <QTableView>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

using namespace ecu_logger;

class LogTable : public QAbstractTableModel {
    const History &rows_;
    QStringList headers_;
public:
    LogTable(const History &rows,QObject *parent):QAbstractTableModel(parent),rows_(rows){}
    void replace(LoggerGraph *graph,const QStringList &names,History points){
        beginResetModel();
        headers_=names;
        headers_.prepend(tr("Time (s)"));
        graph->reset(names,std::move(points));
        endResetModel();
    }
    int rowCount(const QModelIndex &parent) const override {
        return parent.isValid()?0:int(rows_.size());
    }
    int columnCount(const QModelIndex &parent) const override {
        return parent.isValid()?0:int(headers_.size());
    }
    QVariant headerData(int section,Qt::Orientation orientation,int role) const override {
        if(role!=Qt::DisplayRole)return {};
        return orientation==Qt::Horizontal?headers_.value(section):QString::number(section+1);
    }
    QVariant data(const QModelIndex &index,int role) const override {
        if(!index.isValid()||role!=Qt::DisplayRole)return {};
        const auto &point=rows_[index.row()];
        if(!index.column())return QString::number(point.seconds,'f',3);
        const auto value=point.values[index.column()-1];
        return std::isfinite(value)?QString::number(value,'g',12):QString();
    }
};

EcuLogViewer::EcuLogViewer(const QString &directory,QWidget *parent,const QString &configDir,const QString &tablesFile)
    :QDialog(parent,Qt::Window),directory_(directory)
{
    setWindowTitle(tr("Log viewer"));
    setAttribute(Qt::WA_DeleteOnClose);
    setAcceptDrops(true);resize(1160,720);
    auto *layout=new QVBoxLayout(this);
    auto *bar=new QMenuBar(this);
    layout->setMenuBar(bar);
    auto *file=bar->addMenu(tr("File"));
    auto *open=file->addAction(tr("Open new log file"),this,&EcuLogViewer::browse);
    open->setShortcut(QKeySequence::Open);
    file->addAction(tr("Settings"),this,&EcuLogViewer::settingsRequested);
    status_=new QLabel(tr("Choose or drop a FastECU, RomRaider or subaruEdit SSM CSV file."),this);
    status_->setTextFormat(Qt::PlainText);status_->setWordWrap(true);
    layout->addWidget(status_);
    auto *tabs=new QTabWidget(this);
    auto *profile=app_settings::logViewerSettings(this,configDir);
    graph_=new LoggerGraph(false,tabs,profile);
    tabs->addTab(graph_,tr("Graph"));
    auto *table=new QTableView(tabs);
    model_=new LogTable(graph_->points(),table);
    table->setObjectName("logSamples");
    table->setModel(model_);
    table->horizontalHeader()->setDefaultSectionSize(180);
    tabs->addTab(table,tr("Samples"));
    grid_=new EcuLogGrid(graph_->points(),profile,tablesFile,tabs);
    tabs->addTab(grid_,tr("Grid"));
    layout->addWidget(tabs);
    timer_=new QTimer(this);
    connect(timer_,&QTimer::timeout,this,&EcuLogViewer::readChunk);
}

// Permanent graph options were changed in the central Settings dialog;
// individual state (loaded file, selection, zoom, per-parameter scales)
// stays untouched.
void EcuLogViewer::reloadSettings()
{
    graph_->refreshSettings();
}

static QFileDialog *logFileDialog(const QString &directory,QWidget *parent)
{
    auto *dialog=new QFileDialog(parent,EcuLogViewer::tr("Open Log File"),directory,
                                 EcuLogViewer::tr("CSV files (*.csv *.CSV)"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(QFileDialog::ExistingFile);
    dialog->setWindowModality(Qt::NonModal);
    return dialog;
}

void EcuLogViewer::openFile(const QString &directory,QWidget *parent,const QString &configDir,const QString &tablesFile,std::function<void()> openSettings)
{
    auto *dialog=logFileDialog(directory,parent);
    connect(dialog,&QFileDialog::fileSelected,parent,[parent,configDir,tablesFile,openSettings](const QString &path){
        auto *viewer=new EcuLogViewer(QFileInfo(path).absolutePath(),parent,configDir,tablesFile);
        connect(viewer,&EcuLogViewer::settingsRequested,parent,openSettings);
        viewer->show();
        viewer->load(path);
    });
    dialog->show();
}

void EcuLogViewer::browse()
{
    auto *dialog=logFileDialog(directory_,this);
    connect(dialog,&QFileDialog::fileSelected,this,&EcuLogViewer::load);
    dialog->show();
}

void EcuLogViewer::dragEnterEvent(QDragEnterEvent *event)
{
    const auto urls=event->mimeData()->urls();
    if(urls.size()==1&&urls.first().isLocalFile())event->acceptProposedAction();
}

void EcuLogViewer::dropEvent(QDropEvent *event)
{
    const auto urls=event->mimeData()->urls();
    if(urls.size()!=1||!urls.first().isLocalFile())return;
    event->acceptProposedAction();
    load(urls.first().toLocalFile());
}

void EcuLogViewer::load(const QString &path)
{
    timer_->stop();input_.close();reader_=LogReader();line_=0;
    model_->replace(graph_,{},{});
    grid_->reset({});
    input_.setFileName(path);
    if(!QFileInfo(path).isFile()||!input_.open(QIODevice::ReadOnly)){
        fail(tr("Cannot open the selected file."));return;
    }
    if(input_.size()>64*1024*1024){fail(tr("CSV exceeds 64 MiB."));return;}
    directory_=QFileInfo(path).absolutePath();
    status_->setText(tr("Loading %1").arg(path));
    timer_->start(1);
}
void EcuLogViewer::fail(const QString &message)
{
    timer_->stop();input_.close();reader_=LogReader();status_->setText(message);
}
void EcuLogViewer::readChunk()
{
    QElapsedTimer clock;clock.start();
    while(!input_.atEnd()){
        const auto record=input_.readLine(65538);
        ++line_;
        if(record.isEmpty()||!reader_.read(record.toStdString())){
            fail(tr("Invalid CSV or import limit reached at line %1.").arg(line_));return;
        }
        if(clock.elapsed()>=6)return;
    }
    if(input_.error()!=QFile::NoError||reader_.points.empty()){
        fail(tr("No readable samples in this file."));return;
    }
    timer_->stop();input_.close();
    QStringList names;
    for(const auto &name:reader_.names)names.append(QString::fromStdString(name));
    status_->setText(tr("%1 | %2 samples | %3 channels").arg(input_.fileName()).arg(int(reader_.points.size())).arg(names.size()));
    model_->replace(graph_,names,std::move(reader_.points));
    grid_->reset(names);
}
