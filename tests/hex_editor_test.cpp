// Real Qt widget smoke test. Run offscreen on Linux or in the Windows GUI.
#include "hexedit/hexedit.h"
#include "hexedit/rom_definition_signature.h"
#include "calibration_maps.h"
#include "calibration_treewidget.h"
#include <QInputDialog>
#include "appearance.h"
#include "rom_document_history.h"
#include <QSpinBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QFont>
#include <QFontMetrics>
#include <QLineEdit>
#include <QColor>
#include <QAction>
#include <QTimer>
#include <QMessageBox>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QListView>
#include <QStackedWidget>
#include <QTabWidget>
#include <QSplitter>
#include <QElapsedTimer>
#include <QDomDocument>
#include <QLabel>
#include <QPlainTextEdit>
#include <QCryptographicHash>
#include <QPushButton>
#include <QTableView>
#include <QTableWidget>
#include <QScreen>
#include <QWindow>
#include "window_fit.h"
#include <QCoreApplication>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QPixmap>
#include <QImage>
#include <QClipboard>
#include <QtTest/QTest>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <algorithm>

static void require(bool ok, const char *message)
{
    if (!ok)
        qFatal("HEX Editor test: %s", message);
}

class CountingBuffer : public QBuffer
{
public:
    qint64 maxRead = 0;
protected:
    qint64 readData(char *data, qint64 count) override
    {
        maxRead = std::max(maxRead, count);
        return QBuffer::readData(data, count);
    }
};

static QString fragment(const QString &xml)
{
    QDomDocument doc;
    require(bool(doc.setContent(xml)), "parse definition fragment");
    return rom_inspector::definitionFragment(doc.documentElement());
}

static void waitDifferences(QLabel *status)
{
    QElapsedTimer timeout;timeout.start();
    while(timeout.elapsed()<5000&&(status->text().startsWith("Scanning")||status->text().contains("will be calculated"))){
        QEventLoop slice;QTimer::singleShot(10,&slice,&QEventLoop::quit);slice.exec();
    }
    require(!status->text().startsWith("Scanning")&&!status->text().contains("will be calculated")&&!status->text().contains("failed"),"ECU Differences scan finishes");
}

static void testComparison(QApplication &app,const QTemporaryDir &tmp)
{
    using namespace rom_inspector;
    const QString firstXml=QStringLiteral("<table name='Test' address='4' storagetype='uint16' endian='big' sizex='1' sizey='1' startpos='1' interval='1' category='Original'><table type='X Axis' address='16' name='RPM'><scaling expression='x' units='rpm'/></table><table type='Y Axis' storageaddress='32' name='Load'><scaling expression='x' units='g'/></table><scaling expression='x*2' to_byte='x/2' units='kPa' format='0.0'/><description>Original</description></table>");
    const QString secondXml=QStringLiteral("<table interval='1' startpos='1' sizey='1' sizex='1' endian='big' storagetype='uint16' address='8' name='Test' category='Updated' level='2'>\n<table address='24' type='X Axis' name='Engine speed'><description>Axis note</description><scaling expression='x' units='rpm'/></table><!-- comment --><table type='Y Axis' storageaddress='40' name='Load revised'><scaling units='g' expression='x'/></table><scaling expression='x*2' to_byte='x/2' units='kPa' format='0.000' inc='1'/><description>Other description</description><note>Extra text</note></table>");
    const QString canonical=fragment(firstXml);
    require(canonical==fragment(secondXml), "ignore addresses, descriptive metadata, attribute order and comments");
    const auto changed=[&](const QString &before,const QString &after){auto xml=secondXml;xml.replace(before,after);return xml;};
    require(canonical==fragment(changed(QStringLiteral("<description>Other description</description>"),QString())), "ignore missing description");
    require(canonical==fragment(changed(QStringLiteral("level='2'"),QStringLiteral("level='3' custom='value'"))), "ignore unknown attributes");
    for(const auto &change : {QStringLiteral("uint8"),QStringLiteral("uint32")}) {
        require(canonical!=fragment(changed(QStringLiteral("uint16"),change)), "reject storage metadata change");
    }
    require(canonical!=fragment(changed(QStringLiteral("endian='big'"),QStringLiteral("endian='little'"))), "reject endian change");
    require(canonical!=fragment(changed(QStringLiteral("sizex='1'"),QStringLiteral("sizex='2'"))), "reject dimensions change");
    require(canonical!=fragment(changed(QStringLiteral("startpos='1'"),QStringLiteral("startpos='2'"))), "reject start position change");
    require(canonical!=fragment(changed(QStringLiteral("interval='1'"),QStringLiteral("interval='2'"))), "reject interval change");
    require(canonical!=fragment(changed(QStringLiteral("units='rpm'"),QStringLiteral("units='Hz'"))), "reject axis units change");
    require(canonical!=fragment(changed(QStringLiteral("units='kPa'"),QStringLiteral("units='bar'"))), "reject data units change");
    require(canonical!=fragment(changed(QStringLiteral("to_byte='x/2'"),QStringLiteral("to_byte='x/3'"))), "reject inverse scaling change");
    const QString modified=changed(QStringLiteral("x*2"),QStringLiteral("x*3"));
    require(canonical!=fragment(modified), "reject scaling change");
    require(fragment(QStringLiteral("<table name='Test' address='10'><description>Only a note</description></table>")).isEmpty(), "ignore descriptive-only override");
    QByteArray first(64,0),second(64,0);first[0]='A';second[0]='B';first[5]=10;second[9]=13;
    const QString path=tmp.filePath("second.bin");
    {QFile output(path);require(output.open(QIODevice::WriteOnly)&&output.write(second)==second.size(), "create second ROM");}
    auto *editor=new HexEdit(first,QString());
    auto *inspector=editor->findChild<RomInspector*>();
    auto *v1=editor->findChild<QHexEdit*>("rom1Hex");
    auto *v2=editor->findChild<QHexEdit*>("rom2Hex");
    auto mode=[&](int i){return editor->findChild<QPushButton*>(QStringLiteral("mapMode%1").arg(i));};
    auto setMode=[&](int i){require(mode(i),"map mode button exists");if(mode(i)->isEnabled())mode(i)->click();};
    auto *table=editor->findChild<QTableView*>("romMapTable");
    auto *title=editor->findChild<QLabel*>("romMapTitle");
    require(inspector&&v1&&v2&&mode(0)&&mode(1)&&mode(2)&&table&&title,"comparison widgets");
    bool incompatible=false;
    editor->setDefinitionLoader([&](qint64 size,const Reader&read){
        const bool left=read(0,1)==QByteArray("A",1);Definitions d;d.source="RomRaider";
        Map m;m.name="Test";m.category=left?"Test category":"Renamed category";m.type="1D";m.columns=m.rows=1;
        m.data.name=m.name;m.data.format="%0.3f";m.data.minimum="0";m.data.maximum="40";m.data.coarse="2";m.data.fine="0.5";m.data.unit="kPa";m.data.storage="uint16";m.data.endian="big";m.data.expression="x*2";m.data.inverse="x/2";m.data.declared=true;
        m.data.bytes=*rom_inspector::span(left?4:8,2,1,1,1,size);
        m.definition={{"XML",(left?canonical:fragment(incompatible?modified:secondXml)).toStdString()}};
        d.maps.append(m);return d;
    });
    require(inspector->openSecondFile(path), "open second ROM");
    app.processEvents();
    require(!v1->isReadOnly()&&!v2->isReadOnly(),"comparison must remain editable");
    require(v1->bytesPerLine()==16&&v2->bytesPerLine()==16,"16 columns in both panes");
    require(v1->addressArea()&&v2->addressArea(),"addresses in both panes");
    require(editor->findChild<CalibrationMaps*>(),"reuse CalibrationMaps widget");
    for(auto *action:editor->findChildren<QAction*>())if(action->text()=="&Options")require(action->isEnabled(),"Options available while comparing");
    v1->setFocus();v1->setCursorPosition(8);app.processEvents();
    auto value=[&](){return table->model()?table->model()->index(0,0).data().toString():QString();};
    setMode(0);require(value()=="20.000", "First ROM display");
    require(table->model()->index(0,0).data(Qt::BackgroundRole).value<QColor>()==CalibrationMaps::rangeColor(20,"0","40"),"table gradient uses XML bounds");
    const auto *modelBeforeOptions=table->model();
    const QByteArray leftBeforeOptions=v1->data(), rightBeforeOptions=v2->data();
    const int initialTableFont=table->font().pointSize();
    const int initialWidth=table->columnWidth(0);
    auto *options=editor->findChild<OptionsDialog*>();
    require(options,"Options dialog exists");
    auto *columns=options->findChild<QSpinBox*>("sbBytesPerLine");
    auto *tableFont=options->findChild<QLineEdit*>("leTableFont");
    auto *tableFontButton=options->findChild<QPushButton*>("pbTableFont");
    auto setTableFont=[&](int size,bool bold=false){QFont f=tableFont->font();f.setPointSize(size);f.setBold(bold);tableFont->setFont(f);options->previewChanged();};
    auto *readOnly=options->findChild<QCheckBox*>("cbReadOnly");
    auto *reset=options->findChild<QPushButton*>("resetThemeColors");
    auto *buttons=options->findChild<QDialogButtonBox*>("buttonBox");
    require(options&&columns&&tableFont&&tableFontButton&&readOnly&&reset&&buttons,"live Options controls");
    options->show();app.processEvents();
    columns->setValue(8);setTableFont(16,true);readOnly->setChecked(true);
    app.processEvents();
    require(v1->bytesPerLine()==8&&v2->bytesPerLine()==8,"live column preview in both ROMs");
    require(table->font().pointSize()==16&&table->font().bold()&&table->columnWidth(0)>initialWidth,"live table font and content width");
    require(v1->isReadOnly()&&v2->isReadOnly(),"live read-only preview");
    require(!(table->model()->flags(table->model()->index(0,0))&Qt::ItemIsEditable),"read-only preference blocks table cells too");
    require(QSettings().value("BytesPerLine",16).toInt()==16&&QSettings().value("TableFont",HexEditorPreferences::defaultTableFont()).value<QFont>().pointSize()==9,"preview is not saved");
    require(table->model()==modelBeforeOptions&&value()=="20.000","preview preserves table and value");
    buttons->button(QDialogButtonBox::Cancel)->click();app.processEvents();
    require(v1->bytesPerLine()==16&&v2->bytesPerLine()==16&&!v1->isReadOnly()&&!v2->isReadOnly(),"Cancel restores HEX preferences");
    require(table->font().pointSize()==initialTableFont,"Cancel restores table font");
    options->show();columns->setValue(12);setTableFont(8,true);
    buttons->button(QDialogButtonBox::Ok)->click();app.processEvents();
    require(v1->bytesPerLine()==12&&v2->bytesPerLine()==12&&table->font().pointSize()==8,"OK applies to both panes without reopening ROM");
    require(QSettings().value("BytesPerLine").toInt()==12&&QSettings().value("TableFont").value<QFont>().pointSize()==8&&QSettings().value("TableFont").value<QFont>().bold(),"OK persists preferences");
    require(v1->data()==leftBeforeOptions&&v2->data()==rightBeforeOptions&&!v1->isModified()&&!v2->isModified(),"Options never change ROM bytes or dirty flags");
    options->show();columns->setValue(16);setTableFont(9);
    buttons->button(QDialogButtonBox::Ok)->click();app.processEvents();
    setMode(1);require(value()=="26.000", "Second ROM relocated map display");
    setMode(2);require(value()=="+6.000", "Compared minus Original despite XML metadata differences");
    auto *apply=editor->findChild<QPushButton*>("applyMapButton");
    require(apply&&apply->toolTip().contains("F11"),"Apply tooltip documents F11");
    for(int i=0;i<3;++i)require(mode(i)->toolTip().contains("F10"),"mode tooltip documents F10");
    require(!mode(2)->isEnabled()&&mode(2)->isChecked()&&mode(0)->isEnabled(),"selected mode disabled");
    editor->activateWindow();v1->setFocus();app.processEvents();
    QTest::keyClick(v1,Qt::Key_F10);app.processEvents();require(mode(0)->isChecked()&&value()=="20.000","F10 Compare to Original");
    QTest::keyClick(v1,Qt::Key_F10);app.processEvents();require(mode(1)->isChecked()&&value()=="26.000","F10 Original to Compared");
    QTest::keyClick(v1,Qt::Key_F10);app.processEvents();require(mode(2)->isChecked()&&value()=="+6.000","F10 Compared to Compare");
    require(apply->isEnabled(),"Apply available for compatible relocated map");
    QTest::keyClick(v1,Qt::Key_F11);app.processEvents();
    require(v1->dataAt(4,2)==v2->dataAt(8,2)&&v1->isModified()&&!v2->isModified(),"F11 copies exact bytes to Original only");
    v1->undo();app.processEvents();require(v1->data()==first&&!v1->isModified(),"Apply is one undo operation");
    v1->gotoByte(4);app.processEvents();
    setMode(0);require(table->model()->setData(table->model()->index(0,0),QStringLiteral("24")),"numeric edit uses inverse scaling");
    app.processEvents();require(v1->dataAt(4,2)==QByteArray::fromHex("000c"),"numeric edit writes raw bytes");
    require(!table->model()->setData(table->model()->index(0,0),QStringLiteral("not numeric")),"invalid value rejected");
    v1->undo();app.processEvents();require(v1->data()==first,"table edit uses HEX undo history");
    // Exercise the real modal value editor and +/- stepping in both modes.
    for(int side:{0,1}){
        v1->setFocus();v1->gotoByte(4);app.processEvents();setMode(side);
        auto *model=table->model();require(model,"physical table available");
        const auto cell=model->index(0,0);require(model->flags(cell)&Qt::ItemIsEditable,"physical cell editable while comparing");
        table->setFocus();table->setCurrentIndex(cell);table->scrollTo(cell);app.processEvents();
        auto *target=side==0?v1:v2;
        bool edited=false;
        QTimer::singleShot(0,editor,[&]{
            auto *dialog=editor->findChild<QInputDialog*>("mapCellEditor");require(dialog,"modal map value editor opened");
            auto *input=dialog->findChild<QLineEdit*>();require(input,"absolute value input");
            target->setCursorPosition(target->cursorPosition());app.processEvents();
            require(table->model()==model,"passive HEX notification preserves model");
            input->setText(side==0?"24":"28");QTest::keyClick(input,Qt::Key_Return);edited=true;
        });
        if(side==0)QTest::keyClick(table,Qt::Key_F2);
        else QTest::mouseDClick(table->viewport(),Qt::LeftButton,Qt::NoModifier,table->visualRect(cell).center());
        app.processEvents();require(edited,"editor accepted Enter");
        require(table->model()==model,"physical edit keeps the live model");
        require(target->dataAt(side==0?4:8,2)==QByteArray::fromHex(side==0?"000c":"000e"),"dialog writes exact scaled bytes");
        require((side==0?v2->data()==second:v1->data()==first),"dialog never changes the other ROM");
        table->setFocus();QTest::keyClick(table,Qt::Key_Z,Qt::ControlModifier);app.processEvents();
        require(v1->data()==first&&v2->data()==second&&table->model()==model,"table Ctrl+Z restores selected ROM without model reset");
        QTest::keyClick(table,Qt::Key_Y,Qt::ControlModifier);app.processEvents();
        require(target->dataAt(side==0?4:8,2)==QByteArray::fromHex(side==0?"000c":"000e"),"table Ctrl+Y restores selected ROM edit");
        QTest::keyClick(table,Qt::Key_Z,Qt::ControlModifier);app.processEvents();
        require(v1->data()==first&&v2->data()==second,"dialog test cleanup");
        QTimer::singleShot(0,editor,[&]{auto *dialog=editor->findChild<QInputDialog*>("mapCellEditor");require(dialog,"cancel dialog");dialog->setTextValue("31");dialog->reject();});
        QTest::keyClick(table,Qt::Key_F2);app.processEvents();require(v1->data()==first&&v2->data()==second,"cancel leaves both ROMs unchanged");
        table->setFocus();QTest::keyClick(table,Qt::Key_Plus);app.processEvents();
        require(target->dataAt(side==0?4:8,2)==QByteArray::fromHex(side==0?"000b":"000e"),"coarse plus uses XML increment");
        QTest::keyClick(table,Qt::Key_Minus);app.processEvents();require(v1->data()==first&&v2->data()==second,"coarse minus restores original bytes");
        QTest::keyClick(table,Qt::Key_Plus,Qt::ControlModifier);app.processEvents();
        require(target->dataAt(side==0?4:8,2)==QByteArray::fromHex(side==0?"000b":"000e"),"fine plus advances past quantization plateau");
        QTest::keyClick(table,Qt::Key_Z,Qt::ControlModifier);app.processEvents();require(v1->data()==first&&v2->data()==second,"fine step one Undo");
    }
    setMode(2);
    require(!(table->model()->flags(table->model()->index(0,0))&Qt::ItemIsEditable),"delta remains read-only");
    require(!table->model()->setData(table->model()->index(0,0),QStringLiteral("100")),"delta rejects direct writes");

    v2->setFocus();v2->setCursorPosition(16);app.processEvents();require(value()=="+6.000", "sign independent of selected ROM");
    auto *tablePage=editor->findChild<QPushButton*>("tablePageButton");
    auto *differencePage=editor->findChild<QPushButton*>("differencesPageButton");
    auto *pages=editor->findChild<QStackedWidget*>("romRightPages");
    auto *list=editor->findChild<QListView*>("ecuDifferenceList");
    auto *status=editor->findChild<QLabel*>("ecuDifferenceStatus");
    auto *addresses=editor->findChild<QTableView*>("addressDifferenceList");auto *tabs=editor->findChild<QTabWidget*>("ecuDifferenceTabs");
    require(tablePage&&differencePage&&pages&&list&&status&&addresses&&tabs&&tabs->count()==3,"separate table, address and information pages exist");
    require(pages->currentIndex()==0&&tablePage->isChecked(),"Table is default page");
    differencePage->click();waitDifferences(status);
    require(pages->currentIndex()==1&&differencePage->isChecked(),"switch to ECU Differences");
    require(list->model()->rowCount()==1&&addresses->model()->rowCount()==3,"relocated table and three independent raw byte differences");
    const auto *rawModel=addresses->model();
    require(rawModel->columnCount()==4,"four address difference columns");
    const QStringList headers={"Address","Original ROM","Compared ROM","Diff"};
    const QStringList expectedRows[]={ {"0x0","41","42","+1"},{"0x5","0A","00","-10"},{"0x9","00","0D","+13"} };
    for(int col=0;col<4;++col){require(rawModel->headerData(col,Qt::Horizontal).toString()==headers.at(col),"address difference header");
        for(int row=0;row<3;++row)require(rawModel->index(row,col).data().toString()==expectedRows[row].at(col),"exact per-byte address/delta row");}
    const auto reportPath=tmp.filePath("relocated-differences.txt");QString reportError;
    auto *exportAction=editor->findChild<QAction*>("saveEcuDifferences");
    require(exportAction&&exportAction->isEnabled(),"export enabled for both ROMs");
    require(inspector->writeDifferenceReport(reportPath,reportError),"export complete comparison");
    const auto reportText=[&](){QFile file(reportPath);require(file.open(QIODevice::ReadOnly),"read exported TXT");return file.readAll();};
    const auto report=reportText();
    require(report.contains("Changed stored table/axis entries: 1")&&report.contains("Test category\tTest\tData\t0x5\t0x9\t"),"relocated table report preserves both offsets");
    require(report.contains("0x000000\t0x000000\t0x000000\t41\t42\n")&&report.contains("0x000005\t0x000005\t0x000005\t0A\t00\n")&&report.contains("0x000009\t0x000009\t0x000009\t00\t0D\n"),"all raw byte positions with exact values");
    require(!inspector->writeDifferenceReport(path,reportError),"reject non-TXT destination");
    require(list->model()->index(0,0).data().toString().contains("Test: Data")&&list->model()->index(0,0).data().toString().contains("0x5"),"table row uses first exact changed byte in ROM 1");
    list->clicked(list->model()->index(0,0));
    require(inspector->activeSide()==0&&v1->cursorPosition()/2==4&&v2->cursorPosition()/2==8&&pages->currentIndex()==1,"table click navigates ROM 1 without switching page");
    tablePage->click();require(pages->currentIndex()==0&&mode(2)->isChecked()&&value()=="+6.000","return to selected table and preserve compare mode");
    differencePage->click();require(list->model()->rowCount()==1&&addresses->model()->rowCount()==3,"switching back preserves completed result");
    tabs->setCurrentIndex(1);addresses->clicked(addresses->model()->index(0,0));require(v1->cursorPosition()/2==0&&v2->cursorPosition()/2==0&&pages->currentIndex()==1,"raw range click uses the same offset");
    v2->replace(9,char(10));require(list->model()->rowCount()==0,"no stale rows after edit");
    require(!inspector->writeDifferenceReport(reportPath,reportError)&&reportText()==report,"dirty comparison does not overwrite existing report");
    waitDifferences(status);
    require(inspector->writeDifferenceReport(reportPath,reportError)&&reportText().contains("Changed stored table/axis entries: 0")&&reportText().contains("modified: yes"),"export current unsaved edit");
    require(list->model()->rowCount()==0&&addresses->model()->rowCount()==3,"matching relocated values remove the table row but retain raw ranges");
    v2->undo();waitDifferences(status);require(list->model()->rowCount()==1,"undo restores table row");
    tabs->setCurrentIndex(0);list->clicked(list->model()->index(0,0));tablePage->click();
    v2->setFocus();v2->setCursorPosition(16);
    v2->replace(9,char(15));
    require(v2->isModified(),"second ROM independently modified");
    QEventLoop delay; QTimer::singleShot(250,&delay,&QEventLoop::quit); delay.exec();
    require(value()=="+10.000","Compare refreshes after second ROM edit");
    v2->undo();require(!v2->isModified(),"undo second ROM");
    incompatible=true;require(inspector->openSecondFile(path), "reload second ROM definition");
    v1->setFocus();v1->setCursorPosition(8);app.processEvents();
    setMode(2);require(!table->model()&&title->text().contains("Cannot compare tables with different definitions"), "reject different scaling");
    setMode(1);require(value()=="26.000", "incompatible table remains viewable");require(!apply->isEnabled(),"incompatible table cannot Apply");
    differencePage->click();waitDifferences(status);
    require(list->model()->rowCount()==1&&addresses->model()->rowCount()==3&&list->model()->index(0,0).data().toString().contains("Not comparable"),"incompatible map has an explicit non-comparable status, not a physical-offset match");
    require(inspector->writeDifferenceReport(reportPath,reportError)&&reportText().contains("Not comparable: 1")&&reportText().contains("Changed stored table/axis entries: 0"),"incompatible map is not a confirmed change");
    list->clicked(list->model()->index(0,0));require(v1->cursorPosition()/2==4&&v2->cursorPosition()/2==8,"incompatible pair still jumps to its own map starts");
    auto *close=editor->findChild<QPushButton*>("closeRom2");require(close,"close second action");
    auto *split=inspector->findChild<QSplitter*>();require(split,"ROM splitter");
    // Leave the Original cursor on a map while the difference page is shown.
    v1->setFocus();v1->gotoByte(4);app.processEvents();
    require(table->model(),"map present before closing Compared");
    close->click();app.processEvents();
    require(!inspector->comparing()&&v1->data()==first&&v2->data().isEmpty(),"close Compared preserves Original bytes");
    require(!exportAction->isEnabled()&&!inspector->writeDifferenceReport(reportPath,reportError),"cannot export after closing Compared");
    require(v2->parentWidget()->isHidden()&&split->sizes().at(1)==0,"closed Compared consumes no splitter width");
    require(pages->currentIndex()==0&&!differencePage->isEnabled()&&list->model()->rowCount()==0&&addresses->model()->rowCount()==0,"close Compared clears differences");
    require(value()=="20.000"&&!apply->isEnabled()&&mode(0)->isChecked()&&!differencePage->isVisible(),"close Compared immediately restores Original map without comparison controls");
    v1->setCursorPosition(v1->cursorPosition());app.processEvents();
    require(value()=="20.000"&&!mode(2)->isVisible(),"passive cursor notification retains Original map, not a closed comparison");
    v1->gotoByte(5);app.processEvents();require(value()=="20.000","new selection restores the Original map");
    require(inspector->openSecondFile(path),"reopen Compared after close");app.processEvents();
    require(v2->isVisible()&&split->sizes().at(1)>0&&inspector->comparing(),"reopen restores Compared pane");
    differencePage->click();waitDifferences(status);require(list->model()->rowCount()==1&&addresses->model()->rowCount()==3,"reopen recalculates differences");
    auto *closeFirst=editor->findChild<QPushButton*>("closeRom1");require(closeFirst,"close first action");closeFirst->click();app.processEvents();
    require(!inspector->comparing()&&v1->data().isEmpty()&&v2->dataAt(0,1)==QByteArray("B",1),"closing ROM 1 keeps ROM 2");
    require(v1->parentWidget()->isHidden()&&split->sizes().at(0)==0&&mode(1)->isChecked()&&!mode(2)->isVisible(),"closing Original hides its pane and restores the surviving ROM mode");
    require(pages->currentIndex()==0&&!differencePage->isEnabled()&&list->model()->rowCount()==0&&addresses->model()->rowCount()==0,"closing either ROM clears differences and restores Table");
    close->click();
    require(v2->data().isEmpty()&&!inspector->comparing(), "both ROMs closed independently");
    editor->close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
}

static void testSameOffsetDifferences(QApplication &app,const QTemporaryDir &tmp)
{
    using namespace rom_inspector;
    QByteArray first(64,0),second(66,0);
    for(int p:{9,10,13,24,32,33})second[p]=1;
    const auto path=tmp.filePath("same-offset.bin");
    {QFile output(path);require(output.open(QIODevice::WriteOnly)&&output.write(second)==second.size(),"create same-offset test ROM");}
    auto *editor=new HexEdit(first,QString());
    auto *inspector=editor->findChild<RomInspector*>();
    auto *v1=editor->findChild<QHexEdit*>("rom1Hex");auto *v2=editor->findChild<QHexEdit*>("rom2Hex");
    auto *list=editor->findChild<QListView*>("ecuDifferenceList");auto *status=editor->findChild<QLabel*>("ecuDifferenceStatus");
    auto *differencePage=editor->findChild<QPushButton*>("differencesPageButton");auto *tablePage=editor->findChild<QPushButton*>("tablePageButton");
    auto *pages=editor->findChild<QStackedWidget*>("romRightPages");auto *title=editor->findChild<QLabel*>("romMapTitle");
    auto *addresses=editor->findChild<QTableView*>("addressDifferenceList");auto *tabs=editor->findChild<QTabWidget*>("ecuDifferenceTabs");
    require(!differencePage->isEnabled(),"list unavailable with one ROM");
    editor->setDefinitionLoader([](qint64 size,const Reader &){
        Definitions d;d.source="EcuFlash";Map m;m.name="Main table";m.type="2D";m.columns=2;m.rows=1;
        m.definition={{"technical","same"}};m.data.declared=true;m.data.bytes=*rom_inspector::span(8,2,1,2,2,size);m.data.storage="uint16";m.data.endian="big";m.data.expression="x";
        m.x.declared=true;m.x.bytes=*rom_inspector::span(24,1,1,1,2,size);m.x.storage="uint8";m.x.expression="x";
        d.maps.append(m);m.name="Alias table";m.x=Series{};d.maps.append(m);return d;
    });
    require(inspector->openSecondFile(path),"open same-offset pair");differencePage->click();waitDifferences(status);
    auto label=[&](int i){return list->model()->index(i,0).data().toString();};
    require(list->model()->rowCount()==3&&addresses->model()->rowCount()==8,"two overlapping maps and changed axis; exhaustive independent raw ranges");
    require(label(0).contains("Main table: Data")&&label(1).contains("Alias table: Data")&&label(2).contains("Main table: X axis"),"one entry for each changed part and alias");
    auto rawLabel=[&](int i){return addresses->model()->index(i,0).data().toString();};
    require(rawLabel(0)=="0x9"&&rawLabel(1)=="0xA"&&rawLabel(4)=="0x20"&&rawLabel(5)=="0x21"&&rawLabel(6)=="0x40"&&rawLabel(7)=="0x41","mapped bytes, gaps and tail all remain in address differences");
    require(addresses->model()->index(6,1).data().toString()=="--"&&addresses->model()->index(6,2).data().toString()=="00"&&addresses->model()->index(6,3).data().toString()=="--","absent original tail, no numeric delta");
    auto *format=editor->findChild<QComboBox*>("hexDisplayFormat");auto *endian=editor->findChild<QComboBox*>("hexDisplayEndian");
    require(format&&endian,"shared numerical format controls");
    format->setCurrentIndex(1);require(addresses->model()->rowCount()==8&&addresses->model()->index(0,2).data().toString()=="1","UInt8 decimal bytes");
    format->setCurrentIndex(2);endian->setCurrentIndex(0);
    require(addresses->model()->rowCount()==6&&rawLabel(0)=="0x8"&&rawLabel(1)=="0xA"&&rawLabel(5)=="0x40","UInt16 rows are aligned and grouped");
    require(addresses->model()->index(0,1).data().toString()=="0"&&addresses->model()->index(0,2).data().toString()=="1"&&addresses->model()->index(0,3).data().toString()=="+1","UInt16 big endian values and delta");
    endian->setCurrentIndex(1);require(addresses->model()->index(0,2).data().toString()=="256"&&addresses->model()->index(0,3).data().toString()=="+256","UInt16 little endian values and delta");
    format->setCurrentIndex(3);endian->setCurrentIndex(0);
    require(addresses->model()->rowCount()==5&&rawLabel(0)=="0x8"&&rawLabel(4)=="0x40","UInt32 grouped rows");
    require(addresses->model()->index(0,2).data().toString()=="65792"&&addresses->model()->index(0,3).data().toString()=="+65792","UInt32 big endian value");
    require(addresses->model()->index(4,1).data().toString()=="--"&&addresses->model()->index(4,2).data().toString()=="--"&&addresses->model()->index(4,3).data().toString()=="--","missing and incomplete words not padded");
    endian->setCurrentIndex(1);require(addresses->model()->index(0,2).data().toString()=="65792","UInt32 little endian value");
    tabs->setCurrentIndex(1);addresses->clicked(addresses->model()->index(0,0));require(v1->cursorPosition()/2==8&&v2->cursorPosition()/2==8,"numeric row jumps to first byte of aligned word");
    v1->setBytesPerLine(15);require(v1->bytesPerLine()==12,"numeric rows keep zero-anchored word alignment");
    format->setCurrentIndex(0);require(v1->bytesPerLine()==15&&addresses->model()->rowCount()==8&&rawLabel(0)=="0x9","return to HEX restores requested columns and exact byte rows");v1->setBytesPerLine(16);
    require(v1->data()==first&&v2->data()==second,"format switching does not edit ROM");
    list->clicked(list->model()->index(1,0));require(v1->cursorPosition()/2==8&&pages->currentIndex()==1,"overlapping table navigation uses data start");
    tablePage->click();require(title->isHidden()&&editor->findChild<QTableView*>("romMapTable")->model()->rowCount()>0&&editor->findChild<QComboBox*>("romMapSelector")->currentText().contains("Alias table"),"return to exact selected alias without duplicate title");
    differencePage->click();tabs->setCurrentIndex(1);addresses->clicked(addresses->model()->index(6,3));
    require(v1->cursorPosition()/2==63&&v2->cursorPosition()/2==64&&pages->currentIndex()==1,"ROM 2-only tail jumps to actual byte and ROM 1 end");
    v2->insert(5,char(1));waitDifferences(status);
    require(list->model()->rowCount()==0,"structural edit invalidates mapped differences");
    v2->undo();waitDifferences(status);require(list->model()->rowCount()==3&&addresses->model()->rowCount()==8,"undo restores mapped differences");
    editor->setDefinitionLoader({});waitDifferences(status);
    require(list->model()->rowCount()==0&&addresses->model()->rowCount()==8,"without XML, every raw range is present");
    editor->close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);app.processEvents();
}

// Native integration coverage for the actual logical comparison wiring.
static void testWrx02Logical(QApplication &app,const QTemporaryDir &tmp)
{
    using namespace rom_inspector;
    QByteArray first(0x28000,char(0));first.replace(0x200,8,QByteArray("A4SE700F"));
    QByteArray second=first;second.insert(0x20000,QByteArray(0x8000,char(0xff)));
    const auto path=tmp.filePath("wrx02-expanded.bin");
    {QFile output(path);require(output.open(QIODevice::WriteOnly)&&output.write(second)==second.size(),"create expanded wrx02 ROM");}
    auto *editor=new HexEdit(first,QString());
    auto *inspector=editor->findChild<RomInspector*>();
    auto *v1=editor->findChild<QHexEdit*>("rom1Hex");auto *v2=editor->findChild<QHexEdit*>("rom2Hex");
    auto *list=editor->findChild<QListView*>("ecuDifferenceList");auto *status=editor->findChild<QLabel*>("ecuDifferenceStatus");
    auto *addresses=editor->findChild<QTableView*>("addressDifferenceList");auto *tabs=editor->findChild<QTabWidget*>("ecuDifferenceTabs");
    editor->setDefinitionLoader([](qint64 size,const Reader &read){
        Definitions d;d.source="EcuFlash";d.id="A4SE700F";d.idAddress=0x200;d.idBytes=read(0x200,8);d.flashMethod="wrx02";
        Map m;m.name="Test map";m.type="1D";m.columns=m.rows=1;m.definition={{"technical","same"}};
        m.data.declared=true;m.data.storage="uint8";m.data.endian="big";m.data.expression=m.data.inverse="x";
        m.data.bytes=*rom_inspector::span(size==0x28000?0x21000:0x29000,1,1,1,1,size);
        d.maps.append(m);return d;
    });
    require(inspector->openSecondFile(path),"open compact and expanded wrx02 pair");
    editor->findChild<QPushButton*>("differencesPageButton")->click();waitDifferences(status);
    require(list->model()->rowCount()==0&&addresses->model()->rowCount()==0&&status->text().contains("logical Flash"),"equivalent layouts have no flash differences");
    v2->replace(0x29000,char(1));waitDifferences(status);
    require(list->model()->rowCount()==1&&addresses->model()->rowCount()==1&&list->model()->index(0,0).data().toString().contains("Test map: Data"),"both views show the logical map change independently");
    QString error;const auto reportPath=tmp.filePath("wrx02-differences.txt");
    require(inspector->writeDifferenceReport(reportPath,error),"export logical Flash report");
    {QFile file(reportPath);require(file.open(QIODevice::ReadOnly),"read logical report");const auto report=file.readAll();
        require(report.contains("logical Flash (RAM omitted)")&&report.contains("0x029000\t0x021000\t0x029000\t00\t01\n"),"logical address and separate file offsets in report");}
    list->clicked(list->model()->index(0,0));
    require(v1->cursorPosition()/2==0x21000&&v2->cursorPosition()/2==0x29000,"logical map jump uses both file offsets");
    v2->undo();waitDifferences(status);require(list->model()->rowCount()==0,"undo logical map difference");
    v2->replace(0x28005,char(1));waitDifferences(status);
    require(list->model()->rowCount()==0&&addresses->model()->rowCount()==1&&addresses->model()->index(0,0).data().toString().contains("0x28005"),"unmapped difference labelled ECU address");
    tabs->setCurrentIndex(1);addresses->clicked(addresses->model()->index(0,0));
    require(v1->cursorPosition()/2==0x20005&&v2->cursorPosition()/2==0x28005,"raw jump uses logical correspondence");
    v2->undo();waitDifferences(status);v2->replace(0x20000,char(0));waitDifferences(status);
    require(list->model()->rowCount()==0&&addresses->model()->rowCount()==0,"expanded RAM has no counterpart");
    v2->undo();waitDifferences(status);require(v1->data()==first&&v2->data()==second,"both source image layouts preserved");
    editor->close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);app.processEvents();
}

// The same physical byte carries independent logical flags and unknown bits.
// Qt integration test: Apply and clipboard must commit a single undo batch.
static void testBitwiseSwitch(QApplication &app,const QTemporaryDir &tmp)
{
    using namespace rom_inspector;
    QByteArray first(64,0),second(64,0);first[16]=char(0x82);second[16]=char(0x49);
    const auto path=tmp.filePath("bitwise-switch.bin");
    {QFile output(path);require(output.open(QIODevice::WriteOnly)&&output.write(second)==second.size(),"create BitwiseSwitch test ROM");}
    auto *editor=new HexEdit(first,QString());
    auto *inspector=editor->findChild<RomInspector*>();
    auto *v1=editor->findChild<QHexEdit*>("rom1Hex");auto *v2=editor->findChild<QHexEdit*>("rom2Hex");
    auto *table=editor->findChild<QTableView*>("romMapTable");
    auto *apply=editor->findChild<QPushButton*>("applyMapButton");
    auto mode=[&](int i){return editor->findChild<QPushButton*>(QStringLiteral("mapMode%1").arg(i));};
    editor->setDefinitionLoader([](qint64 size,const Reader &){
        Definitions d;d.source="RomRaider";Map m;m.name="Test flags";m.type="2D";m.rows=1;m.columns=2;
        m.definition={{"technical","same"}};m.data.declared=true;
        m.data.bytes=*layoutSpan(16,1,1,1,2,1,0,false,false,false,0,false,{1,8},size);
        m.data.storage="uint8";m.data.endian="big";m.data.expression=m.data.inverse="x";m.data.format="0";
        m.x.declared=true;m.x.fixed=QStringList{"Flag 0","Flag 3"};d.maps.append(m);return d;
    });
    require(inspector->openSecondFile(path),"open BitwiseSwitch ROM");
    editor->activateWindow();v1->setFocus();v1->gotoByte(16);app.processEvents();
    if(mode(2)->isEnabled())
        mode(2)->click();
    app.processEvents();
    require(table->model()&&table->model()->rowCount()==2&&table->model()->columnCount()==2,"BitwiseSwitch has named flag columns");
    require(table->model()->index(0,0).data().toString()=="Flag 0","static flag label");
    table->selectionModel()->clearSelection();require(apply->isEnabled(),"Apply enabled for changed bits");
    apply->click();app.processEvents();
    require(v1->dataAt(16,1)==QByteArray::fromHex("8b")&&v2->data()==second,"Apply transfers only declared bits");
    require(!apply->isEnabled(),"Compare does not treat unknown bits as flag differences");
    auto *list=editor->findChild<QListView*>("ecuDifferenceList");auto *status=editor->findChild<QLabel*>("ecuDifferenceStatus");
    editor->findChild<QPushButton*>("differencesPageButton")->click();waitDifferences(status);
    auto *addresses=editor->findChild<QTableView*>("addressDifferenceList");
    require(list->model()->rowCount()==0&&addresses->model()->rowCount()==1&&addresses->model()->index(0,0).data().toString().contains("0x10"),"unmapped bits remain an address difference");
    editor->findChild<QPushButton*>("tablePageButton")->click();v1->undo();app.processEvents();
    require(v1->data()==first&&!v1->isModified(),"multi-flag Apply undoes once");
    if(mode(0)->isEnabled())
        mode(0)->click();
    app.processEvents();
    table->setCurrentIndex(table->model()->index(1,0));table->setFocus();
    QApplication::clipboard()->setText(QStringLiteral("1\t1"));QTest::keyClick(table,Qt::Key_V,Qt::ControlModifier);app.processEvents();
    require(v1->dataAt(16,1)==QByteArray::fromHex("8b"),"paste merges disjoint bits in one byte");
    v1->undo();app.processEvents();require(v1->data()==first&&!v1->isModified(),"multi-flag paste undoes once");
    editor->close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);app.processEvents();
}

static bool hasColor(QHexEdit *view,const QColor &color)
{
    const QImage image=view->viewport()->grab().toImage().convertToFormat(QImage::Format_RGB32);
    for(int y=0;y<image.height();++y)
        for(int x=0;x<image.width();++x)
            if(image.pixel(x,y)==color.rgb())return true;
    return false;
}

static void testKeyboardTransfers(QApplication &app,const QTemporaryDir &tmp)
{
    using namespace rom_inspector;
    constexpr qint64 address=0x6082;
    const QByteArray replacement=QByteArray::fromHex("12345678"),original=QByteArray::fromHex("deadbeef");
    QByteArray first(0x10000,char(0xaa)),second=first;
    first.replace(address,4,replacement);second.replace(address,4,original);
    const auto path=tmp.filePath("keyboard-transfer.bin");
    {QFile output(path);require(output.open(QIODevice::WriteOnly)&&output.write(second)==second.size(),"create keyboard test ROM");}
    auto *editor=new HexEdit(first,QString());
    auto *inspector=editor->findChild<RomInspector*>();
    auto *v1=editor->findChild<QHexEdit*>("rom1Hex");auto *v2=editor->findChild<QHexEdit*>("rom2Hex");
    auto *list=editor->findChild<QListView*>("ecuDifferenceList");auto *status=editor->findChild<QLabel*>("ecuDifferenceStatus");
    auto *table=editor->findChild<QTableView*>("romMapTable");auto mode=[&](int i){return editor->findChild<QPushButton*>(QStringLiteral("mapMode%1").arg(i));};
    auto setMode=[&](int i){require(mode(i),"map mode button exists");if(mode(i)->isEnabled())mode(i)->click();};
    auto *differencePage=editor->findChild<QPushButton*>("differencesPageButton");auto *tablePage=editor->findChild<QPushButton*>("tablePageButton");
    editor->setDefinitionLoader([](qint64 size,const Reader &){
        Definitions d;d.source="EcuFlash";Map m;m.name="Transfer table";m.type="2D";m.rows=1;m.columns=4;
        m.definition={{"technical","same"}};m.data.declared=true;m.data.bytes=*rom_inspector::span(0x6082,1,1,1,4,size);
        m.data.storage="uint8";m.data.endian="big";m.data.expression="x";m.data.format="%0.0f";m.x.declared=true;m.x.fixed=QStringList{"0","1","2","3"};d.maps.append(m);return d;
    });
    require(inspector->openSecondFile(path),"open keyboard test ROM 2");
    editor->activateWindow();v1->setFocus();app.processEvents();
    const QColor differenceColor(255,220,150),localEditColor(17,201,93);
    v2->setHighlightingColor(localEditColor);v2->setHighlighting(true);
    v2->setOverwriteMode(true);v1->setOverwriteMode(true);
    v2->gotoByte(address);app.processEvents();
    require(hasColor(v2,differenceColor),"original differences are painted");
    // Copy must not alter cursor, history, or bytes. Paste into a selected range
    // starts at its lower address, not the cursor at its exclusive end.
    require(v1->indexOf(replacement,address)==address,"select source bytes");
    const auto sourceCursor=v1->cursorPosition();
    QTest::keyClick(v1,Qt::Key_C,Qt::ControlModifier);
    require(QApplication::clipboard()->text()=="12345678"&&v1->cursorPosition()==sourceCursor&&!v1->isModified(),"Ctrl+C preserves source");
    differencePage->click();waitDifferences(status);require(list->model()->rowCount()==1,"one changed table");
    v2->setFocus();app.processEvents();require(v2->indexOf(original,address)==address,"select destination bytes");
    QTest::keyClick(v2,Qt::Key_V,Qt::ControlModifier);
    require(v2->data()==first&&v1->data()==first&&v2->isModified()&&!v1->isModified(),"Ctrl+V transfers selected bytes without shifting offsets or editing source");
    require(list->model()->rowCount()==0,"stale difference rows cleared synchronously");
    app.processEvents();waitDifferences(status);
    require(list->model()->rowCount()==0&&status->text().contains("No differences"),"matching bytes remove ECU Differences entry");
    require(!hasColor(v2,differenceColor)&&hasColor(v2,localEditColor),"matched dirty bytes lose Compare color and retain local-edit highlight");
    editor->findChild<QTabWidget*>("ecuDifferenceTabs")->setCurrentIndex(1);
    tablePage->click();v2->setFocus();v2->gotoByte(address);setMode(2);app.processEvents();
    require(table->model()&&table->model()->index(1,0).data().toString()=="0","Table immediately shows zero difference");
    // Undo and redo address the first modified byte, not a half/1.5x offset.
    QTest::keyClick(v2,Qt::Key_Z,Qt::ControlModifier);
    require(v2->data()==second&&v2->cursorPosition()/2==address&&!v2->isModified()&&v1->data()==first,"Ctrl+Z restores the entire paste once at the correct address");
    app.processEvents();require(table->model()&&table->model()->index(1,0).data().toString()=="+204","table delta restored after undo");
    require(hasColor(v2,differenceColor)&&!hasColor(v2,localEditColor),"undo restores visual differences and clears local marks");
    v2->gotoByte(address+16);const auto emptyUndoCursor=v2->cursorPosition();
    QTest::keyClick(v2,Qt::Key_Z,Qt::ControlModifier);
    require(v2->cursorPosition()==emptyUndoCursor&&v2->data()==second,"empty Undo leaves cursor and bytes unchanged");
    QTest::keyClick(v2,Qt::Key_Y,Qt::ControlModifier);
    require(v2->data()==first&&v2->cursorPosition()/2==address,"Ctrl+Y restores the entire paste at the correct address");
    QTest::keyClick(v2,Qt::Key_Y,Qt::ControlModifier);require(v2->cursorPosition()/2==address,"empty Redo is a no-op");
    require(!hasColor(v2,differenceColor)&&hasColor(v2,localEditColor),"redo restores local color only");
    v2->replace(address,char(0x33));v2->gotoByte(address);app.processEvents();
    require(hasColor(v2,differenceColor)&&hasColor(v2,localEditColor),"both states visible together");
    v2->replace(address,replacement.at(0));v2->gotoByte(address);app.processEvents();
    require(!hasColor(v2,differenceColor)&&hasColor(v2,localEditColor),"manual matching edit removes only Compare color");
    v2->replace(address,4,original);v2->gotoByte(address);app.processEvents();
    require(hasColor(v2,differenceColor)&&!hasColor(v2,localEditColor),"manually restored saved bytes lose local color despite undo history");
    // Restore the original paste history shape for the remaining shortcut tests.
    v2->undo();v2->undo(); // last replacement and merged single-byte edit
    require(v2->data()==first,"restore pasted image");
    differencePage->click();waitDifferences(status);require(list->model()->rowCount()==0,"redo removes list entry");
    // Reject malformed or oversized clipboard content, and honor ReadOnly.
    for(const QString &text:{QStringLiteral("12xz"),QStringLiteral("abc"),QStringLiteral(" ")}){
        QApplication::clipboard()->setText(text);QTest::keyClick(v2,Qt::Key_V,Qt::ControlModifier);require(v2->data()==first,"invalid paste leaves ROM intact");
    }
    v2->gotoByte(v2->dataSize()-1);QApplication::clipboard()->setText("1122");QTest::keyClick(v2,Qt::Key_V,Qt::ControlModifier);
    require(v2->data()==first,"overlong overwrite is not truncated");
    v2->setReadOnly(true);QTest::keyClick(v2,Qt::Key_Z,Qt::ControlModifier);QTest::keyClick(v2,Qt::Key_V,Qt::ControlModifier);
    require(v2->data()==first,"read-only blocks paste and undo");v2->setReadOnly(false);
    QTest::keyClick(v2,Qt::Key_Z,Qt::ControlModifier);require(v2->data()==second&&!v2->isModified(),"cleanup independent history");
    // Both panes have separate histories, and list navigation clears old selections.
    v1->setFocus();v1->gotoByte(address);QApplication::clipboard()->setText("de ad\nbe ef");QTest::keyClick(v1,Qt::Key_V,Qt::ControlModifier);
    require(v1->data()==second&&v2->data()==second&&v1->isModified(),"transfer into ROM 1");
    waitDifferences(status);require(list->model()->rowCount()==0,"reverse transfer clears list");
    QTest::keyClick(v1,Qt::Key_Z,Qt::ControlModifier);require(v1->data()==first&&!v1->isModified(),"ROM 1 undo independent of ROM 2");
    editor->close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
}

// Integration smoke test for the actual linked Qt widget. This is intentionally
// separate from the pure C++ journal test: it requires Qt and an event loop.
static void testLinkedWorkspace(QApplication &app)
{
    QMap<quint64,RomDocumentHistory> history;
    history[1].initialize(QByteArray(128,'a'));
    history[2].initialize(QByteArray(128,'b'));
    history[3].initialize(QByteArray(128,'c'));
    int definitionsRead=0;
    RomDocumentBridge bridge;
    auto documentName=[](quint64 id){return id==2?QString(160,QLatin1Char('x'))+QStringLiteral(".bin"):QString::number(id)+QStringLiteral(".bin");};
    bridge.list=[&]{QVector<RomDocumentEntry> entries;
        for(auto it=history.cbegin();it!=history.cend();++it){const auto name=documentName(it.key());entries.append({it.key(),name,name,it.value().modified()});}return entries;};
    bridge.state=[&](quint64 id){RomDocumentState state;
        if(history.contains(id)){const auto &doc=history[id];state.id=id;state.revision=doc.revision;state.definitionRevision=1;state.path=documentName(id);state.bytes=doc.current;state.saved=doc.saved;state.modified=doc.modified();}return state;};
    bridge.definition=[&](quint64 id){
        ++definitionsRead;rom_inspector::Definitions d;rom_inspector::Map m;
        d.source="EcuFlash";d.id="TEST";m.name="Workspace map";m.type="1D";m.rows=m.columns=1;
        m.description=id==1?QStringLiteral("Original description <literal>"):id==2?QStringLiteral("Compared description"):QString();
        m.data.declared=true;m.data.bytes=*rom_inspector::span(17,1,1,1,1,128);
        m.data.storage="uint8";m.data.endian="big";m.data.expression="x";m.data.inverse="x";
        m.definition={{"technical","same"}};d.maps.append(m);return d;
    };
    bridge.edit=[&](quint64 id,const QByteArray &bytes){if(!history.contains(id)||bytes.size()!=history[id].current.size())return false;history[id].record(bytes);return true;};
    bridge.history=[&](quint64 id,bool redo)->qint64{auto &doc=history[id];return (redo?doc.redo():doc.undo())?doc.changedFirst:-1;};
    bridge.save=[&](quint64 id,bool){history[id].markSaved();return true;};
    HexEdit editor{QByteArray(),QString()};editor.setAttribute(Qt::WA_DeleteOnClose,false);editor.setDocuments(bridge,1);app.processEvents();
    auto *original=editor.findChild<QComboBox*>("originalDocument");auto *compared=editor.findChild<QComboBox*>("comparedDocument");
    auto *a=editor.findChild<QHexEdit*>("rom1Hex");auto *b=editor.findChild<QHexEdit*>("rom2Hex");
    require(original&&compared&&a&&b,"linked workspace widgets");
    auto select=[](QComboBox *combo,quint64 id){const int index=combo->findData(QVariant::fromValue<qulonglong>(id));require(index>=0,"workspace item");combo->setCurrentIndex(index);require(QMetaObject::invokeMethod(combo,"activated",Qt::DirectConnection,Q_ARG(int,index)),"activate workspace item");};
    require(!compared->isVisible()&&!editor.findChild<QPushButton*>("differencesPageButton")->isVisible(),"single ROM hides comparison selector and pages");
    require(editor.openComparison()&&!editor.findChild<RomInspector*>()->comparing()&&compared->currentData().toULongLong()==0&&compared->isVisible(),
            "menu with existing ROMs leaves the Compared selector available without a file dialog");
    select(compared,2);require(a->data()==history[1].current&&b->data()==history[2].current,"load existing workspace documents");
    require(compared->findData(QVariant::fromValue<qulonglong>(1))<0,"exclude original from compared list");
    auto *info=editor.findChild<QPlainTextEdit*>("romComparisonInformation");
    auto *infoTabs=editor.findChild<QTabWidget*>("ecuDifferenceTabs");
    require(editor.openComparison()&&infoTabs->currentIndex()==1,"menu comparison uses address differences of unified editor");
    require(info&&info->isReadOnly()&&infoTabs->indexOf(info)==2,"read-only ROM information tab");
    infoTabs->setCurrentWidget(info);
    auto checkInformation=[&]{
        app.processEvents();
        const auto text=info->toPlainText();
        for(quint64 id:{1,2}){
            const auto sha=QString::fromLatin1(QCryptographicHash::hash(history[id].current,QCryptographicHash::Sha256).toHex());
            require(text.contains(sha),"information hashes current linked ROM bytes");
        }
        require(text.contains("N/A (no validated checksum profile)"),"no invented checksum for unrecognized image");
        require(text.contains("Raw file-offset differences: 128 bytes"),"raw difference count");
        require(text.contains("DIFFERENT"),"raw comparison result");
    };
    checkInformation();
    const int initialReads=definitionsRead;
    a->replace(7,'x');require(history[1].current.at(7)=='x'&&history[2].current.at(7)=='b',"HEX publishes only its own document");
    QByteArray external=history[1].current;external[8]='y';history[1].record(external);editor.refreshDocuments();
    require(a->dataAt(7,2)==QByteArray("xy"),"external main edit refreshes HEX");
    checkInformation();
    a->undo();require(history[1].current.at(8)=='a'&&a->dataAt(7,2)==QByteArray("xa"),"shared undo across editor origins");
    a->undo();require(!history[1].modified()&&a->data()==history[1].current,"shared undo reaches saved baseline");
    checkInformation();
    editor.findChild<QPushButton*>("tablePageButton")->click();
    infoTabs->setCurrentIndex(0);
    require(definitionsRead==initialReads,"byte edits do not reload definitions");
    a->gotoByte(17);select(original,3);select(original,1);require(a->cursorPosition()==34,"restore per-document cursor");
    a->insert(0,'!');require(a->dataSize()==128&&history[1].current.size()==128,"linked ROM geometry remains fixed");
    auto *inspector=editor.findChild<RomInspector*>();auto *split=inspector->findChild<QSplitter*>();
    auto *table=editor.findChild<QTableView*>("romMapTable");auto *title=editor.findChild<QLabel*>("romMapTitle");
    auto *list=editor.findChild<QListView*>("ecuDifferenceList");auto *status=editor.findChild<QLabel*>("ecuDifferenceStatus");
    auto *page=editor.findChild<QPushButton*>("differencesPageButton");auto *close=editor.findChild<QPushButton*>("closeRom2");
    auto *pages=editor.findChild<QStackedWidget*>("romRightPages");
    auto *summary=editor.findChild<QLabel*>("romComparisonSummary");
    auto *originalInfo=editor.findChild<QLabel*>("originalDefinitionInfo");
    auto *comparedInfo=editor.findChild<QLabel*>("comparedDefinitionInfo");
    auto checkHeaders=[&]{
        app.processEvents();
        require(a->parentWidget()->isAncestorOf(original)&&b->parentWidget()->isAncestorOf(compared),"pickers belong to corresponding HEX panes");
        require(original->width()==a->width()&&compared->width()==b->width(),"picker width equals HEX pane width");
        require(originalInfo->text()==QStringLiteral("EcuFlash / TEST / 1 tables (0 skipped) — 128 bytes")&&comparedInfo->text()==originalInfo->text(),"definition and size on one metadata line without duplicated filename");
        require(summary&&split->widget(2)->isAncestorOf(summary),"comparison summary belongs to right pane");
    };
    checkHeaders();split->setSizes({250,430,500});checkHeaders();split->setSizes({440,250,500});checkHeaders();
    auto *description=editor.findChild<QLabel*>("romMapDescription");auto *mapInfo=editor.findChild<QLabel*>("romMapInfo");
    require(description&&mapInfo,"optional table description and compact footer");
    a->setFocus();a->gotoByte(16);a->gotoByte(17);app.processEvents();
    if(editor.findChild<QPushButton*>("mapMode0")->isEnabled())editor.findChild<QPushButton*>("mapMode0")->click();
    require(title->isHidden()&&description->isVisible()&&description->text().contains("Original description <literal>")&&description->textFormat()==Qt::PlainText,"original table has no redundant heading; description is plain text");
    require(mapInfo->text()=="Original: 0x11 / Compared: 0x11","one compact address footer");
    editor.findChild<QPushButton*>("mapMode1")->click();
    require(title->isHidden()&&description->text().contains("Compared description")&&!description->text().contains("Original description"),"description follows the selected ROM");
    editor.findChild<QPushButton*>("mapMode2")->click();
    require(description->text().contains("Original description")&&description->text().contains("Compared description"),"distinct descriptions remain distinct in delta mode");
    editor.findChild<QPushButton*>("mapMode0")->click();
    select(compared,3);a->setFocus();a->gotoByte(16);a->gotoByte(17);app.processEvents();editor.findChild<QPushButton*>("mapMode1")->click();
    require(description->isHidden()&&description->text().isEmpty(),"no description placeholder when XML has no text");
    select(compared,2);editor.findChild<QPushButton*>("mapMode0")->click();

    for(int side:{0,1}){
        a->setFocus();a->gotoByte(17);app.processEvents();
        auto *mode=editor.findChild<QPushButton*>(QStringLiteral("mapMode%1").arg(side));if(mode->isEnabled())mode->click();
        auto *model=table->model();require(model,"linked physical table available");
        const auto before=history[quint64(2-side)].current;
        require(model->setData(model->index(0,0),QStringLiteral("42")),"linked calibration edit accepted");app.processEvents();
        require(history[quint64(side+1)].current.at(17)==char(42)&&history[quint64(2-side)].current==before,"table edit publishes only selected workspace ROM");
        require(table->model()==model,"linked table model remains alive after publish");
        table->setFocus();QTest::keyClick(table,Qt::Key_Z,Qt::ControlModifier);app.processEvents();
        require(history[quint64(side+1)].current.at(17)==char('a'+side)&&table->model()==model,"linked table undo restores shared history and preserves model");
    }
    auto checkClosed=[&]{
        app.processEvents();
        require(!inspector->comparing()&&b->dataSize()==0&&a->data()==history[1].current,"detached Compared preserves Original");
        require(b->parentWidget()->isHidden()&&split->sizes().at(1)==0&&!compared->isVisible(),"Compared selector hidden in single-ROM mode");
        require(split->widget(2)->isAncestorOf(compared)&&!comparedInfo->isVisible(),"closed picker moves to right without empty metadata");
        require(table->model()&&list->model()->rowCount()==0&&editor.findChild<QTableView*>("addressDifferenceList")->model()->rowCount()==0&&pages->currentIndex()==0&&!page->isVisible(),"linked close restores ordinary map and clears comparison results");
        require(description->text().contains("Original description"),"surviving ROM keeps its own description");
        require(compared->currentData().toULongLong()==0,"Compared selector reset");
    };
    a->setFocus();a->gotoByte(17);app.processEvents();require(table->model(),"linked map present");
    page->click();waitDifferences(status);require(list->model()->rowCount()>0,"linked differences present");
    close->click();checkClosed();require(history.contains(2),"detach keeps main-window document");
    // The same byte can be explicitly inspected again after a close.
    QTest::keyClick(a,Qt::Key_Right);QTest::keyClick(a,Qt::Key_Left);app.processEvents();require(table->model(),"explicit navigation restores linked map");
    require(editor.openComparison()&&compared->isVisible(),"explicit Compare reveals selector");select(compared,2);app.processEvents();require(b->isVisible()&&split->sizes().at(1)>0,"reopen linked Compared pane");checkHeaders();
    // Stop a pending comparison scan as well as a completed one.
    page->click();select(compared,0);checkClosed();
    require(editor.openComparison(),"reopen compare after selector close");select(compared,2);app.processEvents();
    history.remove(2);editor.refreshDocuments();checkClosed();
    require(compared->findData(QVariant::fromValue<qulonglong>(2))<0,"main-window close removes the selection entry");
    editor.close();app.processEvents();
}

static void testUnifiedComparison(QApplication &app,const QTemporaryDir &tmp)
{
    // A ROM can be opened through All files even with a .txt suffix.
    const auto path=tmp.filePath("compare-information.txt");
    {QFile file(path);require(file.open(QIODevice::WriteOnly)&&file.write("abdX",4)==4,"create raw comparison fixture");}
    HexEdit editor(QByteArray("abc"),QString());editor.setAttribute(Qt::WA_DeleteOnClose,false);
    auto *inspector=editor.findChild<RomInspector*>();
    auto *info=editor.findChild<QPlainTextEdit*>("romComparisonInformation");
    auto *tabs=editor.findChild<QTabWidget*>("ecuDifferenceTabs");
    auto *pages=editor.findChild<QStackedWidget*>("romRightPages");
    require(inspector->openSecondFile(path)&&editor.openComparison()&&pages->currentIndex()==1&&tabs->currentIndex()==1,"unified comparison entry");
    tabs->setCurrentWidget(info);app.processEvents();
    require(info->toPlainText().contains("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),"known SHA-256");
    require(info->toPlainText().contains("Raw file-offset differences: 2 bytes"),"unequal lengths include unmatched tail");
    auto *status=editor.findChild<QLabel*>("ecuDifferenceStatus");waitDifferences(status);
    QString error;const auto reportPath=tmp.filePath("compare-information-report.txt");
    require(!inspector->writeDifferenceReport(path,error),"protect open ROM even with TXT suffix");
    require(inspector->writeDifferenceReport(reportPath,error),"export unequal images");
    {QFile file(reportPath);require(file.open(QIODevice::ReadOnly),"read tail report");const auto report=file.readAll();
        require(report.contains("Different byte positions: 2")&&report.contains("0x000003\t--\t0x000003\t--\t58\n"),"unmatched tail byte and absent offset");}
    auto *compared=inspector->view(1);compared->replace(2,'c');app.processEvents();
    require(info->toPlainText().contains("Raw file-offset differences: 1 bytes"),"edited comparison refreshed");
    require(compared->isModified()&&compared->data()==QByteArray("abcX"),"info does not correct or revert ROM");
    {QFile file(path);require(file.open(QIODevice::ReadOnly)&&file.readAll()==QByteArray("abdX"),"info never saves edits");}
    compared->undo();app.processEvents();
    require(info->toPlainText().contains("Raw file-offset differences: 2 bytes"),"undo refreshes information");
    editor.findChild<QPushButton*>("closeRom2")->click();app.processEvents();
    require(info->toPlainText().isEmpty()&&!inspector->comparing(),"no stale information after close");
    {QFile file(path);require(file.open(QIODevice::WriteOnly|QIODevice::Truncate)&&file.write("abc",3)==3,"create identical comparison fixture");}
    require(inspector->openSecondFile(path)&&editor.openComparison(),"reopen comparison");
    tabs->setCurrentWidget(info);app.processEvents();
    require(info->toPlainText().contains("Raw file-offset differences: 0 bytes")&&info->toPlainText().contains("IDENTICAL"),"identical images");
    editor.close();
    HexEdit empty{QByteArray(),QString()};empty.setAttribute(Qt::WA_DeleteOnClose,false);
    require(!empty.openComparison(),"no compared chooser after cancelled Original selection");
    empty.close();
}

static void testChecksumInformation(QApplication &app,const QTemporaryDir &tmp)
{
    using namespace rom_inspector;
    QByteArray first(0x200000,0);
    first.replace(0x2f675,8,QByteArray("TEST1234"));
    first[0x6000]=first[0x6001]=char(0x55);
    first[0x1ffff2]=first[0x1ffff3]=char(0xaa);
    quint32 sum=0;
    for(int p=0x6000;p<first.size();p+=2)sum+=(quint32(quint8(first.at(p)))<<8)|quint8(first.at(p+1));
    const auto balance=quint16(0x5aa5-sum);
    first[first.size()-2]=char(balance>>8);first[first.size()-1]=char(balance&255);
    QByteArray second=first;second[0x10000]=1;
    const auto path=tmp.filePath("checksum-information.bin");
    {QFile output(path);require(output.open(QIODevice::WriteOnly)&&output.write(second)==second.size(),"checksum fixture");}
    HexEdit editor(first,QString());editor.setAttribute(Qt::WA_DeleteOnClose,false);
    editor.setDefinitionLoader([](qint64 size,const Reader &read){
        Definitions d;
        if(size!=0x200000||read(0x2f675,8)!=QByteArray("TEST1234"))return d;
        d.source="EcuFlash";d.id="TEST1234";d.idAddress=0x2f675;d.idBytes=QByteArray("TEST1234");
        d.flashMethod="sub_ecu_hitachi_sh72543r_can";d.xmlFlashMethod="subaruhitachi";d.xmlChecksumModule="subaruhitachi";
        d.xmlMake="Subaru";d.memModel="SH72543R";d.checksumProtocol=d.flashMethod;d.checksumPolicy="prewrite";return d;
    });
    auto *inspector=editor.findChild<RomInspector*>();auto *info=editor.findChild<QPlainTextEdit*>("romComparisonInformation");
    require(inspector->openSecondFile(path)&&editor.openComparison(),"open checksum ROM pair");
    editor.findChild<QTabWidget*>("ecuDifferenceTabs")->setCurrentWidget(info);app.processEvents();
    require(info->toPlainText().contains("XML memmodel: SH72543R")&&info->toPlainText().contains("FastECU checksum protocol: sub_ecu_hitachi_sh72543r_can"),"profile metadata displayed");
    require(info->toPlainText().contains("0x5AA5 (expected 0x5AA5, PASS)")&&info->toPlainText().contains("0x5BA5 (expected 0x5AA5, FAIL)"),"known profile valid and invalid checksum");
    require(inspector->view(0)->data()==first&&inspector->view(1)->data()==second,"inspection does not modify either image");
    inspector->view(1)->replace(0x10000,char(0));app.processEvents();
    require(!info->toPlainText().contains("FAIL")&&info->toPlainText().count("0x5AA5 (expected 0x5AA5, PASS)")==2,"recheck unsaved edit");
    inspector->view(1)->replace(0x2f675,char('X'));app.processEvents();
    require(!info->toPlainText().contains("0x5BA5 (expected 0x5AA5, FAIL)")&&info->toPlainText().count("0x5AA5 (expected 0x5AA5, PASS)")==1,"changed identity cannot retain a PASS result");
    inspector->view(1)->undo();inspector->view(1)->undo();app.processEvents();
    require(info->toPlainText().contains("0x5BA5 (expected 0x5AA5, FAIL)"),"undo restores checksum result");
    {QFile input(path);require(input.open(QIODevice::ReadOnly)&&input.readAll()==second,"inspection never writes source file");}
    editor.close();
}

static void testDifferentAxes(QApplication &app,const QTemporaryDir &tmp)
{
    using namespace rom_inspector;
    QByteArray first(0x4000,0),second(0x6000,0);
    first[0]='A';second[0]='B';first[0x104]=30;first[0x105]=40;second[0x2104]=35;second[0x2105]=42;
    first[0x200]=10;first[0x201]=20;second[0x3100]=11;second[0x3101]=20;
    const auto path=tmp.filePath("different-axes.bin");
    {QFile output(path);require(output.open(QIODevice::WriteOnly)&&output.write(second)==second.size(),"create different-axis ROM");}
    auto *editor=new HexEdit(first,QString());auto *inspector=editor->findChild<RomInspector*>();
    auto *v1=inspector->view(0),*v2=inspector->view(1);
    editor->setDefinitionLoader([](qint64 size,const Reader &read){
        const bool original=read(0,1)==QByteArray("A",1);Definitions d;d.source=original?"EcuFlash":"RomRaider";
        Map m;m.name="Different axis grid";m.category=original?"Test":"Other category";m.type="2D";m.columns=2;m.rows=1;m.definition={{"technical","same"}};
        m.data.declared=true;m.data.storage="uint8";m.data.expression=m.data.inverse="x";m.data.unit="degrees C";m.data.format="%.0f";
        m.data.bytes=*rom_inspector::span(original?0x104:0x2104,1,1,1,2,size);
        m.x=m.data;m.x.bytes=*rom_inspector::span(original?0x200:0x3100,1,1,1,2,size);
        if(!original)for(auto *part:{&m.data,&m.x}){
            part->alternatives.push_back(static_cast<const SeriesScaling &>(*part));
            part->unit="degrees F";part->expression="x*1.8+32";part->inverse="(x-32)/1.8";
        }
        d.maps.append(m);return d;
    });
    require(inspector->openSecondFile(path),"open relocated unequal-axis pair");
    auto *table=editor->findChild<QTableView*>("romMapTable");auto *title=editor->findChild<QLabel*>("romMapTitle");
    auto *apply=editor->findChild<QPushButton*>("applyMapButton");auto *compare=editor->findChild<QPushButton*>("mapMode2");
    auto *status=editor->findChild<QLabel*>("ecuDifferenceStatus");auto *list=editor->findChild<QListView*>("ecuDifferenceList");
    auto *tabs=editor->findChild<QTabWidget*>("ecuDifferenceTabs");auto *raw=editor->findChild<QTableView*>("addressDifferenceList");
    v1->setFocus();v1->gotoByte(0x104);app.processEvents();compare->click();
    require(table->model()&&title->text().contains("Different axes")&&table->model()->index(1,0).data().toString()=="+5","unequal verified axes permit read-only index delta");
    require(table->model()->index(0,0).data().toString().contains(QStringLiteral("10 \u2192 11"))&&apply->isEnabled(),"both axis values shown; whole-map Apply enabled");
    require(!(table->model()->flags(table->model()->index(1,0))&Qt::ItemIsEditable),"index delta is read-only");
    // Selecting one cell cannot lead to a partially transferred grid.
    table->selectionModel()->select(table->model()->index(1,0),QItemSelectionModel::ClearAndSelect);
    auto chooseApply=[&](QMessageBox::StandardButton button){
        QTimer::singleShot(0,editor,[editor,button]{auto *choice=editor->findChild<QMessageBox*>("applyAxesConfirmation");require(choice,"whole-map confirmation");choice->button(button)->click();});
        apply->click();app.processEvents();
    };
    chooseApply(QMessageBox::Cancel);require(v1->data()==first&&v2->data()==second,"cancel whole-map Apply is non-mutating");
    chooseApply(QMessageBox::Ok);
    QByteArray expected=first;expected.replace(0x104,2,second.mid(0x2104,2));expected.replace(0x200,2,second.mid(0x3100,2));
    require(v1->data()==expected&&v2->data()==second&&!apply->isEnabled(),"whole data and relocated axis transferred despite one selected cell");
    v1->undo();app.processEvents();require(v1->data()==first&&v2->data()==second&&apply->isEnabled(),"one Undo restores complete original grid");
    v1->redo();app.processEvents();require(v1->data()==expected&&v2->data()==second,"one Redo restores complete transfer");
    v1->undo();app.processEvents();require(v1->data()==first,"whole-map test cleanup");
    editor->findChild<QPushButton*>("differencesPageButton")->click();waitDifferences(status);
    require(list->model()->rowCount()==2&&raw->model()->rowCount()>0,"data and axis changed separately");
    list->clicked(list->model()->index(0,0));require(v1->cursorPosition()/2==0x104&&v2->cursorPosition()/2==0x2104,"each side jumps to its data offset");
    list->clicked(list->model()->index(1,0));require(v1->cursorPosition()/2==0x104&&v2->cursorPosition()/2==0x2104,"axis difference jumps to each table data start");
    app.processEvents();require(hasColor(v1,QColor(255,220,150))&&hasColor(v2,QColor(255,220,150)),"relocated table differences painted without Go");
    require(v1->verticalScrollBar()->value()==qMin(int(0x104/v1->bytesPerLine()),v1->verticalScrollBar()->maximum())&&
            v2->verticalScrollBar()->value()==qMin(int(0x2104/v2->bytesPerLine()),v2->verticalScrollBar()->maximum()),"ECU Differences positions both table starts at viewport top");
    const int peerScroll=v2->verticalScrollBar()->value();v1->verticalScrollBar()->setValue(v1->verticalScrollBar()->maximum());app.processEvents();require(v2->verticalScrollBar()->value()==peerScroll,"table navigation has independent scrollbars");
    tabs->setCurrentIndex(1);require(v2->cursorPosition()/2==v1->cursorPosition()/2,"address mode restores same-offset navigation");
    tabs->setCurrentIndex(0);list->clicked(list->model()->index(0,0));editor->findChild<QPushButton*>("tablePageButton")->click();
    v2->replace(0x3100,char(10));app.processEvents();require(title->text().contains("Common axes")&&apply->isEnabled(),"making axes equal restores strict Apply eligibility");
    table->clearSelection();editor->activateWindow();v1->setFocus();app.processEvents();
    require(apply->isEnabled(),"cross-format explicit common scaling enables F11");
    QTest::keyClick(v1,Qt::Key_F11);app.processEvents();
    require(v1->dataAt(0x104,2)==v2->dataAt(0x2104,2),"F11 transfers exact bytes with common XML scaling");
    v1->undo();app.processEvents();require(v1->data()==first,"cross-format Apply is one undo operation");
    v2->undo();app.processEvents();require(title->text().contains("Different axes")&&apply->isEnabled(),"undo restores whole-grid Apply");
    QTimer::singleShot(0,editor,[&]{auto *choice=editor->findChild<QMessageBox*>("applyAxesConfirmation");require(choice,"F11 whole-grid confirmation");choice->button(QMessageBox::Ok)->click();});
    QTest::keyClick(v1,Qt::Key_F11);app.processEvents();require(v1->data()==expected&&v2->data()==second,"F11 with unequal axes transfers complete grid");
    v1->undo();app.processEvents();require(v1->data()==first,"F11 undo restores original");
    editor->close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);app.processEvents();
}

// Exercise the real modal resume choice without driving a platform-specific
// window manager or relying on translated button text.
static void chooseSearchResume(HexEdit &editor,const char *button){
    QTimer::singleShot(0,&editor,[&editor,button]{
        auto *choice=editor.findChild<QMessageBox*>("tableSearchResume");require(choice,"resume choice appears");
        if(button){auto *action=choice->findChild<QPushButton*>(button);require(action,"resume action exists");action->click();}
        else choice->button(QMessageBox::Cancel)->click();
    });
}

static void testSingleRomTools(QApplication &app)
{
    QByteArray curve=QByteArray::fromHex("010203040a141e28");
    // Also provide a 16x16 uint16 surface for manual preview and width tests.
    curve.append(QByteArray(0x260-curve.size(),char(0)));
    for(int i=0;i<16;++i){curve[0x20+i*2]=char(0xf0);curve[0x21+i*2]=char(i);curve[0x40+i*2]=char(0xf1);curve[0x41+i*2]=char(i);}
    for(int i=0;i<256;++i){curve[0x60+i*2]=char(0xff);curve[0x61+i*2]=char(0xff-i);}
    HexEdit editor(curve,QString());editor.setAttribute(Qt::WA_DeleteOnClose,false);app.processEvents();
    auto *view=editor.findChild<QHexEdit*>("rom1Hex");
    auto *panel=editor.findChild<QWidget*>("romInspectorPanel");
    auto *data=editor.findChild<QAction*>("showDataInspector");
    auto *table=editor.findChild<QAction*>("showTableInspector");
    auto *search=editor.findChild<QAction*>("findTableCandidates");
    auto *dialog=editor.findChild<QDialog*>("dataInspectorDialog");
    require(view&&panel&&data&&table&&search&&dialog,"single ROM tools exist");
    require(!editor.findChild<QPushButton*>("differencesPageButton")->isVisible()&&!editor.findChild<QPushButton*>("applyMapButton")->isVisible(),"single ROM has no comparison controls");
    require(panel->isVisible()&&!dialog->isVisible(),"ordinary map pane visible, inspector closed");
    table->setChecked(false);app.processEvents();require(!panel->isVisible()&&view->isVisible(),"raw-only view");
    data->setChecked(true);app.processEvents();require(dialog->isVisible()&&dialog->isWindow()&&!dialog->isModal(),"independent modeless Data Inspector");
    view->gotoByte(4);app.processEvents();require(dialog->findChild<QLabel*>("dataInspectorValues")->text().contains("0x4"),"Data Inspector tracks selection");
    dialog->close();app.processEvents();require(!data->isChecked()&&!dialog->isVisible(),"Data Inspector can be closed independently");
    data->setChecked(true);app.processEvents();require(dialog->isVisible(),"Data Inspector reopens");dialog->close();
    table->setChecked(true);app.processEvents();require(panel->isVisible(),"ordinary map pane restored");
    QTimer::singleShot(0,&editor,[&]{
        auto *settings=editor.findChild<QDialog*>("tableCandidateSettings");require(settings,"candidate settings dialog");
        settings->findChild<QComboBox*>("tableCandidateStorage")->setCurrentIndex(0);
        settings->findChild<QSpinBox*>("tableCandidateColumns")->setValue(4);
        settings->findChild<QSpinBox*>("tableCandidateRows")->setValue(1);
        settings->accept();
    });
    search->trigger();app.processEvents();
    auto *results=editor.findChild<QDialog*>("tableCandidateResults");require(results&&results->isVisible()&&!results->isModal(),"modeless candidate results");
    auto *list=results->findChild<QTableWidget*>("tableCandidateList");require(list&&list->rowCount()>0,"found a synthetic curve");
    auto *preview=results->findChild<QTableWidget*>("candidatePreview");
    auto *toggle=results->findChild<QPushButton*>("candidateShowTable");
    auto *previewSplit=results->findChild<QSplitter*>("candidatePreviewSplit");
    auto *forward=results->findChild<QLineEdit*>("candidateDataForward");auto *inverse=results->findChild<QLineEdit*>("candidateDataInverse");
    auto *refresh=results->findChild<QPushButton*>("candidatePreviewButton");auto *xml=results->findChild<QPushButton*>("candidateExportXml");
    require(preview&&toggle&&previewSplit&&forward&&inverse&&refresh&&xml,"candidate preview controls exist");
    require(previewSplit->orientation()==Qt::Horizontal&&previewSplit->widget(1)==preview,"preview is right of candidates and parameters");
    require(preview->isHidden()&&toggle->text()=="Show Table","preview hidden initially");
    list->setCurrentCell(0,2);list->cellClicked(0,2);app.processEvents();
    require(preview->isHidden()&&toggle->isEnabled()&&view->cursorPosition()/2==4&&view->researchAddress()==4,"selected candidate can be opened by button");
    toggle->click();app.processEvents();
    require(preview->isVisible()&&toggle->text()=="Close table"&&preview->rowCount()==1&&preview->columnCount()==4&&xml->isEnabled(),"button opens valid candidate preview");
    const auto *header=preview->horizontalHeader();
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
    const int compact=QFontMetrics(header->font()).horizontalAdvance(QStringLiteral("00000"))+12;
#else
    const int compact=QFontMetrics(header->font()).width(QStringLiteral("00000"))+12;
#endif
    require(header->sectionResizeMode(0)==QHeaderView::Interactive&&header->defaultSectionSize()==compact&&!header->stretchLastSection(),"five-digit default and manual column sizing");
    require(preview->columnWidth(0)==compact&&preview->columnWidth(3)==compact,"new columns have compact widths");
    preview->setColumnWidth(0,compact+37);
    toggle->click();app.processEvents();require(preview->isHidden()&&toggle->text()=="Show Table"&&results->isVisible(),"button closes only preview");
    list->cellClicked(0,2);app.processEvents();require(preview->isHidden(),"single click does not reopen preview");
    list->scrollToItem(list->item(0,2));app.processEvents();
    const QPoint candidateCell=list->visualItemRect(list->item(0,2)).center();
    QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,candidateCell);app.processEvents();
    require(preview->isHidden(),"actual single click does not reopen preview");
    QTest::mouseDClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,candidateCell);app.processEvents();
    require(preview->isVisible()&&toggle->text()=="Close table"&&preview->columnWidth(0)==compact+37,"double click reopens and retains manual width");
    for(int repeat=0;repeat<2;++repeat){view->gotoByte(0);list->cellDoubleClicked(0,2);app.processEvents();require(results->isVisible()&&view->cursorPosition()/2==4&&view->researchAddress()==4,"navigate and mark candidate without closing results");}
    toggle->click();list->setFocus();app.processEvents();QTest::keyClick(list,Qt::Key_Return);app.processEvents();
    require(preview->isVisible()&&toggle->text()=="Close table","Enter opens selected candidate");
    const QByteArray before=view->data();forward->setText("x*2");require(!xml->isEnabled(),"changed formula requires a preview");
    refresh->click();require(!xml->isEnabled()&&preview->rowCount()==1,"incorrect inverse blocks export but not preview");
    inverse->setText("x/2");refresh->click();require(xml->isEnabled()&&view->data()==before&&preview->columnWidth(0)==compact+37,"scaled preview round trips and retains manual widths without ROM edits");
    results->findChild<QSpinBox*>("candidateXCount")->setValue(16);
    results->findChild<QSpinBox*>("candidateYCount")->setValue(16);
    const QString prefixes[]={"candidateData","candidateX","candidateY"};const QString addresses[]={"0x60","0x20","0x40"};
    for(int i=0;i<3;++i){results->findChild<QLineEdit*>(prefixes[i]+"Address")->setText(addresses[i]);results->findChild<QComboBox*>(prefixes[i]+"Storage")->setCurrentIndex(1);}
    forward->setText("x");inverse->setText("x");refresh->click();app.processEvents();
    require(preview->rowCount()==16&&preview->columnCount()==16&&xml->isEnabled(),"16x16 preview round trips");
    require(preview->columnWidth(15)==compact&&preview->columnWidth(0)==compact+37,"new large-table columns are compact, existing manual width retained");
    require(preview->item(0,0)->text()=="65535"&&preview->item(0,0)->toolTip()=="65535"&&preview->horizontalHeaderItem(0)->toolTip()=="61440","five-digit values and axes remain exact");
    forward->setText("x*100000");inverse->setText("x/100000");refresh->click();
    require(preview->item(0,0)->text()=="6553500000"&&preview->item(0,0)->toolTip()=="6553500000"&&preview->columnWidth(15)==compact,"long scaled values are preserved without widening every column");
    require(view->data()==before,"large preview does not edit ROM");
    // Preserve the actual dialog, including pending (not yet applied) edits.
    auto *candidateName=results->findChild<QLineEdit*>("candidateName");candidateName->setText("My research table");
    preview->horizontalScrollBar()->setValue(preview->horizontalScrollBar()->maximum());const int previewScroll=preview->horizontalScrollBar()->value();
    const auto columnWidth=preview->columnWidth(0);const auto lastAddress=view->researchAddress();
    results->close();app.processEvents();require(results->isHidden()&&view->researchAddress()==-1,"closing inspector hides it and clears HEX marker");
    view->gotoByte(0);chooseSearchResume(editor,nullptr);search->trigger();app.processEvents();
    require(results->isHidden()&&view->cursorPosition()/2==0,"cancel resume leaves session and HEX alone");
    chooseSearchResume(editor,"continueTableSearch");search->trigger();app.processEvents();
    require(editor.findChild<QDialog*>("tableCandidateResults")==results&&results->isVisible()&&preview->isVisible()&&list->currentRow()==0,"guided session retains selected candidate and open preview");
    require(candidateName->text()=="My research table"&&forward->text()=="x*100000"&&inverse->text()=="x/100000"&&preview->columnWidth(0)==columnWidth&&preview->horizontalScrollBar()->value()==previewScroll&&preview->item(0,0)->text()=="6553500000","guided session retains fields, scaling, geometry and preview scroll");
    require(view->researchAddress()==lastAddress&&view->cursorPosition()/2==lastAddress,"continue restores last HEX navigation");
    forward->setText("x*2");require(!xml->isEnabled(),"pending formula not yet validated");
    results->close();app.processEvents();chooseSearchResume(editor,"continueTableSearch");search->trigger();app.processEvents();
    require(forward->text()=="x*2"&&!xml->isEnabled()&&preview->rowCount()==0,"pending formula and invalidated preview remain intact");
    auto *format=editor.findChild<QComboBox*>("hexDisplayFormat");auto *endian=editor.findChild<QComboBox*>("hexDisplayEndian");
    require(format&&endian,"display controls available in single-ROM mode");
    for(int mode=1;mode<=3;++mode){format->setCurrentIndex(mode);endian->setCurrentIndex(1);app.processEvents();view->gotoByte(4);
        require(view->displayWidth()==(1<<(mode-1))&&view->displayLittleEndian()&&view->cursorPosition()/2==4,"numeric view preserves physical byte address");
        QTest::keyClick(view,Qt::Key_1);QTest::keyClick(view,Qt::Key_Delete);QTest::keyClick(view,Qt::Key_V,Qt::ControlModifier);app.processEvents();
        require(view->data()==before,"numeric input cannot mutate ROM");}
    format->setCurrentIndex(0);require(view->displayWidth()==0,"restore HEX editing mode");
    view->replace(0,char(9));app.processEvents();view->gotoByte(0);list->cellDoubleClicked(0,2);app.processEvents();
    require(results->isVisible()&&!list->isEnabled()&&view->cursorPosition()/2==0&&preview->isHidden()&&!toggle->isEnabled(),"stale search cannot jump or reopen the preview after ROM change");
    results->close();view->undo();app.processEvents();
    // Undo must not resurrect stale results; a new search is required.
    QTimer::singleShot(0,&editor,[&]{auto *settings=editor.findChild<QDialog*>("tableCandidateSettings");require(settings&&!editor.findChild<QMessageBox*>("tableSearchResume"),"stale session is not offered after undo");settings->reject();});
    search->trigger();app.processEvents();editor.close();
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);require(!editor.findChild<QDialog*>("tableCandidateResults"),"closing HEX Editor clears session");
}

// Exercise the real bulk-export button without a native platform file dialog.
static QDomDocument exportAllCandidates(QDialog *results,const QString &path,const QString &scope=QString())
{
    auto *button=results->findChild<QPushButton*>("candidateExportAllXml");require(button&&button->isEnabled(),"bulk XML export enabled");
    QTimer driver;driver.setInterval(5);bool saved=false;int attempts=0;
    QObject::connect(&driver,&QTimer::timeout,results,[&]{
        require(++attempts<2000,"bulk export file dialog automation timed out");
        for(QWidget *widget:QApplication::topLevelWidgets()){
            if(!widget->isVisible())continue;
            if(auto *choice=qobject_cast<QMessageBox*>(widget)){
                if(choice->windowTitle()=="Export All XML"&&!scope.isEmpty())for(auto *action:choice->buttons())if(action->text()==scope){action->click();return;}
            }
            if(auto *file=qobject_cast<QFileDialog*>(widget)){
                if(file->acceptMode()!=QFileDialog::AcceptSave)continue;
                file->selectFile(path);saved=true;driver.stop();QMetaObject::invokeMethod(file,"accept",Qt::QueuedConnection);return;
            }
        }
    });
    driver.start();button->click();driver.stop();require(saved,"bulk export path selected");
    QFile file(path);require(file.open(QIODevice::ReadOnly),"bulk XML saved");QDomDocument xml;
    require(bool(xml.setContent(file.readAll())),"bulk XML parses");return xml;
}

// Smart search uses noncontiguous pointers, per-row geometry and full-cluster
// pagination, and stores the unclipped range in the user's configuration.
static void testSmartSearch(QApplication &app,const QTemporaryDir &tmp)
{
    const int start=0x10000,axis=0x30000,yaxis=0x31000,data=0x32000;
    QByteArray image(0x60000,char(0xff));
    auto be=[](quint32 value){QByteArray b;for(int shift:{24,16,8,0})b.append(char((value>>shift)&0xff));return b;};
    const auto curve=be(3u<<24)+be(axis)+be(data);
    const auto surface=be(data+0x100)+be(axis)+be(yaxis)+be((4u<<24)|(2u<<16));
    QByteArray directory=curve+surface;
    for(int i=0;i<201;++i){
        const int target=data+0x200+i*0x10;
        directory+=be(3u<<24)+be(axis)+be(target);
        image.replace(target,6,QByteArray::fromHex("000a0014001e"));
    }
    directory+=curve; // identical geometry, another source descriptor
    image.replace(start,directory.size(),directory);
    image.replace(axis,8,QByteArray::fromHex("0001000200030004"));
    image.replace(yaxis,4,QByteArray::fromHex("00050006"));
    image.replace(data,6,QByteArray::fromHex("000a0014001e"));
    image.replace(data+0x100,16,QByteArray::fromHex("00010002000300040005000600070008"));
    HexEdit editor(image,QString());editor.setAttribute(Qt::WA_DeleteOnClose,false);app.processEvents();
    auto *inspector=editor.findChild<RomInspector*>();auto *view=editor.findChild<QHexEdit*>("rom1Hex");
    auto *search=editor.findChild<QAction*>("findTableCandidates");
    const QString configPath=tmp.filePath("smart-search.cfg");
    require(inspector&&view&&search,"smart-search controls");inspector->setTableSearchConfigPath(configPath);
    QTimer::singleShot(0,&editor,[&]{
        auto *settings=editor.findChild<QDialog*>("tableCandidateSettings");require(settings,"smart-search settings dialog");
        auto *mode=settings->findChild<QComboBox*>("tableSearchMode");mode->setCurrentIndex(1);
        auto *from=settings->findChild<QLineEdit*>("descriptorSearchStart");auto *to=settings->findChild<QLineEdit*>("descriptorSearchEnd");auto *floor=settings->findChild<QLineEdit*>("descriptorPointerFloor");
        require(from->isVisible()&&to->isVisible()&&floor->isVisible()&&!settings->findChild<QSpinBox*>("tableCandidateColumns")->isVisible(),"descriptor search replaces fixed geometry settings");
        require(from->text()=="0x10000"&&to->text()=="0x80000"&&floor->text()=="0x10000","SH7254R preset defaults");
        require(settings->findChild<QComboBox*>("descriptorXmlFilter")->currentData().toString()=="hide_defined","default XML filter");
        floor->setText("0x20000");settings->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    search->trigger();app.processEvents();
    auto *results=editor.findChild<QDialog*>("tableCandidateResults");require(results&&results->isVisible(),"smart-search results");
    auto *list=results->findChild<QTableWidget*>("tableCandidateList");auto *preview=results->findChild<QTableWidget*>("candidatePreview");
    auto *toggle=results->findChild<QPushButton*>("candidateShowTable");auto *next=results->findChild<QPushButton*>("tableCandidateNext");
    auto *nx=results->findChild<QSpinBox*>("candidateXCount");auto *ny=results->findChild<QSpinBox*>("candidateYCount");
    require(list&&preview&&toggle&&next&&nx&&ny&&list->rowCount()==200&&list->columnCount()==10&&next->isEnabled(),"smart search has bounded result pages and XML metadata");
    require(list->item(0,8)->text()=="Unknown"&&results->findChild<QLabel*>("tableCandidateStatus")->text().contains("No usable XML"),"no XML does not silently imply verified absence");
    const auto bulk=exportAllCandidates(results,tmp.filePath("bulk-hitachi.xml"));
    const auto root=bulk.documentElement();const auto summary=root.firstChildElement("researchsummary");
    require(root.tagName()=="rom"&&summary.attribute("candidates")=="203"&&summary.attribute("tables")=="203"&&summary.attribute("research_only")=="0","bulk XML includes all 203 unique maps before page two");
    require(list->rowCount()==200&&preview->isHidden()&&view->data()==image,"bulk export preserves current page, preview and ROM");
    require(list->item(0,0)->text()=="0x30000"&&list->item(0,4)->text()=="0x10000 (+1)"&&list->item(0,5)->text()=="LEADING_12"&&list->item(1,5)->text()=="TRAILING_16","layout and addresses");
    require(list->horizontalHeader()->visualIndex(2)==0&&list->item(0,4)->toolTip().contains("Source descriptor records"),"map target first, descriptor provenance retained");
    list->cellClicked(0,4);app.processEvents();
    require(view->cursorPosition()/2==data&&preview->isHidden()&&nx->value()==3&&ny->value()==1,"descriptor metadata click navigates to data target; curve normalized; preview stays closed");
    list->cellDoubleClicked(0,4);app.processEvents();
    require(view->cursorPosition()/2==data&&preview->isVisible()&&preview->rowCount()==1&&preview->columnCount()==3&&preview->item(0,2)->text()=="30","double click opens the referenced curve");
    list->cellClicked(1,2);app.processEvents();
    require(nx->value()==4&&ny->value()==2&&preview->rowCount()==2&&preview->columnCount()==4&&preview->item(1,3)->text()=="8","surface geometry changes with descriptor");
    require(view->data()==image,"smart preview never edits ROM");
    const auto cluster=list->item(199,6)->text();next->click();app.processEvents();
    require(list->rowCount()==3&&!next->isEnabled()&&list->item(0,6)->text()==cluster&&preview->isHidden()&&!toggle->isEnabled(),"cluster spans pages without splitting; new page resets selection");
    list->setCurrentCell(1,4);list->cellDoubleClicked(1,4);app.processEvents();
    const auto descriptor=list->item(1,4)->text();const auto pageStatus=results->findChild<QLabel*>("tableCandidateStatus")->text();
    preview->setColumnWidth(0,90);toggle->click();require(preview->isHidden(),"close table only before session close");
    results->close();app.processEvents();
    chooseSearchResume(editor,"newTableSearch");
    // Schedule rejection when the new settings dialog enters its own loop.
    QTimer cancelNew;cancelNew.setInterval(0);bool newSettingsSeen=false;
    QObject::connect(&cancelNew,&QTimer::timeout,&editor,[&]{if(auto *settings=editor.findChild<QDialog*>("tableCandidateSettings")){newSettingsSeen=true;cancelNew.stop();settings->reject();}});
    cancelNew.start();search->trigger();cancelNew.stop();app.processEvents();require(newSettingsSeen&&results->isHidden(),"cancel new search preserves previous hidden session");
    chooseSearchResume(editor,"continueTableSearch");search->trigger();app.processEvents();
    require(results->isVisible()&&list->rowCount()==3&&!next->isEnabled()&&list->currentRow()==1&&list->item(1,4)->text()==descriptor&&results->findChild<QLabel*>("tableCandidateStatus")->text()==pageStatus,"smart resume preserves second page and selected descriptor");
    require(preview->isHidden()&&preview->columnWidth(0)==90,"smart resume retains hidden table and manual width");
    toggle->click();app.processEvents();require(preview->isVisible()&&preview->columnWidth(0)==90,"restored preview opens with retained width");
    QSettings stored(configPath,QSettings::IniFormat);stored.beginGroup("SmartSearch");
    require(stored.value("scan_end").toString()=="0x80000"&&stored.value("pointer_floor").toString()=="0x20000"&&stored.value("xml_filter").toString()=="hide_defined","unclipped range, floor and XML filter persist");
    QTimer::singleShot(0,&editor,[&]{
        auto *settings=editor.findChild<QDialog*>("tableCandidateSettings");require(settings,"reopened search settings");
        settings->findChild<QComboBox*>("tableSearchMode")->setCurrentIndex(1);
        require(settings->findChild<QLineEdit*>("descriptorPointerFloor")->text()=="0x20000","smart configuration reloads");settings->reject();
    });
    search->trigger();app.processEvents();require(results->isVisible(),"cancel leaves existing results open");
    results->close();app.processEvents();
    // Explicit new search replaces the previous session only after acceptance.
    chooseSearchResume(editor,"newTableSearch");QTimer startNew;startNew.setInterval(0);bool newAccepted=false;
    QObject::connect(&startNew,&QTimer::timeout,&editor,[&]{if(auto *settings=editor.findChild<QDialog*>("tableCandidateSettings")){newAccepted=true;startNew.stop();settings->findChild<QComboBox*>("tableSearchMode")->setCurrentIndex(1);settings->accept();}});
    startNew.start();search->trigger();startNew.stop();app.processEvents();
    auto *replacement=editor.findChild<QDialog*>("tableCandidateResults");require(newAccepted&&replacement&&replacement!=results&&replacement->isVisible()&&replacement->findChild<QTableWidget*>("tableCandidateList")->rowCount()==200,"accepted new search resets the page and replaces prior session");
    replacement->close();app.processEvents();editor.close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    require(!editor.findChild<QDialog*>("tableCandidateResults"),"HEX close removes smart session");
}

// XML matching happens after descriptor discovery; the known table uses
// uint8 data and a separate uint16 axis. Shared axes are not table matches.
static void testSmartXmlSearch(QApplication &app,const QTemporaryDir &tmp)
{
    using namespace rom_inspector;
    QByteArray image(0x60000,char(0xff));
    const int axis=0x30000;
    auto be=[](quint32 value){QByteArray b;for(int shift:{24,16,8,0})b.append(char((value>>shift)&0xff));return b;};
    QByteArray directory;
    for(int address:{0x32000,0x32100,0x32201,0x32300})directory+=be(3u<<24)+be(axis)+be(address);
    image.replace(0x10000,directory.size(),directory);
    image.replace(axis,8,QByteArray::fromHex("0001000200030004"));
    image.replace(0x32000,3,QByteArray::fromHex("09141f"));
    HexEdit editor(image,QString());editor.setAttribute(Qt::WA_DeleteOnClose,false);app.processEvents();
    auto *inspector=editor.findChild<RomInspector*>();auto *view=editor.findChild<QHexEdit*>("rom1Hex");
    auto *search=editor.findChild<QAction*>("findTableCandidates");
    require(inspector&&view&&search,"XML smart-search controls");
    inspector->setTableSearchConfigPath(tmp.filePath("smart-xml-search.cfg"));
    editor.setDefinitionLoader([axis](qint64 size,const Reader &){
        Definitions d;d.source="EcuFlash";
        auto append=[&](const QString &name,int address,int n){
            Map m;m.name=name;m.category="Known category";m.type="2D";m.columns=n;m.rows=1;
            m.data.declared=true;m.data.storage="uint8";m.data.endian="big";m.data.expression="x*2";m.data.inverse="x/2";m.data.unit="test";
            m.data.bytes=*span(address,1,1,1,n,size);m.data.xmlAddress=address;
            m.x=m.data;m.x.storage="uint16";m.x.expression=m.x.inverse="x";m.x.unit="raw";m.x.bytes=*span(axis,2,1,1,n,size);m.x.xmlAddress=axis;
            d.maps.append(m);
        };
        append("Known curve",0x32000,3);append("Partial curve",0x32100,4);append("Overlapping curve",0x32200,4);return d;
    });
    auto run=[&](int filter){
        QTimer::singleShot(0,&editor,[&]{
            auto *settings=editor.findChild<QDialog*>("tableCandidateSettings");require(settings,"XML filter settings");
            settings->findChild<QComboBox*>("tableSearchMode")->setCurrentIndex(1);
            auto *control=settings->findChild<QComboBox*>("descriptorXmlFilter");require(control,"XML filter control");
            control->setCurrentIndex(filter);settings->accept();
        });
        search->trigger();app.processEvents();
        auto *results=editor.findChild<QDialog*>("tableCandidateResults");require(results&&results->isVisible(),"XML results");return results;
    };
    auto *results=run(0);auto *list=results->findChild<QTableWidget*>("tableCandidateList");
    auto *preview=results->findChild<QTableWidget*>("candidatePreview");
    require(list&&preview&&list->rowCount()==4,"all XML statuses");
    require(list->item(0,8)->text()=="Defined"&&list->item(0,9)->text()=="Known curve"&&list->item(1,8)->text()=="Partial match"&&list->item(2,8)->text()=="Overlap"&&list->item(3,8)->text()=="Unknown","exact/partial/overlap/unknown classification");
    list->setCurrentCell(0,2);list->cellDoubleClicked(0,2);app.processEvents();
    require(view->cursorPosition()/2==0x32000&&preview->rowCount()==1&&preview->columnCount()==3,"read referenced known curve");
    require(results->findChild<QLineEdit*>("candidateName")->text()=="Known curve"&&results->findChild<QComboBox*>("candidateDataStorage")->currentText()=="uint8"&&results->findChild<QComboBox*>("candidateXStorage")->currentText()=="uint16"&&results->findChild<QLineEdit*>("candidateDataForward")->text()=="x*2"&&results->findChild<QLineEdit*>("candidateDataUnits")->text()=="test","XML storage/scaling copied independently");
    require(preview->item(0,0)->text()=="18"&&preview->item(0,2)->text()=="62","XML scaling applied to target bytes");
    list->setCurrentCell(3,2);app.processEvents();require(results->findChild<QLineEdit*>("candidateDataForward")->text()=="x"&&results->findChild<QLineEdit*>("candidateDataUnits")->text()=="raw","unknown map does not inherit previous XML scaling");
    auto *filtered=run(1);require(filtered->findChild<QTableWidget*>("tableCandidateList")->rowCount()==3,"hide defined only");
    const auto all=exportAllCandidates(filtered,tmp.filePath("bulk-xml-all.xml"),"All found maps");
    const auto subset=exportAllCandidates(filtered,tmp.filePath("bulk-xml-filtered.xml"),"Current XML filter");
    require(all.documentElement().firstChildElement("researchsummary").attribute("candidates")=="4"&&subset.documentElement().firstChildElement("researchsummary").attribute("candidates")=="3","bulk export filter scope includes or excludes hidden known map");
    require(run(2)->findChild<QTableWidget*>("tableCandidateList")->rowCount()==1,"unknown only");
    results=run(3);require(results->findChild<QTableWidget*>("tableCandidateList")->rowCount()==2,"conflicts only");
    require(view->data()==image,"XML discovery does not modify ROM");
    editor.setDefinitionLoader({});app.processEvents();require(!results->findChild<QTableWidget*>("tableCandidateList")->isEnabled()&&!results->findChild<QPushButton*>("candidateExportAllXml")->isEnabled(),"XML reload invalidates active Smart results and bulk export");
    results->close();editor.close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
}

static void testDensoSearch(QApplication &app,const QTemporaryDir &tmp)
{
    const int axis=0x21000,data=0x22000;
    QByteArray image(0x30000,char(0xff));
    auto be=[](quint32 value){QByteArray b;for(int shift:{24,16,8,0})b.append(char((value>>shift)&0xff));return b;};
    const QByteArray directory=be(0x00030400)+be(axis)+be(data)+be(0x3f000000)+be(0xc0000000)+be(0x00030000)+be(axis)+be(data+0x100);
    image.replace(0x10000,directory.size(),directory);
    image.replace(axis,12,be(0x3f800000)+be(0x40000000)+be(0x40400000));image.replace(data,3,QByteArray::fromHex("06080a"));
    image.replace(data+0x100,12,be(0x3f800000)+be(0x40000000)+be(0x40400000));
    HexEdit editor(image,QString());editor.setAttribute(Qt::WA_DeleteOnClose,false);app.processEvents();
    auto *inspector=editor.findChild<RomInspector*>();auto *view=editor.findChild<QHexEdit*>("rom1Hex");auto *search=editor.findChild<QAction*>("findTableCandidates");
    require(inspector&&view&&search,"Denso controls");const auto config=tmp.filePath("denso-search.cfg");inspector->setTableSearchConfigPath(config);
    QTimer::singleShot(0,&editor,[&]{auto *settings=editor.findChild<QDialog*>("tableCandidateSettings");require(settings,"Denso settings");
        auto *mode=settings->findChild<QComboBox*>("tableSearchMode");mode->setCurrentIndex(2);
        require(settings->findChild<QLineEdit*>("descriptorSearchStart")->text()=="0x0"&&settings->findChild<QLineEdit*>("descriptorSearchEnd")->text()=="0x800000","Denso full-image preset independent of Hitachi");settings->accept();});
    search->trigger();app.processEvents();auto *results=editor.findChild<QDialog*>("tableCandidateResults");require(results,"Denso results");
    auto *list=results->findChild<QTableWidget*>("tableCandidateList");require(list&&list->rowCount()==2&&list->item(0,5)->text()=="DENSO_CURVE","typed descriptor discovery");
    list->setCurrentCell(0,2);list->cellDoubleClicked(0,2);app.processEvents();
    auto *preview=results->findChild<QTableWidget*>("candidatePreview");
    require(results->findChild<QComboBox*>("candidateDataStorage")->currentText()=="uint8"&&results->findChild<QComboBox*>("candidateXStorage")->currentText()=="float"&&preview->rowCount()==1&&preview->item(0,0)->text()=="1"&&preview->item(0,2)->text()=="3","typed Denso preview applies multiplier and offset");
    const auto bulk=exportAllCandidates(results,tmp.filePath("bulk-denso.xml"));require(bulk.documentElement().firstChildElement("researchsummary").attribute("tables")=="2","Denso bulk export");
    QSettings stored(config,QSettings::IniFormat);require(stored.value("DensoSearch/scan_end").toString()=="0x800000"&&!stored.contains("SmartSearch/scan_end"),"Denso bounds stored separately");
    require(view->data()==image,"Denso preview and export do not edit ROM");results->close();editor.close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
}

// Modeless ROM structure: repeated Start/End navigation, exact offset and
// top row, stale results after editing, and no loss of the original editor.
static void testRomStructure(QApplication &app)
{
    HexEdit editor(QByteArray(0x10000,0),QString());editor.setAttribute(Qt::WA_DeleteOnClose,false);app.processEvents();
    auto *view=editor.findChild<QHexEdit*>("rom1Hex");
    auto *action=editor.findChild<QAction*>("showRomStructure");
    require(view&&action,"ROM Structure available");
    QTimer::singleShot(0,&editor,[&]{
        auto *input=editor.findChild<QInputDialog*>();require(input,"ROM Structure block-size dialog");
        auto *combo=input->findChild<QComboBox*>();require(combo,"ROM Structure block-size selector");combo->setCurrentIndex(0);input->accept();
    });
    action->trigger();app.processEvents();
    auto *dialog=editor.findChild<QDialog*>("romStructureResults");
    auto *list=dialog?dialog->findChild<QTableWidget*>("romStructureList"):nullptr;
    require(dialog&&list&&dialog->isVisible()&&!dialog->isModal()&&list->rowCount()==16,"modeless structure table");
    for(int row:{2,7,3,15})for(int column:{0,1}){
        list->cellClicked(row,column);app.processEvents();
        const qint64 address=qint64(row)*4096+(column?4095:0);
        require(view->cursorPosition()/2==address&&dialog->isVisible(),"structure address click does not close window");
        require(view->verticalScrollBar()->value()==qMin(int(address/view->bytesPerLine()),view->verticalScrollBar()->maximum()),"structure address at top unless EOF");
    }
    view->replace(123,char(1));app.processEvents();const auto cursor=view->cursorPosition();
    list->cellClicked(1,0);app.processEvents();require(dialog->isVisible()&&!list->isEnabled()&&view->cursorPosition()==cursor,"stale structure cannot navigate");
    dialog->close();view->undo();app.processEvents();editor.close();
}

static void testModifiedMapTree()
{
    FileActions::EcuCalDefStructure cal{};
    cal.FullRomData=QByteArray(256,0);cal.FullRomData.replace(0,2,"ID");
    cal.definitionIdentityAddress=0;cal.definitionIdentityBytes="ID";
    cal.documentHistory.initialize(cal.FullRomData);
    cal.NameList=QStringList{QStringLiteral("A"),QStringLiteral("B"),QStringLiteral("C")};
    for(int i=0;i<3;++i){
        definition_resolver::Table map;map.name=cal.NameList.at(i).toStdString();
        map.data.layout=i==0?rom_inspector::Span(32,2,1,3):i==1?rom_inspector::Span(34,1,1,1):rom_inspector::Span(80,1,1,1);
        if(i<2)map.x.layout=rom_inspector::Span(60,1,1,2);
        cal.inspectorTables.push_back(map);
    }
    QTreeWidget tree;tree.setColumnCount(2);
    auto *group=new QTreeWidgetItem(&tree,QStringList{"Group"});auto *other=new QTreeWidgetItem(&tree,QStringList{"Other"});
    auto *a=new QTreeWidgetItem(group,QStringList{"A","0"});auto *b=new QTreeWidgetItem(group,QStringList{"B","1"});auto *c=new QTreeWidgetItem(other,QStringList{"C","2"});
    group->setExpanded(true);a->setCheckState(0,Qt::Checked);tree.setCurrentItem(a);
    auto check=[&](bool da,bool db,bool dc){
        CalibrationTreeWidget::refreshModifiedMaps(&tree,&cal);
        require(a->font(0).bold()==da&&b->font(0).bold()==db&&c->font(0).bold()==dc,"exact dirty map flags");
        require(group->font(0).bold()==(da||db)&&other->font(0).bold()==dc,"folder flags follow modified maps");
        require(group->isExpanded()&&a->checkState(0)==Qt::Checked&&tree.currentItem()==a,"dirty flags preserve expansion and selection");
    };
    auto edit=[&](int pos,char value){cal.FullRomData[pos]=value;cal.documentHistory.record(cal.FullRomData);};
    check(false,false,false);edit(33,1);check(false,false,false); // strided gap
    edit(34,2);check(true,true,false); // overlapping data
    edit(60,3);check(true,true,false); // shared X axis
    edit(80,4);check(true,true,true);
    require(cal.documentHistory.undo(),"undo map");cal.FullRomData=cal.documentHistory.current;check(true,true,false);
    require(cal.documentHistory.redo(),"redo map");cal.FullRomData=cal.documentHistory.current;check(true,true,true);
    cal.documentHistory.markSaved();check(false,false,false);
    require(cal.documentHistory.undo(),"undo after save");cal.FullRomData=cal.documentHistory.current;check(false,false,true);
    require(cal.documentHistory.redo(),"redo to saved state");cal.FullRomData=cal.documentHistory.current;check(false,false,false);
}

static void testLinkedApplyVisibility(QApplication &app)
{
    QMap<quint64,RomDocumentHistory> history;
    constexpr int firstOffset=0x4100,peerOffset=0x8800;
    QByteArray first(0x10000,0),second(first);
    first.replace(firstOffset,2,QByteArray::fromHex("1234"));second.replace(peerOffset,2,QByteArray::fromHex("1256"));
    history[1].initialize(first);history[2].initialize(second);
    int publishes=0;bool reject=false;
    RomDocumentBridge bridge;
    bridge.list=[&]{return QVector<RomDocumentEntry>{{1,"first.bin","first.bin",history[1].modified()},{2,"second.bin","second.bin",history[2].modified()}};};
    bridge.state=[&](quint64 id){RomDocumentState state;if(history.contains(id)){const auto &doc=history[id];state.id=id;state.revision=doc.revision;state.definitionRevision=1;state.path=QString::number(id)+".bin";state.bytes=doc.current;state.saved=doc.saved;state.modified=doc.modified();}return state;};
    bridge.definition=[&](quint64 id){rom_inspector::Definitions d;rom_inspector::Map m;d.source="EcuFlash";d.id="TEST";m.name="Apply map";m.type="1D";m.rows=m.columns=1;m.data.declared=true;m.data.bytes=*rom_inspector::span(id==1?firstOffset:peerOffset,2,1,1,1,first.size());m.data.storage="uint16";m.data.endian="big";m.data.expression=m.data.inverse="x";m.definition={{"technical","same"}};d.maps.append(m);return d;};
    bridge.edit=[&](quint64 id,const QByteArray &bytes){++publishes;if(reject)return false;history[id].record(bytes);return true;};
    bridge.history=[&](quint64 id,bool redo)->qint64{auto &doc=history[id];return (redo?doc.redo():doc.undo())?doc.changedFirst:-1;};
    HexEdit editor{QByteArray(),QString()};editor.setAttribute(Qt::WA_DeleteOnClose,false);editor.setDocuments(bridge,1);app.processEvents();
    auto *a=editor.findChild<QHexEdit*>("rom1Hex"),*b=editor.findChild<QHexEdit*>("rom2Hex");
    auto *combo=editor.findChild<QComboBox*>("comparedDocument");auto *apply=editor.findChild<QPushButton*>("applyMapButton");
    auto *table=editor.findChild<QTableView*>("romMapTable");require(a&&b&&combo&&apply&&table,"linked Apply widgets");
    require(editor.openComparison(),"open Compare selector");const int index=combo->findData(QVariant::fromValue<qulonglong>(2));require(index>=0,"peer selectable");
    combo->setCurrentIndex(index);require(QMetaObject::invokeMethod(combo,"activated",Qt::DirectConnection,Q_ARG(int,index)),"activate peer");
    editor.findChild<QPushButton*>("tablePageButton")->click();app.processEvents();
    const QColor dirtyColor(3,197,143);a->setHighlighting(true);a->setHighlightingColor(dirtyColor);
    auto selectMap=[&]{
        b->setFocus();b->gotoByte(peerOffset-1);b->gotoByte(peerOffset);app.processEvents();
        auto *mode=editor.findChild<QPushButton*>("mapMode2");if(mode->isEnabled())mode->click();
        require(table->model(),"relocated map visible");table->selectionModel()->clearSelection();a->verticalScrollBar()->setValue(0);app.processEvents();
        require(apply->isEnabled()&&a->verticalScrollBar()->value()==0,"Original initially scrolled away from changed map");
    };
    selectMap();reject=true;apply->click();app.processEvents();app.processEvents();
    require(history[1].current==first&&a->data()==first&&b->data()==second&&publishes==1,"rejected Apply rolls back local HEX and preserves both documents");
    reject=false;
    for(int attempt=0;attempt<2;++attempt){
        selectMap();const int before=publishes;apply->click();app.processEvents();
        require(publishes==before+1&&a->data()==history[1].current&&a->dataAt(firstOffset,2)==QByteArray::fromHex("1256")&&b->data()==second,"Apply publishes once, exact new bytes visible in Original");
        require(a->cursorPosition()/2==firstOffset+1&&b->cursorPosition()/2==peerOffset+1,"Apply follows first differing stored byte, including relocated peer");
        require(a->verticalScrollBar()->value()==qMin((firstOffset+1)/a->bytesPerLine(),a->verticalScrollBar()->maximum()),"Original changed row at top");
        require(!apply->isEnabled()&&hasColor(a,dirtyColor),"equal applied values disable Apply and retain local dirty highlight");
        a->undo();app.processEvents();require(a->data()==first&&!history[1].modified(),"one Undo reverts Apply");
    }
    editor.close();app.processEvents();
}

static void testWindowGeometry(QApplication &app)
{
    QSettings settings;settings.remove("HexEditor/geometry");
    QWidget parent;parent.show();
    auto open=[&](){auto *e=new HexEdit(QByteArray(4096,0),QString(),&parent);app.processEvents();return e;};
    auto close=[&](HexEdit *e){e->close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);app.processEvents();};
    auto *e=open();e->resize(900,600);const auto area=e->windowHandle()->screen()->availableGeometry();e->move(area.topLeft());app.processEvents();
    const auto normal=e->size();const auto position=e->pos();
    require(e->windowHandle()->screen()->availableGeometry().contains(e->frameGeometry()),"normal editor fits available work area");e->findChild<RomInspector*>()->fitPanels();app.processEvents();
    require(e->size()==normal,"fitPanels must not resize the window");
    close(e);settings.sync();require(settings.status()==QSettings::NoError&&!settings.value("HexEditor/geometry").toByteArray().isEmpty(),"saved window geometry exists in persistent settings");
    e=open();require(e->size()==normal&&e->pos()==position,"normal window size and position restored");
    e->showMaximized();app.processEvents();require(e->isMaximized(),"test maximized window");close(e);
    e=open();require(e->isMaximized(),"maximized window restored");e->showNormal();app.processEvents();e->resize(820,550);app.processEvents();
    const auto resized=e->size();e->saveWindowGeometry();close(e);
    e=open();require(!e->isMaximized()&&e->size()==resized,"new normal size overrides old maximized state");close(e);
    settings.remove("HexEditor/geometry");
}

int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QCoreApplication::setOrganizationName("FastECU-test");
    QCoreApplication::setApplicationName("HexEditor");
    QTemporaryDir tmp;
    require(tmp.isValid(), "temporary directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());

    // The real top-level editor must also open without a loaded calibration.
    auto *empty = new HexEdit(QByteArray(), QString());
    app.processEvents();
    auto *view = empty->findChild<QHexEdit *>();
    require(empty->isVisible() && view && view->data().isEmpty(), "open empty editor");
    auto *openSecond=empty->findChild<QPushButton*>("openRom2");
    require(openSecond&&!openSecond->isEnabled(),"cannot open ROM 2 before ROM 1");
    require(view->bytesPerLine()==16&&view->addressArea(),"default HEX columns and address area");
    require(view->font().pointSize()==10,"default HEX font size");
    require(empty->findChild<QTableView*>("romMapTable")->font().pointSize()==9,"default table font size");
    QSettings().setValue("HexFontColor",QColor(10,100,200));
    auto *options=empty->findChild<OptionsDialog*>();options->show();options->accept();
    require(view->hexFontColor()==QColor(10,100,200),"explicit HEX color overrides theme");
    options->show();options->findChild<QPushButton*>("resetThemeColors")->click();
    require(view->hexFontColor()==QApplication::palette().color(QPalette::Text),"reset previews theme color");
    options->reject();
    require(view->hexFontColor()==QColor(10,100,200)&&QSettings().contains("HexFontColor"),"cancel restores custom color");
    options->show();options->findChild<QPushButton*>("resetThemeColors")->click();options->accept();
    require(!QSettings().contains("HexFontColor"),"reset clears persisted override");
    require(view->hexFontColor()==QApplication::palette().color(QPalette::Text),"return to system palette");
    require(CalibrationMaps::formatValue(1.23456,"%0.3f")=="1.235","EcuFlash printf format");
    require(CalibrationMaps::formatValue(1.23456,"0.000")=="1.235","RomRaider format");
    require(CalibrationMaps::rangeColor(0,"0","10")==QColor::fromHsvF(0,0.85,0.85),"default red minimum");
    require(CalibrationMaps::rangeColor(10,"0","10")==QColor::fromHsvF(210.0/360.0,0.85,0.85),"default blue maximum");
    require(CalibrationMaps::rangeColor(1,"2","2")==QColor::fromHsvF(0,0.85,0.85),"default flat map retains legacy red");
    require(!CalibrationMaps::rangeColor(1,"3","2").isValid(),"reversed bounds no gradient");
    appearance::setTablePalette("clouds");
    require(CalibrationMaps::rangeColor(0,"0","10")==QColor(86,185,255)&&CalibrationMaps::rangeColor(10,"0","10")==QColor(255,255,255),"Clouds gradient endpoints");
    require(!CalibrationMaps::rangeColor(1,"2","2").isValid(),"Clouds flat map has no gradient");
    appearance::setTablePalette("default");
    empty->close();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    for (int size : {0, 1, 0x180000, 0x280000, 0x800000, 0x1000000, 0x4000000}) {
        QByteArray image(size, char(0x5a));
        if (size) image[size - 1] = char(0xa5);
        CountingBuffer source;
        source.setData(image);
        QHexEdit widget;
        widget.resize(900, 600);
        require(widget.setData(source), "load buffer");
        widget.show();
        app.processEvents();
        require(!widget.grab().isNull(), "initial paint");
        require(source.maxRead < 0x10000, "paint must not read entire ROM");
        widget.verticalScrollBar()->setValue(widget.verticalScrollBar()->maximum());
        app.processEvents();
        require(!widget.grab().isNull(), "last page paint");
        if (size) require(widget.dataAt(size - 1, 1) == image.right(1), "last byte");
        widget.resize(1, 1);
        widget.setBytesPerLine(0);
        require(widget.bytesPerLine() == 1, "invalid column count clamped");
        app.processEvents();
        widget.resize(900, 600);
        widget.setBytesPerLine(16);
        widget.setData(QByteArray("abc", 3));
        app.processEvents();
        require(widget.data() == QByteArray("abc", 3), "reload after scrolling");
        require(widget.verticalScrollBar()->value() == 0, "scroll reset");
        widget.close();
    }

    const QString path = tmp.filePath("sample.bin");
    const QByteArray image(0x800000, char(0x33));
    {
        QFile output(path);
        require(output.open(QIODevice::WriteOnly), "create BIN");
        require(output.write(image) == image.size(), "write test BIN");
    }
    // Standalone file backing, atomic save, and rebasing after an insert.
    auto *editor = new HexEdit(QByteArray(), QString());
    editor->loadFile(path);
    app.processEvents();
    auto *fileView = editor->findChild<QHexEdit *>();
    require(fileView && fileView->dataAt(0, 1) == image.left(1), "open file-backed BIN");
    fileView->insert(0x1000, char(0x91));
    QByteArray expected = image;
    expected.insert(0x1000, char(0x91));
    for (int attempt = 0; attempt < 2; ++attempt) {
        bool saved = false;
        require(QMetaObject::invokeMethod(editor, "save", Qt::DirectConnection, Q_RETURN_ARG(bool, saved)) && saved,
                "save file-backed BIN");
        QFile input(path);
        require(input.open(QIODevice::ReadOnly) && input.readAll() == expected, "exact BIN after save");
    }
    editor->close();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    testComparison(app,tmp);
    testDifferentAxes(app,tmp);
    testWindowGeometry(app);
    testSingleRomTools(app);
    testSmartSearch(app,tmp);
    testSmartXmlSearch(app,tmp);
    testDensoSearch(app,tmp);
    testRomStructure(app);
    testModifiedMapTree();
    testLinkedApplyVisibility(app);
    testSameOffsetDifferences(app,tmp);
    testKeyboardTransfers(app,tmp);
    testLinkedWorkspace(app);
    testUnifiedComparison(app,tmp);
    testChecksumInformation(app,tmp);
    testBitwiseSwitch(app,tmp);
    testWrx02Logical(app,tmp);
    qInfo("PASS: actual Qt editor, 0-64 MiB images, painting, scrolling, reload, exact file save, strict XML, comparison, live Options and keyboard transfers");
}
