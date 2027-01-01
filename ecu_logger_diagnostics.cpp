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
    if(!polling_||diagnostic_||stopRequested_)return;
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
        if(!definition()->can)return;
        if(QMessageBox::warning(this,tr("Clear DTC"),tr("Clear diagnostic codes on ECU %1? This can erase freeze frames and reset readiness monitors. Only continue with the vehicle stationary and engine off.").arg(ecuId_),
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
    }
    if(!polling_||stopRequested_)return;
    diagnostic_=operation;
    updateMenus();
}

bool EcuLoggerWindow::runDiagnostic(QString &error)
{
    const auto *d=definition();
    QStringList lines;
    auto show=[&](const QString &message){
        if(!message.isEmpty())lines<<message;
        diagnosticText_->setPlainText(ecuId_+"  "+QDateTime::currentDateTime().toString(Qt::ISODate)+"\n\n"+lines.join("\n"));
        tabs_->setCurrentWidget(diagnosticText_);
        logEvent(lines.value(0));return true;
    };
    Bytes reply;
    if(diagnostic_==3){
        // Never retry a clear, even after a timeout.
        if(!d->can)return show(tr("Clear requires CAN."));
        const bool alternate=!d->subuds&&(d->tester!=0x7e0||d->ecu!=0x7e8);
        if(alternate)return show(tr("Select the engine OBD endpoint for clearing SSM codes."));
        const Bytes cmd=d->subuds?Bytes{0x14,0xff,0xff,0xff}:Bytes{4};
        const auto result=exchange(cmd,d->subuds?0x54:0x44,-1,reply,error);
        if(result==Reply::Negative)return show(error);
        if(result!=Reply::Positive)return false;
        return show(reply.size()==1?tr("Clear acknowledged. Read DTC again to verify."):tr("Unexpected response. Clear not confirmed."));
    }
    const auto protocol=d->diagnostics;
    const auto codes=protocol.firstChildElement("dtcodes");
    if(diagnostic_==2&&d->subuds){
        const auto result=exchange({0x19,2,0xff},0x59,2,reply,error);
        if(result==Reply::Negative)return show(error);
        if(result!=Reply::Positive)return false;
        if(reply.size()<3||(reply.size()-3)%4)return show(tr("Malformed DTC response."));
        QHash<uint32_t,QString> names;
        for(auto e=codes.firstChildElement("dtcode");!e.isNull();e=e.nextSiblingElement("dtcode")){
            uint32_t addr;if(hexAddress(e.attribute("tmpaddr"),addr))names.insert(addr,e.attribute("name"));
        }
        for(size_t i=3;i<reply.size();i+=4){
            const unsigned code=(reply[i]<<16)|(reply[i+1]<<8)|reply[i+2];
            const unsigned status=reply[i+3];
            if(!status)continue;
            QString state;
            if(status&4)state+=" pending";
            if(status&8)state+=" confirmed";
            lines<<QString("%1  %2  [0x%3]%4").arg(code,6,16,QChar('0')).arg(names.value(code)).arg(status,2,16,QChar('0')).arg(state);
        }
        return show(lines.isEmpty()?tr("No DTC reported."):QString());
    }
    if(d->subuds){
        LearningPlan plan;SubudsPlan batch;
        if(!plan.build(protocol.firstChildElement("learning"),ecuId_)||!batch.build(plan.addresses,d->id=="MPC574XR"))
            return show(tr("No compatible learning definition for this ECU ID."));
        if(!installPlan(batch,error))return false;
        std::vector<Bytes> data;
        const auto result=exchange(batch.request,0x62,-1,reply,error);
        if(result==Reply::Fault)return false;
        const auto refusal=error;
        if(!installPlan(subudsPlan_,error))return false;
        if(result==Reply::Negative)return show(refusal);
        if(!batch.unpack(reply,data)||!plan.render(data,lines)){lines.clear();return show(tr("Invalid learning response."));}
        return show({});
    }

    // SSM uses the same addressed A8 service on CAN and K-Line.
    QMap<uint32_t,uint8_t> values;
    QMap<int,std::vector<uint32_t>> params;
    QVector<std::vector<uint32_t>> knock;
    struct Flag {QString label;uint32_t address;int bit;};
    QVector<Flag> flags;
    if(diagnostic_==2){
        for(auto e=codes.firstChildElement("dtcode");!e.isNull();e=e.nextSiblingElement("dtcode")){
            const int bit=decimalAttribute(e,"bit",-1);if(bit<0||bit>7)continue;
            for(QString field:QStringList{"tmpaddr","memaddr"}){
                uint32_t addr;
                if(!hexAddress(e.attribute(field),addr)||addr>0xffffff)continue;
                values[addr]=0;
                flags.append(Flag{e.attribute("name")+(field=="tmpaddr"?" [temporary]":" [stored]"),addr,bit});
            }
        }
    }else{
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
    for(const auto &flag:flags)if(values.value(flag.address)&(1<<flag.bit))lines<<flag.label;
    for(auto p=params.cbegin();p!=params.cend();++p){
        Bytes raw{0xe8};for(auto a:p.value())raw.push_back(values.value(a));
        double value;
        if(!convertValue(p.key(),raw,value,error))return false;
        const auto &channel=d->parameters[p.key()];
        lines<<channel.name+"   "+QString::number(value,'f',3)+" "+channel.conversions[units_[p.key()]].units;
    }
    return show(lines.isEmpty()?tr("No set DTC bits in the selected definition."):QString());
}
