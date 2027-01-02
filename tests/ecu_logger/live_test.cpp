#include "ecu_logger_window.h"
#include "app_settings.h"
#include "ecu_logger_graph.h"
#include "ecu_log_viewer.h"
#include "fake/serial_port_actions.h"
#include "ecu_logger_csv.h"
#include <QApplication>
#include <QAction>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QScreen>
#include <QSpinBox>
#include <QListWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QLabel>
#include <QGridLayout>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QThread>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>

int main(int argc,char **argv){
    if(qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    QTemporaryDir tmp;assert(tmp.isValid());
    const QString xml=tmp.filePath("test.xml");
    const QByteArray rpm=R"(<parameter id="rpm" name="Speed"><address>0x0C</address><conversions><conversion units="rpm" expr="x/4" format="0" storagetype="uint16"/></conversions></parameter>)";
    const QByteArray psi=R"(<conversion units="psi" expr="x*0.145" format="0.0"/>)";
    const QByteArray kpa=R"(<conversion units="kPa" expr="x" format="0"/>)";
    auto write=[&](bool reverse){
        const QByteArray map=R"(<parameter id="map" name="Pressure"><address>0x0B</address><conversions>)"+
            (reverse?psi+kpa:kpa+psi)+"</conversions></parameter>";
        QFile file(xml);assert(file.open(QIODevice::WriteOnly));
        file.write(R"(<logger><protocols><protocol id="OBD"><transports><transport id="iso15765"><module id="ecu"/></transport></transports><parameters>)");
        file.write(reverse?map+rpm:rpm+map);
        file.write("</parameters></protocol></protocols></logger>");
    };
    auto button=[](QWidget &w,const QString &text)->QPushButton*{
        for(auto *b:w.findChildren<QPushButton*>())if(b->text()==text)return b;
        qFatal("Missing button %s",qPrintable(text));
    };
    auto wait=[&](auto condition){
        QElapsedTimer clock;clock.start();
        while(!condition()&&clock.elapsed()<3000)app.processEvents();
        assert(condition());
    };
    SerialPortActions adapter;
    auto diagnostics=[&](EcuLoggerWindow &w,bool uds){
        auto *output=w.findChild<QPlainTextEdit*>("diagnosticResults");
        auto request=[&](QString label){
            for(auto *a:w.findChildren<QAction*>())if(a->text()==label){assert(a->isEnabled());a->trigger();return;}
            assert(false);
        };
        request("Read DTC");
        auto *codes=w.findChild<QTableWidget*>("dtcTable");
        wait([&]{return codes->rowCount()==1;});
        assert(codes->item(0,2)->text().contains("P0335"));
        assert(codes->item(0,3)->text().contains(uds?"Confirmed":"Temporary"));
        if(!uds){
            assert(codes->item(0,1)->text()=="P0335"&&codes->item(0,2)->text().contains("Crank sensor"));
            assert(codes->item(0,3)->text().contains("Stored"));
            adapter.ambiguousSsm=true;
            request("Read DTC");
            wait([&]{return codes->item(0,3)->text().contains("Unverified");});
            adapter.ambiguousSsm=false;
        }
        auto *learning=w.findChild<QPlainTextEdit*>("learningResults");
        request("Learning Table Values");
        wait([&]{return learning->toPlainText().contains(uds?"DAM":"Learning");});
        const int before=adapter.clears;
        for(auto answer:{QMessageBox::Cancel,QMessageBox::Yes}){
            QTimer::singleShot(20,[answer]{
                auto *box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                assert(box);box->button(answer)->click();
            });
            request("Clear DTC...");
            if(answer==QMessageBox::Cancel)assert(adapter.clears==before);
        }
        wait([&]{return output->toPlainText().contains("Clear acknowledged");});
        assert(w.polling()&&adapter.clears==before+1);
    };
    auto setup=[&](EcuLoggerWindow &w){
        w.setAcquireGuard([]{return QString();});
        w.setSource(xml,"iso15765","OBD","Mock",tmp.path(),tmp.filePath("logger.cfg"));
        w.show();app.processEvents();
        auto *table=w.findChild<QTableWidget*>("loggerParameters");
        assert(table&&table->rowCount()==2);
        return table;
    };
        auto action=[](QWidget &w,const QString &label)->QAction*{
            for(auto *a:w.findChildren<QAction*>())if(a->text()==label)return a;
            qFatal("Missing action %s",qPrintable(label));
        };
    {
        using namespace ecu_dtc;
        Records rows;
        assert(uds({0x59,2,255},rows)&&rows.isEmpty());
        for(unsigned mask:{0u,4u,12u,128u,255u})for(unsigned status=0;status<256;++status){
            assert(uds({0x59,2,uint8_t(mask),0xab,0xcd,0xef,uint8_t(status)},rows));
            const auto r=rows.value(0xabcdef);
            assert(r.status==status&&r.mask==mask);
            const QStringList expected={"Test failed","Test failed this operation cycle","Pending DTC",
                "Confirmed DTC","Test not completed since last clear","Test failed since last clear",
                "Test not completed this operation cycle","Warning indicator requested"};
            for(int bit=0;bit<8;++bit)assert(r.states().contains(expected[bit])==bool(status&mask&(1u<<bit)));
            assert(bool(r.state&Temporary)==bool(mask&status&4));
            assert(bool(r.state&Stored)==bool(mask&status&8));
        }
        assert(uds({0x59,2,255,1,2,3,4,1,2,3,8,2,3,4,0},rows)&&rows.size()==2&&rows.value(0x10203).status==12);
        for(const auto &bad:std::vector<Payload>{{},{0x59,2},{0x59,1,0},{0x58,2,0},{0x59,2,0,1},{0x59,2,255,1,2,3}})
            assert(!uds(bad,rows));
        rows.clear();
        assert(obd({0x43,0},3,true,false,rows)&&rows.isEmpty());
        assert(!obd({0x43,1,1},3,true,false,rows)&&!obd({0x43,0,1,2},3,true,false,rows));
        assert(!obd({0x47,0},3,true,false,rows)&&!obd({0x43,1},3,false,false,rows));
        assert(obd({0x43,2,1,0x71,0xff,0xff},3,true,true,rows));
        assert(obd({0x47,1,1,0x71},7,true,true,rows)&&rows.value(0x171).state==3);
        assert(rows.value(65535).code()=="U3FFF"&&rows.value(0x171).code()=="P0171");
        assert(clearAck({0x54},true)&&!clearAck({0x54,0},true)&&!clearAck({0x44},true));
        assert(!readiness({0x41,1,2}).size()&&readiness({0x41,1,128,1,0,0}).contains("MIL ON"));
        std::cout<<"PASS DTC framing, status masks, unknown and duplicate codes\n";
    }
    write(false);
    {
        QTemporaryDir dir;assert(dir.isValid());
        SerialPortActions bus;EcuLoggerWindow w(&bus);
        w.setAcquireGuard([]{return QString();});
        const QString cfg=dir.filePath("logger.cfg");
        w.setSource(xml,"iso15765","OBD","Mock",dir.path(),cfg);
        auto *rows=w.findChild<QTableWidget*>("loggerParameters");
        button(w,"Select All")->click();
        button(w,"Start")->click();assert(w.polling());
        button(w,"Start log file")->click();assert(w.recording());
        bus.scripted={QByteArray::fromHex("000007E87F0131")};
        wait([&]{return rows->item(0,0)->checkState()==Qt::Unchecked;});
        assert(rows->item(1,0)->checkState()==Qt::Checked&&w.recording()&&w.polling());
        assert(rows->item(0,1)->toolTip().contains("Excluded"));
        wait([&]{return bus.request.endsWith(QByteArray::fromHex("010B"));});
        QElapsedTimer clock;clock.start();while(clock.elapsed()<120)app.processEvents();
        button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
        const auto files=QDir(dir.path()).entryList({"*.csv"});assert(files.size()==1);
        QFile csv(dir.filePath(files.first()));assert(csv.open(QIODevice::ReadOnly));
        const auto header=csv.readLine();
        assert(header.contains("Speed")&&header.contains("Pressure")&&csv.readAll().contains(",,100"));
        EcuLoggerWindow reopened(&bus);
        reopened.setSource(xml,"iso15765","OBD","Mock",dir.path(),cfg);
        auto *saved=reopened.findChild<QTableWidget*>("loggerParameters");
        assert(saved->item(0,0)->checkState()==Qt::Checked&&saved->item(1,0)->checkState()==Qt::Checked);
        std::cout<<"PASS temporary channel exclusion preserves CSV columns and saved selection\n";
    }
    {
        SerialPortActions bus;EcuLoggerWindow w(&bus);
        auto *params=setup(w);
        const auto initial=params->item(0,0)->checkState();
        auto *transport=w.findChild<QComboBox*>("loggerTransport");
        auto *protocol=w.findChild<QComboBox*>("loggerProtocol");
        assert(transport&&protocol&&transport->count()==2);
        assert(transport->itemText(0).startsWith("CAN")&&transport->itemText(1).startsWith("K-Line"));
        for(const QString &id:QStringList{"SSM","OBD","SH725XX","RH850","MPC574XR","SUBUDS"}){
            const auto *rule=ecu_logger::loggerProtocolSupport(id);
            assert(rule);
            for(bool can:{false,true})for(bool tcu:{false,true})
                assert(rule->accepts(can,tcu)==(id=="SSM"||(can&&(id=="OBD"||!tcu))));
        }
        assert(!ecu_logger::loggerProtocolSupport("DS2"));
        auto refresh=[&](QString vehicle,QString configured){
            w.setSource(xml,w.transportForVehicle(vehicle,configured),"OBD","Mock",tmp.path(),tmp.filePath("logger.cfg"));
        };
        refresh("raw","CAN");
        assert(transport->currentText()=="Select transport"&&!protocol->count());
        transport->setCurrentIndex(transport->findData("iso15765"));
        assert(transport->count()==2&&protocol->count()==1);
        refresh("1","iso15765");
        assert(transport->currentData()=="iso15765"&&protocol->count()==1);
        transport->setCurrentIndex(transport->findData("K-Line"));
        refresh("1","iso15765");
        assert(transport->currentData()=="K-Line"&&protocol->count()==0);
        refresh("2","iso15765");
        assert(transport->currentData()=="iso15765"&&protocol->count()==1);
        refresh("3","K-Line");
        assert(transport->currentData()=="K-Line");
        transport->setCurrentIndex(transport->findData("iso15765"));
        refresh("3","K-Line");
        assert(transport->currentData()=="iso15765"&&protocol->count()==1);
        w.hide();refresh("3","K-Line");assert(transport->currentData()=="K-Line");
        refresh("1","iso15765");w.show();app.processEvents();
        button(w,"Select All")->click();
        bus.scripted={QByteArray::fromHex("000007E8410000100000")};
        action(w,"Connect for diagnostics only")->trigger();
        assert(params->item(0,0)->checkState()==Qt::Checked);
        assert(params->item(1,0)->checkState()==Qt::Unchecked&&params->isRowHidden(1));
        assert(!transport->isEnabled());
        assert(w.connected()&&!w.polling()&&!w.recording());
        auto *out=w.findChild<QPlainTextEdit*>("diagnosticResults");
        auto *table=w.findChild<QTableWidget*>("dtcTable");
        action(w,"Read DTC")->trigger();
        assert(table->rowCount()==1&&table->item(0,1)->text()=="P0171");
        auto confirm=[&](QMessageBox::StandardButton answer){
            const int sent=bus.clearWrites;
            QTimer::singleShot(10,[answer]{
                auto *box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                assert(box&&box->defaultButton()==box->button(QMessageBox::Cancel));
                box->button(answer)->click();
            });
            action(w,"Clear DTC...")->trigger();
            assert(bus.clearWrites==sent+(answer==QMessageBox::Yes?1:0));
        };
        confirm(QMessageBox::Cancel);
        const int before=bus.storedReads;
        bus.scripted={QByteArray::fromHex("000007E944"),QByteArray::fromHex("000007E87F0478"),QByteArray::fromHex("000007E844")};
        confirm(QMessageBox::Yes);
        assert(bus.scripted.isEmpty()&&bus.storedReads==before+1&&table->rowCount()==1);
        assert(out->toPlainText().contains("Clear acknowledged")&&table->item(0,1)->text()=="P0171");
        bus.scripted={QByteArray::fromHex("000007E87F0422")};
        confirm(QMessageBox::Yes);
        assert(out->toPlainText().contains("Clear refused")&&bus.storedReads==before+1);
        bus.scripted={QByteArray::fromHex("000007E84400")};
        confirm(QMessageBox::Yes);assert(out->toPlainText().contains("outcome unknown"));
        bus.scripted={"timeout"};confirm(QMessageBox::Yes);bus.scripted.clear();
        assert(out->toPlainText().contains("outcome unknown")&&bus.storedReads==before+1);
        bus.scripted={QByteArray::fromHex("000007E844"),"failure"};
        confirm(QMessageBox::Yes);
        assert(out->toPlainText().contains("verification incomplete")&&!w.connected());
        assert(params->item(0,0)->checkState()==initial&&table->item(0,3)->text().contains("Stale"));
        button(w,"Stop")->click();assert(!w.ownsTransport());
        assert(transport->isEnabled());
        std::cout<<"PASS vehicle defaults and independent logger transport selection\n";
        std::cout<<"PASS diagnostics-only, foreign reply, pending, clear confirmation, timeout and failed verification\n";
    }

    {
        EcuLoggerWindow w(&adapter);auto *table=setup(w);
        assert(w.isMaximized()&&button(w,"Start")->isHidden()&&button(w,"Stop")->isHidden());
        auto *sort=w.findChild<QComboBox*>("parameterSort");sort->setCurrentIndex(1);
        assert(table->visualRow(1)==0);
        sort->setCurrentIndex(2);assert(table->visualRow(1)==1);
        button(w,"Select All")->click();
        assert(table->item(0,0)->checkState()&&table->item(1,0)->checkState());
        assert(!table->cellWidget(0,2)&&table->item(0,2)->text()=="rpm");
        assert(!(table->item(0,2)->flags()&Qt::ItemIsEditable));
        auto *choices=qobject_cast<QComboBox*>(table->cellWidget(1,2));
        assert(choices&&choices->count()==2);
        auto firstGauge=[&]{
            const auto cards=w.findChildren<QFrame*>("loggerGauge");
            assert(cards.size()==2);
            auto *grid=qobject_cast<QGridLayout*>(cards.first()->parentWidget()->layout());
            assert(grid&&grid->itemAtPosition(0,0));
            return grid->itemAtPosition(0,0)->widget()->findChild<QLabel*>()->text();
        };
        assert(firstGauge()=="Speed (rpm)");
        sort->setCurrentIndex(1);assert(firstGauge()=="Pressure (kPa)");
        choices->setCurrentText("psi");assert(firstGauge()=="Pressure (psi)");
        sort->setCurrentIndex(0);assert(firstGauge()=="Speed (rpm)");
        sort->setCurrentIndex(2);
        auto *filter=w.findChild<QLineEdit*>("parameterFilter");filter->setText("Spe");
        sort->setCurrentIndex(1);assert(firstGauge()=="Pressure (psi)");
        sort->setCurrentIndex(2);assert(firstGauge()=="Speed (rpm)");
        button(w,"Unselect All")->click();
        assert(!table->item(0,0)->checkState()&&table->item(1,0)->checkState());
        qobject_cast<QComboBox*>(table->cellWidget(1,2))->setCurrentText("psi");
        w.findChild<QCheckBox*>("autoRecord")->setChecked(true);
    }
    write(true);
    {QSettings prefs(tmp.filePath("ecu_logger.ini"),QSettings::IniFormat);prefs.setValue("debugLog",true);prefs.sync();}
    {
        EcuLoggerWindow w(&adapter);auto *table=setup(w);
        assert(table->item(0,0)->checkState()&&!table->item(1,0)->checkState());
        assert(table->visualRow(1)==0);
        auto *units=qobject_cast<QComboBox*>(table->cellWidget(0,2));
        assert(units->currentText()=="psi");
        button(w,"Start")->click();assert(w.polling()&&w.recording());
        assert(QDir(tmp.path()).entryList({"*.csv.part"}).size()==1);
        assert(QDir(tmp.path()).entryList({"*.csv"}).isEmpty());
        auto *console=w.findChild<QPlainTextEdit*>("loggerConsole");
        assert(console&&console->isReadOnly()&&console->maximumBlockCount()==0);
        const auto text=[&]{return console->toPlainText();};
        assert(text().contains("Log started at: ")&&text().contains("Logger type: OBD"));
        assert(text().contains("Interface: Mock\n")&&text().contains("ISO: iso15765\n"));
        assert(text().contains("XML: "+xml));
        assert(text().contains("CAL ID: LF9B200U")&&text().contains("CVN: 0123ABCD"));
        assert(text().contains("ECU ID: not available")&&text().contains("Start write log file"));
        adapter.wrongPid=true;
        wait([&]{return adapter.reads>=4;});
        assert(text().contains("incorrect CAN answer:")&&text().contains("41 0D 00"));
        adapter.readError=true;wait([&]{return !w.polling();});
        assert(!w.recording()&&w.ownsTransport());
        adapter.readError=false;button(w,"Retry")->click();
        assert(adapter.opens==2&&adapter.releases==1&&w.polling()&&w.recording());
        wait([&]{return adapter.reads>=7;});
        button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
        auto files=QDir(tmp.path()).entryList({"fastecu_logger_*.csv"});
        assert(files.size()==2&&QDir(tmp.path()).entryList({"*.csv.part"}).isEmpty());
        assert(text().count("Log started at: ")==2&&text().count("End write log file")==2);
        assert(text().count("Save log file: ")==2&&text().contains("Receive/transport error"));
        for(const auto &name:files){
            assert(text().contains("Save log file: "+tmp.filePath(name)));
            QFile txt(tmp.filePath(QFileInfo(name).completeBaseName()+".txt"));assert(txt.open(QIODevice::ReadOnly));
            const auto events=txt.readAll();
            assert(events.contains("Interface: Mock")&&events.contains("ISO: iso15765")&&events.contains("XML: "+xml.toUtf8()));
            assert(events.count("Save log file: ")==1&&events.contains(name.toUtf8()));
            assert(events.count("Log started at: ")==1&&events.count("Start write log file")==1);
            QFile csv(tmp.filePath(name));assert(csv.open(QIODevice::ReadOnly));
            assert(csv.readLine().contains("Pressure (psi)")&&csv.readLine().trimmed().endsWith(",14.5"));
        }
        w.findChild<QCheckBox*>("autoRecord")->setChecked(false);
        units->setCurrentText("kPa");
        button(w,"Start")->click();assert(w.polling()&&!w.recording());
        wait([&]{return adapter.reads>=10;});
        assert(text().count("Start write log file")==2);
        button(w,"Save full session")->click();assert(w.polling()&&!w.recording());
        button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
        files=QDir(tmp.path()).entryList({"fastecu_session_*.csv"});
        assert(files.size()==1);
        assert(text().contains("Save log file: "+tmp.filePath(files.first())));
        assert(text().contains("File logging is off."));
        QFile fullText(tmp.filePath(QFileInfo(files.first()).completeBaseName()+".txt"));
        assert(fullText.open(QIODevice::ReadOnly));
        const auto all=fullText.readAll();
        assert(all.count("Log started at: ")==3&&all.contains("Receive/transport error"));
        assert(all.contains(files.first().toUtf8())&&all.contains("File logging is off."));
        const auto rate=w.findChild<QLabel*>("loggerMetrics")->text();
        assert(rate.startsWith("0.0 Hz | -- ms/cycle"));
        QFile csv(tmp.filePath(files.first()));assert(csv.open(QIODevice::ReadOnly));
        ecu_logger::LogReader reader;
        while(!csv.atEnd())assert(reader.read(csv.readLine().toStdString()));
        assert(reader.names.size()==2&&reader.points.size()>=7);
        assert(reader.points.front().values[0]==14.5&&std::isnan(reader.points.front().values[1]));
        assert(std::isnan(reader.points.back().values[0])&&reader.points.back().values[1]==100);
        const auto traces=QDir(tmp.path()).entryList({"*.log.trace"});
        assert(traces.size()==1);
        QFile raw(tmp.filePath(traces.first()));assert(raw.open(QIODevice::ReadOnly));
        const auto data=raw.readAll();
        assert(data.mid(data.lastIndexOf("File logging is off")).contains("raw: row "));
        int n=0;
        QList<QByteArray> traceRows;
        for(const auto &line:data.split('\n'))if(line.contains("raw: row ")){
            ++n;assert(line.contains("raw: row "+QByteArray::number(n)+" t="));
            traceRows<<line;
        }
        assert(n>=int(reader.points.size()));
        // Review R09: while a CSV recording runs, every RAW row carries the
        // exact stamp of its CSV row - each phase-1 recording stamp is present
        // in the trace instead of the session clock.
        const auto logFiles=QDir(tmp.path()).entryList({"fastecu_logger_*.csv"});
        assert(logFiles.size()==2);
        for(const auto &name:logFiles){
            QFile c(tmp.filePath(name));assert(c.open(QIODevice::ReadOnly));
            c.readLine();
            while(!c.atEnd()){
                const QString stamp=QString::fromLatin1(c.readLine()).section(',',0,0);
                bool found=false;
                for(const auto &t:traceRows)if(t.contains(" t="+stamp.toUtf8()+" ")){found=true;break;}
                assert(found);
            }
        }
        // After recording stopped the session clock stamps the rows again: the
        // region between the first "File logging is off" marker (the recording-
        // off Start) and the next log start grows monotonically and contains
        // the last recorded session point.
        const int regionStart=data.indexOf("File logging is off");
        assert(regionStart>=0);
        const int regionEnd=data.indexOf("Log started at: ",regionStart);
        const auto region=data.mid(regionStart,(regionEnd<0?data.size():regionEnd)-regionStart);
        double prev=-1;bool lastPointSeen=false;int regionRows=0;
        for(const auto &line:QString::fromLatin1(region).split('\n'))if(line.contains("raw: row ")){
            const int at=line.indexOf(QStringLiteral(" t="));
            const double stamp=line.mid(at+3,line.indexOf(' ',at+3)-at-3).toDouble();
            assert(stamp>=prev);prev=stamp;++regionRows;
            if(qFuzzyCompare(1.0+stamp,1.0+reader.points.back().seconds))lastPointSeen=true;
        }
        // The recording-off Start guarantees at least one more completed
        // cycle; its row (and the last session point) carry the session clock.
        assert(regionRows>=1&&lastPointSeen);
        assert(data.contains(" 410b64\n"));
        assert(data.contains("raw: row "+QByteArray::number(int(reader.points.size()))+" t="));
        auto *g=w.findChild<QListWidget*>("graphChannels");assert(g->count()==1);
        g->item(0)->setCheckState(Qt::Unchecked);g->item(0)->setCheckState(Qt::Checked);
        table->item(0,0)->setCheckState(Qt::Unchecked);table->item(1,0)->setCheckState(Qt::Checked);
        button(w,"Start")->click();assert(w.polling()&&g->count()==1&&g->item(0)->checkState()==Qt::Checked);
        g->item(0)->setCheckState(Qt::Unchecked);
        button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
        button(w,"Start")->click();assert(w.polling()&&g->item(0)->checkState()==Qt::Unchecked);
        button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
        button(w,"Unselect All")->click();
        w.close();w.show();assert(!button(w,"Save full session")->isEnabled());
    }
    {
        EcuLoggerWindow w(&adapter);auto *table=setup(w);
        assert(!table->item(0,0)->checkState()&&!table->item(1,0)->checkState());
        button(w,"Start")->click();assert(!adapter.open);
    }
    {
        QFile sub(tmp.filePath("sub.xml"));assert(sub.open(QIODevice::WriteOnly));
        sub.write(R"xml(<logger><protocols><protocol id="SH725XX">
          <transports><transport id="iso15765"><module id="ecu" tester="7E0" address="7E8"/>
          <module id="ecu" tester="7A2" address="7AA"/></transport></transports>
          <ecuparams><ecuparam id="map" name="Pressure"><ecu id="9200000007" mask="FF000000FF"><address>0x1234</address></ecu>
          <conversions><conversion units="kPa"/><conversion units="psi" expr="x*0.145"/></conversions>
          </ecuparam>
          <ecuparam id="other" name="Other ROM"><ecu id="92045C7008"><address>0x5678</address></ecu>
          <conversions><conversion units="kPa"/></conversions></ecuparam></ecuparams>
          <learning damtype="uint8" damexpr="x/16"><learningecu ids="92045C7007" dam="0xf81100"/></learning>
          <dtcodes><dtcode name="P0335" tmpaddr="0x000335"/></dtcodes></protocol></protocols></logger>)xml");
        sub.close();
        QSettings prefs(tmp.filePath("ecu_logger.ini"),QSettings::IniFormat);
        prefs.setValue("debugLog",true);prefs.sync();
        for(int pass=0;pass<2;++pass){
            if(pass==1)QThread::msleep(3);
            EcuLoggerWindow w(&adapter);
            w.setSource(xml,"iso15765","OBD","Mock",tmp.path(),tmp.filePath("logger.cfg"),{sub.fileName()});
            auto *protocol=w.findChild<QComboBox*>("loggerProtocol");
            auto *table=w.findChild<QTableWidget*>("loggerParameters");
            assert(protocol->count()==3);
            auto unit=[&]{return qobject_cast<QComboBox*>(table->cellWidget(0,2));};
            if(!pass){
                protocol->setCurrentIndex(2);
                button(w,"Unselect All")->click();
                unit()->setCurrentText("psi");
                protocol->setCurrentIndex(1);
                assert(unit()->currentText()=="kPa"&&table->item(0,0)->checkState());
                protocol->setCurrentIndex(2);
            }
            assert(protocol->currentIndex()==2&&unit()->currentText()=="psi"&&!table->item(0,0)->checkState());
            if(pass==1){
                protocol->setCurrentIndex(1);
                w.setAcquireGuard([]{return QString();});
                button(w,"Start")->click();
                assert(w.polling()&&!w.recording());
                auto *console=w.findChild<QPlainTextEdit*>("loggerConsole");
                const auto text=console->toPlainText();
                assert(text.contains("Logger type: SUBUDS / SH725XX"));
                assert(text.contains("CAL ID: LF9B200U")&&text.contains("ECU ID: 92045C7007"));
                assert(text.contains("CVN: 0123ABCD")&&text.contains("VIN: TESTABC1234567890"));
                diagnostics(w,true);
                button(w,"Start log file")->click();
                const int start=adapter.batches;
                wait([&]{return adapter.batches>=start+3;});
                QThread::msleep(130);
                wait([&]{return adapter.batches>=start+6;});
                button(w,"End log file")->click();
                assert(w.polling()&&!w.recording());
                assert(console->toPlainText().contains("End write log file"));
                assert(console->toPlainText().contains("Save log file: "));
                button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
                const int before=adapter.batches;
                protocol->setCurrentIndex(2);
                button(w,"Select All")->click();
                assert(table->rowCount()==2&&table->item(1,0)->checkState()==Qt::Checked);
                console->clear();
                adapter.badVin=true;
                button(w,"Start")->click();
                adapter.badVin=false;
                assert(table->item(0,0)->checkState()==Qt::Checked);
                assert(table->item(1,0)->checkState()==Qt::Unchecked&&table->isRowHidden(1));
                assert(w.polling()&&adapter.extraFilters==1);
                const auto alternate=console->toPlainText();
                assert(alternate.contains("CAL ID: LF9B200U")&&alternate.contains("ECU ID: 92045C7007"));
                assert(alternate.contains("CVN: 0123ABCD")&&alternate.contains("VIN: TESTABC1234567890"));
                wait([&]{return adapter.batches>before;});
                button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
                assert(!table->isRowHidden(1)&&table->item(1,0)->checkState()==Qt::Checked);
                assert(table->item(1,1)->toolTip().contains("XML candidate"));
                w.close();
                bool verified=false;
                for(const auto &name:QDir(tmp.path()).entryList({"*.log.trace"})){
                    QFile trace(tmp.filePath(name));assert(trace.open(QIODevice::ReadOnly));
                    const auto data=trace.readAll();
                    if(!data.contains("raw: columns=map")||!data.contains("SUBUDS / SH725XX"))continue;
                    assert(data.contains("raw: row 1 t=")&&data.contains("raw: row 2 t="));
                    assert(data.contains(" 64\n")&&data.contains("Git commit: "));
                    assert(data.contains("TX=09 02 RX=49 02 01")&&data.contains("Invalid VIN characters"));
                    assert(data.contains("TX=22 F1 90 RX=62 F1 90")&&data.contains("length=20 result=Accepted"));
                    QFile ring(tmp.filePath(name.chopped(6)));assert(ring.open(QIODevice::ReadOnly));
                    auto timing=ring.readAll();
                    assert(timing.contains("timing: cycle=")&&timing.contains(" tx=")&&timing.contains(" rx="));
                    assert(timing.contains(" decode=")&&timing.contains(" csv=")&&!timing.contains("raw: row"));
                    assert(timing.contains("slow=1")&&timing.contains(" response_wait=")&&timing.contains(" ui="));
                    assert(w.findChild<QLabel*>("loggerMetrics")->text().startsWith("0.0 Hz"));
                    assert(data.contains("session_cycle="));
                    verified=true;
                }
                assert(verified);
                std::cout<<"PASS compact RAW trace, VIN fallback, cycle timing and per-recording console files\n";
            }
        }
    }
    {
        QSettings prefs(tmp.filePath("ecu_logger.ini"),QSettings::IniFormat);
        prefs.setValue("debugLog",false);prefs.sync();
        for(const auto &name:QDir(tmp.path()).entryList({"*.csv"})){
            QFile csv(tmp.filePath(name));assert(csv.open(QIODevice::ReadOnly));
            assert(!csv.readAll().contains("TESTABC1234567890"));
        }
        QFile ssm(tmp.filePath("ssm.xml"));assert(ssm.open(QIODevice::WriteOnly));
        ssm.write(R"xml(<logger><protocols><protocol id="SSM">
          <transports><transport id="iso15765"><module id="ecu"/></transport>
          <transport id="K-Line"><module id="ecu" tester="F0" address="10" fastpoll="true"/></transport></transports>
          <dtcodes><dtcode id="D001" name="P0335" desc="Crank sensor" tmpaddr="0x8e" memaddr="0xae" bit="0"/>
          <dtcode id="D002" name="(end of list, not a trouble code)" tmpaddr="0x34F" memaddr="0x34F" bit="0"/></dtcodes>
          <parameters><parameter id="P8" name="Learning"><address length="2">0x0E</address>
          <conversions><conversion units="rpm" expr="x/4"/></conversions>
          </parameter>
          <parameter id="P200" name="Double"><depends><ref parameter="P8"/></depends>
          <conversions><conversion units="rpm" expr="[P8:rpm]*2"/></conversions></parameter>
          <parameter id="P242" name="Nested"><depends><ref parameter="P200"/></depends>
          <conversions><conversion units="rpm" expr="P200+1"/></conversions></parameter>
          </parameters></protocol></protocols></logger>)xml");
        ssm.close();
        EcuLoggerWindow w(&adapter);w.setAcquireGuard([]{return QString();});
        w.setSource(ssm.fileName(),"iso15765","SSM","Mock",tmp.path(),tmp.filePath("logger.cfg"));
        auto *busChoice=w.findChild<QComboBox*>("loggerTransport");
        auto *protocolChoice=w.findChild<QComboBox*>("loggerProtocol");
        w.setSource(ssm.fileName(),"iso15765","SSM","Serial only",tmp.path(),tmp.filePath("logger.cfg"));
        assert(protocolChoice->count()==0&&!action(w,"Connect for diagnostics only")->isEnabled());
        busChoice->setCurrentIndex(busChoice->findData("K-Line"));
        assert(protocolChoice->count()==1&&protocolChoice->currentText()=="SSM");
        auto *stream=action(w,"Fast Polling (K-Line)");
        assert(stream->isEnabled()&&!stream->isChecked());
        stream->trigger();assert(stream->isChecked());
        assert(action(w,"Connect for diagnostics only")->isEnabled());
        busChoice->setCurrentIndex(busChoice->findData("iso15765"));
        assert(!protocolChoice->count());
        assert(!stream->isEnabled()&&!stream->isChecked());
        w.setSource(ssm.fileName(),"iso15765","SSM","Mock",tmp.path(),tmp.filePath("logger.cfg"));
        assert(protocolChoice->count()==1);
        auto *console=w.findChild<QPlainTextEdit*>("loggerConsole");
        for(bool bad:{false,true}){
            adapter.badVin=bad;console->clear();const int before=adapter.reads;
            button(w,"Start")->click();assert(w.polling());
            const auto text=console->toPlainText();
            assert(text.contains("ECU ID: 92045C7007")&&text.contains("CVN: 0123ABCD")&&text.contains("CAL ID: LF9B200U"));
            assert(w.findChild<QLabel*>("loggerIdentity")->text()=="ECU ID: 92045C7007 | CAL ID: LF9B200U");
            if(!bad)diagnostics(w,false);
            if(bad){
                assert(!text.contains("VIN")&&!text.contains("incorrect CAN answer"));
                assert(!text.contains("TESTABC")&&!text.contains("54 45 53 54"));
            }else assert(text.contains("VIN: TESTABC1234567890"));
            wait([&]{return adapter.reads>before;});
            button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
        }
        adapter.noOptionalIds=true;console->clear();
        button(w,"Start")->click();assert(w.polling());
        const auto *identity=w.findChild<QLabel*>("loggerIdentity");
        assert(identity&&identity->text().contains("92045C7007"));
        button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
        assert(identity->text().isEmpty()&&identity->toolTip().isEmpty());
        for(const auto field:{"VIN","CAL ID","CVN"}){
            assert(!console->toPlainText().contains(field)&&!identity->text().contains(field));
        }
        adapter.noOptionalIds=false;adapter.badVin=false;
        w.show();app.processEvents();
        button(w,"Unselect All")->click();
        auto *rows=w.findChild<QTableWidget*>("loggerParameters");
        assert(rows->rowCount()==3);
        rows->item(2,0)->setCheckState(Qt::Checked);
        w.findChild<QCheckBox*>("autoRecord")->setChecked(true);
        const int before=adapter.reads;
        action(w,"Connect to ECU")->trigger();
        wait([&]{return adapter.reads>=before+2;});
        assert(w.recording());
        w.close();wait([&]{return !w.isVisible()&&!w.ownsTransport();});
        assert(!w.recording());
        const auto path=console->toPlainText().section("Save log file: ",-1).section('\n',0,0);
        QFile result(path);assert(result.open(QIODevice::ReadOnly));
        const auto header=result.readLine();
        assert(header.contains("Nested")&&!header.contains("Learning")&&!header.contains("Double"));
        assert(result.readLine().contains(",4001"));
        assert(QFile::exists(QFileInfo(path).absolutePath()+"/"+QFileInfo(path).completeBaseName()+".txt"));
        w.findChild<QCheckBox*>("autoRecord")->setChecked(false);
    }
    {
        QTemporaryDir profile;assert(profile.isValid());
        const auto second=profile.filePath("test.xml");
        assert(QFile::copy(xml,second));
        for(int pass=0;pass<2;++pass){
            EcuLoggerWindow w(&adapter);
            w.setSource(xml,"iso15765","OBD","Mock",tmp.path(),profile.filePath("logger.cfg"),{},10,
                        {xml,second,second,profile.filePath("missing.xml")});
            auto *protocol=w.findChild<QComboBox*>("loggerProtocol");
            auto *table=w.findChild<QTableWidget*>("loggerParameters");
            assert(protocol->count()==2&&protocol->itemText(0)!=protocol->itemText(1));
            assert(protocol->itemData(1,Qt::ToolTipRole)==second);
            assert(protocol->currentIndex()==pass);
            if(!pass){
                button(w,"Unselect All")->click();
                protocol->setCurrentIndex(1);
                assert(table->item(0,0)->checkState()==Qt::Checked);
                button(w,"Select All")->click();
            }else{
                assert(table->item(0,0)->checkState()&&table->item(1,0)->checkState());
                protocol->setCurrentIndex(0);
                assert(!table->item(0,0)->checkState()&&!table->item(1,0)->checkState());
            }
        }
        std::cout<<"PASS distinct OBD files, missing and duplicate paths, saved profiles and selection\n";
    }
    {
        using namespace ecu_logger;
        Definition d;d.id="SSM";d.can=true;
        Parameter p;p.id="P1";p.name="Speed";Conversion v;v.units="km/h";
        p.conversions.append(v);d.parameters.append(p);
        LoggerScheme empty,parsed;
        auto xml=empty.serialize(d,{1},{0},{},false);
        assert(parsed.parse(xml,d).isEmpty()&&parsed.matched.size()==1&&parsed.units.value("P1")=="km/h");
        d.parameters[0].name="Battery";
        assert(parsed.parse(xml,d).isEmpty()&&parsed.matched.isEmpty()&&parsed.missing.size()==1);
        d.id="OBD";assert(!parsed.parse(xml,d).isEmpty());
        assert(!parsed.parse("<logger/>",d).isEmpty());
        assert(!parsed.parse("<!DOCTYPE logscheme><logscheme/>",d).isEmpty());
    }
    {
        QTemporaryDir profile;assert(profile.isValid());
        const auto vendor=profile.filePath("import.xml"),saved=profile.filePath("saved.xml");
        QFile f(vendor);assert(f.open(QIODevice::WriteOnly));
        f.write(R"xml(<logscheme><parameter><element name="Speed (OBD)" read_freq="1"/>
          <element name="Boost" trashmin="-3"/><element name="Unknown"/></parameter>
          <graph><element parameter1="boost|psi" parameter1min="0" parameter1max="100"/></graph>
          <custom_dash><element class="4"/></custom_dash></logscheme>)xml");f.close();
        auto choose=[](const QString &path){
            QTimer::singleShot(40,[path]{
                auto *d=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());assert(d);
                d->setDirectory(QFileInfo(path).absolutePath());d->selectFile(path);
                d->findChild<QLineEdit*>("fileNameEdit")->setText(path);
                QMetaObject::invokeMethod(d,"accept");
            });
        };
        const auto cfg=profile.filePath("logger.cfg");
        for(int pass=0;pass<2;++pass){
            EcuLoggerWindow w(&adapter);w.setAcquireGuard([]{return QString();});
            w.setSource(xml,"iso15765","OBD","Mock",profile.path(),cfg);
            auto *table=w.findChild<QTableWidget*>("loggerParameters");
            auto *bar=w.findChild<QMenuBar*>();assert(bar&&bar->actions().size()==3);
            auto *recent=action(w,"Recent Logger Scheme")->menu();
            auto *autoconnect=action(w,"Auto connect on start");
            auto *write=action(w,"Auto write log on start");
            auto *open=action(w,"Open Logger Scheme...");
            auto *save=action(w,"Save Logger Scheme...");
            auto *stop=action(w,"Disconnect from ECU");
            const int opens=adapter.opens;
            w.show();app.processEvents();
            if(!pass){
                assert(!autoconnect->isChecked()&&!write->isChecked()&&!adapter.open);
                assert(!stop->isEnabled()&&open->isEnabled());
                choose(vendor);
                QTimer::singleShot(100,[]{
                    auto *d=qobject_cast<QDialog*>(QApplication::activeModalWidget());assert(d);
                    auto *matches=d->findChild<QTableWidget*>();assert(matches&&matches->rowCount()==2);
                    auto *pick=qobject_cast<QComboBox*>(matches->cellWidget(0,1));
                    assert(pick&&pick->count()==2);pick->setCurrentIndex(1);
                    d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
                });
                open->trigger();
                assert(table->item(0,0)->checkState()&&table->item(1,0)->checkState());
                int map=table->item(0,1)->text()=="Pressure"?0:1;
                qobject_cast<QComboBox*>(table->cellWidget(map,2))->setCurrentText("psi");
                action(w,"Connect to ECU")->trigger();
                assert(w.polling()&&stop->isEnabled()&&!open->isEnabled()&&!save->isEnabled());
                auto *graph=w.findChild<QListWidget*>("graphChannels");
                assert(graph->item(map)->checkState()&&!graph->item(1-map)->checkState());
                auto *metrics=w.findChild<QLabel*>("loggerMetrics");
                assert(metrics&&metrics->text().contains(" Hz")&&metrics->text().contains("ms/cycle"));
                assert(metrics->alignment()&Qt::AlignRight);
                graph->item(map)->setCheckState(Qt::Unchecked);
                graph->item(1-map)->setCheckState(Qt::Checked);
                stop->trigger();wait([&]{return !w.ownsTransport();});
                action(w,"Connect to ECU")->trigger();
                assert(!graph->item(map)->checkState()&&graph->item(1-map)->checkState());
                graph->item(map)->setCheckState(Qt::Checked);
                graph->item(1-map)->setCheckState(Qt::Unchecked);
                stop->trigger();wait([&]{return !w.ownsTransport();});
                choose(saved);save->trigger();
                QFile result(saved);assert(result.open(QIODevice::ReadOnly));
                const auto data=result.readAll();
                assert(data.contains("custom_dash")&&data.contains("Unknown")&&data.contains("trashmin"));
                assert(data.contains("fastecu_units=\"psi\"")&&data.contains("fastecu_id=\"map\""));
                assert(recent->actions().first()->data()==saved);
                button(w,"Unselect All")->click();
                qobject_cast<QComboBox*>(table->cellWidget(map,2))->setCurrentText("kPa");
                QTimer::singleShot(60,[]{
                    auto *d=qobject_cast<QDialog*>(QApplication::activeModalWidget());assert(d);
                    d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
                });
                recent->actions().first()->trigger();
                wait([&]{return table->item(map,0)->checkState()==Qt::Checked;});
                assert(qobject_cast<QComboBox*>(table->cellWidget(map,2))->currentText()=="psi");
                // "Settings" now opens the central Settings dialog; the logger
                // window only receives the opener callback.
                int openerCalls=0;
                w.setSettingsOpener([&openerCalls]{++openerCalls;});
                action(w,"Settings")->trigger();
                assert(openerCalls==1);
                {
                    // The Settings dialog persists to the shared ecu_logger.ini;
                    // applyStoredPreferences applies it to the open window.
                    QSettings prefs(profile.filePath("ecu_logger.ini"),QSettings::IniFormat);
                    prefs.setValue("display/console",17);
                    prefs.setValue("display/columns",2);prefs.sync();
                    w.applyStoredPreferences();
                }
                assert(w.findChild<QPlainTextEdit*>("loggerConsole")->font().pointSize()==17);
                // Quick Debug log switch opens and closes the ring log in the
                // datalog folder without leaving a stale capture behind.
                action(w,"Debug log")->trigger();
                assert(action(w,"Debug log")->isChecked());
                assert(QDir(profile.path()).entryList({"fastecu_debug_*.log"}).size()==1);
                action(w,"Debug log")->trigger();
                assert(!action(w,"Debug log")->isChecked());
                write->trigger();assert(w.findChild<QCheckBox*>("autoRecord")->isChecked());
                autoconnect->trigger();
            }else{
                wait([&]{return w.polling()&&w.recording();});
                assert(autoconnect->isChecked()&&write->isChecked()&&adapter.opens==opens+1);
                auto *restored=w.findChild<QListWidget*>("graphChannels");
                assert(restored->count()==2);
                for(int i=0;i<2;++i)
                    assert((restored->item(i)->checkState()==Qt::Checked)==restored->item(i)->text().startsWith("Pressure"));
                assert(w.findChild<QPlainTextEdit*>("loggerConsole")->font().pointSize()==17);
                assert(recent->actions().first()->data()==saved);
                stop->trigger();wait([&]{return !w.ownsTransport();});
                assert(!w.recording());autoconnect->trigger();
            }
            action(w,"Exit")->trigger();assert(!w.isVisible());
        }
        std::cout<<"PASS scheme mapping, XML round trip, graph selection, recent files, options and automatic start\n";
    }
    {
        QTemporaryDir temp;
        QSettings prefs(temp.filePath("ecu_logger.ini"),QSettings::IniFormat);
        prefs.setValue("openFullSize",false);
        prefs.setValue("normalSize",QSize(12000,9000));
        prefs.setValue("csvPattern",QString("run_{protocol}_{cal}_{time}_")+QString(70,'x'));
        prefs.setValue("absoluteTime",true);prefs.sync();
        QComboBox ports;ports.addItems({"Mock","Backup"});
        QPushButton refresh;
        EcuLoggerWindow w(&adapter);w.bindAdapters(&ports,&refresh);
        w.setAcquireGuard([]{return QString();});
        w.setSource(xml,"iso15765","OBD","Mock",temp.path(),temp.filePath("logger.cfg"));
        w.show();app.processEvents();
        const auto bounds=app.primaryScreen()->availableGeometry();
        assert(!w.isMaximized()&&w.width()<=bounds.width()&&w.height()<=bounds.height());
        w.resize(QSize(720,510).boundedTo(bounds.size()-QSize(24,24)));
        app.processEvents();const auto size=w.size();w.close();
        w.resize(840,600);w.show();app.processEvents();assert(w.size()==size);
        auto *combo=w.findChild<QComboBox*>("loggerAdapter");
        auto checkRow=[&]{
            const QList<QWidget*> controls={w.findChild<QComboBox*>("loggerTransport"),
                w.findChild<QComboBox*>("loggerProtocol"),w.findChild<QCheckBox*>("loggerEcuTarget"),
                w.findChild<QCheckBox*>("loggerTcuTarget"),button(w,"Start log file"),
                w.findChild<QPushButton*>("saveSession"),combo,w.findChild<QPushButton*>("loggerRefresh")};
            int right=-1;
            for(auto *control:controls){
                assert(control&&control->isVisible()&&control->x()>right);
                assert(qAbs(control->geometry().center().y()-combo->geometry().center().y())<=1);
                right=control->geometry().right();
            }
            assert(right<w.width());
        };
        checkRow();
        const auto oldName=combo->currentText();
        auto *choice=w.findChild<QComboBox*>("loggerProtocol");
        const auto oldProtocol=choice->currentText();
        choice->setItemText(choice->currentIndex(),QString(120,'P'));
        combo->setItemText(combo->currentIndex(),QString(160,'A'));
        w.resize(720,510);app.processEvents();checkRow();
        choice->setItemText(choice->currentIndex(),oldProtocol);
        combo->setItemText(combo->currentIndex(),oldName);app.processEvents();
        assert(combo->count()==2);combo->activated(1);assert(ports.currentIndex()==1);
        combo->activated(0);
        button(w,"Start")->click();assert(!combo->isEnabled());
        button(w,"Start log file")->click();
        auto *ids=w.findChild<QLabel*>("loggerIdentity");
        auto *recording=w.findChild<QLabel*>("loggerRecording");
        auto *metrics=w.findChild<QLabel*>("loggerMetrics");
        auto *proto=w.findChild<QComboBox*>("loggerProtocol");
        auto *end=button(w,"End log file");
        const int endWidth=end->width();
        assert(ids->text()=="CAL ID: LF9B200U");
        const auto color=recording->palette().color(QPalette::WindowText);
        assert(color.green()>color.red()&&color.green()>color.blue());
        assert(recording->toolTip().startsWith("Recording: ")&&recording->toolTip().endsWith(".csv"));
        for(int width:{1400,600,1400}){
            w.resize(width,510);app.processEvents();app.processEvents();
            assert(recording->isVisible()&&metrics->isVisible());
            assert(!ids->geometry().intersects(recording->geometry()));
            assert(!metrics->geometry().intersects(recording->geometry()));
            assert(!metrics->geometry().intersects(ids->geometry()));
            assert(recording->fontMetrics().horizontalAdvance(recording->text())<=recording->contentsRect().width());
            if(width==1400){
                assert(proto->width()==proto->sizeHint().width());
                assert(proto->geometry().right()<end->x()&&combo->x()>w.width()/2);
                assert(recording->text()==recording->fontMetrics().elidedText(recording->toolTip(),Qt::ElideMiddle,recording->width()));
                assert(ids->x()<recording->x()&&recording->x()<metrics->x());
            }else{
                assert(w.width()<800);
                assert(recording->text()!=recording->toolTip()&&recording->text().endsWith(".csv"));
                // The wrap threshold depends on the platform font and style.
                const bool stacked=recording->y()>ids->y()&&metrics->y()>recording->y();
                const bool inlineRow=ids->geometry().right()<recording->x()
                    &&recording->geometry().right()<metrics->x();
                assert(stacked||inlineRow);
            }
        }
        const int before=adapter.reads;wait([&]{return adapter.reads>=before+4;});
        button(w,"Stop")->click();wait([&]{return !w.ownsTransport();});
        assert(recording->isHidden()&&ids->text().isEmpty());
        assert(button(w,"Start log file")->width()==endWidth);
        auto files=QDir(temp.path()).entryList({"run_OBD_LF9B200U_*.csv"});assert(files.size()==1);
        QFile csv(temp.filePath(files.first()));assert(csv.open(QIODevice::ReadOnly));
        ecu_logger::LogReader reader;
        while(!csv.atEnd())assert(reader.read(csv.readLine().toStdString()));
        assert(!reader.points.empty()&&combo->isEnabled());
        std::cout<<"PASS diagnostics, confirmation, adapter selection, CSV pattern and absolute time\n";
    }
    {
        LoggerSession history;history.reset();
        QStringList names;QByteArray data;
        for(int n=0;n<98;++n){names.append(QString::number(n));data+=",1";}
        history.begin(names,names);
        for(int n=0;n<20000;++n)assert(history.append(data));
        const auto path=tmp.filePath("long.csv");
        assert(history.startSave(path));
        assert(history.saveChunk());
        history.begin({"extra"},{"Extra"});
        assert(history.append(",75"));
        while(history.saving())assert(history.saveChunk());
        QFile saved(path);assert(saved.open(QIODevice::ReadOnly));
        auto csv=saved.readAll();assert(csv.count('\n')==20001&&!csv.contains("Extra"));
        assert(!history.startSave(path));
        const auto again=tmp.filePath("again.csv");
        assert(history.startSave(again));
        while(history.saving())assert(history.saveChunk());
        QFile second(again);assert(second.open(QIODevice::ReadOnly));
        csv=second.readAll();assert(csv.count('\n')==20002&&csv.contains("Extra")&&csv.endsWith(",75\n"));
        history.reset();assert(!history.hasData());
        history.begin({"new"},{"New"});assert(history.append(",10"));
        assert(history.startSave(tmp.filePath("fresh.csv"))&&history.saveChunk());
        QFile fresh(tmp.filePath("fresh.csv"));assert(fresh.open(QIODevice::ReadOnly));
        csv=fresh.readAll();assert(csv.count('\n')==2&&csv.endsWith(",10\n"));
        std::cout<<"PASS logger console, calibration IDs, CVN, VIN, CAN warnings and CSV paths\n";
        std::cout<<"PASS isolated SUBUDS endpoints, 20000 x 98 snapshot, continued polling and session reset\n";
    }
    {
        // Shared log_viewer.ini: the central Settings dialog writes it and open
        // graphs apply the permanent options immediately; per-window state stays.
        QTemporaryDir cfgdir;assert(cfgdir.isValid());
        const auto iniPath=cfgdir.filePath("log_viewer.ini");
        {
            QSettings profile(iniPath,QSettings::IniFormat);
            profile.setValue("graph/traces",2);
            profile.setValue("graph/sort",1);
            profile.setValue("graph/labelSize",12);profile.sync();
        }
        QSettings profile(iniPath,QSettings::IniFormat);
        LoggerGraph graph(false,nullptr,&profile);
        graph.refreshSettings();
        assert(graph.findChild<QSpinBox*>("tracesPerPlot")->value()==2);
        assert(graph.findChild<QComboBox*>("channelSort")->currentIndex()==1);
        assert(graph.findChild<QListWidget*>("graphChannels")->font().pointSize()==12);
        {
            QSettings editor(iniPath,QSettings::IniFormat);
            editor.setValue("graph/traces",4);
            editor.setValue("graph/sort",2);
            editor.setValue("graph/labelSize",20);editor.sync();
        }
        graph.refreshSettings();
        assert(graph.findChild<QSpinBox*>("tracesPerPlot")->value()==4);
        assert(graph.findChild<QComboBox*>("channelSort")->currentIndex()==2);
        assert(graph.findChild<QListWidget*>("graphChannels")->font().pointSize()==20);
        const auto csv=cfgdir.filePath("viewer.csv");
        {QFile f(csv);assert(f.open(QIODevice::WriteOnly));
         f.write("Time (s),rpm\n0,100\n0.1,200\n");}
        EcuLogViewer viewer(cfgdir.path(),nullptr,cfgdir.path(),QString());
        viewer.load(csv);
        wait([&]{return viewer.findChild<QListWidget*>("graphChannels")->count()==1||
                        viewer.findChild<QLabel*>()->text().startsWith("Invalid");});
        assert(viewer.findChild<QListWidget*>("graphChannels")->count()==1);
        {
            QSettings editor(iniPath,QSettings::IniFormat);
            editor.setValue("graph/traces",1);editor.sync();
        }
        assert(!viewer.findChild<QSpinBox*>("graphLabelSize"));
        bool requested=false;
        QObject::connect(&viewer,&EcuLogViewer::settingsRequested,[&]{requested=true;viewer.reloadSettings();});
        action(viewer,"Settings")->trigger();
        assert(requested);
        auto *samples=viewer.findChild<QTableView*>("logSamples");
        assert(samples->model()->rowCount()==2);
        action(viewer,"Open new log file")->trigger();
        auto *chooser=viewer.findChild<QFileDialog*>();
        assert(chooser);chooser->reject();
        assert(samples->model()->rowCount()==2);
        const auto second=cfgdir.filePath("second.csv");
        {QFile f(second);assert(f.open(QIODevice::WriteOnly));f.write("Time (s),speed\n0,10\n1,20\n2,30\n");}
        action(viewer,"Open new log file")->trigger();
        auto *next=viewer.findChildren<QFileDialog*>().last();
        next->fileSelected(second);next->reject();
        wait([&]{return samples->model()->rowCount()==3;});
        assert(samples->model()->headerData(1,Qt::Horizontal).toString()=="speed");
        assert(viewer.findChild<QSpinBox*>("tracesPerPlot")->value()==1);
        std::cout<<"PASS shared log_viewer.ini reload in open graphs and viewers\n";
    }
    for(const QString &protocol:{QString("SSM"),QString("OBD")}){
        QTemporaryDir dir;SerialPortActions bus;EcuLoggerWindow logger(&bus);
        QFile source(dir.filePath("targets.xml"));assert(source.open(QIODevice::WriteOnly));
        source.write("<logger><protocols><protocol id='");source.write(protocol.toLatin1());
        source.write("'><transports><transport id='iso15765'><module id='ecu'/><module id='tcu' tester='0x7E1' address='0x7E9'/></transport></transports><parameters>");
        source.write("<parameter id='P8' target='3' name='RPM'><address length='2'>");
        source.write(protocol=="SSM"?"0x0E":"0x0C");
        source.write("</address><conversions><conversion units='rpm' expr='x/4' format='0' storagetype='uint16'/></conversions></parameter></parameters></protocol></protocols></logger>");
        source.close();
        logger.setAcquireGuard([]{return QString();});
        logger.setSource(source.fileName(),"iso15765",protocol,"Mock",dir.path(),dir.filePath("logger.cfg"));
        auto *ecu=logger.findChild<QCheckBox*>("loggerEcuTarget");
        auto *tcu=logger.findChild<QCheckBox*>("loggerTcuTarget");
        auto *params=logger.findChild<QTableWidget*>("loggerParameters");
        assert(ecu->isChecked()&&!tcu->isChecked()&&params->rowCount()==1);
        tcu->click();assert(params->rowCount()==2);
        button(logger,"Start")->click();assert(logger.polling()&&bus.tcuFilter&&!ecu->isEnabled());
        button(logger,"Start log file")->click();
        wait([&]{return bus.tcuReads>=3;});
        if(protocol=="OBD"){
            auto *modules=logger.findChild<QComboBox*>("diagnosticModule");
            modules->setCurrentIndex(modules->findData(3));
            assert(!action(logger,"Clear DTC...")->isEnabled());
            action(logger,"Read DTC")->trigger();
            auto *table=logger.findChild<QTableWidget*>("dtcTable");
            wait([&]{return table->rowCount()==2;});
            assert(table->item(0,0)->text()!=table->item(1,0)->text());
            assert(logger.polling()&&button(logger,"End log file")->isEnabled());
            modules->setCurrentIndex(modules->findData(1));
            button(logger,"Readiness / Freeze Frame")->click();
            wait([&]{return logger.findChild<QPlainTextEdit*>("diagnosticResults")->toPlainText().contains("P0171");});
        }
        button(logger,"Stop")->click();wait([&]{return !logger.ownsTransport();});
        const auto files=QDir(dir.path()).entryList({"*.csv"});assert(files.size()==1);
        QFile log(dir.filePath(files.first()));assert(log.open(QIODevice::ReadOnly));
        auto header=log.readLine();assert(header.contains("ECU: RPM")&&header.contains("TCU: RPM"));
        assert(log.readAll().contains(",2000,1000"));
        ecu->click();assert(params->rowCount()==1&&tcu->isChecked());
        const int before=bus.tcuReads;
        button(logger,"Start")->click();assert(logger.polling()&&bus.tx==0x7e1&&bus.rx==0x7e9);
        wait([&]{return bus.tcuReads>before;});
        button(logger,"Stop")->click();wait([&]{return !logger.ownsTransport();});
        std::cout<<"PASS standalone and combined TCU "<<protocol.toStdString()<<" CAN polling and CSV\n";
    }
    std::cout<<"PASS native logger UI, settings, auto recording, retry and full session CSV (mock adapter)\n";
}
