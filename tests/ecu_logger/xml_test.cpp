#include "ecu_logger_definitions.h"
#include "ecu_logger_graph.h"
#include "ecu_log_viewer.h"
#include "ecu_log_templates.h"
#include "user_paths.h"
#include <QApplication>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QPixmap>
#include <QTableView>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QComboBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QFile>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>

int main(int argc,char **argv) {
    if(qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    using namespace ecu_logger;
    if(argc==2){
        QVector<Definition> defs;QString error;QStringList ignored;
        assert(loadDefinitions(QString::fromLocal8Bit(argv[1]),"iso15765",defs,error,ignored));
        QVector<Definition> tcu;
        assert(loadDefinitions(QString::fromLocal8Bit(argv[1]),"iso15765",tcu,error,ignored,true));
        assert(tcu.size()==2);
        for(const auto &d:tcu){
            assert(d.tcu&&d.tester==0x7e1&&d.ecu==0x7e9);
            if(d.id=="OBD")assert(d.parameters.size()==3);
            if(d.id=="SSM")assert(d.parameters.size()>=50);
            for(const auto &p:d.parameters)assert(p.tcu);
        }
        assert(loadDefinitions(QString::fromLocal8Bit(argv[1]),"K-Line",tcu,error,ignored,true));
        assert(tcu.size()==1&&tcu.first().ecu==0x18&&!tcu.first().fastPoll);
        QVector<Definition> kline;
        assert(loadDefinitions(QString::fromLocal8Bit(argv[1]),"K-Line",kline,error,ignored));
        assert(kline.size()==1&&kline.first().fastPoll);
        for(const auto &d:defs)assert(!d.fastPoll);
        int calculated=0,wide=0,gear=0,ratio=0,dtc=0;
        for(const auto &d:defs){
            if(d.id=="SSM")assert(d.skipped==120);
            if(d.id=="OBD")assert(d.skipped==0&&d.parameters.size()==98);
            for(const auto &p:d.parameters){
                if(d.id=="SSM"){
                    if(p.calculated)++calculated;
                    if(p.id=="E145"){++gear;assert(p.addresses.size()==4);}
                    if(p.id=="E152"){
                        ++ratio;
                        for(const auto &id:p.ecuIds)assert(id!="7412587207");
                    }
                }else if(d.id=="OBD"){
                    const auto read=[&](int unit,const Bytes &bytes){
                        const auto &c=p.conversions[unit];double raw,value;
                        assert(decode(bytes,c.type,raw)&&evaluate(c.expression.toStdString(),raw,value));
                        return value;
                    };
                    if(p.id=="PID1b"){
                        ++dtc;
                        assert(read(0,{0x83,0xff,0xff,0xff})==3&&read(0,{3,0,0,0})==3);
                    }
                    if((p.pid>=0x24&&p.pid<=0x2b)||(p.pid>=0x34&&p.pid<=0x3b)){
                        ++wide;
                        assert(p.conversions.size()==3);
                        assert(read(0,{0x80,0,0xff,0xff})==1&&read(0,{0x40,0,1,1})==0.5);
                        assert(read(1,{0x80,0,0,0})==14.64);
                        assert(read(2,{0x80,0,0,0})==(p.pid<0x34?0:-128));
                    }
                }
            }
        }
        assert(calculated==10&&gear==1&&ratio==21&&dtc==1&&wide==16);
        std::cout<<"PASS v370 formulas, ECU mappings and OBD test vectors\n";
    }
    QDomDocument switches; Parameter sw;
    assert(switches.setContent(QByteArray("<switch id='S1' name='Test' byte='0x000061' bit='6' ecubyteindex='19' target='1'/>")));
    assert(parseParameter(switches.documentElement(),false,sw) && sw.isSwitch && sw.ecuByte==19 && sw.ecuBit==6);
    QTemporaryDir directory; assert(directory.isValid());
    const QString fileName=directory.filePath("logger.xml");
    const QByteArray fixture=R"xml(<logger><protocols>
    <protocol id="SSM"><transports><transport id="iso15765"><module id="ecu" address="0x7E8" tester="0x7E0"/></transport></transports>
    <parameters><parameter id="J01" name="Engine Speed" target="1"><address length="2">0x00000E</address><conversions><conversion units="rpm" expr="x/4" format="0" storagetype="uint16"/></conversions></parameter>
    <parameter id="J02" name="Invalid"><address>0x12</address><conversions><conversion expr="unsupported(x)"/></conversions></parameter>
    <parameter id="J03" name="TCU" target="2"><address>0x13</address><conversions><conversion expr="x"/></conversions></parameter>
    <parameter id="J01" name="Duplicate"><address>0x14</address><conversions><conversion expr="x"/></conversions></parameter></parameters>
    <ecuparams><ecuparam id="E1" name="ECU specific"><ecu id="ABC"><address>0x123456</address></ecu></ecuparam>
    <ecuparam id="E2" name="Exact ECU RPM" target="1"><ecu id="92045c7007, 1122334455"><address length="2">0x000100</address></ecu><ecu id="C000A04007"><address length="2">0x000200</address></ecu><conversions><conversion units="rpm" expr="x/4" format="0" storagetype="uint16"/></conversions></ecuparam>
    <ecuparam id="E3" name="Ambiguous"><ecu id="92045C7007"><address>0x123456</address></ecu><ecu id="92045C7007"><address>0x123457</address></ecu><conversions><conversion expr="x"/></conversions></ecuparam></ecuparams></protocol>
    <protocol id="OBD"><transports><transport id="iso15765"><module id="ecu" address="0x7E8" tester="0x7E0"/></transport></transports>
    <parameters><parameter id="O24" name="Lambda"><address>0x24</address><conversions><conversion units="lambda" expr="(x&gt;&gt;16)/32768" format="0.000" storagetype="uint32"/></conversions></parameter>
    <parameter id="O0F" name="IAT"><address>0x0F</address><conversions><conversion units="C" expr="x-40" format="0" storagetype="uint8"/><conversion units="F" expr="(x-40)*1.8+32" format="0" storagetype="uint8"/></conversions></parameter></parameters></protocol>
    <protocol id="OTHER"/></protocols></logger>)xml";
    auto write=[&](const QByteArray &v){QFile f(fileName);assert(f.open(QIODevice::WriteOnly|QIODevice::Truncate));assert(f.write(v)==v.size());};
    QVector<Definition> definitions;QString error;QStringList unsupported;
    write(R"xml(<logger><protocols><protocol id="OBD"><transports>
    <transport id="iso9141"><module id="ecu" address="10" tester="F0"/></transport></transports>
    <parameters><parameter id="O0F" name="IAT"><address>0x0F</address><conversions>
    <conversion units="C" expr="x-40" storagetype="uint8"/></conversions></parameter></parameters>
    </protocol></protocols></logger>)xml");
    assert(!loadDefinitions(fileName,"K-Line",definitions,error,unsupported)&&definitions.isEmpty());
    write(fixture);
    assert(loadDefinitions(fileName,"iso15765",definitions,error,unsupported));
    assert(definitions.size()==2&&unsupported.contains("OTHER"));
    assert(definitions[0].id=="SSM"&&definitions[0].parameters.size()==3&&definitions[0].skipped==5);
    assert(definitions[0].parameters[0].addresses==std::vector<std::uint32_t>({0xe,0xf}));
    assert(definitions[0].parameters[1].ecuIds==std::vector<std::string>({"92045C7007","1122334455"}));
    assert(definitions[0].parameters[1].addresses==std::vector<std::uint32_t>({0x100,0x101}));
    assert(definitions[0].parameters[2].ecuIds==std::vector<std::string>({"C000A04007"}));
    assert(definitions[0].parameters[2].addresses==std::vector<std::uint32_t>({0x200,0x201}));
    assert(definitions[1].id=="OBD"&&definitions[1].parameters.size()==2);
    assert(definitions[1].parameters[0].conversions[0].type.width==4&&definitions[1].parameters[0].conversions[0].expression=="(x>>16)/32768");
    assert(definitions[1].parameters[1].conversions.size()==2);
    assert(!loadDefinitions(fileName,"K-Line",definitions,error,unsupported));
    write(R"xml(<logger><protocols><protocol id="MPC574XR" baud="500000">
    <transports><transport id="iso15765">
    <module id="ecu" tester="7A2" address="7AA"/><module id="ecu (7E0)" tester="7E0" address="7E8"/>
    </transport></transports><ecuparams>
    <ecuparam id="A" name="RPM"><ecu id="BB2CA07107,BB2CA07207"><address length="2">0xF8AB2A</address></ecu>
    <ecu id="92045c7007"><address length="2">0x51802394</address></ecu>
    <conversions><conversion storagetype="uint16" endian="little" expr="x/4"/></conversions></ecuparam>
    <ecuparam id="B" name="Overflow"><ecu id="92045C7007"><address length="2">0xFFFFFFFF</address></ecu>
    <conversions><conversion storagetype="uint16"/></conversions></ecuparam>
    </ecuparams></protocol></protocols></logger>)xml");
    assert(loadDefinitions(fileName,"iso15765",definitions,error,unsupported));
    assert(definitions.size()==2&&definitions[0].tester==0x7a2&&definitions[1].tester==0x7e0);
    assert(definitions[0].parameters.size()==1&&definitions[0].skipped==1);
    const auto channel=definitions[0].parameters[0];
    assert(channel.byEcu.size()==3&&channel.byEcu.at("BB2CA07207")[1]==0xfff8ab2b);
    assert(channel.byEcu.at("92045C7007")[0]==0x51802394&&channel.conversions.first().type.littleEndian);
    assert(!loadDefinitions(fileName,"K-Line",definitions,error,unsupported));
    write(R"xml(<logger><protocols><protocol id="SH725XX">
    <transports><transport id="iso15765"><module id="ecu" tester="7E0" address="7E8"/></transport></transports>
    <ecuparams><ecuparam id="M" name="Masked">
    <ecu id="1200000002" mask="FF000000FF"><address>0x123456</address></ecu>
    <ecu id="12a0000002" mask="fff00000ff"><address>0x123457</address></ecu>
    <ecu id="12A473B102"><address>0x123458</address></ecu>
    <ecu id="1200700002" mask="FF00F000FF"><address>0x123459</address></ecu>
    <ecu id="1200000002" mask="FF000000FF"><address>0x123456</address></ecu>
    <conversions><conversion units="raw"/></conversions></ecuparam>
    </ecuparams></protocol></protocols></logger>)xml");
    assert(loadDefinitions(fileName,"iso15765",definitions,error,unsupported));
    const auto &masked=definitions.first().parameters.first();
    auto expect=[&](const std::string &id,unsigned address){
        const auto *match=addressFor(masked,id);
        assert(match&&match->size()==1&&match->front()==address);
    };
    expect("12B433B102",0x123456);
    expect("12A433B102",0x123457);
    expect("12A473B102",0x123458);
    assert(!addressFor(masked,"12A473B202")&&!addressFor(masked,"12A433B103"));
    assert(!addressFor(masked,"13A433B102")&&!addressFor(masked,"12"));
    for(const QByteArray &bad:QList<QByteArray>{"","FF","0000000000","FG000000FF","+F000000FF"}){
        QDomDocument doc;
        assert(doc.setContent(QByteArray("<ecuparam id='M' name='Invalid'><ecu id='1200000002' mask='")+bad+
            "'><address>0x123456</address></ecu><conversions><conversion units='raw'/></conversions></ecuparam>"));
        QVector<Parameter> rows;
        assert(!parseEcuParameter(doc.documentElement(),rows,true));
    }
    auto acceptsRoute=[&](const QByteArray &module,bool tcu){
        write(QByteArray("<logger><protocols><protocol id='SSM'><transports><transport id='iso15765'>")+
              module+"</transport></transports><parameters><parameter id='P8' target='3' name='RPM'>"
              "<address>0x0E</address><conversions><conversion units='raw'/></conversions>"
              "</parameter></parameters></protocol></protocols></logger>");
        return loadDefinitions(fileName,"iso15765",definitions,error,unsupported,tcu);
    };
    assert(!acceptsRoute("<module id='tcu' tester='7A3' address='7AB'/>",true));
    assert(acceptsRoute("<module id='tcu' tester='7E1' address='7E9'/>",true));
    assert(definitions.first().tester==0x7e1&&definitions.first().ecu==0x7e9);
    assert(!acceptsRoute("<module id='tcu' tester='7A3' address='7E9'/>",true));
    assert(!acceptsRoute("<module id='tcu' tester='7E0' address='7E8'/>",true));
    assert(!acceptsRoute("<module id='ecu' tester='7E1' address='7E9'/>",false));
    assert(!acceptsRoute("<module id='ecu' tester='7DF' address='7E8'/>",false));
    // A withdrawn static DID profile must never fall back to SSM memory reads.
    write(R"xml(<logger><protocols><protocol id="SSM4" baud="500000">
    <transports><transport id="iso15765"><module id="ecu" tester="7E0" address="7E8"/>
    <module id="tcu" tester="7E1" address="7E9" romids="1122334455"/></transport></transports>
    <parameters><parameter id="DF40C" target="3" name="RPM"><address length="2">0xF40C</address>
    <conversions><conversion expr="x/4" storagetype="uint16"/></conversions></parameter>
    </parameters></protocol></protocols></logger>)xml");
    for(bool tcu:{false,true}){
        assert(!loadDefinitions(fileName,"iso15765",definitions,error,unsupported,tcu));
        assert(definitions.isEmpty()&&unsupported.contains("SSM4"));
    }
    write("<logger><protocols>");assert(!loadDefinitions(fileName,"iso15765",definitions,error,unsupported));
    write(R"xml(<config><logger><ecu id="92045C7007"><protocol id="SSM"><parameters><gauges><parameter id="J01"/></gauges><lower_panel><parameter id="E2"/></lower_panel></parameters><switches><switch id="S01"/></switches></protocol></ecu><ecu id="C000A04007"><protocol id="SSM"><parameters><gauges><parameter id="E99"/></gauges></parameters></protocol></ecu></logger></config>)xml");
    const auto ids=savedLoggerSelection(fileName,"92045C7007","SSM");
    assert(ids.size()==3&&ids.contains("J01")&&ids.contains("E2")&&ids.contains("S01")&&!ids.contains("E99"));
    assert(savedLoggerSelection(fileName,"92045C7007","OBD").isEmpty());
    assert(savedLoggerSelection(fileName,"1122334455","SSM").isEmpty());
    LoggerGraph graph(true);
    graph.resize(800,500);
    graph.reset({"RPM","Boost"});
    graph.append({0,{800,0}});
    auto *pause=graph.findChild<QCheckBox*>();
    assert(pause);
    pause->setChecked(true);
    graph.append({0.1,{1024,0.2}});
    assert(graph.points().size()==2&&!graph.grab().isNull());
    pause->setChecked(false);
    assert(!graph.grab().isNull());

    const auto custom=directory.filePath("custom/log_custom_tables.xml");
    assert(user_paths::logCustomTablesFile()==QDir(user_paths::defaultRoot()).filePath("log_custom_tables.xml"));
    assert(user_paths::logCustomTablesFile(custom)==custom);
    QSettings old(directory.filePath("legacy.ini"),QSettings::IniFormat);
    old.setValue("templates/54657374",QStringList{"Load","RPM","AFR","0.3 0.6","800 2000","1","0"});
    assert(log_templates::create(custom,&old).isEmpty());
    assert(!log_templates::create(custom).isEmpty());
    log_templates::Catalog catalog(custom);
    assert(catalog.read().isEmpty()&&catalog.names().size()==2);
    const auto stock=catalog.table(log_templates::defaultName());
    assert(stock.cols.startsWith("0.35 0.70")&&stock.rows.endsWith("6400 6800"));
    assert(catalog.table("Test").rows=="800 2000"&&catalog.table("Test").cols=="0.3 0.6");
    assert(old.contains("templates/54657374"));
    log_templates::Catalog other(custom);
    assert(other.read().isEmpty());
    assert(catalog.remove("Test").isEmpty());
    assert(!other.remove(log_templates::defaultName()).isEmpty());
    assert(other.read().isEmpty()&&other.names().size()==1);
    EcuLogViewer viewer(directory.path(),nullptr,directory.path(),custom);
    auto *table=viewer.findChild<QTableView*>("logSamples");
    assert(table&&table->model());
    write("Time (msec),RPM,Boost\n0,800,\n125,1024,0.2\n");
    viewer.load(fileName);
    QElapsedTimer timeout;timeout.start();
    while(!table->model()->rowCount()&&timeout.elapsed()<2000)app.processEvents();
    assert(table->model()->rowCount()==2&&table->model()->columnCount()==3);
    assert(table->model()->index(1,0).data().toString()=="0.125");
    assert(table->model()->index(0,2).data().toString().isEmpty());
    viewer.show();
    auto *channels=viewer.findChild<QListWidget*>("graphChannels");
    auto *sort=viewer.findChild<QComboBox*>("channelSort");
    auto *search=viewer.findChild<QLineEdit*>("channelSearch");
    auto *overlay=viewer.findChild<QSpinBox*>("tracesPerPlot");
    auto *all=viewer.findChild<QPushButton*>("selectAllChannels");
    auto *none=viewer.findChild<QPushButton*>("unselectAllChannels");
    auto *plots=viewer.findChild<QAbstractScrollArea*>("plotArea");
    assert(!viewer.findChild<QSpinBox*>("graphLabelSize")&&plots);
    QSettings labels(directory.filePath("log_viewer.ini"),QSettings::IniFormat);
    labels.setValue("graph/labelSize",17);labels.sync();
    viewer.reloadSettings();
    assert(plots->font().pointSize()==17&&channels->font().pointSize()==17);
    {
        EcuLogViewer another(directory.path(),nullptr,directory.path(),custom);
        assert(!another.findChild<QSpinBox*>("graphLabelSize"));
        assert(another.findChild<QAbstractScrollArea*>("plotArea")->font().pointSize()==17);
    }
    labels.setValue("graph/labelSize",10);labels.sync();viewer.reloadSettings();
    auto *tabs=viewer.findChild<QTabWidget*>();
    auto *grid=viewer.findChild<QTableWidget*>("logGrid");
    assert(channels&&sort&&search&&overlay&&all&&none&&plots&&tabs&&grid);
    auto reload=[&](const QByteArray &csv){
        write(csv);
        viewer.load(fileName);
        timeout.restart();
        while(!table->model()->rowCount()&&timeout.elapsed()<3000)app.processEvents();
        assert(table->model()->rowCount()>0);
        app.processEvents();
    };
    none->click();
    search->setText("oOs");
    all->click();
    assert(channels->item(0)->isHidden()&&channels->item(0)->checkState()==Qt::Unchecked);
    assert(channels->item(1)->checkState()==Qt::Checked);
    search->clear();
    sort->setCurrentIndex(1);
    assert(channels->item(0)->text()=="Boost"&&channels->item(0)->data(Qt::UserRole).toInt()==1);
    channels->setCurrentRow(0);
    QTimer::singleShot(0,[]{
        auto *d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(d);
        d->findChild<QCheckBox*>()->setChecked(false);
        d->findChild<QLineEdit*>("yMinimum")->setText("-1");
        d->findChild<QLineEdit*>("yMaximum")->setText("2");
        d->accept();
    });
    viewer.findChild<QPushButton*>("editScale")->click();
    overlay->setValue(12);
    assert(overlay->value()==10);
    reload("Time (s),Boost,Other,RPM\n0,0.5,20,900\n");
    assert(channels->item(0)->text()=="Boost"&&channels->item(0)->checkState()==Qt::Checked);
    assert(channels->item(0)->data(Qt::UserRole).toInt()==0&&channels->item(1)->checkState()==Qt::Unchecked);
    QSettings profile(directory.filePath("log_viewer.ini"),QSettings::IniFormat);
    assert(profile.value("scale/"+QString::fromLatin1(QByteArray("1:boost").toHex())).toList()==QVariantList({-1.,2.}));
    assert(overlay->value()==10&&sort->currentIndex()==1);
    QByteArray columns="Time (s)",values="0";
    for(int i=0;i<98;++i){
        columns+=",Param"+QByteArray::number(i);
        values+=","+QByteArray::number(i);
    }
    reload(columns+"\n"+values+"\n");
    all->click();overlay->setValue(1);app.processEvents();
    assert(plots->verticalScrollBar()->maximum()>12000);
    plots->verticalScrollBar()->setValue(plots->verticalScrollBar()->maximum());
    assert(!viewer.grab().isNull());
    overlay->setValue(10);
    assert(plots->verticalScrollBar()->maximum()>0&&!viewer.grab().isNull());
    none->click();assert(plots->verticalScrollBar()->maximum()==0);
    reload("Time (s),Load,RPM,AFR\n0,0.4,800,14\n1,0.35,800,12\n2,0.7,1200,\n3,2,2000,11\n");
    tabs->setCurrentWidget(grid->parentWidget());app.processEvents();
    auto axis=[&](const char *id,const QString &value){
        viewer.findChild<QComboBox*>(id)->setCurrentText(value);
    };
    axis("gridX","Load");axis("gridY","RPM");axis("gridData","AFR");
    viewer.findChild<QLineEdit*>("columnBreaks")->setText("0.35 0.7");
    viewer.findChild<QLineEdit*>("rowBreaks")->setText("800 1200");
    auto *mapping=viewer.findChild<QComboBox*>("gridMapping");
    auto *view=viewer.findChild<QComboBox*>("gridView");
    mapping->setCurrentIndex(0);
    view->setCurrentIndex(2);
    assert(grid->rowCount()==3&&grid->columnCount()==3);
    assert(grid->item(0,0)->text()=="13"&&grid->item(2,2)->text()=="11"&&!grid->item(1,1));
    const int expected[]={14,12,13,12,14,2};
    for(int i=0;i<6;++i){
        view->setCurrentIndex(i);assert(grid->item(0,0)->text().toInt()==expected[i]);
    }
    mapping->setCurrentIndex(1);
    assert(grid->item(0,0)->text()=="1"&&grid->item(0,1)->text()=="1");
    QTimer::singleShot(0,[]{
        auto *d=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        assert(d);d->setTextValue("Bench 2x2");d->accept();
    });
    viewer.findChild<QPushButton*>("saveGridTemplate")->click();
    reload("Time (s),RPM,AFR,Load\n0,800,14,0.4\n");
    assert(viewer.findChild<QComboBox*>("gridTemplate")->currentText()=="Bench 2x2");
    assert(view->currentIndex()==5&&grid->item(0,1)->text()=="1"&&!grid->item(0,0));
    viewer.findChild<QLineEdit*>("columnBreaks")->setText("1 1");
    view->setCurrentIndex(0);assert(!grid->item(0,1));
    assert(catalog.read().isEmpty()&&catalog.names().contains("Bench 2x2"));
    const auto bench=catalog.table("Bench 2x2");
    assert(bench.rows=="800 1200"&&bench.cols=="0.35 0.7"&&bench.view==5&&bench.mapping==1);
    auto *refresh=viewer.findChild<QPushButton*>("reloadGridTemplates");
    auto *templates=viewer.findChild<QComboBox*>("gridTemplate");
    assert(refresh&&templates);
    log_templates::Table extra;
    extra.name="Road & test";extra.cols="1 2";extra.rows="900 1300";
    assert(catalog.add(extra).isEmpty());
    refresh->click();
    assert(templates->findText(extra.name)>0);
    templates->setCurrentText(extra.name);
    assert(viewer.findChild<QLineEdit*>("rowBreaks")->text()=="900 1300");
    QFile malformed(custom);
    assert(malformed.open(QIODevice::WriteOnly|QIODevice::Truncate));
    malformed.write("<ecus>");malformed.close();
    const auto parseError=catalog.read();
    assert(parseError.startsWith("XML line 1: ")&&parseError.size()>12);
    refresh->click();
    assert(!viewer.findChild<QPushButton*>("saveGridTemplate")->isEnabled());
    assert(!catalog.remove(extra.name).isEmpty());
    assert(malformed.open(QIODevice::ReadOnly)&&malformed.readAll()=="<ecus>");
    std::cout<<"PASS XML grid catalog, migration, multiple templates, reload, stale and invalid files\n";
    std::cout<<"PASS native profile, sort, filter, selection, scale, scroll, overlays and reusable grid templates\n";
    std::cout<<"PASS native graph, CSV viewer and SUBUDS mappings\n";
    std::cout<<"PASS Qt XML fixture: SSM, OBD, conversions, exact ECU mappings, duplicate IDs, saved selections, wrong transport and malformed XML\n";
}
