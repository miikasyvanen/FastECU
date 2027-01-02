#include "ecu_logger_window.h"
#include "app_settings.h"
#include "ecu_logger_graph.h"
#include <QScreen>
#include <QStorageInfo>
#include <QWindow>
#include <QStyle>
#include <functional>
#include <QTabWidget>
#include <QAction>
#include <QPlainTextEdit>
#include <QFontDatabase>
#include <QCheckBox>
#include <QSettings>
#include <QShowEvent>
#include "user_paths.h"
#include "serial_port_actions.h"
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSerialPort>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <algorithm>

using namespace ecu_logger;
class EcuLoggerWindow::FooterMessage final : public QLabel {
public:
    explicit FooterMessage(QWidget *parent):QLabel(parent){
        setTextFormat(Qt::PlainText);
        setTextInteractionFlags(Qt::TextSelectableByMouse);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    }
    void display(const QString &message){
        setToolTip(message);
        setText(fontMetrics().elidedText(message,Qt::ElideMiddle,contentsRect().width()));
        setVisible(!message.isEmpty());
    }
protected:
    void changeEvent(QEvent *event) override {
        QLabel::changeEvent(event);
        if(event->type()==QEvent::FontChange)display(toolTip());
    }
    void resizeEvent(QResizeEvent *event) override {
        QLabel::resizeEvent(event);
        display(toolTip());
    }
};

namespace {
// Prefer the widest item but allow both selectors to shrink on small screens.
class LoggerCombo final : public QComboBox {
public:
    explicit LoggerCombo(QWidget *parent):QComboBox(parent){
        setSizeAdjustPolicy(AdjustToContents);
        setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Fixed);
        connect(this,&QComboBox::currentTextChanged,this,&QWidget::setToolTip);
    }
    QSize minimumSizeHint() const override {
        auto size=QComboBox::minimumSizeHint();
        size.setWidth(qMin(size.width(),fontMetrics().height()*3));
        return size;
    }
};

// Stack messages beneath the identity when the centre would be too narrow.
class LoggerFooter final : public QWidget {
    QBoxLayout *row;
    QLabel *identity,*rate;
public:
    LoggerFooter(QLabel *ids,QLabel *metrics,QVBoxLayout *messages,QWidget *parent)
        :QWidget(parent),row(new QHBoxLayout(this)),identity(ids),rate(metrics){
        row->setContentsMargins(0,0,0,0);
        row->addWidget(identity);
        row->addLayout(messages,1);
        row->addWidget(rate);
    }
protected:
    QSize minimumSizeHint() const override {
        // A wide row must not prevent the window from shrinking into stacked mode.
        auto minimum=QWidget::minimumSizeHint();
        minimum.setWidth(qMax(identity->minimumSizeHint().width(),rate->minimumSizeHint().width()));
        return minimum;
    }
    bool event(QEvent *event) override {
        if(event->type()==QEvent::Resize||event->type()==QEvent::LayoutRequest){
            const int needed=identity->sizeHint().width()+rate->sizeHint().width()
                +2*row->spacing()+fontMetrics().height()*14;
            row->setDirection(width()<needed?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight);
        }
        return QWidget::event(event);
    }
};

// Review R14: keep this much free disk for the CSV; the RAW trace stops below
// it (the ring log and CSV recording are unaffected).
constexpr qint64 traceMinFreeBytes=64*1024*1024;
// SHA-256 of a definition file, computed once at load time (review S05).
QString xmlFileSha(const QString &path){
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly))return {};
    return QString::fromLatin1(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex());
}
Bytes bytes(const QByteArray &v) { return Bytes(v.begin(),v.end()); }
QByteArray array(const Bytes &v) { return QByteArray(reinterpret_cast<const char*>(v.data()),static_cast<int>(v.size())); }
QString keyPart(const QString &value){return QString::fromLatin1(value.toUtf8().toHex());}
QString profileGroup(const Definition &d){
    return "profiles/"+keyPart(d.source)+"/"+d.id+"/"+(d.can?"can":"kline")+"/"+
        QString::number(d.tester)+"/"+QString::number(d.ecu)+(d.dual?"/dual/":"/");
}
QString csvQuoted(const QString &v) { return QString::fromStdString(csvCell(v.toStdString())); }
QString displayNumber(double n,int decimals) { return QString::number(n,'f',decimals); }
// Debug log file access through QFile: Qt's cross-platform Unicode-safe file
// handling (CONTRIBUTION.md 9). The default narrow-runtime sink cannot open
// Windows datalog paths with non-ASCII (e.g. Cyrillic) characters, where a
// narrow path is encoded with the ANSI code page.
class QFileSink : public DebugLogSink {
public:
    bool open(const std::string &path,bool append)override{
        file_.close();
        file_.setFileName(QString::fromStdString(path));
        QIODevice::OpenMode mode=QIODevice::WriteOnly|QIODevice::Text;
        mode|=append?QIODevice::Append:QIODevice::Truncate;
        return file_.open(mode);
    }
    bool write(const std::string &line)override{
        return file_.write(line.data(),static_cast<qint64>(line.size()))==static_cast<qint64>(line.size())
            &&file_.write("\n",1)==1;
    }
    bool close()override{
        if(!file_.isOpen())return true;
        const bool ok=file_.flush();
        file_.close();
        return ok;
    }
private:
    QFile file_;
};
// Ops wiring the debug log to Qt facilities: Unicode-safe open/write and
// rename/remove for the rotation. rename reports 0/1/-1 (ok/missing/error)
// like the default ops; QFile::exists decides the missing case.
DebugLog::Ops debugLogQtOps(){
    DebugLog::Ops ops;
    ops.createSink=[] { return static_cast<DebugLogSink*>(new QFileSink()); };
    ops.rename=[](const std::string &from,const std::string &to){
        const QString f=QString::fromStdString(from),t=QString::fromStdString(to);
        if(!QFile::exists(f))return 1;
        return QFile::rename(f,t)?0:-1;
    };
    ops.remove=[](const std::string &path){return QFile::remove(QString::fromStdString(path));};
    return ops;
}
}
EcuLoggerWindow::EcuLoggerWindow(SerialPortActions *serial,QWidget *parent) : QDialog(parent,Qt::Window),serial_(serial) {
    setObjectName("EcuLoggerWindow");setWindowTitle(tr("ECU Logger"));setModal(false);resize(1050,650);
    auto *layout=new QVBoxLayout(this);auto *tools=new QHBoxLayout;
    protocol_=new LoggerCombo(this);protocol_->setObjectName("loggerProtocol");
    start_=new QPushButton(tr("Start"),this);stop_=new QPushButton(tr("Stop"),this);record_=new QPushButton(tr("Start log file"),this);reset_=new QPushButton(tr("Reset Data"),this);
    start_->hide();stop_->hide();
    record_->setText(tr("End log file"));
    const int endWidth=record_->sizeHint().width();
    record_->setText(tr("Start log file"));
    record_->setFixedWidth(qMax(endWidth,record_->sizeHint().width()));
    transportSelector_=new LoggerCombo(this);
    transportSelector_->setAccessibleName(tr("Transport"));
    protocol_->setAccessibleName(tr("Protocol"));
    transportSelector_->setObjectName("loggerTransport");
    transportSelector_->addItem(tr("CAN (ISO 15765)"),"iso15765");
    transportSelector_->addItem(tr("K-Line (ISO 9141)"),"K-Line");
    transportSelector_->setCurrentIndex(-1);
    tools->addWidget(transportSelector_);
    tools->addWidget(protocol_);
    connect(transportSelector_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int index){
        if(index<0||transportSelector_->itemData(index).toString().isEmpty()||ownsTransport()||reconnectPending_||!preferences_)return;
        setSource(xml_,transportSelector_->itemData(index).toString(),preferred_,port_,
                  datalogDirectory_,profileFile_,subudsFiles_,subudsInterval_,additionalFiles_);
    });
    ecuTarget_=new QCheckBox(tr("ECU"),this);
    tcuTarget_=new QCheckBox(tr("TCU"),this);
    ecuTarget_->setObjectName("loggerEcuTarget");
    tcuTarget_->setObjectName("loggerTcuTarget");
    ecuTarget_->setChecked(true);
    tools->addWidget(ecuTarget_);
    tools->addWidget(tcuTarget_);
    tools->addWidget(record_);
    layout->addLayout(tools);
    for(auto *box:{ecuTarget_,tcuTarget_}){
        connect(box,&QCheckBox::clicked,this,[this,box]{
            if(!ecuTarget_->isChecked()&&!tcuTarget_->isChecked()){
                box->setChecked(true);
                return;
            }
            if(preferences_){
                preferences_->setValue("targets",(ecuTarget_->isChecked()?1:0)|(tcuTarget_->isChecked()?2:0));
                setSource(xml_,transport_,preferred_,port_,datalogDirectory_,profileFile_,subudsFiles_,subudsInterval_,additionalFiles_);
            }
        });
    }
    autoRecord_=new QCheckBox(tr("Auto record on Start"),this);
    autoRecord_->setObjectName("autoRecord");autoRecord_->hide();
    saveSession_=new QPushButton(tr("Save full session"),this);
    saveSession_->setObjectName("saveSession");
    saveSession_->setToolTip(tr("Save all completed cycles since opening this window, including previous starts and stops. Temporary data is discarded on close."));
    adapter_=new LoggerCombo(this);adapter_->setObjectName("loggerAdapter");
    refreshAdapter_=new QPushButton(style()->standardIcon(QStyle::SP_BrowserReload),QString(),this);
    adapter_->setAccessibleName(tr("Adapter"));
    refreshAdapter_->setObjectName("loggerRefresh");
    refreshAdapter_->setToolTip(tr("Refresh adapters"));
    refreshAdapter_->setAccessibleName(refreshAdapter_->toolTip());
    tools->addWidget(saveSession_);tools->addStretch();tools->addWidget(adapter_);tools->addWidget(refreshAdapter_);
    metrics_=new QLabel(this);metrics_->setObjectName("loggerMetrics");
    metrics_->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    connect(this,&QDialog::finished,this,[this]{
        if(preferences_&&normalGeometry().isValid())preferences_->setValue("normalSize",normalGeometry().size());
    });
    connect(autoRecord_,&QCheckBox::toggled,this,[this](bool on){
        if(preferences_)preferences_->setValue("autoRecord",on);
    });
    connect(saveSession_,&QPushButton::clicked,this,&EcuLoggerWindow::saveSession);
    connect(this,&QDialog::finished,this,[this]{
        session_.reset();sessionCycle_=0;
        windowOffset_=console_->document()->characterCount()-1;
        saveSession_->setText(tr("Save full session"));updateSessionControls();
    });
    identityLabel_=new QLabel(this);identityLabel_->setObjectName("loggerIdentity");identityLabel_->setTextFormat(Qt::PlainText);identityLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *split=new QSplitter(Qt::Horizontal,this);auto *left=new QWidget(split);auto *leftLayout=new QVBoxLayout(left);leftLayout->setContentsMargins(0,0,0,0);
    filter_=new QLineEdit(left);filter_->setObjectName("parameterFilter");filter_->setPlaceholderText(tr("Filter parameters"));leftLayout->addWidget(filter_);
    auto *choices=new QHBoxLayout;
    sort_=new QComboBox(left);sort_->setObjectName("parameterSort");
    sort_->addItems({tr("XML order"),tr("Name A–Z"),tr("Name Z–A")});
    selectAll_=new QPushButton(tr("Select All"),left);
    unselectAll_=new QPushButton(tr("Unselect All"),left);
    choices->addWidget(sort_,1);choices->addWidget(selectAll_);choices->addWidget(unselectAll_);
    leftLayout->addLayout(choices);
    connect(selectAll_,&QPushButton::clicked,this,[this]{selectVisible(true);});
    connect(unselectAll_,&QPushButton::clicked,this,[this]{selectVisible(false);});
    connect(sort_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int index){
        if(preferences_)preferences_->setValue("sort",index);
        sortParameters();
        rebuildGauges();
    });
    parameters_=new QTableWidget(left);parameters_->setObjectName("loggerParameters");parameters_->setColumnCount(3);parameters_->setHorizontalHeaderLabels({tr("Select"),tr("Parameter"),tr("Units")});parameters_->verticalHeader()->hide();parameters_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);parameters_->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);parameters_->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);parameters_->setEditTriggers(QAbstractItemView::NoEditTriggers);parameters_->setSelectionBehavior(QAbstractItemView::SelectRows);leftLayout->addWidget(parameters_);
    auto *tabs=new QTabWidget(split);tabs_=tabs;
    auto *scroll=new QScrollArea(tabs);scroll->setWidgetResizable(true);auto *panel=new QWidget(scroll);gauges_=new QGridLayout(panel);gauges_->setAlignment(Qt::AlignTop);gauges_->setContentsMargins(8,8,8,8);gauges_->setSpacing(8);scroll->setWidget(panel);auto *dash=new QWidget(tabs);
    auto *dashLayout=new QVBoxLayout(dash);
    dashLayout->addWidget(reset_,0,Qt::AlignRight);dashLayout->addWidget(scroll);
    tabs->addTab(dash,tr("Dash"));
    graph_=new LoggerGraph(true,tabs);
    tabs->addTab(graph_,tr("Live graph"));
    console_=new QPlainTextEdit(tabs);
    console_->setObjectName("loggerConsole");
    console_->setReadOnly(true);

    console_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    tabs->addTab(console_,tr("Console"));
    diagnosticText_=new QPlainTextEdit(tabs);diagnosticText_->setObjectName("diagnosticResults");
    diagnosticText_->setReadOnly(true);diagnosticText_->setFont(console_->font());
    buildDiagnostics();
    split->addWidget(left);split->addWidget(tabs);split->setStretchFactor(0,1);split->setStretchFactor(1,2);split->setSizes({350,690});
    // On small or high-DPI screens keep the toolbar and footer accessible
    // even when the splitter cannot shrink below its panels' minimum sizes.
    auto *workspace=new QScrollArea(this);
    workspace->setFrameShape(QFrame::NoFrame);
    workspace->setWidgetResizable(true);
    workspace->setWidget(split);
    layout->addWidget(workspace,1);
    status_=new FooterMessage(this);status_->setObjectName("loggerStatus");
    recordingLabel_=new FooterMessage(this);recordingLabel_->setObjectName("loggerRecording");
    auto *messages=new QVBoxLayout;
    messages->setSpacing(0);
    messages->addWidget(recordingLabel_);
    messages->addWidget(status_);
    layout->addWidget(new LoggerFooter(identityLabel_,metrics_,messages,this));
    setStatus(tr("Disconnected"));
    pollTimer_=new QTimer(this);pollTimer_->setSingleShot(true);
    connect(pollTimer_,&QTimer::timeout,this,&EcuLoggerWindow::pollOne);
    reconnectTimer_.setSingleShot(true);
    connect(&reconnectTimer_,&QTimer::timeout,this,&EcuLoggerWindow::attemptReconnect);
    connect(start_,&QPushButton::clicked,this,[this]{connectEcu();});connect(stop_,&QPushButton::clicked,this,&EcuLoggerWindow::disconnectEcu);connect(record_,&QPushButton::clicked,this,&EcuLoggerWindow::toggleRecording);connect(reset_,&QPushButton::clicked,this,&EcuLoggerWindow::resetData);
    connect(protocol_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int){if(!owned_&&!busy_){
        if(preferences_&&definition())preferences_->setValue("last/"+keyPart(transport_),group());
        populateParameters();
    }});
    connect(filter_,&QLineEdit::textChanged,this,[this]{filterParameters();});
    connect(parameters_,&QTableWidget::itemChanged,this,[this](QTableWidgetItem *item){if(rebuilding_||polling_||busy_||recording()||item->column()!=0)return;const int row=item->row();if(row<0||row>=available_.size()||!available_[row])return;selectionEdited_=true;selected_[row]=item->checkState()==Qt::Checked;saveSelection();rebuildGauges();updateControls();});
    createMenus();updateControls();
}
const Definition *EcuLoggerWindow::definition() const {const int i=protocol_->currentIndex();return i>=0&&i<definitions_.size()?&definitions_[i]:nullptr;}
void EcuLoggerWindow::setSource(const QString &xml,const QString &transport,const QString &preferred,const QString &port,const QString &directory,const QString &profileFile,
                                const QStringList &subudsFiles,int subudsInterval,const QStringList &additionalFiles) {
    if(ownsTransport())return;
    {
        const QSignalBlocker block(transportSelector_);
        // Raw CAN and unknown vehicle settings must not initiate an ISO15765 session.
        if(transportSelector_->count()>2)transportSelector_->removeItem(2);
        const int index=transportSelector_->findData(transport,Qt::UserRole,Qt::MatchFixedString);
        if(index<0)transportSelector_->addItem(tr("Select transport"));
        transportSelector_->setCurrentIndex(index<0?2:index);
    }
    const bool newProfile=!preferences_||profileFile_!=profileFile;
    if(newProfile){
        delete preferences_;
        preferences_=app_settings::loggerSettings(this,profileFile);
        const QSignalBlocker block(autoRecord_),order(sort_);
        autoRecord_->setChecked(preferences_->value("autoRecord",false).toBool());
        sort_->setCurrentIndex(qBound(0,preferences_->value("sort",0).toInt(),2));
        restoreOptions();refreshRecent();
        const int mask=qBound(1,preferences_->value("targets",1).toInt(),3);
        ecuTarget_->setChecked(mask&1);
        tcuTarget_->setChecked(mask&2);
    }
    const int targets=(ecuTarget_->isChecked()?1:0)|(tcuTarget_->isChecked()?2:0);
    preferred_=preferred;subudsFiles_=subudsFiles;additionalFiles_=additionalFiles;
    if(port_!=port)++revision_;
    port_=port;
    if(adapter_->findText(port)<0&&!port.isEmpty())adapter_->addItem(port);
    adapter_->setCurrentIndex(adapter_->findText(port));
    if((debugLog_.isOpen()||trace_.isOpen())&&(datalogDirectory_!=directory||!debugLogEnabled_))closeDebugLog();
    datalogDirectory_=directory;profileFile_=profileFile;
    subudsInterval_=qBound(10,subudsInterval,1000);
    QStringList standard;
    if(!xml.isEmpty())standard.append(xml);
    for(const auto &file:additionalFiles)
        if(!file.isEmpty()&&!standard.contains(file,user_paths::pathCase()))standard.append(file);
    QStringList files=standard;
    // Allow offline configuration without an adapter. The driver still checks
    // the actual connection and filters when opening or reconnecting.
    const bool remote=serial_&&!serial_->isDirectConnection();
    const bool serialOnly=isCanTransport(transport)&&!port.isEmpty()&&serial_&&!serial_->hasJ2534Route(port);
    if(remote||serialOnly)files.clear();
    else if(isCanTransport(transport)||isKlineTransport(transport)){
        if(loggerProtocolSupport("SUBUDS")->accepts(isCanTransport(transport),targets&2))
            files.append(subudsFiles);
    }
    files.removeDuplicates();
    QVector<QDateTime> modified;
    for(const auto &file:files)modified.append(QFileInfo(file).lastModified());
    if(!newProfile&&loadedTargets_==targets&&xml_==xml&&transport_==transport&&sources_==files&&standardFiles_==standard&&modified_==modified&&!definitions_.isEmpty()){
        if(debugLogEnabled_&&!(debugLog_.isOpen()||trace_.isOpen()))openDebugLog();
        return;
    }
    ++revision_;
    const auto *old=definition();
    const QString oldFile=old?old->source:QString(),oldId=old?old->id:QString();
    const auto oldTester=old?old->tester:0;
    loadedTargets_=targets;
    xml_=xml;transport_=transport;sources_=files;standardFiles_=standard;modified_=modified;
    definitions_.clear();unsupported_.clear();
    QStringList errors;
    for(const auto &file:files){
        QVector<Definition> loaded;
        QString error;QStringList unsupported;
        if(!loadDefinitions(file,transport_,loaded,error,unsupported,targets==2))
            errors.append(QFileInfo(file).fileName()+": "+error);
        QVector<Definition> transmissions;
        if(targets==3)loadDefinitions(file,transport_,transmissions,error,unsupported,true);
        // Review S05: hash the file exactly once, while it is being loaded.
        sourceShas_.insert(file,xmlFileSha(file));
        unsupported_.append(unsupported);
        const auto before=definitions_.size();
        const bool regular=standard.contains(file);
        auto collapse=[](Definition &d){
            // Collapse ECU-specific variants only when their wire format is identical.
            if(d.id=="SSM"){
                QVector<Parameter> rows;
                QHash<QString,int> indexes;
                for(const auto &p:d.parameters){
                    if(p.ecuIds.empty()&&p.masked.empty()){rows.append(p);continue;}
                    const auto key=p.id+"/"+QString::number(p.addresses.size());
                    if(!indexes.contains(key)){
                        indexes.insert(key,rows.size());rows.append(p);rows.last().ecuIds.clear();rows.last().masked.clear();
                    }
                    auto &row=rows[indexes.value(key)];
                    row.masked.insert(row.masked.end(),p.masked.begin(),p.masked.end());
                    for(const auto &id:p.ecuIds){row.ecuIds.push_back(id);row.byEcu[id]=p.addresses;}
                }
                d.parameters=rows;
            }
        };
        for(auto &d:loaded){
            collapse(d);
            if(d.tcu)for(auto &p:d.parameters)p.name.prepend("TCU: ");
            if(targets==3){
                if(d.subuds||(d.can&&(d.tester!=0x7e0||d.ecu!=0x7e8)))continue;
                auto match=std::find_if(transmissions.begin(),transmissions.end(),
                    [&d](const Definition &other){return other.id==d.id;});
                if(match==transmissions.end())continue;
                collapse(*match);
                d.dual=true;
                d.secondaryTester=match->tester;d.secondaryModule=match->ecu;
                const int offset=d.parameters.size();
                for(auto &p:d.parameters){p.id.prepend("ECU:");p.name.prepend("ECU: ");}
                for(auto p:match->parameters){
                    p.id.prepend("TCU:");p.name.prepend("TCU: ");
                    for(auto &conversion:p.conversions)
                        for(auto &input:conversion.inputs)input.first+=offset;
                    d.parameters.append(p);
                }
            }
            if(file==xml||(d.subuds?subudsFiles.contains(file):regular))definitions_.append(d);
        }
        if(before==definitions_.size()&&error.isEmpty())
            errors.append(QFileInfo(file).fileName()+(regular?tr(": no OBD / SSM channels."):tr(": no SUBUDS channels.")));
    }
    {
        const QSignalBlocker block(protocol_);
        protocol_->clear();
        int match=-1,previous=-1;
        const auto last=preferences_->value("last/"+keyPart(transport_)).toString();
        for(const auto &d:definitions_){
            QString name=d.id;
            if(d.subuds)name=tr("SUBUDS / %1 / %2 / %3").arg(d.id,QString::number(d.tester,16).toUpper(),QFileInfo(d.source).fileName());
            else if(standard.size()>1){
                const auto shortName=QFileInfo(d.source).fileName();
                const bool duplicate=std::count_if(standard.cbegin(),standard.cend(),[&](const QString &file){
                    return user_paths::samePath(QFileInfo(file).fileName(),shortName);
                })>1;
                name=d.id+" / "+(duplicate?QDir::toNativeSeparators(d.source):shortName);
            }
            protocol_->addItem(name);
            const int index=protocol_->count()-1;
            protocol_->setItemData(index,d.source,Qt::ToolTipRole);
            if(profileGroup(d)==last)previous=index;
            if(d.source==oldFile&&d.id==oldId&&d.tester==oldTester)match=index;
        }
        if(previous>=0&&(match<0||newProfile))match=previous;
        if(match<0)for(int i=0;i<definitions_.size();++i)
            if(definitions_[i].id==preferred.toUpper()){match=i;break;}
        if(match>=0)protocol_->setCurrentIndex(match);
    }
    populateParameters();
    if(debugLogEnabled_&&!(debugLog_.isOpen()||trace_.isOpen()))openDebugLog();
    if(remote)errors=QStringList{tr("Logger requires a local adapter.")};
    else if(serialOnly)errors=QStringList{tr("CAN requires a J2534 adapter. Select K-Line for a serial interface.")};
    else if(targets!=1&&definitions_.isEmpty())
        errors=QStringList{tr("No compatible TCU channels. Select an SSM or OBD XML with a TCU module in Settings > Logger.")};
    else if(files.isEmpty())errors.append(tr("Select a logger XML in Settings > Logger. SUBUDS requires CAN."));
    setStatus(errors.isEmpty()?tr("Disconnected. Choose parameters, then Connect to ECU."):errors.join(" | "));
}
void EcuLoggerWindow::logEvent(const QString &message)
{
    console_->appendPlainText(QDateTime::currentDateTime().toString("[HH:mm:ss.zzz] ")+message);
    debugLog("event",message);
}

// Basic diagnostics (Connect > Options > Debug log): event lines, CSV
// operations and 10-second cycle statistics in the datalog folder. The log
// keeps the vehicle identity (VIN, ECU/CAL ID) so a recording can be matched
// to the car it came from during later analysis.
void EcuLoggerWindow::debugLog(const QString &category,const QString &message)
{
    // Review R13: the ring log and the RAW trace are independent files with
    // independent error handling. A ring failure (write error, aborted
    // rotation, full file) must never stop a healthy trace, and a trace
    // failure must never stop the ring.
    if(!debugLog_.isOpen()&&!trace_.isOpen())return;
    const auto line=(QStringLiteral("[")+QDateTime::currentDateTime().toString("HH:mm:ss.zzz")
        +QStringLiteral("] ")+category+QStringLiteral(": ")+message).toUtf8();
    if(debugLog_.isOpen()){
        const int rotationsBefore=debugLog_.rotations();
        // Keep initialization, the recording map and raw samples outside the ring.
        if(category!="raw")debugLog_.write(line.toStdString());
        // Review tail: re-emit the build/definition banner (including the
        // session identity) so every rotated file stays self-describing.
        // Review S05: never re-enter the banner from its own emission - a
        // banner write that triggers another rotation must not recurse.
        if(debugLog_.rotations()!=rotationsBefore&&!bannerBuilding_){
            bannerBuilding_=true;logBuildBanner();bannerBuilding_=false;
        }
        if(debugLog_.failed()&&!ringFailedReported_){
            ringFailedReported_=true;
            logEvent(tr("Debug log write failed. Diagnostic data is incomplete."));
        }
        if(debugLog_.dropped()>ringDroppedReported_){
            ringDroppedReported_=debugLog_.dropped();
            logEvent(tr("Debug log: %1 record(s) dropped (file full or rotation failed); diagnostic data is incomplete.").arg(debugLog_.dropped()));
        }
    }
    if(trace_.isOpen()&&category!="timing"&&category!="stats"){
        if(trace_.write(line)!=line.size()||trace_.write("\n",1)!=1||!trace_.flush()){
            trace_.close();
            logEvent(tr("Debug trace write failed. RAW capture incomplete. Check free space."));
        }
    }
}

void EcuLoggerWindow::openDebugLog()
{
    if(debugLog_.isOpen()||trace_.isOpen()||!debugLogEnabled_||datalogDirectory_.isEmpty())return;
    if(!QDir().mkpath(datalogDirectory_)){
        logEvent(tr("Cannot create the datalog directory for the debug log."));
        return;
    }
    const QString path=QDir(datalogDirectory_).filePath(
        QStringLiteral("fastecu_debug_")+QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")+QStringLiteral(".log"));
    if(!debugLog_.open(path.toStdString(),DebugLog::defaultMaxBytes,DebugLog::defaultMaxBackups,debugLogQtOps())){
        logEvent(tr("Cannot open debug log: %1").arg(path));
        return;
    }
    ringFailedReported_=false;ringDroppedReported_=0;
    trace_.setFileName(path+".trace");
    traceOrder_.clear();
    verifyRaw_.clear();
    // Review R14: reserve disk space for the CSV before starting the RAW
    // trace. The ring log and CSV recording stay unaffected either way.
    const auto freeBytes=QStorageInfo(QFileInfo(trace_.fileName()).absolutePath()).bytesAvailable();
    if(freeBytes>=0&&freeBytes<traceMinFreeBytes)
        logEvent(tr("RAW trace not started: less than %1 MiB free on disk; CSV recording is unaffected.").arg(traceMinFreeBytes/(1024*1024)));
    else if(!trace_.open(QIODevice::WriteOnly|QIODevice::NewOnly))
        logEvent(tr("Cannot create RAW trace: %1").arg(trace_.errorString()));
    logBuildBanner();
    // Review R09/S02: RAW capture may start during an active CSV recording,
    // which would otherwise get no detailed row at all. The anchor record is
    // armed here and emitted with the first CSV row written after the trace
    // opened - at this point no RAW data of the current cycle exists yet, and
    // emitting it now would record empty RAW and stale samples.
    pendingVerify_=recording()&&trace_.isOpen();
    logEvent(tr("Debug log: %1").arg(path));
}

// Build and definition identity for independent RAW -> CSV verification: the
// app version, the Git revision and a SHA-256 of the definition file pin
// exactly which software and which conversion table produced the recording.
// Re-emitted after every rotation so rotated files stay self-describing.
void EcuLoggerWindow::logBuildBanner()
{
    const auto *d=definition();
    debugLog("debug",tr("FastECU ECU Logger | XML: %1 | protocol: %2 | transport: %3 | interface: %4")
        .arg(d?d->source:xml_).arg(d?d->id:QString()).arg(transport_).arg(port_));
    debugLog("debug",tr("Session: %1").arg(QString::fromStdString(debugLog_.path())));
#ifdef FASTECU_BUILD_REVISION
    extern const char fastEcuBuildRevision[];
    debugLog("debug",QStringLiteral("Git commit: ")+QString::fromLatin1(fastEcuBuildRevision));
#else
    debugLog("debug",QStringLiteral("Git commit: unavailable"));
#endif
    const QString appVersion=QCoreApplication::applicationVersion();
    const QString xmlSha=definitionXmlSha();
    debugLog("debug",tr("FastECU version: %1 | definition XML SHA-256: %2")
        .arg(appVersion.isEmpty()?tr("unknown"):appVersion)
        .arg(xmlSha.isEmpty()?tr("unavailable"):xmlSha));
}

// Review S05: the hash is fixed at definition load time (sourceShas_), so a
// file changed on disk afterwards can never lend its hash to a recording of
// the previously loaded definitions.
QString EcuLoggerWindow::definitionXmlSha() const
{
    const auto *d=definition();
    if(!d||d->source.isEmpty())return {};
    return sourceShas_.value(d->source);
}

void EcuLoggerWindow::closeDebugLog()
{
    // Review S03: the ring log and the RAW trace close independently - a ring
    // that failed and closed itself must not strand a healthy trace, and a
    // trace-only capture must still be closable.
    if(!debugLog_.isOpen()&&!trace_.isOpen())return;
    debugLog("debug",tr("Debug capture stopped."));
    trace_.close();
    pendingVerify_=false;
    if(!debugLog_.close())
        // The files are closed now, so this reaches the console (logEvent
        // appends there before the file gate).
        logEvent(tr("Debug log final write failed; the log may be incomplete."));
}

void EcuLoggerWindow::logStart()
{
    const auto now=QDateTime::currentDateTime();
    console_->appendPlainText(tr("Log started at: %1").arg(now.toString("dd.MM.yyyy HH:mm:ss")));
    logEvent(tr("Logger type: %1").arg(protocol_->currentText()));
    logEvent(tr("Interface: %1").arg(port_));
    logEvent(tr("ISO: %1").arg(transport_));
    if(serial_->hasJ2534Route(port_))logEvent(tr("Adapter type: J2534"));
    else if(definition()&&!definition()->can)
        logEvent(tr("Adapter type: Serial K-Line | 4800 baud | 8N1 | no flow control"));
    if(definition())logEvent(tr("XML: %1").arg(definition()->source));
    const auto shown=[](const QString &value){return value.isEmpty()?tr("not available"):value;};
    if(!calId_.isEmpty())logEvent(tr("CAL ID: %1").arg(calId_));
    logEvent((definition()->tcu?tr("TCU ID: %1"):tr("ECU ID: %1")).arg(shown(ecuId_)));
    if(definition()->dual)logEvent(tr("TCU ID: %1").arg(shown(tcuId_)));
    if(!cvn_.isEmpty())logEvent(tr("CVN: %1").arg(cvn_));
    if(!vin_.isEmpty())logEvent(tr("VIN: %1").arg(vin_));
    if(debugLogEnabled_)for(int row:cycle_){
        const auto &p=definition()->parameters[row];
        if(p.masked.empty())continue;
        const auto &id=definition()->dual&&p.tcu?tcuId_:ecuId_;
        const MaskedAddress *rule=nullptr;
        const auto *addresses=addressFor(p,id.toStdString(),&rule);
        if(!addresses)continue;
        QStringList bytes;
        for(auto address:*addresses)bytes.append(QString::number(address,16).toUpper());
        const auto match=rule?QStringLiteral("MASKED mask=%1 pattern=%2")
            .arg(rule->mask,10,16,QLatin1Char('0')).arg(rule->pattern,10,16,QLatin1Char('0')).toUpper()
            :QStringLiteral("EXACT");
        debugLog("mapping",QStringLiteral("ROM ID=%1 parameter=%2 match=%3 addresses=%4")
            .arg(id,p.id,match,bytes.join(",")));
    }
    consoleHeader_=console_->toPlainText().mid(sessionOffset_).trimmed();
    if(!autoRecord_->isChecked())logEvent(tr("File logging is off. Use Start log file or Save full session."));
}

void EcuLoggerWindow::logCanProblem(const QString &reason,const Bytes &payload)
{
    const auto *d=definition();
    if(!d||!d->can)return;
    if(polling_&&awaiting_)++errors_;
    // Keep a noisy bus from flooding the UI. Never log the entire data batch.
    if(reason==lastCanReason_&&lastCanWarning_.isValid()&&lastCanWarning_.elapsed()<250){
        ++suppressedWarnings_;return;
    }
    lastCanReason_=reason;
    lastCanWarning_.start();
    QString text=tr("incorrect CAN answer: %1 | expected RX 0x%2 | request SID 0x%3")
        .arg(reason).arg(requestRx_,3,16,QLatin1Char('0')).arg(requestSid_,2,16,QLatin1Char('0'));
    if(expectedPid_>=0)text+=tr(" | expected byte 2: 0x%1").arg(expectedPid_,2,16,QLatin1Char('0'));
    const bool vinReply=payload.size()>=2&&((payload[0]==0x49&&payload[1]==2)||
        (payload[0]==0x62&&payload[1]==0xf1&&payload.size()>=3&&payload[2]==0x90));
    const bool vinRequest=(requestSid_==9&&expectedPid_==2)||(requestSid_==0x22&&expectedDidLow_==0x90);
    if(!payload.empty()&&!vinReply&&!vinRequest){
        text+=" | "+QString::fromLatin1(array(payload).left(24).toHex(' ').toUpper());
        if(payload.size()>24)text+=" ...";
    }
    if(suppressedWarnings_)text+=tr(" (%1 previous messages suppressed)").arg(suppressedWarnings_);
    suppressedWarnings_=0;
    logEvent(text);
}

void EcuLoggerWindow::setStatus(const QString &s)
{
    statusText_=s;
    const bool active=recording();
    const QString path=active?tr("Recording: %1").arg(QDir::toNativeSeparators(outputPath_)):QString();
    if(active){
        auto colors=palette();
        colors.setColor(QPalette::WindowText,colors.color(QPalette::Window).lightness()<128
            ?QColor("#65df87"):QColor("#147334"));
        recordingLabel_->setPalette(colors);
    }
    recordingLabel_->display(path);
    status_->display(active&&s==tr("Recording: %1").arg(outputPath_)?QString():s);
}
QString EcuLoggerWindow::group() const {return profileGroup(*definition());}
void EcuLoggerWindow::saveSelection()
{
    QStringList ids;
    const auto &parameters=definition()->parameters;
    for(int i=0;i<selected_.size();++i)
        if(selected_[i]&&!ids.contains(parameters[i].id))ids.append(parameters[i].id);
    preferences_->setValue(group()+"selected",ids);
}

void EcuLoggerWindow::selectVisible(bool checked)
{
    if(!parameters_->isEnabled()||!definition())return;
    const QSignalBlocker block(parameters_);
    bool changed=false;
    for(int i=0;i<selected_.size();++i){
        if(!available_[i]||parameters_->isRowHidden(i))continue;
        selected_[i]=checked;
        parameters_->item(i,0)->setCheckState(checked?Qt::Checked:Qt::Unchecked);
        changed=true;
    }
    if(!changed)return;
    selectionEdited_=true;
    saveSelection();rebuildGauges();updateControls();
}

void EcuLoggerWindow::sortParameters()
{
    const auto *d=definition();
    if(!d)return;
    // Move only visual sections. Logical rows remain XML/ECU indices.
    auto *header=parameters_->verticalHeader();
    QVector<int> order;
    for(int i=0;i<parameters_->rowCount();++i)order.append(i);
    const int mode=sort_->currentIndex();
    if(mode)std::stable_sort(order.begin(),order.end(),[d,mode](int a,int b){
        const int cmp=QString::compare(d->parameters[a].name,d->parameters[b].name,Qt::CaseInsensitive);
        return mode==1?cmp<0:cmp>0;
    });
    parameters_->setUpdatesEnabled(false);
    for(int i=0;i<order.size();++i)header->moveSection(header->visualIndex(order[i]),i);
    parameters_->setUpdatesEnabled(true);
}

void EcuLoggerWindow::populateParameters() {
    schemeGraphPending_=false;scheme_=LoggerScheme();setWindowTitle(tr("ECU Logger"));
    graph_->reset({});
    rebuilding_=true;selectionEdited_=false;parameters_->clearContents();parameters_->setRowCount(0);samples_.clear();available_.clear();selected_.clear();units_.clear();cycle_.clear();
    const auto *d=definition();
    if(d){
        const int count=d->parameters.size();parameters_->setRowCount(count);samples_.resize(count);available_.fill(true,count);selected_.fill(0,count);units_.fill(0,count);
        const auto prefix=group();
        selectionEdited_=preferences_->contains(prefix+"selected");
        const auto saved=preferences_->value(prefix+"selected").toStringList();
        for(int i=0;i<count;++i){
            const auto &p=d->parameters[i];
            auto *check=new QTableWidgetItem;
            available_[i]=p.ecuIds.empty()&&(d->subuds||p.masked.empty());
            const bool first=i==0||(d->dual&&p.tcu&&!d->parameters[i-1].tcu);
            selected_[i]=selectionEdited_?saved.contains(p.id):(first&&available_[i]);
            check->setCheckState(selected_[i]?Qt::Checked:Qt::Unchecked);
            if(available_[i])check->setFlags(Qt::ItemIsEnabled|Qt::ItemIsUserCheckable|Qt::ItemIsSelectable);
            else check->setFlags(Qt::NoItemFlags);
            parameters_->setItem(i,0,check);
            auto *name=new QTableWidgetItem(p.name);name->setToolTip(p.id+"\n"+p.description);parameters_->setItem(i,1,name);
            if(p.conversions.size()==1){
                auto *unit=new QTableWidgetItem(p.conversions.front().units);
                unit->setFlags(Qt::ItemIsEnabled|Qt::ItemIsSelectable);
                parameters_->setItem(i,2,unit);
                continue;
            }
            auto *unit=new QComboBox(parameters_);for(const auto &v:p.conversions)unit->addItem(v.units);parameters_->setCellWidget(i,2,unit);
            const auto unitKey=prefix+"units/"+keyPart(p.id);
            if(preferences_->contains(unitKey)){
                const int match=unit->findText(preferences_->value(unitKey).toString());
                if(match>=0)unit->setCurrentIndex(match);
            }
            units_[i]=unit->currentIndex();
            connect(unit,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this,i,unit,unitKey](int index){
                if(index<0||rebuilding_||polling_||busy_||recording()||i>=samples_.size())return;
                units_[i]=index;preferences_->setValue(unitKey,unit->currentText());
                samples_[i].valid=false;samples_[i].seen=false;rebuildGauges();
            });
        }
        protocol_->setToolTip(tr("%1 supported definitions; %2 skipped. Unsupported XML protocols: %3").arg(count).arg(d->skipped).arg(unsupported_.join(", ")));
    }
    rebuilding_=false;sortParameters();filterParameters();rebuildGauges();updateControls();
}
void EcuLoggerWindow::filterParameters() {const auto *d=definition();if(!d)return;for(int i=0;i<d->parameters.size();++i)parameters_->setRowHidden(i,!available_[i]||(!d->parameters[i].name.contains(filter_->text(),Qt::CaseInsensitive)&&!d->parameters[i].id.contains(filter_->text(),Qt::CaseInsensitive)));}
void EcuLoggerWindow::rebuildGauges() {
    while(auto *item=gauges_->takeAt(0)){delete item->widget();delete item;}
    for(auto &s:samples_)s.current=s.minLabel=s.maxLabel=nullptr;
    const auto *d=definition();if(!d)return;int n=0;
    // Mirror visual order without changing polling indices or CSV columns.
    // The search filter hides table rows only, not selected gauges.
    for(int visual=0;visual<parameters_->rowCount();++visual){
        const int i=parameters_->verticalHeader()->logicalIndex(visual);
        if(!selected_[i]||!available_[i])continue;
        auto *card=new QFrame;
        card->setObjectName("loggerGauge");
        card->setFrameShape(QFrame::StyledPanel);
        card->setStyleSheet("QFrame#loggerGauge { background:#25282c; color:#f4f4f4; border:1px solid #444; } QFrame#loggerGauge QLabel {color:#f4f4f4;}");
        auto *l=new QVBoxLayout(card);
        const auto &p=d->parameters[i];
        const auto &v=p.conversions[units_[i]];
        auto *title=new QLabel(p.name+" ("+v.units+")",card);
        title->setTextFormat(Qt::PlainText);title->setWordWrap(true);title->setAlignment(Qt::AlignCenter);
        l->addWidget(title);
        auto *value=new QLabel("--",card);
        auto f=font();f.setPointSize(gaugeSize_);f.setBold(true);
        value->setFont(f);value->setAlignment(Qt::AlignCenter);l->addWidget(value);
        auto *extremes=new QHBoxLayout;
        auto *minLabel=new QLabel("Min: --",card),*maxLabel=new QLabel("Max: --",card);
        extremes->addWidget(minLabel);extremes->addStretch();extremes->addWidget(maxLabel);
        l->addLayout(extremes);card->setMinimumWidth(175);
        minLabel->setVisible(showExtrema_);maxLabel->setVisible(showExtrema_);
        gauges_->addWidget(card,n/gaugeColumns_,n%gaugeColumns_);++n;
        samples_[i].current=value;samples_[i].minLabel=minLabel;samples_[i].maxLabel=maxLabel;
        refreshSample(i);
    }
}
void EcuLoggerWindow::refreshSample(int row){auto &s=samples_[row];if(!s.current)return;const auto *d=definition();if(!d)return;const auto &v=d->parameters[row].conversions[units_[row]];s.current->setText(s.valid?displayNumber(s.value,v.decimals):QStringLiteral("--"));s.minLabel->setText(tr("Min: %1").arg(s.seen?displayNumber(s.minimum,v.decimals):QStringLiteral("--")));s.maxLabel->setText(tr("Max: %1").arg(s.seen?displayNumber(s.maximum,v.decimals):QStringLiteral("--")));}
void EcuLoggerWindow::resetData()
{
    // Reset statistics only; the most recent valid sample remains available
    // to the display and the current CSV cycle. Seed extrema on the next reply.
    for(auto &sample:samples_){
        sample.seen=false;
        sample.minimum=sample.maximum=0;
        if(sample.minLabel)sample.minLabel->setText(tr("Min: %1").arg(QStringLiteral("--")));
        if(sample.maxLabel)sample.maxLabel->setText(tr("Max: %1").arg(QStringLiteral("--")));
    }
}
void EcuLoggerWindow::clearSamples()
{
    resetData();
    for(auto &sample:samples_){
        sample.valid=false;
        sample.value=0;
        if(sample.current)sample.current->setText(QStringLiteral("--"));
    }
}
void EcuLoggerWindow::updateControls(){
    protocol_->setEnabled(!owned_&&!busy_);
    transportSelector_->setEnabled(!ownsTransport()&&!reconnectPending_);
    ecuTarget_->setEnabled(!ownsTransport()&&!reconnectPending_);
    tcuTarget_->setEnabled(!ownsTransport()&&!reconnectPending_);
    // Start includes ECU identification; Stop owns the explicit release path.
    const bool retry=owned_&&fault_&&!awaiting_&&!stopRequested_;
    start_->setText(retry?tr("Retry"):tr("Start"));
    start_->setEnabled((!owned_||retry)&&!busy_&&definition()!=nullptr);
    stop_->setEnabled(owned_&&!stopRequested_&&(!busy_||polling_||awaiting_));
    record_->setEnabled(recording()||polling_);record_->setText(recording()?tr("End log file"):tr("Start log file"));reset_->setEnabled(!samples_.isEmpty());
    parameters_->setEnabled(!busy_&&!polling_&&!recording());updateSessionControls();emit stateChanged();
}
bool EcuLoggerWindow::beginExchange(const Bytes &request, std::uint8_t expected, int pid, QString &error,LoggerRoute route)
{
    lastNrc_=0;timedOut_=false;error.clear();
    const auto *d=definition();
    if(streamActive_||!owned_||!d||request.empty()||awaiting_){error=tr("No available owned interface.");return false;}
    // A second flow filter leaves the primary XML route intact. Bind each
    // request to its own receive ID, including pending and delayed replies.
    const bool info=route==LoggerRoute::VehicleInfo;
    const bool tcu=route==LoggerRoute::Transmission||(route==LoggerRoute::Primary&&d->tcu);
    const bool second=tcu&&d->dual;
    const auto tx=second?d->secondaryTester:(info?0x7e0u:d->tester);
    requestRx_=second?d->secondaryModule:(info?0x7e8u:d->ecu);
    if((tcu&&tcuOffline_)||(!d->dual&&tcu!=d->tcu)||(tcu&&d->subuds)||
       (info&&(!d->can||d->tcu||d->dual||
               !(request==Bytes{9,2}||request==Bytes{9,4}||request==Bytes{9,6}||
                 request==Bytes{0x22,0xf1,0x90}||request==Bytes{0x22,0xf1,0x94})))||
       !loggerEndpoint(d->can,tcu,tx,requestRx_)){
        error=tr("Invalid logger target or address pair. Request blocked.");return false;
    }
    expectedDidLow_=request.size()==3&&request[0]==0x22&&request[1]==0xf1?request[2]:-1;
    const auto frame=d->can?canFrame(tx,request):ssmFrame(static_cast<uint8_t>(requestRx_),static_cast<uint8_t>(tx),request);
    // Mark before writing: an incomplete write can still reach the ECU.
    if(!d->can&&request.size()>1&&request[0]==0xa8&&request[1]==1)streamActive_=true;
    if(frame.empty()||!serial_->write_serial_frame_checked(array(frame))){error=tr("Transmit error. Use Connect to ECU to retry or Disconnect from ECU to release.");return false;}
    rx_.clear();pending_=false;requestSid_=request[0];expected_=expected;expectedPid_=pid;
    requestClock_.start();awaiting_=true;
    return true;
}

EcuLoggerWindow::Reply EcuLoggerWindow::receiveStep(Bytes &response, QString &error)
{
    response.clear();error.clear();
    const auto *d=definition();
    if(!awaiting_||!d){error=tr("No request in progress.");return Reply::Fault;}
    const auto timeout=[&] {
        awaiting_=false;timedOut_=true;
        error=pending_?tr("Response Pending deadline expired. Use Connect to ECU to retry or Disconnect from ECU to release."):tr("No ECU response. Use Connect to ECU to retry or Disconnect from ECU to release.");
        return Reply::Fault;
    };
    const qint64 left=(pending_?5000:1200)-requestClock_.elapsed();
    if(left<=0)return timeout();
    Bytes payload;
    const bool buffered=streamActive_&&ssmPayload(rx_,static_cast<uint8_t>(requestRx_),
                                                  static_cast<uint8_t>(d->tester),payload);
    QByteArray received;
    // Checked Windows reads expose every reply. Scope raw ISO15765 replies
    // for the legacy local fallback as well; never alter other owners' policy.
    SerialPortActions::RawIso15765Replies raw(*serial_);
    if(!buffered&&!serial_->read_serial_frame_checked(static_cast<uint16_t>(qMin<qint64>(20,left)),received)){
        awaiting_=false;error=tr("Receive/transport error. Use Connect to ECU to retry or Disconnect from ECU to release.");return Reply::Fault;
    }
    if(requestClock_.elapsed()>(pending_?5000:1200))return timeout();
    if(d->can){
        if(received.size()!=0&&!canPayload(bytes(received),requestRx_,payload)){
            const auto frame=bytes(received);
            logCanProblem(tr("Unexpected CAN ID or short frame"),Bytes(frame.begin(),frame.begin()+std::min<std::size_t>(4,frame.size())));
            return Reply::Waiting;
        }
    }
    else if(!buffered){
        const auto chunk=bytes(received);rx_.insert(rx_.end(),chunk.begin(),chunk.end());
        if(rx_.size()>8192){awaiting_=false;error=tr("Invalid SSM frame stream.");return Reply::Fault;}
        ssmPayload(rx_,static_cast<uint8_t>(requestRx_),static_cast<uint8_t>(d->tester),payload);
    }
    if(payload.size()>=3&&payload[0]==0x7f&&payload[1]==requestSid_){
        if(diagnostic_&&payload.size()!=3){awaiting_=false;error=tr("Malformed negative response.");return Reply::Fault;}
        if(payload[2]==0x78){pending_=true;return Reply::Waiting;}
        if((requestSid_==9&&expectedPid_==2)||expectedDidLow_==0x90)response=payload;
        lastNrc_=payload[2];awaiting_=false;error=tr("ECU refused request (NRC 0x%1).").arg(payload[2],2,16,QLatin1Char('0'));return Reply::Negative;
    }
    if(!payload.empty()&&payload[0]==expected_&&(expectedPid_<0||(payload.size()>=2&&payload[1]==expectedPid_))&&
       (expectedDidLow_<0||(payload.size()>=3&&payload[2]==expectedDidLow_))){
        awaiting_=false;response=std::move(payload);return Reply::Positive;
    }
    if(d->can&&!payload.empty())logCanProblem(tr("Unexpected service or PID"),payload);
    return Reply::Waiting;
}

// Connection initialization only. Polling uses the same bounded receiver one
// timer tick at a time, without nested user-input event loops.
EcuLoggerWindow::Reply EcuLoggerWindow::exchange(const Bytes &request,std::uint8_t expected,int pid,Bytes &response,QString &error,LoggerRoute route)
{
    if(!beginExchange(request,expected,pid,error,route))return Reply::Fault;
    while(awaiting_){
        const auto result=receiveStep(response,error);
        if(result!=Reply::Waiting)return result;
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents,1);
        QThread::msleep(1);
    }
    error=tr("Request cancelled unexpectedly.");return Reply::Fault;
}

Bytes EcuLoggerWindow::valueRequest(int row) const
{
    const auto *d=definition();
    if(!d||row<0||row>=d->parameters.size()||!available_[row])return {};
    const auto &p=d->parameters[row];
    if(d->id=="OBD")return {1,static_cast<uint8_t>(p.pid)};
    if(p.byEcu.empty()&&p.masked.empty())return ssmRequest(p.addresses);
    const auto *found=addressFor(p,(d->dual&&p.tcu?tcuId_:ecuId_).toStdString());
    return found?ssmRequest(*found):Bytes();
}

// Returns 1 when the value was converted, 0 when the response length/structure
// is invalid (a fault: the frame cannot be trusted and must never be shown as
// a value), and -1 when only this parameter's conversion failed (bad formula or
// storage, e.g. division by zero). A -1 must not stop acquisition: the caller
// marks that single value invalid and keeps polling, while a 0 still fails the
// whole exchange like a short or misaligned frame.
int EcuLoggerWindow::convertValue(int row,const Bytes &response,double &value,QString &error) const
{
    return convertValueAt(row,units_[row],response,value,error);
}
// The verification trail needs the value a calculated dependency actually
// references: the (row, unit) pair can differ from the unit displayed for
// that channel (review R10). Same conversion path as convertValue, explicit
// unit, with a bounds check because the trail walks arbitrary references.
int EcuLoggerWindow::convertValueAt(int row,int unit,const Bytes &response,double &value,QString &error) const
{
    const auto *d=definition();
    if(!d||row<0||row>=d->parameters.size())return 0;
    const auto &p=d->parameters[row];
    if(unit<0||unit>=p.conversions.size())return 0;
    const auto &c=p.conversions[unit];
    Bytes data;double raw=0;
    if(d->subuds)data=response;
    else if(!valueBytes(response,d->id=="OBD",unsigned(qMax(0,p.pid)),c.type.width,data)){
        error=tr("Invalid length for %1.").arg(p.name);return 0;
    }
    // <address bit="N">: a single-bit test on the raw bytes (RomRaider),
    // ignoring the formula and storage type. p.bit<0 falls through.
    if(bitTest(data,p.bit,value))return 1;
    if(!decode(data,c.type,raw)){
        error=tr("Invalid storage type for %1.").arg(p.name);return -1;
    }
    if(!evaluate(c.expression.toStdString(),raw,value)){
        error=tr("Conversion failed for %1.").arg(p.name);return -1;
    }
    return 1;
}

QString EcuLoggerWindow::identityText() const
{
    QString text;
    if(!ecuId_.isEmpty())text=(definition()&&definition()->tcu?tr("TCU ID: %1"):tr("ECU ID: %1")).arg(ecuId_);
    if(!tcuId_.isEmpty())text+=tr(" | TCU ID: %1").arg(tcuId_);
    if(!calId_.isEmpty()){
        if(!text.isEmpty())text+=" | ";
        text+=tr("CAL ID: %1").arg(calId_);
    }
    return text;
}

void EcuLoggerWindow::clearIdentity()
{
    tcuId_.clear();ecuId_.clear();calId_.clear();cvn_.clear();vin_.clear();
    identityLabel_->setText(QString());
    identityLabel_->setToolTip(QString());
}

void EcuLoggerWindow::updateAvailability()
{
    const auto *d=definition();if(!d)return;
    rebuilding_=true;
    for(int i=0;i<available_.size();++i){
        const auto &p=d->parameters[i];
        if(!available_[i])selected_[i]=0;
        parameters_->item(i,0)->setCheckState(selected_[i]?Qt::Checked:Qt::Unchecked);
        if(available_[i])parameters_->item(i,0)->setFlags(Qt::ItemIsEnabled|Qt::ItemIsUserCheckable|Qt::ItemIsSelectable);
        else parameters_->item(i,0)->setFlags(Qt::NoItemFlags);
        const QString qualification=!owned_?tr("XML candidate. Support is checked on connection."):
            !available_[i]?tr("Not applicable to this ECU."):
            (!p.masked.empty()||d->subuds)?tr("ROM ID mapping in XML."):
            (d->id=="SSM"&&p.ecuByte<0?(p.ecuIds.empty()?tr("XML candidate: no ECU-specific capability bit; verify the definition against the ECU."):tr("Exact ECU ID mapping in XML.")):tr("ECU reports support."));
        parameters_->item(i,1)->setToolTip(p.id+"\n"+p.description+"\n"+qualification);
    }
    rebuilding_=false;filterParameters();rebuildGauges();
}

void EcuLoggerWindow::traceVin(const Bytes &request,const Bytes &response,const QString &error)
{
    const bool uds=request[0]==0x22;
    QString reason=error;
    if(reason.isEmpty()){
        if(response.size()!=20)reason=tr("Expected 20 bytes");
        else if(!uds&&response[2]!=1)reason=tr("Unexpected record number");
        else if(vehicleVin(response,uds).empty())reason=tr("Invalid VIN characters or all zeros");
        else reason=tr("Accepted");
    }
    debugLog("vin",QStringLiteral("TX=%1 RX=%2 length=%3 result=%4")
        .arg(QString::fromLatin1(array(request).toHex(' ').toUpper()))
        .arg(QString::fromLatin1(array(response).toHex(' ').toUpper()))
        .arg(int(response.size())).arg(reason));
}

bool EcuLoggerWindow::readVehicleInfo(QString &error)
{
    const auto *d=definition();
    if(!d||!d->can)return true;
    const bool engine=d->subuds||d->id=="SSM";
    const bool alternate=engine&&!d->tcu&&(d->tester!=0x7e0||d->ecu!=0x7e8);
    if(alternate){
        if(!serial_->add_iso15765_filter_checked(0x7e0,0x7e8)){
            debugLog("identity",tr("OBD filter unavailable. Continuing on the selected ECU route."));
            return true;
        }
        debugLog("identity",tr("CAL ID, CVN and VIN source: OBD 7E0/7E8. ECU ID uses the selected logger route."));
    }
    // A transport failure or unresolved Response Pending cannot be followed
    // by a new exchange. A missing optional identifier is not an ECU ID.
    auto query=[&](const Bytes &request,const QString &label,QString &field){
        const bool uds=request[0]==0x22;
        Bytes response;
        const auto result=exchange(request,uds?0x62:0x49,request[1],response,error,alternate?LoggerRoute::VehicleInfo:LoggerRoute::Primary);
        if(debugLog_.isOpen()&&(request[1]==2||(uds&&request[2]==0x90)))
            traceVin(request,response,error);
        if(result==Reply::Fault&&(!timedOut_||pending_))return false;
        if(result!=Reply::Positive){
            debugLog("identity",tr("%1 unavailable: %2").arg(label).arg(result==Reply::Fault?tr("timeout"):error));
            error.clear();
            return true;
        }
        std::string value;
        if(uds&&request[2]==0x94){
            // RH850 identifies the calibration using DID F194 on the OBD pair.
            if(response.size()>=9&&response.size()<=19){
                value.assign(response.begin()+3,response.end());
                while(!value.empty()&&(value.back()==0||value.back()==' '))value.pop_back();
                if(value.size()<6||value.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz")!=std::string::npos)value.clear();
            }
        }else if(uds||request[1]==2)value=vehicleVin(response,uds);
        else if(request[1]==4)value=obdCalId(response);
        else value=obdCvn(response);
        if(value.empty()){
            // Optional identifiers may be absent on any market.
            debugLog("identity",tr("Invalid %1 response.").arg(label));
        }else field=QString::fromStdString(value);
        return true;
    };
    if(!query({9,4},tr("CAL ID"),calId_))return false;
    if(!engine&&timedOut_)return true; // Keep standalone OBD's timeout behavior.
    if(!query({9,6},tr("CVN"),cvn_))return false;
    if(!engine)return true;
    if(!query({9,2},tr("VIN"),vin_))return false;
    if(d->subuds&&d->id=="RH850"&&calId_.isEmpty()&&!query({0x22,0xf1,0x94},tr("CAL ID"),calId_))return false;
    if(d->subuds&&vin_.isEmpty()&&!query({0x22,0xf1,0x90},tr("VIN"),vin_))return false;
    return true;
}

bool EcuLoggerWindow::initializeEcu(QString &error)
{
    const auto *d=definition();if(!d)return false;
    tcuOffline_=false;
    available_.fill(false,d->parameters.size());
    if(d->subuds){
        // Read legislated OBD information before entering the extended UDS session.
        if(!readVehicleInfo(error))return false;
        Bytes response;
        if(exchange({0x10,0x03},0x50,0x03,response,error)!=Reply::Positive)return false;
        if(exchange({0x22,0xf1,0x82},0x62,0xf1,response,error)!=Reply::Positive)return false;
        const auto id=subudsEcuId(response);
        if(id.empty()){error=tr("Invalid SUBUDS ECU ID reply.");logCanProblem(error,response);return false;}
        ecuId_=QString::fromStdString(id);
        identityLabel_->setText(tr("ECU ID: %1").arg(ecuId_));
        // Select All can include channels for other ROMs before identification.
        // The common availability pass unchecks them before building the DID plan.
        for(int i=0;i<available_.size();++i)
            available_[i]=addressFor(d->parameters[i],id)!=nullptr;
        if(diagnosticsOnly_){updateAvailability();return true;}
        if(available_.indexOf(true)<0){
            noApplicableSelection_=true;
            error=tr("No SUBUDS definitions for ECU ID %1.").arg(ecuId_);
            return false;
        }
    }else{
        // Query each controller independently. Never share PID maps, SSM
        // capability bytes or ECU-specific address mappings between modules.
        for(int pass=0;pass<(d->dual?2:1);++pass){
            const bool secondary=pass!=0;
            const bool tcu=d->tcu||secondary;
            const auto route=tcu?LoggerRoute::Transmission:LoggerRoute::Engine;
            auto missingTcu=[&](Reply result){
                // Only a missing secondary controller may degrade to ECU-only.
                // Pending, adapter faults and corrupt handshakes remain fatal.
                if(!secondary||stopRequested_||!((result==Reply::Fault&&timedOut_&&!pending_)||
                   (result==Reply::Negative&&(lastNrc_==0x11||lastNrc_==0x12||lastNrc_==0x31))))return false;
                tcuOffline_=true;
                logEvent(tr("TCU unavailable. Continuing with ECU only. ")+error);
                error.clear();
                return true;
            };
            if(d->id=="OBD"){
                int maxPid=0;
                for(const auto &p:d->parameters)if(p.tcu==tcu)maxPid=qMax(maxPid,p.pid);
                for(int base=0;base<maxPid&&base<=224;base+=32){
                    Bytes map;const auto result=exchange(Bytes{1,static_cast<uint8_t>(base)},0x41,base,map,error,route);
                    if(base==0&&missingTcu(result))break;
                    if(result!=Reply::Positive)return false;
                    if(map.size()!=6){error=tr("Invalid OBD supported-PID response.");logCanProblem(error,map);return false;}
                    for(int i=0;i<d->parameters.size();++i){
                        const auto &p=d->parameters[i];
                        if(p.tcu==tcu&&obdSupported(map,unsigned(base),unsigned(p.pid)))available_[i]=true;
                    }
                    if(!obdSupported(map,unsigned(base),unsigned(base+32)))break;
                }
                if(!secondary&&available_.indexOf(true)>=0&&!readVehicleInfo(error))return false;
            }else{
                Bytes init;const auto result=exchange(Bytes{static_cast<uint8_t>(d->can?0xaa:0xbf)},d->can?0xea:0xff,-1,init,error,route);
                if(missingTcu(result))break;
                if(result!=Reply::Positive)return false;
                const auto id=ssmEcuId(init,d->can);
                if(id.empty()){error=tr("Invalid SSM initialization: no valid ECU ID.");logCanProblem(error,init);return false;}
                ssmInitLength_[tcu]=int(init.size())-1;
                if(secondary)tcuId_=QString::fromStdString(id);
                else ecuId_=QString::fromStdString(id);
                if(d->can&&!secondary&&!readVehicleInfo(error))return false;
                for(int i=0;i<d->parameters.size();++i){
                    const auto &p=d->parameters[i];
                    if(p.tcu!=tcu)continue;
                    available_[i]=p.masked.empty()?ssmAvailable(init,id,p.ecuIds,p.ecuByte,p.ecuBit):
                        addressFor(p,id)&&ssmAvailable(init,id,{},p.ecuByte,p.ecuBit);
                }
            }
        }
        if(d->id=="SSM")filterCalculated();
        if(diagnosticsOnly_){updateAvailability();return true;}
        if(d->id=="SSM"){
            if(!d->dual&&!d->tcu&&!selectionEdited_){
                const auto saved=savedLoggerSelection(profileFile_,ecuId_,d->id);
                if(!saved.isEmpty())for(int i=0;i<selected_.size();++i)selected_[i]=available_[i]&&saved.contains(d->parameters[i].id);
            }
        }
        if(d->dual){
            for(bool tcu:{false,true}){
                int first=-1;bool selected=false;
                for(int i=0;i<d->parameters.size();++i)if(available_[i]&&d->parameters[i].tcu==tcu){
                    if(first<0)first=i;
                    if(selected_[i])selected=true;
                }
                if(tcu&&(first<0||(!selected&&selectionEdited_))){
                    if(!tcuOffline_)logEvent(tr("No selected TCU channels are available. Polling ECU only."));
                    continue;
                }
                if(first<0||(!selected&&selectionEdited_)){
                    noApplicableSelection_=true;
                    error=tr("ECU + TCU requires an available parameter from each controller.");return false;
                }
                if(!selected)selected_[first]=1;
            }
        }
    }
    const int first=available_.indexOf(true);
    if(first>=0){
        bool selected=false;for(int i=0;i<selected_.size();++i)if(available_[i]&&selected_[i])selected=true;
        if(!selected&&selectionEdited_){
            noApplicableSelection_=true;
            error=tr("No selected channels are available for this ECU.");return false;
        }
        if(!selected)selected_[first]=1;
    }
    if(first<0){noApplicableSelection_=true;error=tr("No applicable parameters for the connected ECU in this XML.");return false;}
    updateAvailability();
    // During auto-reconnect the ECU identity is validated BEFORE temporary
    // logger DIDs are installed, so a different ECU that answers the handshake
    // is never written to (the DIDs would carry the previous session's plan).
    if(d->subuds&&!reconnectEcuId_.isEmpty()&&ecuId_!=reconnectEcuId_){
        error=tr("Auto-reconnect: a different ECU responded (expected %1, got %2). Temporary definitions were not installed.").arg(reconnectEcuId_).arg(ecuId_);
        return false;
    }
    return !d->subuds||configureSubuds(error);
}

bool EcuLoggerWindow::configureSubuds(QString &error)
{
    const auto *d=definition();
    const auto id=ecuId_.toStdString();
    std::vector<std::vector<std::uint32_t>> channels;
    for(int i=0;i<selected_.size();++i){
        if(!selected_[i]||!available_[i])continue;
        const auto *addresses=addressFor(d->parameters[i],id);
        if(!addresses){error=tr("Missing SUBUDS address.");return false;}
        channels.push_back(*addresses);
    }
    if(!pages_.build(channels,d->id=="MPC574XR")){
        error=tr("Invalid SUBUDS channel definition.");return false;
    }
    if(pages_.size()>1)logEvent(tr("SUBUDS: %1 sequential groups per cycle.").arg(pages_.size()));
    pages_.installed=installPlan(pages_.plan(),error);
    return pages_.installed;
}

bool EcuLoggerWindow::installPlan(const SubudsPlan &plan,QString &error)
{
    if(stopRequested_)return false;
    // Clear temporary logger definitions only after the ECU and plan match.
    Bytes response;
    if(exchange({0x2c,0x03},0x6c,0x03,response,error)!=Reply::Positive)return false;
    if(response.size()!=2){error=tr("Invalid clear-DID response.");logCanProblem(error,response);return false;}
    for(const auto &frame:plan.definitions){
        if(stopRequested_){error=tr("Stopped during DID setup.");return false;}
        if(exchange(frame,0x6c,0x02,response,error)!=Reply::Positive)return false;
        if(response!=Bytes{0x6c,0x02,frame[2],frame[3]}){
            error=tr("Unexpected SUBUDS definition acknowledgement.");logCanProblem(error,response);return false;
        }
    }
    return true;
}
bool EcuLoggerWindow::openAndInitialize(QString &error)
{
    noApplicableSelection_=false;
    const auto *d=definition();if(!d)return false;
    // Check both routes before touching the adapter, including reconnect.
    if(!loggerEndpoint(d->can,d->tcu,d->tester,d->ecu)||
       (d->subuds&&(d->tcu||d->dual||!d->can))||
       (d->dual&&(d->tcu||!loggerEndpoint(d->can,true,d->secondaryTester,d->secondaryModule)))){
        error=tr("Invalid ECU/TCU route in logger definition.");return false;
    }
    for(const auto &p:d->parameters)if(!d->dual&&p.tcu!=d->tcu){
        error=tr("Parameter belongs to another controller.");return false;
    }
    // No reset or release of an existing connection, even if opening fails.
    serial_->set_serial_port_list(QStringList()<<port_);serial_->set_add_ssm_header(false);serial_->set_add_iso9141_header(false);serial_->set_add_iso14230_header(false);serial_->set_is_iso14230_connection(false);serial_->set_is_can_connection(false);serial_->set_is_iso15765_connection(d->can);serial_->set_is_29_bit_id(false);serial_->set_can_speed("500000");serial_->set_serial_port_baudrate("4800");serial_->set_serial_port_parity(QSerialPort::NoParity);serial_->set_iso15765_source_address(d->tester);serial_->set_iso15765_destination_address(d->ecu);
    error.clear();
    ++connectionEpoch_;
    owned_=serial_->open_serial_port_checked(error);
    if(owned_){
        const auto previousAvailability=available_;
        const auto previousSelection=selected_;
        clearIdentity();clearSamples();
        if(d->dual&&d->can&&!serial_->add_iso15765_filter_checked(d->secondaryTester,d->secondaryModule)){
            error=tr("The adapter cannot add the TCU CAN filter. Select one module.");
            connected_=false;
        }else connected_=initializeEcu(error);
        fault_=!connected_;
        if(!connected_){
            if(d->dual){
                // A partial handshake must not erase the other controller’s profile.
                available_=previousAvailability;selected_=previousSelection;clearIdentity();
                return false;
            }
            // A failed handshake has no matching list. Restore editable SUBUDS
            // candidates for the next attempt without borrowing any address.
            if(d->subuds&&available_.indexOf(true)<0)available_.fill(true,available_.size());
            // A timeout must not erase the selection needed for Retry.
            if(available_.indexOf(true)<0)filterParameters();
            else updateAvailability();
        }
    }
    return connected_;
}

bool EcuLoggerWindow::connectEcu(){
    if(busy_||awaiting_||stopRequested_)return false;
    if(owned_&&fault_){
        disconnectEcu();
        if(owned_)return false;
    }
    if(owned_)return connected_;
    const auto revision=revision_;
    const QString blocked=acquireGuard_?acquireGuard_():tr("Transport ownership is unavailable.");
    if(!blocked.isEmpty()){QMessageBox::warning(this,tr("Adapter busy"),blocked);return false;}
    if(revision_!=revision){setStatus(tr("Source changed. Review the protocol and parameters, then connect again."));return false;}
    if(!serial_->isDirectConnection()){QMessageBox::warning(this,tr("ECU Logger"),tr("This logger requires a local interface. The remote transport has no exclusive ownership contract."));return false;}
    if(serial_->is_serial_port_open()||serial_->get_is_comm_busy()){QMessageBox::warning(this,tr("Adapter busy"),tr("Disconnect the current adapter owner first. No connection was changed."));return false;}
    const auto *d=definition();if(!d||port_.isEmpty()){QMessageBox::warning(this,tr("ECU Logger"),tr("Select an interface and logger XML first."));return false;}
    if(!diagnosticsOnly_&&(d->subuds||selectionEdited_)&&selected_.indexOf(1)<0){
        setStatus(tr("Select at least one parameter before starting."));return false;
    }
    beforeConnect_=selected_;
    beginConsoleSession();
    logEvent(tr("Connecting: %1").arg(d->id));
    autoReconnectAttempts_=0;reconnectPending_=false;reconnectTimer_.stop();reconnectStabilizing_=false;recordingBeforeFault_=false;
    reconnectEcuId_.clear();reconnectCalId_.clear();reconnectCvn_.clear();reconnectVin_.clear();
    busy_=true;fault_=false;connected_=false;updateControls();setStatus(tr("Opening interface..."));
    QString error;
    openAndInitialize(error);
    busy_=false;
    if(connected_){
        int candidates=0;for(int i=0;i<available_.size();++i)if(available_[i]&&d->id=="SSM"&&d->parameters[i].ecuIds.empty()&&d->parameters[i].masked.empty()&&d->parameters[i].ecuByte<0)++candidates;
        if(candidates)emit LOG_W(tr("ECU Logger: %1 generic XML candidates without an ECU capability bit; check definition compatibility.").arg(candidates),true,true);
        const QString info=tr("Connected | %1 | %2 applicable parameters (%3 XML-only) | %4 skipped definitions").arg(d->id).arg(available_.count(true)).arg(candidates).arg(d->skipped);
        identityLabel_->setText(identityText());
        identityLabel_->setToolTip(info);setStatus(info);emit LOG_I(tr("ECU Logger: ")+info,true,true);
        debugLog("connect",tr("connected: %1 | %2").arg(d->id).arg(identityText()));
    }
    else{if(error.isEmpty())error=tr("ECU initialization failed.");setStatus(error+(owned_?tr(" Use the Connect menu to retry or disconnect."):QString()));}
    updateControls();
    if(!connected_){
        debugLog("connect",tr("failed: %1").arg(statusText_));
        logEvent(statusText_);
        if(!noApplicableSelection_){
            emit LOG_W(tr("ECU Logger: ")+statusText_,true,true);
            QMessageBox::warning(this,tr("ECU Logger"),statusText_);
        }
    }
    else if(diagnosticsOnly_)setStatus(tr("Connected for diagnostics."));
    else startPolling();
    return connected_;
}
void EcuLoggerWindow::disconnectEcu()
{
    // Cancel any pending auto-reconnect FIRST: an explicit disconnect wins even
    // when the adapter is already gone (owned_ == false after a failed reopen),
    // so a stale timer callback can never reopen it afterwards.
    reconnectPending_=false;reconnectTimer_.stop();
    auto restoreCandidates=[this]{
        if(!definition())return;
        // Stopped rows are XML candidates, never a capability map for the next car.
        // Restore only choices removed by identification, not edits to visible rows.
        for(int i=0;i<selected_.size()&&i<beforeConnect_.size();++i)
            if(!available_[i])selected_[i]=beforeConnect_[i];
        beforeConnect_.clear();
        available_.fill(true,selected_.size());
        tcuOffline_=false;
        updateAvailability();
    };
    if(!owned_&&!busy_&&beforeConnect_.size())restoreCandidates();
    if(!owned_)return;
    ++connectionEpoch_;
    if(!busy_)diagnostic_=0;
    stopRequested_=true;
    reconnectStabilizing_=false;recordingBeforeFault_=false;
    reconnectEcuId_.clear();reconnectCalId_.clear();reconnectCvn_.clear();reconnectVin_.clear();
    if(polling_)stopPolling();
    if(busy_||awaiting_){
        setStatus(tr("Stopping after current request..."));updateControls();return;
    }
    busy_=true;updateControls();
    const bool released=stopStream()&&serial_->release_serial_port_checked();
    connected_=false;owned_=!released;fault_=!released;busy_=false;stopRequested_=false;
    autoReconnectAttempts_=0;
    clearIdentity();clearSamples();
    if(released)restoreCandidates();
    setStatus(released?tr("Stopped. Adapter released."):tr("Adapter release failed. Check the interface, then retry from the Connect menu."));
    updateControls();
    logEvent(statusText_);
    finishClose(released);
    if(!released)QMessageBox::warning(this,tr("ECU Logger"),statusText_);
}

// Bounded auto-reconnect after a transport fault (adapter loss, ECU sleep,
// host resume from sleep). Three attempts with a fixed backoff; every step
// is logged. Data-stage faults never reach this path. A pending attempt is
// cancelled by close, reject and disconnect - before any ownership check -
// so the adapter is never reopened after the logger stopped owning the
// session, even when a failed attempt already released it.
void EcuLoggerWindow::scheduleReconnect()
{
    if(stopRequested_||!fault_||reconnectPending_)return;
    reconnectPending_=true;
    // A cancellable member timer instead of a detached singleShot: rescheduling
    // restarts it (a stale callback can never fire after a cancel or consume a
    // newly scheduled attempt) and every cancel path stops it cleanly.
    reconnectTimer_.start(reconnectBackoffMs_);
}

void EcuLoggerWindow::attemptReconnect()
{
    if(!reconnectPending_)return;
    reconnectPending_=false;
    if(!fault_||stopRequested_||closing_||busy_||awaiting_||polling_||!definition())return;
    // Review R12/S01: never end auto-reconnect with the interface still held
    // by the logger and no working path forward - not when the attempts are
    // exhausted, not when a successful re-initialization turns out to belong
    // to a different ECU, and not when the interface or definition changed.
    // Release through the normal disconnect path; if that release fails, stay
    // in Fault with Retry available and the explicit release-failure warning
    // (disconnectEcu shows it). The state afterwards is consistent:
    // released -> owned_=false, fault_=false, Start available;
    // release failed -> owned_=true, fault_=true, Retry/Disconnect work.
    const auto terminalFailure=[&](const QString &base){
        const bool held=owned_;
        if(held)disconnectEcu();
        const QString note=!held?tr(" Use Connect to ECU to retry.")
                        :!owned_?tr(" The interface was released. Use Connect to ECU to retry.")
                                :tr(" The interface could not be released. Use Connect to ECU to retry or Disconnect from ECU.");
        setStatus(base+note);
        logEvent(statusText_);
        debugLog("connect",statusText_);
        updateControls();
    };
    if(autoReconnectAttempts_>=autoReconnectMax_){
        terminalFailure(tr("Auto-reconnect failed after %1 attempts.").arg(autoReconnectMax_));
        emit LOG_W(tr("ECU Logger: ")+statusText_,true,true);
        return;
    }
    // Preserve the original session identity across ALL attempts: a failed
    // initialization clears ecuId_/calId_/cvn_/vin_ (openAndInitialize starts
    // every open with a fresh session), so the expected identity is captured
    // once, before the first attempt, and is never re-read from the cleared
    // state of a later one.
    if(autoReconnectAttempts_==0){
        reconnectTcuId_=tcuId_;
        reconnectEcuId_=ecuId_;reconnectCalId_=calId_;reconnectCvn_=cvn_;reconnectVin_=vin_;
    }
    ++autoReconnectAttempts_;
    const QString attempt=tr("Auto-reconnect %1 of %2...").arg(autoReconnectAttempts_).arg(autoReconnectMax_);
    beginConsoleSession();
    logEvent(attempt);
    debugLog("connect",attempt);
    const unsigned prevRevision=revision_;
    const QString prevPort=port_;
    busy_=true;updateControls();
    QString error;
    bool reopened=false;
    if(owned_&&(!stopStream()||!serial_->release_serial_port_checked())){
        error=tr("Cannot release the interface before auto-reconnect.");
    }else{
        owned_=false;
        // Re-check exclusive ownership immediately before reopening: another
        // FastECU operation could have taken the adapter during the fault, and
        // a ROM read/write must never be interrupted by the logger.
        const QString blocked=acquireGuard_?acquireGuard_():tr("Transport ownership is unavailable.");
        if(!blocked.isEmpty()||serial_->is_serial_port_open()||serial_->get_is_comm_busy())
            error=tr("Auto-reconnect paused: the interface is busy with another operation.");
        else
            reopened=openAndInitialize(error);
    }
    busy_=false;
    if(reopened){
        if(revision_!=prevRevision||port_!=prevPort){
            terminalFailure(tr("Auto-reconnect stopped: the interface or definition changed."));
            return;
        }
        if(!tcuOffline_&&!reconnectTcuId_.isEmpty()&&tcuId_!=reconnectTcuId_){
            terminalFailure(tr("Auto-reconnect stopped: a different TCU responded."));
            return;
        }
        if(!reconnectEcuId_.isEmpty()&&ecuId_!=reconnectEcuId_){
            terminalFailure(tr("Auto-reconnect stopped: a different ECU responded (expected %1, got %2).")
                .arg(reconnectEcuId_).arg(ecuId_.isEmpty()?tr("none"):ecuId_));
            return;
        }
        // Review R11: CAL ID, CVN and VIN are informational on every market -
        // a known-but-different value warns and continues; it never blocks
        // the reconnect by itself. Only the ECU ID above (needed for safe
        // address selection) stops the reconnect.
        const auto identityChanged=[&](const QString &label,const QString &expected,const QString &actual){
            if(!expected.isEmpty()&&!actual.isEmpty()&&actual!=expected){
                const QString warning=tr("Auto-reconnect warning: the %1 changed (expected %2, got %3). Continuing; verify the vehicle identity.")
                    .arg(label).arg(expected).arg(actual);
                logEvent(warning);debugLog("connect",warning);
                emit LOG_W(tr("ECU Logger: ")+warning,true,true);
            }
        };
        identityChanged(tr("CAL ID"),reconnectCalId_,calId_);
        identityChanged(tr("CVN"),reconnectCvn_,cvn_);
        identityChanged(tr("VIN"),reconnectVin_,vin_);
        reconnectStabilizing_=true;reconnectStableCycles_=0;
        const QString info=tr("Reconnected | %1").arg(ecuId_.isEmpty()?tr("not available"):ecuId_);
        setStatus(info);logEvent(info);
        debugLog("connect",tr("reconnected: %1").arg(identityText()));
        identityLabel_->setText(identityText());
        emit LOG_I(tr("ECU Logger: ")+info,true,true);
        updateControls();
        startPolling();
        if(recordingBeforeFault_&&!recording())toggleRecording();
        recordingBeforeFault_=false;
        return;
    }
    if(error.isEmpty())error=tr("Auto-reconnect failed.");
    setStatus(error);logEvent(error);debugLog("connect",error);
    updateControls();
    scheduleReconnect();
}
void EcuLoggerWindow::startGraph()
{
    QStringList names;
    for(int row:cycle_){
        const auto &p=definition()->parameters[row];
        names.append(p.name+" ("+p.conversions[units_[row]].units+")");
    }
    beginSessionCycle(names);
    graph_->reset(names);
    auto layout=scheme_.layout(*definition(),cycle_,units_);
    const bool fromScheme=schemeGraphPending_&&(layout.explicitChecks||!layout.groups.isEmpty());
    schemeGraphPending_=false;
    // Use stable parameter IDs. Changing units or the order of the XML rows
    // must not move a check mark to another signal.
    const auto key=group()+"graphChecked";
    QStringList ids;
    for(int row:cycle_)ids.append(definition()->parameters[row].id);
    const bool saved=preferences_->contains(key);
    if(!fromScheme&&saved){
        const auto selected=preferences_->value(key).toStringList();
        layout.checked.clear();
        for(int i=0;i<ids.size();++i)if(selected.contains(ids[i]))layout.checked.insert(i);
        // No overlap is different from explicitly clearing every checkbox.
        if(!selected.isEmpty()&&layout.checked.isEmpty())
            for(int i=0;i<ids.size()&&i<2;++i)layout.checked.insert(i);
    }
    if(fromScheme||saved||layout.explicitChecks||!layout.groups.isEmpty())
        graph_->setLiveLayout(layout.groups,layout.checked,layout.limits);
    graph_->liveSelectionChanged=[this,key,ids](const QVector<int> &checked){
        // Retain choices for temporarily unavailable or unpolled parameters.
        auto selected=preferences_->value(key).toStringList();
        if(checked.isEmpty())selected.clear();
        else for(const auto &id:ids)selected.removeAll(id);
        for(int col:checked)selected.append(ids[col]);
        preferences_->setValue(key,selected);
    };
    if(fromScheme){
        preferences_->setValue(key,QStringList());
        graph_->liveSelectionChanged(graph_->checkedChannels());
    }
    traceOrder_.clear();
    verifyRaw_.clear();
    graphClock_.start();
}
void EcuLoggerWindow::appendGraph()
{
    LogPoint point{graphClock_.elapsed()/1000.0,{}};
    for(int row:cycle_)
        point.values.push_back(samples_[row].valid?samples_[row].value:std::numeric_limits<double>::quiet_NaN());
    graph_->append(std::move(point));
}
void EcuLoggerWindow::filterCalculated()
{
    const auto &rows=definition()->parameters;
    for(int i=0;i<rows.size();++i)if(rows[i].calculated)
        for(const auto &unit:rows[i].conversions)
            for(const auto &ref:unit.inputs)if(!available_[ref.first])available_[i]=false;
}

void EcuLoggerWindow::planInputs()
{
    wire_.clear();replies_.clear();
    const auto &rows=definition()->parameters;
    QSet<int> seen;
    std::function<void(int,int)> add=[&](int row,int unit){
        if(!rows[row].calculated){
            if(!seen.contains(row)){seen.insert(row);wire_.append(row);}
            return;
        }
        replies_.resize(rows.size());
        for(const auto &ref:rows[row].conversions[unit].inputs)add(ref.first,ref.second);
    };
    for(int row:cycle_)add(row,units_[row]);
}

void EcuLoggerWindow::calculateRows()
{
    if(replies_.isEmpty())return;
    const auto &rows=definition()->parameters;
    std::function<bool(int,int,double&)> read=[&](int row,int unit,double &value){
        const auto &c=rows[row].conversions[unit];
        if(!rows[row].calculated){
            Bytes data;double raw;
            if(!valueBytes(replies_[row],false,0,c.type.width,data))return false;
            // <address bit="N"> inputs contribute the single-bit test, not the formula.
            if(bitTest(data,rows[row].bit,value))return true;
            return decode(data,c.type,raw)&&evaluate(c.expression.toStdString(),raw,value);
        }
        QString expr=c.fragments.first();
        for(int i=0;i<c.inputs.size();++i){
            const auto &ref=c.inputs[i];double input;
            if(!read(ref.first,ref.second,input))return false;
            expr+="("+QString::number(input,'g',17)+")"+c.fragments[i+1];
        }
        return evaluate(expr.toStdString(),0,value);
    };
    for(int row:cycle_)if(rows[row].calculated){
        auto &sample=samples_[row];
        sample.valid=read(row,units_[row],sample.value);
        if(sample.valid){
            sample.minimum=sample.seen?qMin(sample.minimum,sample.value):sample.value;
            sample.maximum=sample.seen?qMax(sample.maximum,sample.value):sample.value;
            sample.seen=true;
        }
        refreshSample(row);
    }
}

bool EcuLoggerWindow::canStream() const
{
    const auto *d=definition();
    return d&&d->fastPoll&&d->id=="SSM"&&!d->can&&!d->dual&&!port_.isEmpty()&&
           serial_&&serial_->isDirectConnection()&&!serial_->hasJ2534Route(port_);
}

bool EcuLoggerWindow::stopStream()
{
    if(!streamActive_)return true;
    bool lost=false;
    const bool quiet=serial_->stopSsmStream(lost);
    if(!quiet&&!lost){
        logEvent(tr("Fast Polling: BREAK or drain failed. Interface retained. Retry Disconnect."));
        return false;
    }
    streamActive_=false;rx_.clear();
    logEvent(lost?tr("Fast Polling: serial device lost. Stream stop unconfirmed."):
                  tr("Fast Polling stopped. Serial line quiet."));
    return true;
}

void EcuLoggerWindow::startPolling()
{
    if(!connected_||fault_||busy_||polling_)return;
    cycle_.clear();for(int i=0;i<selected_.size();++i)if(selected_[i]&&available_[i])cycle_.append(i);
    if(cycle_.isEmpty()){setStatus(tr("Select at least one parameter."));return;}
    planInputs();
    slowCycles_=0;txNs_=rxNs_=waitNs_=decodeNs_=uiNs_=0;cycleClock_.invalidate();
    singleSsm_=false;recovered_=false;diagnostic_=0;cycles_=errors_=reqs_=0;statsCycleNs_=0;cycleStartErrors_=0;statsClock_.start();updateStats(false);
    logStart();
    streamEligible_=streamRequested_&&canStream();
    if(streamEligible_){
        // A stream has no address tags. Never rotate groups or modules under it.
        int addresses=0;
        for(int index:wire_){
            const auto request=valueRequest(index);
            if(request.size()<5){addresses=0;break;}
            addresses+=int((request.size()-2)/3);
        }
        streamEligible_=addresses>0&&addresses<=16;
        logEvent(streamEligible_?tr("Fast Polling: continuous SSM K-Line (A8 01)."):
                 tr("Fast Polling requires 1-16 addresses. Using normal polling."));
    }
    startGraph();
    cursor_=0;polling_=true;setStatus(tr("Reading data"));updateControls();
    debugCycles_=0;debugStatsClock_.invalidate();
    debugLog("poll",tr("start: %1 channel(s) | batch polling: %2").arg(cycle_.size()).arg(batchPolling_?tr("on"):tr("off")));
    startAutoRecording();
    if(polling_)pollTimer_->start(0);
}
void EcuLoggerWindow::stopPolling()
{
    polling_=false;
    streamEligible_=false;
    if(streamActive_){
        if(awaiting_){awaiting_=false;busy_=false;}
        if(!stopStream()){fault_=true;connected_=false;}
    }
    if(temporarilyExcluded_){
        temporarilyExcluded_=false;
        updateAvailability();
    }
    diagnostic_=0;
    showStoppedRate();
    debugLog("poll","stop");
    logEvent(tr("Polling stopped."));
    // A reply already in flight must be consumed before another request can
    // start. In particular SSM A8 does not echo the requested address.
    if(!awaiting_)pollTimer_->stop();
    stopRecording();
    if(owned_&&!fault_)setStatus(awaiting_?tr("Stopping after current request..."):tr("Polling stopped."));
    updateControls();
}
void EcuLoggerWindow::pollOne()
{
    if((!polling_&&!awaiting_)||!owned_||fault_||wire_.isEmpty())return;
    const auto *d=definition();
    const int row=wire_[cursor_];QString error;Bytes response;
    Reply result=Reply::Waiting;
    if(!cycleClock_.isValid())cycleClock_.start();
    const auto stageStart=cycleClock_.nsecsElapsed();
    if(!awaiting_){
        if(!polling_)return;
        busy_=true;updateControls();
        const auto requestStart=cycleClock_.nsecsElapsed();
        uiNs_+=requestStart-stageStart;
        const auto route=d->parameters[row].tcu?LoggerRoute::Transmission:LoggerRoute::Engine;
        const bool obd=d->id=="OBD";
        if(streamActive_){
            // Preserve a second reply already buffered by the previous read.
            requestClock_.start();pending_=timedOut_=false;lastNrc_=0;awaiting_=true;
        }else if(tcuOffline_&&d->parameters[row].tcu){
            groupCount_=1;
            error=tr("TCU unavailable.");
            result=Reply::Negative;
        }else if(d->subuds){
            groupCount_=pages_.count();
            if(!pages_.installed)pages_.installed=installPlan(pages_.plan(),error);
            if(!pages_.installed||stopRequested_||!polling_)result=Reply::Fault;
            else if(beginExchange(pages_.plan().request,0x62,-1,error,route))++reqs_;
            else result=Reply::Fault;
        }else{
            auto request=valueRequest(row);
            groupCount_=1;
            // Continuous mode always needs the entire selection in one frame.
            if(!obd&&!singleSsm_&&(batchPolling_||streamEligible_)&&!request.empty()){
                for(int i=cursor_+1;i<wire_.size();++i){
                    if(d->parameters[wire_[i]].tcu!=d->parameters[row].tcu)break;
                    const auto next=valueRequest(wire_[i]);
                    if(next.size()<5||request.size()+next.size()-2>50)break;
                    request.insert(request.end(),next.begin()+2,next.end());++groupCount_;
                }
            }
            if(streamEligible_&&groupCount_==wire_.size()&&request.size()>=5&&request[0]==0xa8)request[1]=1;
            if(beginExchange(request,obd?0x41:0xe8,obd?d->parameters[row].pid:-1,error,route))++reqs_;else result=Reply::Fault;
        }
        waitStartNs_=cycleClock_.nsecsElapsed();
        txNs_+=waitStartNs_-requestStart;
    } else {
        waitNs_+=stageStart-waitStartNs_;
        result=receiveStep(response,error);
        waitStartNs_=cycleClock_.nsecsElapsed();
        rxNs_+=waitStartNs_-stageStart;
    }
    const auto decodeStart=cycleClock_.nsecsElapsed();
    // Transport-level faults (bounded timeout, read/write error) are the only
    // ones eligible for the bounded auto-reconnect; data-stage failures below
    // (refusals, batch/conversion mismatches) are not.
    // A plain secondary timeout after a successful engine read can be isolated.
    // Keep the original CSV schema. Never infer absence on a driver or pending fault.
    if(d->dual&&d->parameters[row].tcu&&result==Reply::Fault&&timedOut_&&!pending_&&
       polling_&&!stopRequested_&&cursor_>0){
        bool engineRead=false;
        for(int i=0;i<cursor_;++i)
            if(!d->parameters[wire_[i]].tcu&&samples_[wire_[i]].valid)engineRead=true;
        if(engineRead){
            tcuOffline_=true;
            logEvent(tr("TCU timed out. Continuing with ECU only until reconnect."));
            result=Reply::Negative;
            groupCount_=1;
        }
    }
    const bool transportFault=result==Reply::Fault;
    bool diagnosticFault=false;
    if(result==Reply::Waiting){pollTimer_->start(5);return;}
    std::vector<Bytes> batch;
    bool rejectedSingle=false;
    if(d->subuds){
        if(result==Reply::Negative&&lastNrc_==0x31&&!recovered_&&polling_&&!stopRequested_){
            recovered_=true;
            if(recoverSession(error)){
                ++errors_;updateStats(false);busy_=false;updateControls();pollTimer_->start(0);return;
            }
        }else if(result==Reply::Negative&&lastNrc_==0x31&&recovered_&&polling_&&!stopRequested_){
            if(pages_.split()){
                logEvent(tr("SUBUDS group refused after recovery. Retrying smaller groups."));
                ++errors_;updateStats(false);busy_=false;updateControls();pollTimer_->start(subudsInterval_);return;
            }
            rejectedSingle=pages_.excludeSingle();
        }
        if(result==Reply::Negative&&!rejectedSingle)result=Reply::Fault;
        if(result==Reply::Positive&&(!pages_.plan().unpack(response,batch)||batch.size()!=std::size_t(groupCount_))){
            error=tr("Invalid SUBUDS batch length or DID order.");logCanProblem(error,response);result=Reply::Fault;
        }
    }
    const int count=groupCount_;
    if(!d->subuds&&count>1&&result==Reply::Positive){
        std::size_t offset=1;
        for(int i=0;i<count;++i){
            const auto width=d->parameters[wire_[cursor_+i]].addresses.size();
            if(offset+width>response.size())break;
            Bytes part{0xe8};
            part.insert(part.end(),response.begin()+offset,response.begin()+offset+width);
            batch.push_back(part);offset+=width;
        }
        if(batch.size()!=std::size_t(count)||offset!=response.size()){
            error=tr("Invalid SSM group length.");logCanProblem(error,response);
            result=Reply::Negative;
        }
    }
    if(streamActive_&&count==1&&result==Reply::Positive&&
       response.size()!=1+d->parameters[row].addresses.size()){
        result=Reply::Negative;
    }
    if(streamActive_&&result==Reply::Negative){
        streamEligible_=false;
        if(!stopStream()){result=Reply::Fault;error=tr("Cannot stop rejected SSM stream.");}
        else {
            busy_=false;++errors_;updateStats(false);
            logEvent(tr("Fast Polling refused or invalid. Retrying normal SSM polling."));
            updateControls();pollTimer_->start(10);return;
        }
    }
    if(!d->subuds&&count>1&&result==Reply::Negative&&polling_&&!stopRequested_){
        // Discard the whole batch. Retry at the same cursor exactly once in single mode.
        singleSsm_=true;busy_=false;++errors_;updateStats(false);
        logEvent(tr("Grouped SSM read failed. Retrying individual channels."));
        updateControls();pollTimer_->start(10);return;
    }
    // Only a matched, individual reply can identify a bad channel safely.
    // Keep the CSV schema and the user's selection intact until reconnect.
    // Review F1: the last channel is excluded too - when wire_ empties,
    // pollOne stops cleanly with an explicit message instead of erroring
    // forever. An excluded channel is not a transport fault: no auto-reconnect
    // is started for it.
    const bool individual=!d->subuds&&count==1;
    bool exclude=(tcuOffline_&&d->parameters[row].tcu)||rejectedSingle||(individual&&result==Reply::Negative&&lastNrc_==0x31);
    std::vector<double> values(count);
    std::vector<char> computed(count,1);
    if(result==Reply::Positive){
        int bad=0;
        for(int i=0;i<count;++i){
            const int kind=convertValue(wire_[cursor_+i],(d->subuds||count>1)?batch[i]:response,values[i],error);
            if(kind==0){
                // A short or misaligned frame cannot be trusted: fail the exchange.
                if(!d->subuds)logCanProblem(error,response);
                exclude=individual;
                result=exclude?Reply::Negative:Reply::Fault;break;
            }
            // kind<0: only this parameter's formula/storage failed (e.g. division
            // by zero). Mark that single value invalid and keep the rest polling.
            if(kind<0){computed[i]=0;++bad;}
        }
        if(bad)debugLog("convert",tr("%1 of %2 value(s) not computable this exchange; last: %3").arg(bad).arg(count).arg(error));
    }
    decodeNs_+=cycleClock_.nsecsElapsed()-decodeStart;
    const auto uiStart=cycleClock_.nsecsElapsed();
    if(result==Reply::Positive)recovered_=false;
    // Capture the exact raw bytes convertValue() consumed while the debug log
    // is open (independent RAW -> CSV verification trail). Review S03: the
    // trace needs these bytes even when the ring log failed and closed - the
    // two files are independent. A no-op when both are closed, so acquisition
    // performance is unaffected by default.
    const bool captureRaw=(debugLog_.isOpen()||trace_.isOpen())&&result!=Reply::Fault;
    if(captureRaw&&int(verifyRaw_.size())<d->parameters.size())verifyRaw_.resize(d->parameters.size());
    if(result!=Reply::Fault)for(int i=0;i<count;++i){
        const int index=wire_[cursor_+i];
        if(!replies_.isEmpty())replies_[index]=result==Reply::Positive?(count>1?batch[i]:response):Bytes{};
        if(captureRaw)verifyRaw_[index]=result==Reply::Positive?((d->subuds||count>1)?batch[i]:response):Bytes{};
        auto &sample=samples_[index];sample.valid=result==Reply::Positive&&computed[i];
        if(sample.valid){
            const auto value=values[i];
            sample.value=value;
            if(!sample.seen){sample.minimum=sample.maximum=value;sample.seen=true;}
            else{sample.minimum=qMin(sample.minimum,value);sample.maximum=qMax(sample.maximum,value);}
        }
        refreshSample(index);
    }
    uiNs_+=cycleClock_.nsecsElapsed()-uiStart;
    if(result!=Reply::Fault&&polling_&&!stopRequested_&&diagnostic_&&cursor_+count==wire_.size()){
        if(!stopStream()){error=tr("Cannot pause Fast Polling for diagnostics.");result=Reply::Fault;}
        else if(!runDiagnostic(error)){result=Reply::Fault;diagnosticFault=true;}
        diagnostic_=0;
    }
    if(result==Reply::Fault||result==Reply::Negative){++errors_;updateStats(false);}
    busy_=false;
    if(result==Reply::Fault){
        fault_=true;connected_=false;reconnectStabilizing_=false;
        for(int i=0;i<samples_.size();++i){samples_[i].valid=false;refreshSample(i);}
        const bool wasRecording=recording();
        logEvent(error);stopPolling();setStatus(error);emit LOG_W(tr("ECU Logger: ")+error,true,true);
        if(stopRequested_){recordingBeforeFault_=false;disconnectEcu();if(!owned_)setStatus(tr("Stopped: %1").arg(error));}
        else if(diagnosticFault){recordingBeforeFault_=wasRecording;scheduleReconnect();}
        else if(transportFault){recordingBeforeFault_=wasRecording;scheduleReconnect();}
        else recordingBeforeFault_=false;
        updateControls();return;
    }
    if(result==Reply::Negative){setStatus(error);logEvent(error);}
    if(stopRequested_){disconnectEcu();return;}
    if(exclude){
        logEvent(tr("Excluded %1 until reconnect. CSV cells will remain empty.").arg(d->parameters[row].name));
        // Only the active session changes. Keep selected_ and cycle_ for retry and CSV.
        if(polling_){
            temporarilyExcluded_=true;
            rebuilding_=true;
            parameters_->item(row,0)->setCheckState(Qt::Unchecked);
            parameters_->item(row,1)->setToolTip(tr("Excluded until reconnect: %1").arg(error));
            rebuilding_=false;
        }
        wire_.erase(wire_.begin()+cursor_);
    }else{
        if(d->subuds)pages_.advance();
        cursor_+=count;
    }
    if(cursor_==wire_.size()){
        cursor_=0;
        if(polling_){
            const auto calcStart=cycleClock_.nsecsElapsed();
            calculateRows();
            const auto graphStart=cycleClock_.nsecsElapsed();
            decodeNs_+=graphStart-calcStart;
            appendGraph();
            uiNs_+=cycleClock_.nsecsElapsed()-graphStart;
            // Only a fully successful cycle proves the link is stable: a cycle
            // whose error count grew (negative responses, session recovery)
            // breaks the streak instead of counting toward the budget reset,
            // so a connection that initializes but keeps dropping its first
            // polls cannot reconnect forever.
            if(reconnectStabilizing_){
                if(errors_==cycleStartErrors_){
                    if(++reconnectStableCycles_>=reconnectStableNeeded_){
                        autoReconnectAttempts_=0;reconnectStabilizing_=false;
                    }
                }else reconnectStableCycles_=0;
            }
            cycleStartErrors_=errors_;
        }
        const auto csvStart=cycleClock_.nsecsElapsed();
        // Review R09: one stamp per completed cycle - the CSV row and its RAW
        // trace row share it exactly.
        const QString cycleStamp=recording()?csvTime():QString();
        if(polling_)captureSession(cycleStamp);
        if(polling_&&recording()){if(skipCsvCycle_)skipCsvCycle_=false;else appendCsvRow(cycleStamp);}
        if(polling_){
            finishCycleTiming(cycleClock_.nsecsElapsed()-csvStart);
            updateStats(true);
        }
    }
    // Review F1: every channel was excluded after invalid responses - stop
    // cleanly (stopPolling finalizes the CSV and zeroes the rate) instead of
    // idling. This is not a transport fault: no auto-reconnect is started and
    // the user's selection stays intact for the next Start/Reconnect.
    if(polling_&&wire_.isEmpty()){
        stopPolling();
        const QString message=tr("No readable parameters remain: every channel was excluded after invalid responses. Reconnect or adjust the selection.");
        setStatus(message);logEvent(message);debugLog("poll",message);
        updateControls();
        return;
    }
    if(!polling_)setStatus(tr("Polling stopped."));
    updateControls();if(polling_)pollTimer_->start(streamActive_?0:(d->subuds?subudsInterval_:10));
}
void EcuLoggerWindow::toggleRecording()
{
    if(recording()){
        const QString fileName=outputPath_;
        if(stopRecording()){
            setStatus(tr("Saved to file: %1").arg(fileName));
            emit LOG_I(tr("ECU Logger: ")+statusText_,true,true);
        }else{
            setStatus(tr("CSV save failed: %1").arg(fileName));
            QMessageBox::warning(this,tr("File log"),statusText_);
        }
        updateControls();return;
    }
    if(!polling_||cycle_.isEmpty())return;
    if(datalogDirectory_.isEmpty()||!QDir().mkpath(datalogDirectory_)){
        logEvent(tr("Cannot access datalog directory."));
        QMessageBox::warning(this,tr("File log"),tr("Cannot access datalog directory."));return;
    }
    const QString name=csvName();
    outputPath_=QDir(datalogDirectory_).filePath(name);
    csv_.setFileName(recordingPath(outputPath_));
    if(!csv_.open(QIODevice::WriteOnly|QIODevice::NewOnly|QIODevice::Text)){
        setStatus(tr("Cannot open CSV: %1").arg(csv_.fileName()));logEvent(statusText_);
        debugLog("csv",tr("open failed: %1").arg(csv_.fileName()));
        QMessageBox::warning(this,tr("File log"),csv_.errorString());return;
    }
    csvStream_.setDevice(&csv_);csvStream_.resetStatus();csvClock_.start();csvRows_=0;
    csvStream_<<(absoluteTime_?"Time":"Time (s)");const auto *d=definition();
    for(int row:cycle_)csvStream_<<","<<csvQuoted(d->parameters[row].name+" ("+d->parameters[row].conversions[units_[row]].units+")");
    csvStream_<<"\n";csvStream_.flush();
    if(csvStream_.status()!=QTextStream::Ok||!csv_.flush()){
        stopRecording(true);setStatus(tr("Cannot write CSV header."));
        debugLog("csv",tr("header failed: %1").arg(csv_.fileName()));
        QMessageBox::warning(this,tr("File log"),statusText_);
    }else{
        skipCsvCycle_=cursor_!=0||awaiting_;setStatus(tr("Recording: %1").arg(outputPath_));
        beginConsoleRecording();
        logEvent(tr("Start write log file"));
        // Associate every recorded row with the exact definition that produced
        // it (independent RAW -> CSV verification trail, CONTRIBUTION.md 7).
        const QString sha=definitionXmlSha();
        debugLog("csv",tr("start: %1 | definition: %2 | XML: %3 | SHA-256: %4")
            .arg(csv_.fileName())
            .arg(d?d->id:tr("unavailable"))
            .arg(d&&!d->source.isEmpty()?d->source:tr("unavailable"))
            .arg(sha.isEmpty()?tr("unavailable"):sha));
    }
    updateControls();
}
void EcuLoggerWindow::appendCsvRow(const QString &time)
{
    csvStream_<<time;
    const auto *d=definition();
    for(int row:cycle_){csvStream_<<",";if(samples_[row].valid)csvStream_<<displayNumber(samples_[row].value,d->parameters[row].conversions[units_[row]].decimals);}
    csvStream_<<"\n";csvStream_.flush();
    if(csvStream_.status()!=QTextStream::Ok||!csv_.flush()){stopRecording(true);setStatus(tr("CSV write failed. Polling continues without file logging."));return;}
    ++csvRows_;
    // Review R09/S02: the first CSV row of a recording normally carries the
    // detailed record; a recording whose RAW capture started mid-session gets
    // its anchor with the first row written after the trace opened (the
    // pendingVerify_ arm), so the record always describes this cycle's RAW
    // data - never an empty or stale snapshot.
    const bool anchor=csvRows_==1||pendingVerify_;
    if(anchor&&trace_.isOpen()){
        // A trace opened mid-cycle lacks the earlier requests, including
        // possible inputs to calculated channels. Keep writing CSV meanwhile.
        for(int row:wire_)if(verifyRaw_.value(row).empty()){
            pendingVerify_=true;
            return;
        }
        pendingVerify_=false;
        logCsvVerifyRow(d,time);
    }
}
// Emit a detailed reference row once per recording. Subsequent compact rows
// use the fixed wire order below. The reference shows the bytes the conversion
// consumed, the conversion (expression or <address bit>), the unit and the
// unrounded value, keyed by the CSV row number and cycle time. Calculated
// channels are derived from other channels and carry no raw of their own, so
// their hidden dependencies are walked too: planInputs() still polls the input
// channels of a calculated channel even when they are not part of the logged
// cycle, and their raw bytes are listed as "dep=" entries (once per row).
void EcuLoggerWindow::traceRow(const QString &time)
{
    if(!trace_.isOpen())return;
    // Review R14: check the disk reserve regularly during long recordings
    // (every 64 rows and on the first row of each polling session).
    if(traceOrder_.isEmpty()||sessionCycle_%64==0){
        const auto freeBytes=QStorageInfo(QFileInfo(trace_).absolutePath()).bytesAvailable();
        if(freeBytes>=0&&freeBytes<traceMinFreeBytes){
            trace_.close();
            logEvent(tr("RAW trace stopped to reserve disk space for CSV. Less than %1 MiB free.").arg(traceMinFreeBytes/(1024*1024)));
            return;
        }
    }
    if(traceOrder_.isEmpty()){
        traceOrder_=wire_;
        QStringList ids;
        for(int row:traceOrder_)ids<<definition()->parameters[row].id;
        debugLog("raw",QStringLiteral("columns=")+ids.join(","));
    }
    QByteArray data;
    for(int row:traceOrder_){
        if(!data.isEmpty())data+=',';
        const auto raw=array(verifyRaw_.value(row));
        data+=raw.isEmpty()?QByteArray("-"):raw.toHex();
    }
    debugLog("raw",QStringLiteral("row %1 t=%2 ").arg(sessionCycle_).arg(time)+QString::fromLatin1(data));
}

void EcuLoggerWindow::logCsvVerifyRow(const Definition *d,const QString &time)
{
    QString line=QStringLiteral("row %1 t=%2").arg(csvRows_).arg(time);
    // Review R10: dependencies are identified by the (row, unit) pair - the
    // same channel can feed a calculated formula through a different unit
    // than the one displayed for it. Each dependency value is recomputed
    // with the conversion actually referenced, never the displayed sample.
    QSet<QPair<int,int>> logged;
    for(int row:cycle_)logged.insert(qMakePair(row,units_[row]));
    std::function<void(int,int)> walk=[&](int row,int unit){
        const auto &p=d->parameters[row];
        if(unit<0||unit>=p.conversions.size()){line+=QStringLiteral(" | dep=")+p.id+QStringLiteral(" =--");return;}
        const auto &c=p.conversions[unit];
        if(p.calculated){
            line+=QStringLiteral(" | dep=")+p.id+QStringLiteral(" calc");
            for(const auto &ref:c.inputs)
                if(!logged.contains(ref)){logged.insert(ref);walk(ref.first,ref.second);}
            return;
        }
        const auto &raw=verifyRaw_.value(row);
        double value=0;QString depError;
        const int status=convertValueAt(row,unit,raw,value,depError);
        line+=QStringLiteral(" | dep=")+p.id+QStringLiteral(" raw=")+QString::fromLatin1(array(raw).toHex(' ').toUpper())
            +(p.bit>=0?QStringLiteral(" bit=")+QString::number(p.bit):QStringLiteral(" expr=")+c.expression)
            +QStringLiteral(" units=")+c.units+QStringLiteral(" =")
            +(status==1?QString::number(value,'g',17):QStringLiteral("--"));
    };
    for(int row:cycle_){
        const auto &p=d->parameters[row];const auto &c=p.conversions[units_[row]];
        line+=QStringLiteral(" | ")+p.id;
        if(p.calculated)line+=QStringLiteral(" calc");
        else line+=QStringLiteral(" raw=")+QString::fromLatin1(array(verifyRaw_.value(row)).toHex(' ').toUpper())
            +(p.bit>=0?QStringLiteral(" bit=")+QString::number(p.bit):QStringLiteral(" expr=")+c.expression);
        line+=QStringLiteral(" units=")+c.units+QStringLiteral(" =")
            +(samples_[row].valid?QString::number(samples_[row].value,'g',17):QStringLiteral("--"));
        if(p.calculated)
            for(const auto &ref:c.inputs)
                if(!logged.contains(ref)){logged.insert(ref);walk(ref.first,ref.second);}
    }
    debugLog("csv",line+QStringLiteral(" | session_cycle=")+QString::number(sessionCycle_));
}
bool EcuLoggerWindow::stopRecording(bool writeFailed)
{
    if(!recording())return true;
    const QString fileName=outputPath_;
    const QString source=csv_.fileName();
    csvStream_.flush();
    const bool streamOk=csvStream_.status()==QTextStream::Ok;
    const bool fileOk=csv_.flush();
    csvStream_.setDevice(nullptr);
    csv_.close();
    setStatus(QString());
    const bool saved=!writeFailed&&streamOk&&fileOk&&csv_.error()==QFileDevice::NoError&&publishRecording();
    logEvent(tr("End write log file"));
    logEvent((saved?tr("Save log file: %1"):tr("CSV save failed: %1")).arg(fileName));
    debugLog("csv",saved?tr("finalized: %1 -> %2").arg(source).arg(fileName)
                        :tr("finalization failed: %1").arg(source));
    if(saved)saveConsole(fileName);
    if(!saved)emit LOG_W(tr("ECU Logger: CSV finalization failed: %1").arg(fileName),true,true);
    return saved;
}
QString EcuLoggerWindow::recordingPath(const QString &path)
{
    return autoRecord_->isChecked()?path+".part":path;
}

bool EcuLoggerWindow::publishRecording()
{
    if(csv_.fileName()==outputPath_||csv_.rename(outputPath_))return true;
    logEvent(tr("Recording retained at %1: %2").arg(csv_.fileName(),csv_.errorString()));
    return false;
}

void EcuLoggerWindow::beginConsoleSession()
{
    sessionOffset_=console_->document()->characterCount()-1;
    if(debugLog_.isOpen()&&definition())
        debugLog("connect",QStringLiteral("%1 | %2 | %3 | XML: %4 | SHA-256: %5")
            .arg(port_,transport_,definition()->id,definition()->source,definitionXmlSha()));
}

void EcuLoggerWindow::beginConsoleRecording()
{
    recordOffset_=console_->document()->characterCount()-1;
}

void EcuLoggerWindow::saveConsole(const QString &path)
{
    const QFileInfo csv(path);
    QFile file(csv.absoluteDir().filePath(csv.completeBaseName()+".txt"));
    const QString contents=path==snapshotPath_?snapshotConsole_:
        consoleHeader_+console_->toPlainText().mid(recordOffset_);
    const auto text=contents.toUtf8()+"\n";
    if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly)||file.write(text)!=text.size()||!file.flush()){
        const auto warning=tr("Cannot save console: %1 (%2)").arg(file.fileName(),file.errorString());
        logEvent(warning);emit LOG_W(warning,true,true);
    }
}

void EcuLoggerWindow::finishClose(bool released)
{
    if(!closing_)return;
    closing_=false;
    if(released)QTimer::singleShot(0,this,[this]{if(!ownsTransport())reject();});
}

void EcuLoggerWindow::closeEvent(QCloseEvent *event)
{
    reconnectPending_=false;reconnectTimer_.stop();
    if(session_.saving()||ownsTransport()){event->ignore();reject();return;}
    closeDebugLog();
    QDialog::closeEvent(event);
}

void EcuLoggerWindow::reject()
{
    reconnectPending_=false;reconnectTimer_.stop();
    if(session_.saving()){closing_=true;return;}
    if(ownsTransport()){
        if(!owned_||closing_||(busy_&&!polling_&&!awaiting_))return;
        closing_=true;
        disconnectEcu();
        return;
    }
    closeDebugLog();
    QDialog::reject();
}

void EcuLoggerWindow::restoreLoggerSize()
{
    if(!preferences_)return;
    if(preferences_->value("openFullSize",true).toBool()){
        setWindowState(windowState()|Qt::WindowMaximized);
        return;
    }
    setWindowState(windowState()&~Qt::WindowMaximized);
    const auto *screen=windowHandle()?windowHandle()->screen():nullptr;
    if(!screen)return;
    const auto bounds=screen->availableGeometry();
    const auto border=windowHandle()->frameMargins();
    const QSize limit=bounds.marginsRemoved(border).size();
    resize(preferences_->value("normalSize",QSize(1050,650)).toSize().boundedTo(limit));
    move(qBound(bounds.left(),x(),qMax(bounds.left(),bounds.right()-frameGeometry().width()+1)),
         qBound(bounds.top(),y(),qMax(bounds.top(),bounds.bottom()-frameGeometry().height()+1)));
}

void EcuLoggerWindow::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    // Offer recovery of interrupted *.csv.part recordings once per window.
    if(!partialScanDone_&&!ownsTransport()){
        partialScanDone_=true;
        QTimer::singleShot(0,this,[this]{recoverPartialLogs();});
    }
    if(event->spontaneous()||ownsTransport()||session_.hasData())return;
    restoreLoggerSize();
    session_.reset();
    if(!autoConnect_->isChecked())return;
    const auto revision=revision_;
    QTimer::singleShot(0,this,[this,revision]{
        if(!isVisible()||revision_!=revision||ownsTransport()||!autoConnect_->isChecked())return;
        if(!definition()||port_.isEmpty()||!selected_.contains(1)){
            setStatus(tr("Auto connect skipped. Select an interface, protocol and parameters."));return;
        }
        const auto last=preferences_->value("last/"+keyPart(transport_)).toString();
        if(last.isEmpty()||last!=group()){
            setStatus(tr("Auto connect skipped. The previous definition is unavailable. Check the protocol and start manually."));return;
        }
        start_->click();
    });
}

void EcuLoggerWindow::updateSessionControls()
{
    const bool editable=!busy_&&!polling_&&!recording()&&definition();
    selectAll_->setEnabled(editable);
    unselectAll_->setEnabled(editable);
    saveSession_->setEnabled(session_.hasData()&&!session_.saving());
    autoRecord_->setEnabled(!busy_&&!polling_);
    updateMenus();
}

void EcuLoggerWindow::startAutoRecording()
{
    if(autoRecord_->isChecked()&&!recording())toggleRecording();
}

void EcuLoggerWindow::beginSessionCycle(const QStringList &names)
{
    QStringList keys;
    const auto *d=definition();
    const auto prefix=group()+ecuId_+"/";
    for(int row:cycle_){
        const auto &p=d->parameters[row];
        keys.append(prefix+keyPart(p.id)+"/"+keyPart(p.conversions[units_[row]].units));
    }
    session_.begin(keys,names);
}

void EcuLoggerWindow::captureSession(const QString &csvStamp)
{
    ++sessionCycle_;
    QByteArray values;
    const auto *d=definition();
    for(int row:cycle_){
        values+=',';
        if(samples_[row].valid)
            values+=QByteArray::number(samples_[row].value,'f',d->parameters[row].conversions[units_[row]].decimals);
    }
    QByteArray time;
    const bool failed=session_.failed();
    const bool written=session_.append(values,&time);
    // Review R09/S07: the cycle number stays the primary identifier. While a
    // CSV recording runs the row carries the exact CSV stamp so each recorded
    // row maps unambiguously to its RAW data; the session clock is appended
    // ("st=") only when it differs, so the row still cross-references the
    // "Save full session" timeline. A cycle whose CSV row was skipped is
    // marked ("nocsv"). Without a recording the session clock stamps the row.
    if(trace_.isOpen()){
        const QString sessionStamp=time.isEmpty()?QStringLiteral("-"):QString::fromLatin1(time);
        QString stamp=!csvStamp.isEmpty()?csvStamp:sessionStamp;
        if(!csvStamp.isEmpty()&&!time.isEmpty()&&sessionStamp!=csvStamp)
            stamp+=QStringLiteral(" st=")+sessionStamp;
        if(recording()&&skipCsvCycle_)stamp+=QStringLiteral(" nocsv");
        traceRow(stamp);
    }
    if(!failed&&!written){
        saveSession_->setText(tr("Save partial session"));
        setStatus(tr("Temporary storage failed. Session history is incomplete."));logEvent(statusText_);
        emit LOG_W(statusText_,true,true);
    }
}

void EcuLoggerWindow::saveSession()
{
    if(!session_.hasData()||session_.saving())return;
    const auto file=QStringLiteral("fastecu_session_")+QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz")+".csv";
    snapshotPath_=QDir(datalogDirectory_).filePath(file);
    if(datalogDirectory_.isEmpty()||!QDir().mkpath(datalogDirectory_)||!session_.startSave(snapshotPath_)){
        setStatus(tr("Cannot start session export. Check the datalog directory and disk space."));logEvent(statusText_);return;
    }
    // Freeze the console at the same boundary as the asynchronous CSV export.
    snapshotConsole_=console_->toPlainText().mid(windowOffset_).trimmed();
    saveSession_->setEnabled(false);
    saveSession_->setText(tr("Saving…"));updateMenus();
    saveSessionChunk();
}

void EcuLoggerWindow::saveSessionChunk()
{
    const bool ok=session_.saveChunk();
    if(session_.saving()){
        QTimer::singleShot(1,this,&EcuLoggerWindow::saveSessionChunk);
        return;
    }
    if(closing_&&!stopRequested_){closing_=false;QTimer::singleShot(0,this,&EcuLoggerWindow::reject);}
    saveSession_->setText(session_.failed()?tr("Save partial session"):tr("Save full session"));
    updateSessionControls();
    if(!ok){
        snapshotConsole_.clear();
        setStatus(tr("Session export failed: %1").arg(snapshotPath_));logEvent(statusText_);
        emit LOG_W(statusText_,true,true);
        return;
    }
    setStatus((session_.failed()?tr("Partial session saved: %1"):tr("Session saved: %1")).arg(snapshotPath_));
    logEvent(session_.failed()?statusText_:tr("Save log file: %1").arg(snapshotPath_));
    snapshotConsole_+="\n"+console_->toPlainText().section('\n',-1);
    saveConsole(snapshotPath_);
    snapshotConsole_.clear();
    emit LOG_I(statusText_,true,true);
}

bool EcuLoggerWindow::recoverSession(QString &error)
{
    if(stopRequested_)return false;
    logEvent(tr("SUBUDS lost dynamic DIDs. Rechecking ECU identity."));
    Bytes r;
    if(exchange({0x10,3},0x50,3,r,error)!=Reply::Positive||stopRequested_||
       exchange({0x22,0xf1,0x82},0x62,0xf1,r,error)!=Reply::Positive)return false;
    if(subudsEcuId(r)!=ecuId_.toStdString()){error=tr("ECU changed during recovery.");return false;}
    // A recovery in the middle of a cycle must not restart at page zero.
    pages_.installed=installPlan(pages_.plan(),error);
    if(!pages_.installed)return false;
    logEvent(tr("SUBUDS session restored."));
    return true;
}

QString EcuLoggerWindow::transportForVehicle(const QString &vehicleId,const QString &configured)
{
    // Refreshing adapters, settings or the acquisition guard must keep a manual choice.
    const bool reset=!isVisible()||vehicleId_!=vehicleId;
    vehicleId_=vehicleId;
    if(!reset&&!transport_.isEmpty())return transport_;
    const auto value=configured.trimmed();
    if(isCanTransport(value))return QStringLiteral("iso15765");
    if(isKlineTransport(value))return QStringLiteral("K-Line");
    return {};
}

void EcuLoggerWindow::bindAdapters(QComboBox *ports,QPushButton *refresh)
{
    adapter_->setModel(ports->model());
    adapter_->setCurrentIndex(ports->currentIndex());
    connect(adapter_,QOverload<int>::of(&QComboBox::activated),ports,[ports](int i){
        if(!ports->isEnabled()||i<0)return;
        ports->setCurrentIndex(i);
        emit ports->activated(i);
    });
    connect(refreshAdapter_,&QPushButton::clicked,refresh,&QPushButton::click);
}

void EcuLoggerWindow::finishCycleTiming(qint64 csvNs)
{
    const auto elapsed=cycleClock_.nsecsElapsed();
    cycleClock_.start();
    if(elapsed>100000000)++slowCycles_;
    // Review S08: accumulate the duration of every completed cycle; the
    // statistics label divides by this, not by the window length (which also
    // counts an unfinished cycle after a mid-window statistics reset).
    statsCycleNs_+=elapsed;
    if(debugLog_.isOpen()){
        const auto ms=[](qint64 ns){return QString::number(ns/1000000.0,'f',3);};
        debugLog("timing",QStringLiteral("cycle=%1 tx=%2 response_wait=%3 rx=%4 decode=%5 ui=%6 csv=%7 ms slow=%8")
            .arg(ms(elapsed),ms(txNs_),ms(waitNs_),ms(rxNs_),ms(decodeNs_),ms(uiNs_),ms(csvNs)).arg(slowCycles_));
    }
    txNs_=rxNs_=waitNs_=decodeNs_=uiNs_=0;
}

void EcuLoggerWindow::showStoppedRate()
{
    metrics_->setText(tr("0.0 Hz | -- ms/cycle | Errors: %1")
        .arg(errors_));
}

void EcuLoggerWindow::updateStats(bool cycle)
{
    if(!polling_&&!cycle){showStoppedRate();return;}
    if(cycle){
        ++cycles_;
        // Basic long-run diagnostics for the debug log: one statistics line
        // per 10 seconds of polling, independent of the 500 ms UI refresh.
        if(debugLog_.isOpen()){
            ++debugCycles_;
            if(!debugStatsClock_.isValid())debugStatsClock_.start();
            else if(debugStatsClock_.elapsed()>=10000){
                const qint64 span=debugStatsClock_.restart();
                debugLog("stats",tr("%1 polls in %2 ms | errors since start: %3 | channels: %4 | recording: %5")
                    .arg(debugCycles_).arg(span).arg(errors_).arg(cycle_.size())
                    .arg(recording()?tr("yes"):tr("no")));
                debugCycles_=0;
            }
        }
    }
    const auto ms=statsClock_.elapsed();
    if(cycle&&ms<500)return;
    // Review R16: Hz is the rate of the data requests actually sent (one poll
    // cycle may issue several, or batch several addresses into one); ms/cycle
    // stays the time of polling all selected parameters. Cycle completion is
    // never presented as a request or diagnostic rate.
    metrics_->setText(tr("%1 Hz | %2 ms/cycle | Errors: %3")
        .arg(ms>0&&reqs_?reqs_*1000.0/ms:0,0,'f',1)
        // Review S08: the accumulated duration of the cycles completed inside
        // this window, not the window length divided by completions.
        .arg(cycles_?statsCycleNs_/1e6/cycles_:0,0,'f',1).arg(errors_));
    if(ms>=500){cycles_=reqs_=statsCycleNs_=0;statsClock_.start();}
}

QString EcuLoggerWindow::csvName() const
{
    const auto stamp=QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");
    auto name=preferences_->value("csvPattern","fastecu_logger_{time}").toString().trimmed();
    if(!name.contains("{time}"))name+="_{time}";
    name.replace("{time}",stamp).replace("{ecu}",ecuId_).replace("{cal}",calId_).replace("{protocol}",definition()->id);
    for(int i=0;i<name.size();++i)
        if(!name.at(i).isLetterOrNumber()&&!QString("_-").contains(name.at(i)))name[i]='_';
    return name+".csv";
}

QString EcuLoggerWindow::csvTime() const
{
    return absoluteTime_?QDateTime::currentDateTime().toString("HH:mm:ss.zzz"):QString::number(csvClock_.elapsed()/1000.0,'f',3);
}
