#!/usr/bin/env python3
"""Terminal protocol and actual exchange method with deterministic clock/transport doubles.
No Qt UI, Windows driver or physical ECU is exercised.
"""
from pathlib import Path
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
terminal = (root/'dataterminal.cpp').read_text()
# Standalone deterministic Qt byte/string and clock doubles.
parts = {'common': '\n#include <algorithm>\n#include <cassert>\n#include <cstdint>\n#include <deque>\n#include <iostream>\n#include <string>\n#include <utility>\n#include <vector>\n#define emit\nusing qint64 = long long;\ntemplate<class T> T qMin(T a,T b) {return std::min(a,b);}\nstatic qint64 now_ms=0;\nstruct QElapsedTimer {\n    qint64 started=0;\n    void start(){started=now_ms;}\n    qint64 elapsed() const {return now_ms-started;}\n};\nstruct QByteArray {\n    std::string bytes;\n    QByteArray()=default;\n    explicit QByteArray(std::string b):bytes(std::move(b)){}\n    QByteArray(const char *b,int n):bytes(b,n){}\n    static QByteArray fromHex(const std::string &s) {\n        std::string b;\n        for(size_t i=0;i<s.size();i+=2)b.push_back(char(std::stoul(s.substr(i,2),nullptr,16)));\n        return QByteArray(b);\n    }\n    static QByteArray fromHex(const QByteArray &s){return fromHex(s.bytes);}\n    static QByteArray fromStdString(const std::string &s){return QByteArray(s);}\n    std::string toStdString() const{return bytes;}\n    QByteArray toHex(char sep=0) const{\n        std::string hex;\n        for(unsigned char b:bytes){if(sep&&!hex.empty())hex+=sep;hex+="0123456789abcdef"[b>>4];hex+="0123456789abcdef"[b&15];}\n        return QByteArray(hex);\n    }\n    QByteArray left(int n) const{return QByteArray(bytes.substr(0,n));}\n    QByteArray toUpper() const {std::string b=bytes;for(char &c:b)if(c>=\'a\'&&c<=\'z\')c=char(c-\'a\'+\'A\');return QByteArray(b);}\n    void clear(){bytes.clear();}\n    void append(uint8_t b){bytes.push_back(char(b));}\n    bool isEmpty() const{return bytes.empty();}\n    int size() const{return int(bytes.size());}\n    char at(int i) const{return bytes.at(i);}\n    QByteArray mid(int off,int len=-1) const{return QByteArray(bytes.substr(off,len<0?std::string::npos:static_cast<size_t>(len)));}\n    bool startsWith(const QByteArray &p)const{return bytes.rfind(p.bytes,0)==0;}\n    QByteArray operator+(const QByteArray &b)const{return QByteArray(bytes+b.bytes);}\n};\n', 'client_types': '\nusing quint8 = uint8_t;\nstruct QString : std::string {\n    using std::string::string;\n    QString(const std::string &s):std::string(s){}\n    QString()=default;\n    static QString fromLatin1(const QByteArray &b){return b.bytes;}\n    static QString fromStdString(const std::string &s){return s;}\n    static QString number(long n){return std::to_string(n);}\n    std::string toUpper() const {\n        std::string result=*this;\n        for(char &c:result)if(c>=\'a\'&&c<=\'z\')c=char(c-\'a\'+\'A\');\n        return result;\n    }\n    QString arg(int n) const {\n        auto result=*this;auto i=result.find("%1");assert(i!=npos);\n        result.replace(i,2,std::to_string(n));return result;\n    }\n};\n#define QStringLiteral(s) QString(s)\n'}
header = '\n#include "' + str(root/'serial_port/terminal_protocol.h') + '"\n'

def extract(signature):
    pos = terminal.index(signature)
    return terminal[pos:terminal.index('\n}\n', pos) + 3]

stub = r'''
using namespace terminal_protocol;
struct QEventLoop {enum {AllEvents};};
struct QCoreApplication {static void processEvents(int,int) {}};
struct QThread {static void msleep(unsigned long ms){now_ms+=ms;}};
struct FileActions {
    static QString parse_nrc_message(const QByteArray &b){return QString("NRC ")+b.toHex().bytes;}
};
struct QMessageBox {
    static int warnings;
    static void warning(void*,const QString&,const QString&){++warnings;}
};
int QMessageBox::warnings=0;
struct Checkbox {bool enabled=true;bool isChecked()const{return enabled;}};
struct UI {Checkbox box;Checkbox *correlate=&box;};
struct SerialPort {
    bool open=true,sendOk=true;
    std::vector<std::string> sent;
    bool is_serial_port_open()const{return open;}
    bool write_serial_frame_checked(const QByteArray &frame){sent.push_back(frame.bytes);return sendOk;}
};
struct DataTerminal {
    SerialPort transport;SerialPort *serial=&transport;
    UI view;UI *ui=&view;
    Mode mode=Mode::Iso15765;
    uint32_t tester=0x7e0,target=0x7e8;
    bool previousIncomplete=false,cancelled=false;
    qint64 cancelAt=-1,failAt=-1;
    std::deque<std::pair<qint64,QByteArray>> events;
    std::vector<std::pair<char,std::string>> logs;
    int reads=0;
    QString tr(const char *s){return QString(s);}
    void appendLog(const QString &s,char level='I'){logs.emplace_back(level,s);}
    bool readFrame(int timeout,QByteArray &received){
        ++reads;auto until=now_ms+timeout;
        if(!events.empty())until=std::min(until,events.front().first);
        if(cancelAt>=0&&cancelAt<=until){now_ms=cancelAt;cancelled=true;return true;}
        if(failAt>=0&&failAt<=until){now_ms=failAt;return false;}
        now_ms=until;
        if(!events.empty()&&events.front().first<=now_ms){received=events.front().second;events.pop_front();}
        return true;
    }
    bool exchange(const QByteArray &bytes);
    void event(qint64 time,const std::string &hex){events.emplace_back(time,QByteArray::fromHex(hex));}
    bool send(const std::string &hex){return exchange(QByteArray::fromHex(hex));}
    int count(const std::string &s)const{return std::count_if(logs.begin(),logs.end(),[&](const auto &l){return l.second.find(s)!=std::string::npos;});}
};
'''
cases = r'''
int main(){
    int count=0;
    auto test=[&](const char *name,auto f){now_ms=0;QMessageBox::warnings=0;DataTerminal t;f(t);++count;std::cout<<name<<" PASS\n";};
    auto b=[](const std::string &h){return QByteArray::fromHex(h).bytes;};
    test("all byte values and arbitrary manual services",[&](auto &){std::string out;for(int i=0;i<256;++i){auto s=std::string(1,char(i));assert(parseHex(hex(s),4095,out)&&out==s);}assert(parseHex("ab CD\t01\n23",4,out)&&out==b("abcd0123"));});
    test("HEX syntax and length only",[&](auto &){std::string out;for(const auto *s:{""," ","A","0x12","GG","12 3x"})assert(!parseHex(s,8,out)&&out.empty());assert(parseHex("0011223344556677",8,out));assert(!parseHex("001122334455667788",8,out));assert(parseHex(std::string(8190,'0'),4095,out)&&out.size()==4095);assert(!parseHex(std::string(8192,'0'),4095,out));});
    test("arbitrary service sends exact bytes",[&](auto &t){t.event(70,"000007e8c11234");assert(t.send("811234"));assert(t.transport.sent==std::vector<std::string>{b("000007e0811234")});});
    test("variable length SecurityAccess response warning, no format restriction",[&](auto &t){for(int n:{0,1,2,4,8,16,32}){auto req="2702"+std::string(2*n,'0');t.event(now_ms+100,"000007e87f2735");assert(!t.send(req));assert(t.transport.sent.back()==b("000007e0"+req));}assert(t.transport.sent.size()==7&&QMessageBox::warnings==7);assert(t.count("SecurityAccess 27 02 rejected")==7);});
    test("negative other subfunction does not warn",[&](auto &t){t.event(80,"000007e87f2731");assert(!t.send("2701"));assert(QMessageBox::warnings==0);});
    test("successful SecurityAccess with arbitrary response length",[&](auto &t){t.event(80,"000007e86702000102030405060708");assert(t.send("27020000"));assert(QMessageBox::warnings==0&&t.transport.sent.size()==1);});
    test("Pending then success is not rejection",[&](auto &t){t.event(80,"000007e87f2778");t.event(9900,"000007e86702");assert(t.send("2702000000"));assert(t.count("Response Pending (NRC 0x78)")==1&&QMessageBox::warnings==0&&now_ms==9900);});
    test("Pending then refusal warns once",[&](auto &t){t.event(80,"000007e87f2778");t.event(9900,"000007e87f2736");assert(!t.send("2702000000"));assert(QMessageBox::warnings==1&&t.transport.sent.size()==1);});
    test("any service renews ten seconds",[&](auto &t){t.event(80,"000007e87f2278");t.event(10000,"000007e87f2278");t.event(19000,"000007e862f190");assert(t.send("22f190"));assert(now_ms==19000&&t.count("Response Pending (NRC 0x78)")==2&&t.transport.sent.size()==1);});
    test("pending timeout ten seconds",[&](auto &t){t.event(80,"000007e87f0978");assert(!t.send("0906"));assert(now_ms>=10080&&now_ms<=10081&&t.count("Response Pending timeout")==1&&t.transport.sent.size()==1);});
    test("wrong service, ID and malformed NRC do not renew",[&](auto &t){t.event(80,"000007e87f0978");t.event(9000,"000007e87f2278");t.event(9300,"000007e97f0978");t.event(9700,"000007e87f097800");assert(!t.send("0906"));assert(now_ms>=10080&&now_ms<=10081&&t.count("Response Pending (NRC 0x78)")==1);});
    test("initial timeout ten seconds",[&](auto &t){assert(!t.send("090a"));assert(now_ms>=10000&&now_ms<=10001&&t.transport.sent.size()==1&&t.count("No matching response within 10 seconds")==1);});
    test("late initial positive response before ten seconds",[&](auto &t){t.event(9900,"000007e849060101020304");assert(t.send("0906"));assert(now_ms==9900&&t.transport.sent.size()==1);});
    test("initial positive response after deadline is not accepted",[&](auto &t){t.event(10001,"000007e849060101020304");assert(!t.send("0906"));assert(now_ms>=10000&&now_ms<=10001&&t.events.size()==1&&t.transport.sent.size()==1&&t.count("No matching response within 10 seconds")==1);});
    test("late initial Pending starts full ten-second interval",[&](auto &t){t.event(9900,"000007e87f0978");t.event(19800,"000007e849060101020304");assert(t.send("0906"));assert(now_ms==19800&&t.transport.sent.size()==1&&t.count("Response Pending (NRC 0x78)")==1);});
    test("no warning on ambiguous send failure",[&](auto &t){t.transport.sendOk=false;assert(!t.send("2702000000"));assert(t.reads==0&&t.transport.sent.size()==1&&QMessageBox::warnings==0&&t.count("delivery not confirmed")==1);});
    test("no warning on transport failure",[&](auto &t){t.failAt=100;assert(!t.send("270200"));assert(QMessageBox::warnings==0&&t.transport.sent.size()==1&&t.count("Transport receive failed")==1);});
    test("cancelled pending no retry",[&](auto &t){t.event(80,"000007e87f0978");t.cancelAt=1000;assert(!t.send("0906"));assert(t.cancelled&&t.transport.sent.size()==1&&t.count("Request cancelled")==1);});
    test("known response decoded in same full log line",[&](auto &t){t.event(80,"000007e8414233f0");assert(t.send("0142"));assert(t.count("Response received: 00 00 07 E8 41 42 33 F0 | ECU voltage: 13.296 V")==1);t.event(now_ms+80,"000007e8490201"+hex(std::string(17,'X')));assert(t.send("0902"));assert(t.count("| VIN: [XXXXXXXXXXXXXXXXX]")==1);});
    test("extended CAN identifiers, actual full log",[&](auto &t){t.tester=0x18da10f1;t.target=0x18daf110;t.event(80,"18daf11049060101020304");assert(t.send("0906"));assert(t.transport.sent==std::vector<std::string>{b("18da10f10906")});assert(t.count("18 DA F1 10 49 06 01 01 02 03 04 | CVN: 01020304")==1);});
    test("unmatched PID not accepted",[&](auto &t){t.event(80,"000007e8490401");t.event(90,"000007e849060101020304");assert(t.send("0906"));assert(now_ms==90&&t.count("Response received:")==2);});
    test("raw response opt-out for nonstandard protocols",[&](auto &t){t.view.box.enabled=false;t.event(80,"000007e8123456");assert(t.send("81"));assert(t.count("Raw reply received (not a confirmed diagnostic success)")==1);});
    test("correlation opt-out still recognizes Pending and refusal",[&](auto &t){t.view.box.enabled=false;t.event(80,"000007e87f2778");t.event(100,"000007e87f2735");assert(!t.send("270200"));assert(QMessageBox::warnings==1&&t.count("Response Pending (NRC 0x78)")==1);});
    test("raw CAN single-frame pending and final",[&](auto &t){t.mode=Mode::RawCan;t.event(80,"000007e8037f097800000000");t.event(9900,"000007e80749060101020304");assert(t.send("0209060000000000"));assert(t.count("CVN: 01020304")==1&&t.transport.sent.size()==1);});
    test("raw CAN no automatic flow control",[&](auto &t){t.mode=Mode::RawCan;t.event(80,"000007e81014490201585858");assert(t.send("0209020000000000"));assert(t.transport.sent.size()==1&&t.count("Raw reply received")==1);});
    test("SSM addressed framing and matching",[&](auto &t){t.mode=Mode::Ssm;t.tester=0xf0;t.target=0x10;auto r=frame(Mode::Ssm,b("ea000000123456789a"),0x10,0xf0);t.event(80,hex(r));assert(t.send("aa"));assert(t.transport.sent==std::vector<std::string>{frame(Mode::Ssm,b("aa"),0xf0,0x10)});assert(t.count("ECU ID: 123456789A")==1);});
    test("raw KWP addressed framing",[&](auto &t){t.mode=Mode::Kwp;t.tester=0xf0;t.target=0x10;auto req=b("8210f00906");req+=char(checksum(req,req.size()));auto r=b("87f01049060101020304");r+=char(checksum(r,r.size()));t.event(80,hex(r));assert(t.send(hex(req)));assert(t.transport.sent==std::vector<std::string>{req}&&t.count("CVN: 01020304")==1);});
    test("timeout warns on later manual request, no unsolicited repeat",[&](auto &t){assert(!t.send("0906"));t.event(now_ms+80,"000007e8414233f0");assert(t.send("0142"));assert(t.transport.sent.size()==2&&t.count("Previous request was incomplete")==1);});
    test("split and concatenated K-Line frames",[&](auto &){auto a=frame(Mode::Ssm,b("ea0102"),0x10,0xf0), z=frame(Mode::Ssm,b("ea0304"),0x10,0xf0);std::string buf=a.substr(0,3),out;assert(!takeKlineFrame(Mode::Ssm,buf,out));buf+=a.substr(3)+z;assert(takeKlineFrame(Mode::Ssm,buf,out)&&out==a);assert(takeKlineFrame(Mode::Ssm,buf,out)&&out==z&&buf.empty());});
    test("wrong K-Line address cannot complete exchange",[&](auto &t){t.mode=Mode::Ssm;t.tester=0xf0;t.target=0x10;auto other=frame(Mode::Ssm,b("ea0102"),0x01,0xf0);auto good=frame(Mode::Ssm,b("ea0304"),0x10,0xf0);t.event(80,hex(other));t.event(90,hex(good));assert(t.send("aa")&&now_ms==90);});
    std::cout<<count<<"/"<<count<<" Terminal exchange/protocol scenarios PASS\n";
}
'''
# QString derives from std::string in the existing doubles; its assignment
# and implicit conversion are sufficient for the extracted GUI-free exchange.
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'test.cpp'
    src.write_text(parts['common']+parts['client_types']+header+stub+extract('QString hexDisplay(')+extract('bool DataTerminal::exchange(')+cases)
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(src),'-o',str(Path(d)/'test')],check=True)
    subprocess.run([str(Path(d)/'test')],check=True)

# Production helper headers remain compatible with the project's C++11 setting.
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'test.cpp';src.write_text(header+'\nint main(){terminal_protocol::Mode m=terminal_protocol::Mode::Iso15765;return terminal_protocol::maxPayload(m)!=4095;}\n')
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror',str(src),'-o',str(Path(d)/'test')],check=True)
    subprocess.run([str(Path(d)/'test')],check=True)

presets = re.findall(r'ui->known->addItem\(tr\("([^"]+)"\), "([^"]+)"\);',terminal)
assert len(presets)==31
assert len({value for _,value in presets})==31
assert not any(value.replace(' ','').lower().startswith(('2701','2702')) for _,value in presets)
assert all(re.fullmatch(r'[0-9A-F ]+',value) and len(value.replace(' ',''))%2==0 for _,value in presets)
assert 'if (value.endsWith(\' \'))' in terminal
assert 'command_session' not in terminal
ui = ET.parse(root/'data_terminal.ui')
assert ui.find(".//widget[@name='presetLabel']/property[@name='text']/string").text == 'Known commands for Subaru:'
names = {w.attrib['name'] for w in ui.iter('widget')}
assert set(('connectButton','disconnectButton','listenButton','known','correlate','command','sendButton','fileButton','cancelButton','saveButton','clearButton','closeButton','text_edit')) <= names
assert 'terminal.exec();' in (root/'menu_actions.cpp').read_text()
assert 'button->setAutoDefault(false);' in terminal
assert 'button->setDefault(false);' in terminal
assert 'if (busy || !connected' in terminal
assert 'if (!exchange(step.bytes))' in terminal
print('PASS static: 31 suggestions without SecurityAccess; form, modal ownership, batch/Enter guards, Read ROM button removal')

# Display-only wrapping: default checkbox and editor mode agree, and both
# states select the matching Qt mode without altering the document or log.
wrap = ui.find(".//widget[@name='wordWrap']")
assert wrap is not None and wrap.attrib['class'] == 'QCheckBox'
assert wrap.findtext("property[@name='text']/string") == 'Word wrap'
assert wrap.findtext("property[@name='checked']/bool") == 'true'
assert ui.findtext(".//widget[@name='text_edit']/property[@name='lineWrapMode']/enum") == 'QPlainTextEdit::WidgetWidth'
assert re.search(r'connect\(ui->wordWrap, &QCheckBox::toggled, this, \[this\]\(bool enabled\) \{\s*'
                 r'ui->text_edit->setLineWrapMode\(enabled \? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap\);\s*\}\);', terminal)
assert 'ui->text_edit->toPlainText().toUtf8()' in extract('void DataTerminal::saveLog()')
print('PASS static: default Word wrap, toggle wiring and unchanged plain-text log export')
