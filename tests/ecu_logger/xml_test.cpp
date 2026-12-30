#include "ecu_logger_definitions.h"
#include "ecu_logger_graph.h"
#include "ecu_log_viewer.h"
#include <QApplication>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QPixmap>
#include <QTableView>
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

    EcuLogViewer viewer(directory.path(),nullptr);
    auto *table=viewer.findChild<QTableView*>();
    assert(table&&table->model());
    write("Time (msec),RPM,Boost\n0,800,\n125,1024,0.2\n");
    viewer.load(fileName);
    QElapsedTimer timeout;timeout.start();
    while(!table->model()->rowCount()&&timeout.elapsed()<2000)app.processEvents();
    assert(table->model()->rowCount()==2&&table->model()->columnCount()==3);
    assert(table->model()->index(1,0).data().toString()=="0.125");
    assert(table->model()->index(0,2).data().toString().isEmpty());
    std::cout<<"PASS native graph, CSV viewer and SUBUDS mappings\n";
    std::cout<<"PASS Qt XML fixture: SSM, OBD, conversions, exact ECU mappings, duplicate IDs, saved selections, wrong transport and malformed XML\n";
}
