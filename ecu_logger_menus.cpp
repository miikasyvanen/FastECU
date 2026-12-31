#include "ecu_logger_window.h"
#include "ecu_logger_graph.h"
#include "ecu_logger_partfiles.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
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
#include <QVBoxLayout>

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
    batchPollingAction_=connection->addAction(tr("Batch Polling"));
    batchPollingAction_->setCheckable(true);
    batchPollingAction_->setToolTip(tr("Batch several SSM addresses into one request (default). "
        "Disable to read one address per request, for example to compare SSM polling speed. "
        "SUBUDS reads its batched 22 request by protocol design and is not affected."));
    connect(batchPollingAction_,&QAction::toggled,this,[this](bool on){
        batchPolling_=on;
        if(preferences_)preferences_->setValue("batchPolling",on);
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
    partialAction_=logging->addAction(tr("Recover partial logs..."),this,[this]{recoverPartialLogs();});
    partialAction_->setToolTip(tr("Scan the datalog folder for .csv.part files left by interrupted recordings."));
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
    scheme_=candidate;schemeGraphPending_=true;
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

QString EcuLoggerWindow::partialRecoveryName(const QString &path) const
{
    return QString::fromStdString(ecu_logger::partialRecoveryName(
        path.toStdString(),
        QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss").toStdString(),
        [](const std::string &candidate){return QFileInfo::exists(QString::fromStdString(candidate));}));
}

void EcuLoggerWindow::recoverPartialLogs()
{
    if(!preferences_||datalogDirectory_.isEmpty())return;
    const QDir directory(datalogDirectory_);
    if(!directory.exists())return;
    const auto found=directory.entryInfoList(QStringList()<<QStringLiteral("*.csv.part"),QDir::Files,QDir::Time);
    // Never offer the file that is being recorded right now: recovering or
    // deleting it would corrupt the active session (review finding C3).
    const QString active=recording()?QFileInfo(csv_.fileName()).absoluteFilePath():QString();
    QFileInfoList parts;
    for(const QFileInfo &info:found)
        if(info.absoluteFilePath()!=active)parts.append(info);
    if(parts.isEmpty())return;
    QDialog dialog(this);dialog.setWindowTitle(tr("Partial log files"));
    auto *layout=new QVBoxLayout(&dialog);
    auto *note=new QLabel(tr("These .csv.part recordings were never finalized (the process was interrupted).\n"
        "Recover validates the CSV structure, drops a corrupt trailing line left by the interrupted write and\n"
        "saves the result as .csv, preserving the original as .recovered (a numbered name if one already exists,\n"
        "never overwriting an earlier backup); Delete removes it."),&dialog);
    note->setWordWrap(true);layout->addWidget(note);
    auto *table=new QTableWidget(static_cast<int>(parts.size()),4,&dialog);
    table->setHorizontalHeaderLabels({tr("File"),tr("Size, bytes"),tr("Modified"),tr("Action")});
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
    for(int i=0;i<table->rowCount();++i){
        const QFileInfo &file=parts.at(i);
        table->setItem(i,0,new QTableWidgetItem(file.fileName()));
        table->setItem(i,1,new QTableWidgetItem(QString::number(file.size())));
        table->setItem(i,2,new QTableWidgetItem(file.lastModified().toString("yyyy-MM-dd HH:mm:ss")));
        auto *action=new QComboBox(table);action->setObjectName("partialAction");
        action->addItem(tr("Leave"));action->addItem(tr("Recover as .csv"));action->addItem(tr("Delete"));
        table->setCellWidget(i,3,action);
    }
    layout->addWidget(table);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Cancel,&dialog);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,&dialog,&QDialog::accept);
    if(dialog.exec()!=QDialog::Accepted)return;
    for(int i=0;i<table->rowCount();++i){
        const auto *action=qobject_cast<QComboBox*>(table->cellWidget(i,3));
        if(!action)continue;
        const QFileInfo file=parts.at(i);
        const int mode=action->currentIndex();
        if(mode==0)continue;
        if(mode==1){
            const QString source=file.absoluteFilePath();
            const QString target=partialRecoveryName(source);
            if(target.isEmpty()){logEvent(tr("Cannot recover %1: the target name is unusable.").arg(file.fileName()));continue;}
            QFile in(source);
            if(!in.open(QIODevice::ReadOnly)||in.size()>128*1024*1024){
                logEvent(tr("Cannot read %1 for recovery.").arg(file.fileName()));continue;
            }
            const QByteArray raw=in.readAll();
            in.close();
            std::string cleaned;int droppedTail=0,dataRows=0,malformedRows=0;
            if(!ecu_logger::sanitizePartialCsv(raw.toStdString(),cleaned,droppedTail,dataRows,malformedRows)){
                logEvent(tr("Cannot recover %1: no valid CSV header found.").arg(file.fileName()));continue;
            }
            QSaveFile out(target);
            const qint64 want=qint64(cleaned.size());
            if(!out.open(QIODevice::WriteOnly)||out.write(cleaned.data(),want)!=want||!out.commit()){
                logEvent(tr("Cannot write the recovered %1: %2").arg(QFileInfo(target).fileName(),out.errorString()));continue;
            }
            // Preserve the raw original as a backup and drop it from the active
            // partial listing so the same file is never recovered twice. An
            // existing backup is never overwritten or removed (review H10):
            // the first free name (.recovered, .recovered.1, ...) is used.
            const QString backup=QString::fromStdString(ecu_logger::uniqueBackupName(
                source.toStdString(),
                [](const std::string &candidate){return QFileInfo::exists(QString::fromStdString(candidate));}));
            if(backup.isEmpty()){
                logEvent(tr("Recovered %1 -> %2 but the backup name is unusable; the original %3 was left in place.")
                    .arg(file.fileName(),QFileInfo(target).fileName(),file.fileName()));
                continue;
            }
            if(QFile::rename(source,backup))
                logEvent(tr("Recovered %1 -> %2: %3 row(s) kept, %4 corrupt tail line(s) dropped, %5 malformed interior row(s) kept, original preserved as %6")
                    .arg(file.fileName(),QFileInfo(target).fileName())
                    .arg(dataRows).arg(droppedTail).arg(malformedRows).arg(QFileInfo(backup).fileName()));
            else
                logEvent(tr("Recovered %1 -> %2 but could not preserve the original %3.")
                    .arg(file.fileName(),QFileInfo(target).fileName(),file.fileName()));
        }else{
            if(QMessageBox::question(this,tr("Delete partial log"),
                    tr("Delete %1 permanently?").arg(file.fileName()))!=QMessageBox::Yes)continue;
            if(QFile::remove(file.absoluteFilePath()))
                logEvent(tr("Deleted partial log: %1").arg(file.fileName()));
            else
                logEvent(tr("Cannot delete %1: %2").arg(file.fileName(),QFile(file.absoluteFilePath()).errorString()));
        }
    }
    updateControls();
}

void EcuLoggerWindow::restoreOptions()
{
    const QSignalBlocker block(autoConnect_);
    if(!recording())absoluteTime_=preferences_->value("absoluteTime",false).toBool();
    autoConnect_->setChecked(preferences_->value("autoConnect",false).toBool());
    autoWrite_->setChecked(autoRecord_->isChecked());
    {
        const QSignalBlocker blockBatch(batchPollingAction_);
        // The option was renamed from "fastPoll" to "batchPolling"; honour an
        // existing saved choice under the old key so an update never resets it.
        const bool batch=preferences_->contains("batchPolling")
            ?preferences_->value("batchPolling").toBool()
            :preferences_->value("fastPoll",true).toBool();
        batchPollingAction_->setChecked(batch);
    }
    batchPolling_=batchPollingAction_->isChecked();
    debugLogEnabled_=preferences_->value("debugLog",false).toBool();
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
    auto *debug=new QCheckBox(tr("Debug log"),&dialog);
    debug->setChecked(debugLogEnabled_);
    debug->setToolTip(tr("Write timing and events to fastecu_debug_*.log and full VIN replies "
        "and recorded RAW samples to .log.trace in the datalog folder. The trace grows "
        "until logging ends. Check free disk space and review identifiers before sharing."));
    form->addRow(debug);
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
        debug->setChecked(false);
        family->setCurrentFont(QApplication::font());size->setValue(QApplication::font().pointSize());
        value->setValue(24);columns->setValue(3);extrema->setChecked(true);
        console->setValue(QFontDatabase::systemFont(QFontDatabase::FixedFont).pointSize());
    });
    if(dialog.exec()!=QDialog::Accepted)return;
    preferences_->setValue("csvPattern",pattern->text());
    preferences_->setValue("openFullSize",full->isChecked());
    preferences_->setValue("absoluteTime",absolute->isChecked());
    preferences_->setValue("debugLog",debug->isChecked());
    debugLogEnabled_=debug->isChecked();
    if(debugLogEnabled_&&!(debugLog_.isOpen()||trace_.isOpen())){
        openDebugLog();
        // Review R09: RAW capture starts now; an active session would only be
        // covered from this point on, so say that a session restart completes
        // the trail from the beginning.
        if(polling_||recording())
            logEvent(tr("Debug log enabled during an active session. Restart polling (Stop/Start) to capture the RAW trace from the beginning of the session."));
    }
    // Review S03: unchecking must close a trace-only capture too (a failed
    // ring log closes itself and must not strand the trace).
    else if(!debugLogEnabled_&&(debugLog_.isOpen()||trace_.isOpen()))closeDebugLog();
    preferences_->setValue("display/font",family->currentFont().family());
    preferences_->setValue("display/size",size->value());
    preferences_->setValue("display/value",value->value());
    preferences_->setValue("display/console",console->value());
    preferences_->setValue("display/columns",columns->value());
    preferences_->setValue("display/extrema",extrema->isChecked());
    restoreOptions();rebuildGauges();
}
