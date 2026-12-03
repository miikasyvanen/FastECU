#!/usr/bin/env python3
"""Execute actual receive/exchange functions against deterministic clock/I/O/UI doubles.
No Qt GUI, native Windows driver, security algorithm or live ECU is exercised.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def method(path, signature):
    s = (root / path).read_text()
    i = s.index(signature)
    return s[i:s.index('\n}\n', i) + 3]


def run(src):
    with tempfile.TemporaryDirectory() as d:
        p = Path(d)
        (p / 'test.cpp').write_text(src)
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=undefined', '-fno-sanitize-recover=all',
                        str(p / 'test.cpp'), '-o', str(p / 'test')], check=True)
        subprocess.run([str(p / 'test')], check=True)


common = r'''
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <deque>
#include <iostream>
#include <string>
#include <utility>
#include <vector>
#define emit
using qint64 = long long;
template<class T> T qMin(T a,T b) {return std::min(a,b);}
static qint64 now_ms=0;
struct QElapsedTimer {
    qint64 started=0;
    void start(){started=now_ms;}
    qint64 elapsed() const {return now_ms-started;}
};
struct QByteArray {
    std::string bytes;
    QByteArray()=default;
    explicit QByteArray(std::string b):bytes(std::move(b)){}
    QByteArray(const char *b,int n):bytes(b,n){}
    static QByteArray fromHex(const std::string &s) {
        std::string b;
        for(size_t i=0;i<s.size();i+=2)b.push_back(char(std::stoul(s.substr(i,2),nullptr,16)));
        return QByteArray(b);
    }
    static QByteArray fromHex(const QByteArray &s){return fromHex(s.bytes);}
    static QByteArray fromStdString(const std::string &s){return QByteArray(s);}
    std::string toStdString() const{return bytes;}
    QByteArray toHex(char sep=0) const{
        std::string hex;
        for(unsigned char b:bytes){if(sep&&!hex.empty())hex+=sep;hex+="0123456789abcdef"[b>>4];hex+="0123456789abcdef"[b&15];}
        return QByteArray(hex);
    }
    QByteArray left(int n) const{return QByteArray(bytes.substr(0,n));}
    QByteArray toUpper() const {std::string b=bytes;for(char &c:b)if(c>='a'&&c<='z')c=char(c-'a'+'A');return QByteArray(b);}
    void clear(){bytes.clear();}
    void append(uint8_t b){bytes.push_back(char(b));}
    bool isEmpty() const{return bytes.empty();}
    int size() const{return int(bytes.size());}
    char at(int i) const{return bytes.at(i);}
    QByteArray mid(int off,int len=-1) const{return QByteArray(bytes.substr(off,len<0?std::string::npos:static_cast<size_t>(len)));}
    bool startsWith(const QByteArray &p)const{return bytes.rfind(p.bytes,0)==0;}
    QByteArray operator+(const QByteArray &b)const{return QByteArray(bytes+b.bytes);}
};
'''
driver_stub = r'''
struct QEventLoop {enum {AllEvents=0, ExcludeUserInputEvents=1, ExcludeSocketNotifiers=2};};
struct QEvent { enum {UpdateRequest=77}; };
struct MSG {};
constexpr unsigned WM_PAINT=15, PM_REMOVE=1;
bool PeekMessageW(MSG*,void*,unsigned a,unsigned b,unsigned){assert(a==WM_PAINT&&b==WM_PAINT);return false;}
void DispatchMessageW(MSG*){}
template<class T> struct QScopedValueRollback {T &v; T old;QScopedValueRollback(T &v,T next):v(v),old(v){v=next;}~QScopedValueRollback(){v=old;}};
static int paint_count=0, input_count=0;
struct QThread {
    static QThread *currentThread(){static QThread t;return &t;}
    static void msleep(unsigned long ms){now_ms+=ms;}
};
struct QCoreApplication {
    static QCoreApplication *instance(){static QCoreApplication a;return &a;}
    QThread *thread(){return QThread::currentThread();}
    static void sendPostedEvents(void*,int type){assert(type==QEvent::UpdateRequest);++paint_count;}
    static void processEvents(int flags,int){
        ++paint_count;
        if(flags==QEventLoop::AllEvents)++input_count;
        assert(flags==(QEventLoop::ExcludeUserInputEvents|QEventLoop::ExcludeSocketNotifiers));
    }
};
struct QString {static std::string number(long n){return std::to_string(n);}};
constexpr unsigned long TX_DONE=8,START_OF_MESSAGE=2,TX_MSG_TYPE=1,RX_MSG_END_IND=64;
constexpr long STATUS_NOERROR=0,ERR_TIMEOUT=9,ERR_BUFFER_EMPTY=16,ERR_FAILED=7;
struct PASSTHRU_MSG {unsigned long RxStatus=0,DataSize=0;uint8_t Data[64]={};};
struct Event {qint64 at;unsigned long status;long error;std::string bytes;unsigned long count=1;};
struct FakeJ2534 {
    std::deque<Event> queue;
    std::vector<unsigned long> timeouts;
    bool immediate_empty=false,stall=false;
    long PassThruReadMsgs(unsigned long,PASSTHRU_MSG *msg,unsigned long *count,
                          unsigned long timeout,void (*idle)()=nullptr){
        timeouts.push_back(timeout);
        auto wait=[&](qint64 until){
            while(idle && now_ms+10<=until){now_ms+=10;idle();}
            now_ms=until;
        };
        if(stall){wait(now_ms+15000);*count=0;return ERR_FAILED;}
        if(queue.empty()||queue.front().at>now_ms+static_cast<qint64>(timeout)){
            if(!immediate_empty)wait(now_ms+static_cast<qint64>(timeout));
            *count=0;return immediate_empty?ERR_BUFFER_EMPTY:ERR_TIMEOUT;
        }
        auto e=queue.front();queue.pop_front();wait(std::max(now_ms,e.at));
        *count=e.error?0:e.count;msg->RxStatus=e.status;msg->DataSize=e.bytes.size();
        std::copy_n(e.bytes.begin(),std::min(e.bytes.size(),sizeof(msg->Data)),msg->Data);
        return e.error;
    }
};
struct SerialPortActionsDirect {
    FakeJ2534 *j2534;
    bool responsive_j2534_reads=true,is_iso15765_connection=true,is_can_connection=false;
    bool j2534_read_active=false,last_receive_error=false;
    unsigned long chanID=1;
    int errors=0;
    void LOG_E(const std::string &,bool,bool){++errors;}
    QByteArray read_j2534_data(unsigned long timeout);
};
#define _WIN32
'''
driver_cases = r'''
int main(){
    const std::string data=QByteArray::fromHex("000007e849060145494705").bytes;
    int tests=0;
    auto test=[&](const char *name,std::deque<Event> events,unsigned long timeout,qint64 elapsed,
                  bool positive,bool error=false,bool cancel=false,bool immediate=false,bool stall=false,
                  bool responsive=true){
        FakeJ2534 api;api.queue=std::move(events);api.immediate_empty=immediate;api.stall=stall;
        SerialPortActionsDirect port{&api};port.responsive_j2534_reads=responsive;
        assert(!cancel);
        now_ms=0;paint_count=0;input_count=0;
        const auto reply=port.read_j2534_data(timeout);
        assert((reply.bytes==data)==positive);assert(now_ms==elapsed);
        assert(!port.j2534_read_active);assert(port.errors==(error?1:0));
        assert(port.last_receive_error==error);
        if(responsive)for(auto t:api.timeouts)assert(t<=50);
        assert(input_count==0);
        if(responsive && timeout && elapsed>=50)assert(paint_count>0);
        if(!responsive)assert(paint_count==0);
        ++tests;
        std::cout<<name<<"\t"<<now_ms<<" ms\t"<<api.timeouts.size()<<" calls\t"<<paint_count<<" event pumps\n";
    };
    test("normal",{{100,0,0,data}},2000,100,true);
    test("silence",{},2000,2000,false);
    test("60 s silence",{},60000,60000,false);
    test("late final without pending",{{59900,0,0,data}},60000,59900,true);
    test("status frames at long deadline",{{1800,TX_DONE,0,{}},{59990,START_OF_MESSAGE,0,{}},{60001,0,0,data}},60000,60000,false);
    test("status frames then final",{{1000,TX_DONE,0,{}},{1500,START_OF_MESSAGE,0,{}},{1900,0,0,data}},2000,1900,true);
    test("status frames cannot restart timeout",{{1800,TX_DONE,0,{}},{3600,START_OF_MESSAGE,0,{}},{5400,0,0,data}},2000,2000,false);
    test("start only",{{1800,START_OF_MESSAGE,0,{}}},2000,2000,false);
    test("echo discarded",{{50,TX_MSG_TYPE,0,data},{100,0,0,data}},2000,100,true);
    test("boundary",{{2000,0,0,data}},2000,2000,true);
    test("fatal driver error",{{50,0,ERR_FAILED,{}}},2000,50,false,true);
    test("invalid count",{{50,0,0,data,2}},2000,50,false,true);
    test("invalid size",{{50,0,0,std::string(65,'x')}},2000,50,false,true);
    test("immediate empty throttled",{},25,25,false,false,false,true);
    test("zero timeout",{},0,0,false);
    test("stalled helper (watchdog, paint events)",{},2000,15000,false,true,false,false,true);
    test("non-opted-in path unchanged",{{1800,TX_DONE,0,{}},{3600,START_OF_MESSAGE,0,{}},{5400,0,0,data}},2000,5400,true,false,false,false,false,false);
    FakeJ2534 api; SerialPortActionsDirect port{&api}; port.j2534_read_active=true;
    assert(port.read_j2534_data(100).isEmpty() && api.timeouts.empty() && port.last_receive_error); ++tests;
    std::cout<<tests<<"/"<<tests<<" driver replay scenarios PASS\n";
}
'''
run(common+driver_stub+method('serial_port/serial_port_actions_direct.cpp',
                           'QByteArray SerialPortActionsDirect::read_j2534_data(')+driver_cases)
