#include "ecu_logger_window.h"
#include "ecu_logger_graph.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QTimer>

using namespace ecu_logger;

void EcuLoggerWindow::createMenus()
{
    auto *bar=new QMenuBar(this);
    bar->setNativeMenuBar(false);
    layout()->setMenuBar(bar);
    auto *connection=bar->addMenu(tr("Connect"));
    connectAction_=connection->addAction(tr("Connect to ECU"),start_,&QPushButton::click);
    disconnectAction_=connection->addAction(tr("Disconnect from ECU"),stop_,&QPushButton::click);
    autoConnect_=connection->addAction(tr("Auto connect on start"));
    autoConnect_->setCheckable(true);
    connect(autoConnect_,&QAction::toggled,this,[this](bool on){
        if(!preferences_)return;
        preferences_->setValue("autoConnect",on);
        if(on&&definition())preferences_->setValue("last/"+QString::fromLatin1(transport_.toUtf8().toHex()),group());
    });
    connection->addSeparator();
    connection->addAction(tr("Options..."),this,&EcuLoggerWindow::editOptions);
    exitAction_=connection->addAction(tr("Exit"),this,&QWidget::close);

    auto *diagnostics=bar->addMenu(tr("Diagnostics"));
    learn_=diagnostics->addAction(tr("Learning Table Values"),this,[this]{queueDiagnostic(1);});
    readCodes_=diagnostics->addAction(tr("Read DTC"),this,[this]{queueDiagnostic(2);});
    clearCodes_=diagnostics->addAction(tr("Clear DTC..."),this,[this]{queueDiagnostic(3);});
    auto *logging=bar->addMenu(tr("Logging"));
    openAction_=logging->addAction(tr("Open Logger Scheme..."),this,[this]{chooseScheme(false);});
    saveAction_=logging->addAction(tr("Save Logger Scheme..."),this,[this]{chooseScheme(true);});
    recent_=logging->addMenu(tr("Recent Logger Scheme"));
    logging->addSeparator();
    autoWrite_=logging->addAction(tr("Auto write log on start"));
    autoWrite_->setCheckable(true);
    connect(autoWrite_,&QAction::toggled,autoRecord_,&QCheckBox::setChecked);
    connect(autoRecord_,&QCheckBox::toggled,autoWrite_,&QAction::setChecked);
}

void EcuLoggerWindow::updateMenus()
{
    adapter_->setEnabled(!ownsTransport());refreshAdapter_->setEnabled(!ownsTransport());
    const auto *d=definition();
    const bool diagnostic=polling_&&!stopRequested_&&!diagnostic_&&d&&(d->subuds||d->id=="SSM");
    learn_->setEnabled(diagnostic);readCodes_->setEnabled(diagnostic);
    clearCodes_->setEnabled(diagnostic&&d->can);
    connectAction_->setEnabled(start_->isEnabled());
    disconnectAction_->setEnabled(stop_->isEnabled());
    autoWrite_->setEnabled(autoRecord_->isEnabled());
    exitAction_->setEnabled(!session_.saving());
    const bool ready=preferences_&&definition()&&!ownsTransport()&&!session_.saving();
    openAction_->setEnabled(ready);
    saveAction_->setEnabled(ready&&selected_.contains(1));
    recent_->setEnabled(ready&&!recent_->isEmpty());
}

void EcuLoggerWindow::refreshRecent(const QString &path)
{
    auto paths=preferences_->value("recentSchemes").toStringList();
    if(!path.isEmpty()){
        const auto absolute=QFileInfo(path).absoluteFilePath();
        paths.removeAll(absolute);paths.prepend(absolute);
        paths=paths.mid(0,10);
        preferences_->setValue("recentSchemes",paths);
    }
    recent_->clear();
    for(const auto &file:paths){
        auto *action=recent_->addAction(QDir::toNativeSeparators(file).replace("&","&&"));
        action->setData(file);
        // Wait for the action to return before rebuilding the recent menu.
        connect(action,&QAction::triggered,this,[this,file]{
            QTimer::singleShot(0,this,[this,file]{if(isVisible())openScheme(file);});
        });
    }
    if(!paths.isEmpty()){
        recent_->addSeparator();
        recent_->addAction(tr("Clear history"),this,[this]{
            preferences_->remove("recentSchemes");
            QTimer::singleShot(0,this,[this]{refreshRecent();updateMenus();});
        });
    }
}

void EcuLoggerWindow::chooseScheme(bool save)
{
    if(!preferences_||ownsTransport()||!definition())return;
    const auto rev=revision_;
    const auto profile=group();
    const auto directory=preferences_->value("schemeDirectory",QFileInfo(preferences_->fileName()).absolutePath()).toString();
    QFileDialog dialog(this,save?tr("Save Logger Scheme"):tr("Open Logger Scheme"),directory,tr("Logger schemes (*.xml)"));
    dialog.setAcceptMode(save?QFileDialog::AcceptSave:QFileDialog::AcceptOpen);
    dialog.setFileMode(save?QFileDialog::AnyFile:QFileDialog::ExistingFile);
    dialog.setDefaultSuffix("xml");
    if(dialog.exec()!=QDialog::Accepted||dialog.selectedFiles().isEmpty())return;
    if(rev!=revision_||!definition()||group()!=profile||ownsTransport())return;
    const auto file=dialog.selectedFiles().first();
    if(save)saveScheme(file);else openScheme(file);
}

void EcuLoggerWindow::schemeError(const QString &error)
{
    setStatus(error);logEvent(error);
    QMessageBox::warning(this,tr("Logger Scheme"),error);
}

void EcuLoggerWindow::schemeSuccess(const QString &path,const QString &message)
{
    preferences_->setValue("schemeDirectory",QFileInfo(path).absolutePath());
    refreshRecent(path);
    setWindowTitle(tr("ECU Logger — %1").arg(QFileInfo(path).fileName()));
    setStatus(message);logEvent(message);updateControls();
}

bool EcuLoggerWindow::reviewScheme(LoggerScheme &scheme)
{
    if(scheme.missing.isEmpty()&&scheme.badUnits.isEmpty())return true;
    QDialog dialog(this);dialog.setWindowTitle(tr("Match logger parameters"));dialog.resize(720,460);
    auto *box=new QVBoxLayout(&dialog);
    auto *summary=new QLabel(tr("Matched %1. Unmatched: %2. Select replacements or leave them skipped.\n"
                                 "Applying replaces the current selection. Save the scheme to keep manual matches.")
                              .arg(scheme.matched.size()).arg(scheme.missing.size()));
    summary->setWordWrap(true);box->addWidget(summary);
    if(!scheme.badUnits.isEmpty()){
        auto *warning=new QLabel(tr("Keeping current units for %1").arg(scheme.badUnits.join(", ")));
        warning->setTextFormat(Qt::PlainText);warning->setWordWrap(true);box->addWidget(warning);
    }
    // Share one model among all unmatched rows, even with large SUBUDS files.
    auto *model=new QStandardItemModel(&dialog);
    model->appendRow(new QStandardItem(tr("Skip")));
    QSet<QString> ids;
    for(const auto &p:definition()->parameters){
        if(scheme.matched.contains(p.id)||ids.contains(p.id))continue;
        ids.insert(p.id);
        auto *item=new QStandardItem(p.name+" ["+p.id+"]");
        item->setData(p.id,Qt::UserRole);model->appendRow(item);
    }
    auto *table=new QTableWidget(scheme.missing.size(),2,&dialog);
    table->setHorizontalHeaderLabels({tr("Scheme"),tr("Current definition")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    QVector<QComboBox*> choices;
    for(int i=0;i<scheme.missing.size();++i){
        table->setItem(i,0,new QTableWidgetItem(scheme.missing[i]));
        auto *pick=new QComboBox(table);pick->setModel(model);pick->setCurrentIndex(0);
        table->setCellWidget(i,1,pick);choices.append(pick);
    }
    box->addWidget(table,1);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Cancel,&dialog);
    box->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,&dialog,[&]{
        QSet<QString> mapped;
        for(auto *choice:choices)if(choice->currentIndex()>0){
            const auto id=choice->currentData().toString();
            if(mapped.contains(id)){summary->setText(tr("Each target parameter may be selected only once."));return;}
            mapped.insert(id);
        }
        if(mapped.isEmpty()&&scheme.matched.isEmpty()){summary->setText(tr("Select at least one match."));return;}
        dialog.accept();
    });
    if(dialog.exec()!=QDialog::Accepted)return false;
    for(int i=choices.size()-1;i>=0;--i)if(choices[i]->currentIndex()>0){
        const auto id=choices[i]->currentData().toString();
        scheme.matched.insert(id,scheme.missingIndexes.takeAt(i));
        scheme.graphIds.insert(LoggerScheme::key(scheme.missing.takeAt(i)),id);
    }
    return true;
}

void EcuLoggerWindow::openScheme(const QString &path)
{
    if(!definition()||ownsTransport()||session_.saving())return;
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)){schemeError(file.errorString()+"\n"+path);return;}
    LoggerScheme candidate;
    const auto error=candidate.parse(file.read(4*1024*1024+1),*definition());
    if(!error.isEmpty()){schemeError(error);return;}
    const auto rev=revision_;
    const auto profile=group();
    if(!reviewScheme(candidate)||rev!=revision_||ownsTransport()||!definition()||group()!=profile)return;
    preferences_->setValue(profile+"selected",QStringList(candidate.matched.keys()));
    for(auto it=candidate.units.cbegin();it!=candidate.units.cend();++it)
        preferences_->setValue(profile+"units/"+QString::fromLatin1(it.key().toUtf8().toHex()),it.value());
    filter_->clear();populateParameters();
    scheme_=candidate;
    schemeSuccess(path,tr("Opened %1 — %2 selected, %3 unmatched.").arg(QFileInfo(path).fileName())
                  .arg(scheme_.matched.size()).arg(scheme_.missing.size()));
}

void EcuLoggerWindow::saveScheme(const QString &path)
{
    const auto *d=definition();
    if(!d||ownsTransport()||session_.saving()||!selected_.contains(1))return;
    QSet<QString> plotted;
    for(int col:graph_->checkedChannels())
        if(col>=0&&col<cycle_.size())plotted.insert(d->parameters[cycle_[col]].id);
    const auto xml=scheme_.serialize(*d,selected_,units_,plotted,!cycle_.isEmpty());
    LoggerScheme saved;
    const auto error=saved.parse(xml,*d);
    if(!error.isEmpty()){schemeError(error);return;}
    if(QFileInfo::exists(path)){
        QFile original(path);QDomDocument doc;
        if(!original.open(QIODevice::ReadOnly)||(original.size()&&!LoggerScheme::readXml(original.read(4*1024*1024+1),doc))){
            schemeError(tr("Cannot verify the destination as a logger scheme. Choose a different file."));return;
        }
    }
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(xml)!=xml.size()||!file.commit()){
        schemeError(file.errorString()+"\n"+path);return;
    }
    scheme_=saved;
    schemeSuccess(path,tr("Saved %1 — %2 selected, %3 unmatched entries retained.")
                  .arg(QFileInfo(path).fileName()).arg(scheme_.matched.size()).arg(scheme_.missing.size()));
}

void EcuLoggerWindow::restoreOptions()
{
    const QSignalBlocker block(autoConnect_);
    if(!recording())absoluteTime_=preferences_->value("absoluteTime",false).toBool();
    autoConnect_->setChecked(preferences_->value("autoConnect",false).toBool());
    autoWrite_->setChecked(autoRecord_->isChecked());
    auto font=QApplication::font();
    font.setFamily(preferences_->value("display/font",font.family()).toString());
    font.setPointSize(qBound(8,preferences_->value("display/size",font.pointSize()).toInt(),28));
    setFont(font);
    auto fixed=QFontDatabase::systemFont(QFontDatabase::FixedFont);
    fixed.setPointSize(qBound(8,preferences_->value("display/console",fixed.pointSize()).toInt(),32));
    console_->setFont(fixed);
    gaugeSize_=qBound(10,preferences_->value("display/value",24).toInt(),72);
    gaugeColumns_=qBound(1,preferences_->value("display/columns",3).toInt(),8);
    showExtrema_=preferences_->value("display/extrema",true).toBool();
    parameters_->verticalHeader()->setDefaultSectionSize(qMax(30,parameters_->fontMetrics().height()+12));
}

void EcuLoggerWindow::editOptions()
{
    if(!preferences_)return;
    QDialog dialog(this);dialog.setWindowTitle(tr("Logger Options"));
    auto *form=new QFormLayout(&dialog);
    auto *full=new QCheckBox(tr("Open full size logger"),&dialog);
    full->setChecked(preferences_->value("openFullSize",true).toBool());form->addRow(full);
    auto *pattern=new QLineEdit(preferences_->value("csvPattern","fastecu_logger_{time}").toString(),&dialog);
    pattern->setMaxLength(90);
    form->addRow(tr("CSV name"),pattern);
    form->addRow(new QLabel(tr("Tokens: {time}, {ecu}, {cal}, {protocol}. Timestamp is always included.")));
    auto *absolute=new QCheckBox(tr("Absolute CSV time (HH:mm:ss.zzz)"),&dialog);
    absolute->setChecked(absoluteTime_);absolute->setEnabled(!recording());form->addRow(absolute);
    auto *family=new QFontComboBox(&dialog);family->setCurrentFont(font());
    form->addRow(tr("Logger font"),family);
    const auto spin=[&](const QString &label,const char *name,int low,int high,int current){
        auto *field=new QSpinBox(&dialog);field->setObjectName(name);
        field->setRange(low,high);field->setValue(current);form->addRow(label,field);return field;
    };
    auto *size=spin(tr("Font size (pt)"),"loggerSize",8,28,font().pointSize());
    auto *value=spin(tr("Gauge value size (pt)"),"gaugeSize",10,72,gaugeSize_);
    auto *columns=spin(tr("Gauge columns"),"gaugeColumns",1,8,gaugeColumns_);
    auto *console=spin(tr("Console size (pt)"),"consoleSize",8,32,console_->font().pointSize());
    auto *extrema=new QCheckBox(tr("Show minimum and maximum on gauges"),&dialog);
    extrema->setChecked(showExtrema_);form->addRow(extrema);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel|QDialogButtonBox::RestoreDefaults,&dialog);
    form->addRow(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults),&QPushButton::clicked,&dialog,[=]{
        full->setChecked(true);
        pattern->setText("fastecu_logger_{time}");if(absolute->isEnabled())absolute->setChecked(false);
        family->setCurrentFont(QApplication::font());size->setValue(QApplication::font().pointSize());
        value->setValue(24);columns->setValue(3);extrema->setChecked(true);
        console->setValue(QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize());
    });
    if(dialog.exec()!=QDialog::Accepted)return;
    preferences_->setValue("csvPattern",pattern->text());
    preferences_->setValue("openFullSize",full->isChecked());
    preferences_->setValue("absoluteTime",absolute->isChecked());
    preferences_->setValue("display/font",family->currentFont().family());
    preferences_->setValue("display/size",size->value());
    preferences_->setValue("display/value",value->value());
    preferences_->setValue("display/console",console->value());
    preferences_->setValue("display/columns",columns->value());
    preferences_->setValue("display/extrema",extrema->isChecked());
    restoreOptions();rebuildGauges();
}
