#include <QTableWidget>
#include <QHeaderView>
#include <QComboBox>
#include <QLineEdit>
#include <QAction>
#include <QClipboard>
#include <QApplication>
#include <QPushButton>
#include <QSaveFile>
#include <QFileDialog>
#include <QSignalBlocker>

#include "ecu_logger_window.h"
#include "ecu_logger_diagnostics.h"
#include <QMessageBox>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QLabel>
#include <QSpinBox>
#include <QPlainTextEdit>
#include <QTabWidget>

using namespace ecu_logger;

void EcuLoggerWindow::queueDiagnostic(int operation)
{
    const auto *selected=definition();
    if(!connected_||!owned_||!selected||fault_||diagnostic_||stopRequested_||(!polling_&&busy_))return;
    if(operation==1&&(!polling_||selected->tcu||selected->dual))return;
    const int modules=diagModule_->currentData().toInt();
    const auto revision=revision_;
    const auto epoch=connectionEpoch_;
    if(operation==1&&!definition()->subuds){
        flkcRows_=flkcCols_=0;flkcIndex_=-1;
        // RomRaider SSM FLKC layouts. Only use matching extended ECU IDs.
        QMap<QString,int> rows;
        const auto &parameters=definition()->parameters;
        for(int i=0;i<parameters.size();++i)
            if(available_[i]&&parameters[i].byEcu.count(ecuId_.toStdString()))rows.insert(parameters[i].id,i);
        int locator=-1,offset=0;
        if(rows.contains("E173"))locator=flkcIndex_=rows["E173"];
        else if(rows.contains("E31")&&rows.contains("E41")){
            locator=rows["E31"];flkcIndex_=rows["E41"];offset=20;
        }else if(rows.contains("E1")&&rows.contains("E12")){
            locator=rows["E1"];flkcIndex_=rows["E12"];offset=2;
        }
        if(locator>=0){
            const auto request=valueRequest(locator);
            if(request.size()<5)return;
            flkcBase_=((request[2]<<16)|(request[3]<<8)|request[4])+offset;
            QDialog dialog(this);dialog.setWindowTitle(tr("SSM learning table"));
            auto *form=new QFormLayout(&dialog);
            form->addRow(new QLabel(tr("Enter FLKC dimensions from the matching ROM. Leave zero to skip FLKC.")));
            QSpinBox r,c;r.setRange(0,16);c.setRange(0,16);
            form->addRow(tr("RPM rows"),&r);form->addRow(tr("Load columns"),&c);
            QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
            form->addRow(&buttons);
            connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
            connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
            if(dialog.exec()!=QDialog::Accepted)return;
            flkcRows_=r.value();flkcCols_=c.value();
        }
    }
    if(operation==3){
        if(!clearCodes_->isEnabled()||modules==3)return;
        const QString target=modules==2?tr("Transmission TCU"):tr("Engine ECU");
        const QString scope=selected->subuds?tr("All UDS DTC groups"):tr("OBD emissions codes only");
        if(QMessageBox::warning(this,tr("Clear DTC"),
            tr("%1 — %2. Clear codes? Freeze frames, readiness and other diagnostic or learned data may be lost. "
               "Continue only when stationary with the engine off.").arg(target,scope),
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
    }
    if(!connected_||!owned_||fault_||stopRequested_||diagnostic_||revision!=revision_||
       epoch!=connectionEpoch_||modules!=diagModule_->currentData().toInt())return;
    requestedModules_=modules;
    diagnostic_=operation;
    if(!polling_){
        busy_=true;updateControls();
        QString error;
        const bool ok=runDiagnostic(error);
        diagnostic_=0;busy_=false;
        if(!ok){fault_=true;connected_=false;setStatus(error);logEvent(error);}
        if(stopRequested_)disconnectEcu();
        updateControls();
    }
    updateMenus();
}

bool EcuLoggerWindow::runDiagnostic(QString &error)
{
    const auto *d=definition();
    QStringList lines;
    auto show=[&](const QString &message){
        if(!message.isEmpty())lines<<message;
        learningText_->setPlainText(ecuId_+"  "+QDateTime::currentDateTime().toString(Qt::ISODate)+"\n\n"+lines.join("\n"));
        tabs_->setCurrentWidget(learningText_);
        logEvent(lines.value(0));return true;
    };
    Bytes reply;
    if(diagnostic_!=1)return readDiagnostics(error);
    const auto protocol=d->diagnostics;
    if(d->subuds){
        LearningPlan plan;SubudsPlan batch;
        if(!plan.build(protocol.firstChildElement("learning"),ecuId_)||!batch.build(plan.addresses,d->id=="MPC574XR"))
            return show(tr("No compatible learning definition for this ECU ID."));
        if(!installPlan(batch,error))return false;
        std::vector<Bytes> data;
        const auto result=exchange(batch.request,0x62,-1,reply,error);
        if(result==Reply::Fault)return false;
        const auto refusal=error;
        if(!installPlan(pages_.plan(),error))return false;
        if(result==Reply::Negative)return show(refusal);
        if(!batch.unpack(reply,data)||!plan.render(data,lines)){lines.clear();return show(tr("Invalid learning response."));}
        return show({});
    }

    // SSM uses the same addressed A8 service on CAN and K-Line.
    QMap<uint32_t,uint8_t> values;
    QMap<int,std::vector<uint32_t>> params;
    QVector<std::vector<uint32_t>> knock;
    {
        if(flkcIndex_>=0&&flkcRows_&&flkcCols_){
            const auto &channel=d->parameters[flkcIndex_];
            const unsigned width=channel.id=="E12"?1:4;
            if(channel.addresses.size()!=width)return show(tr("Unexpected FLKC storage width."));
            for(int cell=0;cell<flkcRows_*flkcCols_;++cell){
                const auto base=flkcBase_+cell*(width==4?8:1);
                if(base+width>0x1000000)return show(tr("Invalid FLKC address range."));
                std::vector<uint32_t> bytes;
                for(unsigned j=0;j<width;++j){values[base+j]=0;bytes.push_back(base+j);}
                knock.append(bytes);
            }
        }
        const QStringList learned={"E1","E31","E13","E14","E15","E16","E44","E45","E46","E47","E62","E63","E64","E65"};
        for(int i=0;i<d->parameters.size();++i){
            const auto &p=d->parameters[i];
            if(!available_[i]||(!learned.contains(p.id)&&!p.name.contains("Learning",Qt::CaseInsensitive)&&!p.name.contains("(DAM)")))continue;
            const auto request=valueRequest(i);
            for(size_t j=2;j+2<request.size();j+=3){
                uint32_t addr=(request[j]<<16)|(request[j+1]<<8)|request[j+2];
                params[i].push_back(addr);values[addr]=0;
            }
        }
    }
    if(values.isEmpty()||values.size()>1024)return show(tr("No usable definition for this ECU."));
    auto it=values.begin();
    while(it!=values.end()){
        auto first=it;Bytes cmd{0xa8,0};
        while(it!=values.end()&&cmd.size()<50){
            const auto a=it.key();cmd.insert(cmd.end(),{uint8_t(a>>16),uint8_t(a>>8),uint8_t(a)});++it;
        }
        const auto result=exchange(cmd,0xe8,-1,reply,error);
        if(result==Reply::Negative)return show(error);
        if(result!=Reply::Positive)return false;
        if(reply.size()!=1+(cmd.size()-2)/3)return show(tr("Invalid SSM diagnostic length."));
        int j=1;while(first!=it){first.value()=reply[j++];++first;}
    }
    if(!knock.isEmpty()){
        lines<<tr("FLKC (RPM rows / load columns)");
        QStringList cells;
        for(const auto &cell:knock){
            Bytes raw{0xe8};for(auto a:cell)raw.push_back(values.value(a));
            double value;
            if(!convertValue(flkcIndex_,raw,value,error))return false;
            cells<<QString::number(value,'f',3).rightJustified(10);
            if(cells.size()==flkcCols_){lines<<cells.join(" ");cells.clear();}
        }
    }
    for(auto p=params.cbegin();p!=params.cend();++p){
        Bytes raw{0xe8};for(auto a:p.value())raw.push_back(values.value(a));
        double value;
        if(!convertValue(p.key(),raw,value,error))return false;
        const auto &channel=d->parameters[p.key()];
        lines<<channel.name+"   "+QString::number(value,'f',3)+" "+channel.conversions[units_[p.key()]].units;
    }
    return show(lines.isEmpty()?tr("No learning values available."):QString());
}

void EcuLoggerWindow::buildDiagnostics()
{
    auto *page=new QWidget(tabs_);
    auto *layout=new QVBoxLayout(page);
    auto *actions=new QHBoxLayout;
    layout->addLayout(actions);
    diagModule_=new QComboBox(page);
    diagModule_->setObjectName("diagnosticModule");
    actions->addWidget(diagModule_);
    auto button=[&](QString label,int op){
        auto *b=new QPushButton(label,page);actions->addWidget(b);
        connect(b,&QPushButton::clicked,this,[this,op]{queueDiagnostic(op);});
        return b;
    };
    diagRead_=button(tr("Read DTC"),2);
    diagClear_=button(tr("Clear DTC..."),3);
    diagInfo_=button(tr("Readiness / Freeze Frame"),4);
    auto *save=new QPushButton(tr("Save Report"),page);actions->addWidget(save);
    auto *filter=new QHBoxLayout;layout->addLayout(filter);
    diagFilter_=new QComboBox(page);
    diagFilter_->addItems({tr("All DTC"),tr("Pending / Temporary"),tr("Confirmed / Stored"),tr("Permanent"),tr("Test failed"),tr("Unverified")});
    diagSearch_=new QLineEdit(page);diagSearch_->setPlaceholderText(tr("Search code or description"));
    filter->addWidget(diagFilter_);filter->addWidget(diagSearch_,1);
    auto *copy=new QPushButton(tr("Copy row"),page);filter->addWidget(copy);
    layout->addWidget(diagnosticText_);diagnosticText_->setMaximumHeight(105);
    diagTable_=new QTableWidget(0,4,page);diagTable_->setObjectName("dtcTable");
    diagTable_->setHorizontalHeaderLabels({tr("Module"),tr("DTC"),tr("Description"),tr("Status")});
    diagTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    diagTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    diagTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    diagTable_->horizontalHeader()->setSectionResizeMode(2,QHeaderView::Stretch);
    diagTable_->setColumnWidth(3,210);diagTable_->setSortingEnabled(true);
    layout->addWidget(diagTable_,1);
    diagDetails_=new QPlainTextEdit(page);diagDetails_->setReadOnly(true);diagDetails_->setMaximumHeight(100);
    layout->addWidget(diagDetails_);
    auto detail=[this]{
        const int row=diagTable_->currentRow();
        auto *item=row<0?nullptr:diagTable_->item(row,0);
        return item?item->data(Qt::UserRole).toString():QString();
    };
    connect(diagTable_,&QTableWidget::itemSelectionChanged,this,[this,detail]{diagDetails_->setPlainText(detail());});
    connect(copy,&QPushButton::clicked,this,[detail]{if(!detail().isEmpty())QApplication::clipboard()->setText(detail());});
    connect(save,&QPushButton::clicked,this,[this]{
        QString report=diagnosticText_->toPlainText()+"\n";
        for(int i=0;i<2;++i)for(const auto &r:dtcs_[i])report+=(stale_[i]?tr("Stale — "):QString())+r.detail()+"\n";
        const auto path=QFileDialog::getSaveFileName(this,tr("Save Report"),"diagnostics.txt",tr("Text (*.txt)"));
        if(path.isEmpty())return;
        QSaveFile file(path);const auto data=report.toUtf8();
        if(!file.open(QIODevice::WriteOnly)||file.write(data)!=data.size()||!file.commit())
            QMessageBox::warning(this,tr("Save Report"),file.errorString());
    });
    connect(diagSearch_,&QLineEdit::textChanged,this,[this]{renderDiagnostics();});
    connect(diagFilter_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{renderDiagnostics();});
    connect(diagModule_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{updateDiagnostics();});
    tabs_->addTab(page,tr("Diagnostics"));
    learningText_=new QPlainTextEdit(tabs_);learningText_->setReadOnly(true);learningText_->setObjectName("learningResults");
    tabs_->addTab(learningText_,tr("Learning Table Values"));
}

void EcuLoggerWindow::updateDiagnostics()
{
    if(!diagModule_||!diagConnect_)return;
    const auto *d=definition();
    const int mask=!d?0:d->dual?(tcuOffline_?1:3):d->tcu?2:1;
    const bool changed=diagModule_->property("mask").toInt()!=mask;
    if(changed){
        QSignalBlocker lock(diagModule_);diagModule_->clear();diagModule_->setProperty("mask",mask);
        if(mask&1)diagModule_->addItem(tr("Engine ECU"),1);
        if(mask&2)diagModule_->addItem(tr("Transmission TCU"),2);
        if(mask==3)diagModule_->addItem(tr("All modules"),3);
    }
    const bool ready=connected_&&owned_&&!fault_&&!stopRequested_&&d;
    if(!ready){stale_[0]=stale_[1]=true;infoStale_[0]=infoStale_[1]=true;}
    if(diagModule_->property("ready").toBool()!=ready||changed||diagnosticText_->document()->isEmpty()){
        diagModule_->setProperty("ready",ready);renderDiagnostics();
    }
    diagConnect_->setEnabled(d&&!ownsTransport()&&!reconnectPending_);
    const bool enabled=ready&&!diagnostic_&&(polling_||!busy_);
    diagModule_->setEnabled(!diagnostic_);
    diagRead_->setEnabled(enabled);readCodes_->setEnabled(enabled);
    const int target=diagModule_->currentData().toInt();
    const bool clear=enabled&&target!=3&&d->can&&(d->subuds||
        (d->id=="OBD"&&(d->tester==0x7e0||d->tester==0x7e1))||
        (d->id=="SSM"&&target==1&&d->tester==0x7e0));
    clearCodes_->setEnabled(clear);diagClear_->setEnabled(clear);
    diagInfo_->setEnabled(enabled&&d->id=="OBD");
}

void EcuLoggerWindow::renderDiagnostics()
{
    QStringList summary;
    if(!connected_||fault_||stopRequested_)summary<<tr("Not connected");
    diagTable_->setSortingEnabled(false);diagTable_->setRowCount(0);diagDetails_->clear();
    for(int m=0;m<2;++m){
        if(!infoSummary_[m].isEmpty())summary<<(infoStale_[m]?tr("Stale — "):QString())+infoSummary_[m];
        if(!diagSummary_[m].isEmpty())summary<<diagSummary_[m]+(stale_[m]?tr(" — Stale"):QString());
        for(const auto &r:dtcs_[m]){
            if(diagFilter_->currentIndex()&&!(r.state&(1u<<(diagFilter_->currentIndex()-1))))continue;
            if(!r.detail().contains(diagSearch_->text(),Qt::CaseInsensitive))continue;
            const int row=diagTable_->rowCount();diagTable_->insertRow(row);
            QStringList cols{m?"TCU":"ECU",r.code(),r.name+" "+r.description,r.states().join(", ")};
            if(stale_[m])cols[3].prepend(tr("Stale — "));
            for(int i=0;i<4;++i){
                auto *item=new QTableWidgetItem(cols[i]);item->setToolTip(r.detail());
                item->setData(Qt::UserRole,cols[0]+" | "+cols[3]+" | "+r.detail());
                diagTable_->setItem(row,i,item);
            }
        }
    }
    diagTable_->setSortingEnabled(true);
    if(diagTable_->rowCount())diagTable_->selectRow(0);
    diagnosticText_->setPlainText(summary.isEmpty()?tr("Connected. Select Read DTC."):summary.join("\n"));
}

bool EcuLoggerWindow::readDiagnostics(QString &error)
{
    using namespace ecu_dtc;
    const auto *d=definition();
    if(!d||!owned_||!connected_||awaiting_||stopRequested_)return true;
    const bool clear=diagnostic_==3;
    if(clear&&requestedModules_==3)return true;
    bool fatal=false;
    for(int m=0;m<2&&!fatal&&!stopRequested_;++m){
        if((m&&tcuOffline_)||!(requestedModules_&(1<<m))||(!d->dual&&bool(m)!=d->tcu))continue;
        const auto route=m?LoggerRoute::Transmission:LoggerRoute::Engine;
        const QString module=m?"TCU":"ECU";
        QStringList notes;
        Bytes data;
        bool incomplete=false;
        auto ask=[&](Bytes request,int sub=-1){
            if(stopRequested_||fatal)return false;
            const auto sid=request.front();
            const auto result=exchange(request,sid+0x40,sub,data,error,route);
            if(result==Reply::Positive)return true;
            incomplete=true;
            const bool unsupported=result==Reply::Negative&&(lastNrc_==0x11||lastNrc_==0x12||lastNrc_==0x31);
            fatal=result==Reply::Fault&&(!timedOut_||pending_);
            notes<<hex(sid,2)+" "+(unsupported?tr("Not supported"):timedOut_?tr("No response"):tr("Read failed"))+" "+error;
            return false;
        };
        auto malformed=[&]{incomplete=true;notes<<tr("Read failed: malformed response");};
        auto finish=[&]{
            diagSummary_[m]=module+" "+d->id+" "+QDateTime::currentDateTime().toString(Qt::ISODate)+" "+notes.join(" | ");
            logEvent(diagSummary_[m]);
        };
        if(diagnostic_==4){
            if(d->id!="OBD")continue;
            if(ask({1,1},1)){
                const auto monitors=readiness(data);
                if(monitors.isEmpty())malformed();else notes<<monitors;
            }
            for(int base=0;base<=0xe0&&!stopRequested_&&!fatal;base+=32){
                if(!ask({2,uint8_t(base),0},base))break;
                if(data.size()!=7||data[2]!=0){malformed();break;}
                const auto bitmap=data;
                if(!base)notes<<tr("Freeze frame 0");
                bool failed=false;
                for(int bit=0;bit<31&&!stopRequested_&&!fatal;++bit){
                    if(!(bitmap[3+bit/8]&(128>>(bit%8))))continue;
                    const int pid=base+bit+1;
                    if(!ask({2,uint8_t(pid),0},pid)){failed=true;break;}
                    if(data.size()<4||data[2]!=0||(pid==2&&data.size()!=5)){malformed();continue;}
                    QString value;
                    for(size_t i=3;i<data.size();++i)value+=hex(data[i],2)+" ";
                    if(pid==2)value+=(data[3]||data[4])?sae((data[3]<<8)|data[4]):tr("No trigger DTC");
                    notes<<QString("PID %1: %2").arg(hex(pid,2),value);
                }
                if(failed||!(bitmap[6]&1))break;
            }
            infoStale_[m]=false;
            infoSummary_[m]=module+" "+QDateTime::currentDateTime().toString(Qt::ISODate)+" "+notes.join(" | ");
            logEvent(infoSummary_[m]);continue;
        }
        stale_[m]=true;
        if(clear){
            if(!d->can||(!d->subuds&&((d->id=="SSM"&&m)||(d->tester!=0x7e0&&d->tester!=0x7e1)))){
                notes<<tr("Clear not supported");finish();continue;
            }
            infoStale_[m]=true;
            const Bytes request=d->subuds?Bytes{0x14,0xff,0xff,0xff}:Bytes{4};
            const auto ack=exchange(request,d->subuds?0x54:0x44,-1,data,error,route);
            if(ack==Reply::Negative){notes<<tr("Clear refused: ")+error;finish();continue;}
            if(ack!=Reply::Positive||!clearAck(data,d->subuds)){
                notes<<tr("Clear outcome unknown. Do not retry automatically.")<<error;
                fatal=ack==Reply::Fault&&(!timedOut_||pending_);finish();continue;
            }
            notes<<tr("Clear acknowledged");
            if(stopRequested_){notes<<tr("Verification cancelled");finish();break;}
        }
        QVector<Record> rows;
        bool valid=false;
        const auto codes=d->diagnostics.firstChildElement("dtcodes");
        // Jengacat terminators can carry a nonzero SSM address. Never poll them.
        auto terminator=[](const QDomElement &e){
            return e.attribute("name").trimmed()=="(end of list, not a trouble code)";
        };
        if(d->subuds){
            Records found;
            if(ask({0x19,2,0xff},2)){
                valid=uds(data,found);
                if(!valid)malformed();
                for(auto e=codes.firstChildElement("dtcode");!e.isNull();e=e.nextSiblingElement("dtcode")){
                    if(terminator(e))continue;
                    for(const auto &key:QStringList{"tmpaddr","memaddr"}){
                        uint32_t code;
                        if(!hexAddress(e.attribute(key),code)||!found.contains(code))continue;
                        auto &r=found[code];r.id=e.attribute("id");r.name=e.attribute("name");r.description=e.attribute("desc");
                    }
                }
                for(const auto &r:found)rows<<r;
            }
        }else if(d->id=="OBD"){
            Records found;
            for(uint8_t sid:{3,7,10}){
                if(!ask({sid}))continue;
                if(!obd(data,sid,true,m,found))malformed();
                else {valid=true;notes<<hex(sid,2)+tr(" count %1").arg(data[1]);}
            }
            for(const auto &r:found)rows<<r;
        }else{
            struct Flag {QDomElement xml;uint32_t tmp,mem;int bit;};
            QVector<Flag> fields;
            QMap<uint32_t,uint8_t> values;
            for(auto e=codes.firstChildElement("dtcode");!e.isNull();e=e.nextSiblingElement("dtcode")){
                if(terminator(e)||!moduleTarget(e,m))continue;
                // RomRaider ReadCodesManagerImpl uses the init data length without SID.
                const auto id=e.attribute("id");
                if((ssmInitLength_[m]<56&&id=="D256")||(ssmInitLength_[m]<104&&id=="D488"))break;
                const int bit=decimalAttribute(e,"bit",-1);uint32_t tmp,mem;
                if(bit<0||bit>7||!hexAddress(e.attribute("tmpaddr"),tmp)||!hexAddress(e.attribute("memaddr"),mem)||
                   tmp>0xffffff||mem>0xffffff){incomplete=true;continue;}
                fields.append(Flag{e,tmp,mem,bit});values.insert(tmp,0);values.insert(mem,0);
            }
            if(values.isEmpty()||values.size()>1024){notes<<tr("Not supported: no usable SSM DTC map");incomplete=true;}
            else {
                auto it=values.begin();
                while(it!=values.end()){
                    auto first=it;Bytes cmd{0xa8,0};
                    while(it!=values.end()&&cmd.size()<50){
                        const auto a=it.key();cmd.insert(cmd.end(),{uint8_t(a>>16),uint8_t(a>>8),uint8_t(a)});++it;
                    }
                    if(!ask(cmd)){
                        // A8 does not echo the addresses. Never let a late E8 become a live sample.
                        if(timedOut_)fatal=true;
                        break;
                    }
                    if(data.size()!=1+(cmd.size()-2)/3){malformed();break;}
                    size_t j=1;while(first!=it){first.value()=data[j++];++first;}
                    valid=it==values.end();
                }
                if(valid)for(const auto &f:fields){
                    const auto t=values[f.tmp],s=values[f.mem];
                    const unsigned bit=1u<<f.bit;
                    if(!((t|s)&bit))continue;
                    Record r;r.format=Ssm;r.tcu=m;r.id=f.xml.attribute("id");r.name=f.xml.attribute("name");
                    r.description=f.xml.attribute("desc");r.raw=f.tmp;
                    r.source=hex(f.tmp,6)+"="+hex(t,2)+" / "+hex(f.mem,6)+"="+hex(s,2)+tr(" bit %1").arg(f.bit);
                    if(t==255&&s==255)r.state=Ambiguous;
                    else r.state=((t&bit)?Temporary:0)|((s&bit)?Stored:0);
                    rows<<r;
                }
            }
        }
        if(valid){
            dtcs_[m]=rows;stale_[m]=false;
            if(incomplete)notes<<tr("Partial result");
            else notes<<(rows.isEmpty()?tr("No DTC"):tr("Reported entries: %1").arg(int(rows.size())));
        }
        if(stopRequested_)notes<<tr("Cancelled");
        if(clear&&(!valid||incomplete))notes<<tr("Clear verification incomplete");
        finish();
    }
    renderDiagnostics();tabs_->setCurrentWidget(diagnosticText_->parentWidget());
    return !fatal;
}
