#!/usr/bin/env python3
"""Write pacing and per-page progress regression on actual production methods.
Qt/transport doubles only: no ECU access.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

STUB = r'''
#pragma once
#include <cassert>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
using std::uint8_t; using std::uint16_t; using std::uint32_t; using std::uint64_t;
struct QByteArray {
    std::string b;
    static QByteArray fromHex(const char *s) {
        QByteArray a; std::string v(s); assert(v.size()%2==0);
        for (size_t i=0;i<v.size();i+=2) a.b.push_back(char(std::stoi(v.substr(i,2),nullptr,16)));
        return a;
    }
    int size() const { return int(b.size()); }
    int length() const { return size(); }
    bool isEmpty() const { return b.empty(); }
    char at(int i) const { return b.at(i); }
    QByteArray mid(int from,int count=-1) const { return {b.substr(from,count<0?std::string::npos:size_t(count))}; }
    void append(char c) { b.push_back(c); }
    void clear() { b.clear(); }
};
struct QString {
    std::string b;
    QString()=default;
    QString(const char *s):b(s){}
    QString(std::string s):b(s){}
    template<class... T> QString arg(T...) const { return *this; }
    static QString number(int n) { return QString(std::to_string(n)); }
    QString toUpper() const { return *this; }
    QString trimmed() const { return *this; }
    QByteArray toUtf8() const { return {b}; }
    bool isEmpty() const { return b.empty(); }
    QString &operator+=(const QString &o) {b+=o.b;return *this;}
    friend QString operator+(const QString &a,const QString &o) {return QString(a.b+o.b);}
};
inline char QLatin1Char(char c) {return c;}
static int64_t clockMs=0;
struct QEventLoop { enum { AllEvents=0 }; };
struct QCoreApplication { static void processEvents(int,int) { ++clockMs; } };
struct QElapsedTimer {
    int64_t since=-1;
    void start() {since=clockMs;}
    int64_t elapsed() const {assert(since>=0);return clockMs-since;}
};
'''
DRIVER = r'''
#include "qt_stubs.h"
#include "modules/ecu/hitachi_sh7254r_reply.h"
#include "modules/page_write_retry.h"
#include <iostream>
#define emit
#define STATUS_SUCCESS 0
#define STATUS_ERROR 1
struct flashblock {uint32_t start,len;};
struct flashdev_t {uint32_t romsize,numblocks;const flashblock *fblocks;};
static const flashblock blocks2[]={{0,0x6000},{0x6000,0x1FA000}};
static const flashblock blocks25[]={{0,0x6000},{0x6000,0x27A000}};
static const flashblock blocks15[]={{0,0x8000},{0x8000,0x178000}};
static const flashdev_t flashdevices[]={{0x200000,2,blocks2},{0x280000,2,blocks25},{0x180000,2,blocks15}};
static QByteArray reply(const char *hex){return QByteArray::fromHex(hex);}
struct FakeSerial {
    enum Fault { None, PagePending, ForeignThenAck, PageSendFailed, PageTimeout, PageForeign,
                 PendingTimeout, PageDenied, WrongReply, ReceiveError, PendingReceiveError, CloseDenied, VerifyWrong, VerifyTimeout } fault=None;
    bool direct=true,open=true;
    int perRequest=0, faultAfterPages=0;
    bool pageAcked=true;
    std::vector<QByteArray> sent;
    std::vector<int64_t> sendTimes, pageAckTimes, firstPageReadTimes;
    bool is_serial_port_open(){return open;}
    bool last_receive_failed(){return (fault==ReceiveError || (fault==PendingReceiveError && perRequest>1)) && !sent.empty() && sid()==0xB6 && int(pageAckTimes.size())>=faultAfterPages;}
    bool isDirectConnection(){return direct;}
    uint8_t sid()const{return uint8_t(sent.back().at(4));}
    bool write_serial_frame_checked(const QByteArray &frame){
        if(!sent.empty()&&!pageAcked) {
            // A retry is permitted by existing SH7254R policy, but only of the same page.
            assert(uint8_t(frame.at(4))==0xB6&&frame.b==sent.back().b);
        }
        sent.push_back(frame);sendTimes.push_back(clockMs);perRequest=0;
        if(sid()==0xB6) pageAcked=false;
        return !(fault==PageSendFailed&&sid()==0xB6&&int(pageAckTimes.size())>=faultAfterPages);
    }
    QByteArray write_serial_data_echo_check(const QByteArray &frame){
        if(!write_serial_frame_checked(frame))open=false;
        return {};
    }
    int count(uint8_t service)const{int n=0;for(auto &f:sent)if(uint8_t(f.at(4))==service)++n;return n;}
    QByteArray read_serial_data(uint16_t ms){
        assert(!sent.empty());++perRequest;
        if(sid()==0xB6&&perRequest==1)firstPageReadTimes.push_back(clockMs);
        clockMs+=10;
        if(sid()==0xB6){
            assert(sent.back().size()==264);
            const auto activeFault=int(pageAckTimes.size())>=faultAfterPages?fault:None;
            if(activeFault==PageForeign){clockMs+=ms;return reply("000007E9F6");}
            if(activeFault==PageTimeout){clockMs+=ms;return {};}
            if(activeFault==PendingTimeout){if(perRequest==1)return reply("000007E87FB678");clockMs+=ms;return {};}
            if(activeFault==PageDenied)return reply("000007E87FB622");
            if(activeFault==WrongReply)return reply("000007E877");
            if(activeFault==ReceiveError)return {};
            if(activeFault==PendingReceiveError)return perRequest==1?reply("000007E87FB678"):QByteArray();
            if(activeFault==PagePending && (perRequest==1||perRequest==3))return reply("000007E87FB678");
            if(activeFault==PagePending && perRequest==2){clockMs+=ms;return {};}
            if(activeFault==ForeignThenAck&&perRequest==1)return reply("000007E9F6");
            pageAckTimes.push_back(clockMs);pageAcked=true;
            return reply("000007E8F6");
        }
        if(sid()==0x37)return fault==CloseDenied?reply("000007E87F3722"):reply("000007E877");
        assert(sid()==0x31);
        if(fault==VerifyTimeout){clockMs+=ms;return {};}
        return fault==VerifyWrong?reply("000007E871010201"):reply("000007E871010202");
    }
};
struct FlashEcuSubaruHitachiSH72543rCan {
    FakeSerial port;FakeSerial *serial=&port;
    bool kill_process=false,diagnostic_unresolved=false;
    int serial_read_timeout=2000,warnings=0;
    uint32_t flashbytescount=0,flashbytesindex=0;
    FlashEcuSubaruHitachiSH72543rCan(){clockMs=0;}
    template<class T> void LOG_E(T,bool,bool){}
    int progressLogs=0;
    struct Update {int64_t time;int value;size_t acknowledged;};
    std::vector<Update> updates;
    void LOG_I(const QString &,bool,bool){}
    void LOG_I(const QByteArray &line,bool,bool){if(line.b.find("Kernel write addr:")==0){assert(port.pageAckTimes.size()==size_t(progressLogs+1));++progressLogs;}}
    void LOG_I(const char *,bool,bool){}
    template<class T> void LOG_W(T,bool,bool){++warnings;}
    void delay(int ms);
    int progress=0;
    void set_progressbar_value(int value){progress=value;updates.push_back({clockMs,value,port.pageAckTimes.size()});}
    bool send_checked_frame(const QByteArray &,bool=false);
    HitachiSh7254rReply::Result programming_exchange(const QByteArray &,QByteArray &,uint8_t,std::initializer_list<uint8_t>,int=0,int=0);
    int reflash_block(const uint8_t *,const flashdev_t *,unsigned);
};
'''
CASES = r'''
static void checkProgress(const FlashEcuSubaruHitachiSH72543rCan &d,int pages){
    assert(d.updates.size()==size_t(pages+2));
    assert(d.updates.front().value==0&&d.updates.front().acknowledged==0);
    assert(d.updates.back().value==100&&d.updates.back().acknowledged==size_t(pages));
    assert(d.updates[d.updates.size()-2].value==99);
    assert(d.progressLogs==int(d.updates.size())-2);
    for(size_t i=1;i+1<d.updates.size();++i){
        const auto &v=d.updates[i];
        assert(v.acknowledged==i);
        const int percent=int(float(i-1)/float(pages)*100);
        assert(v.value==percent&&v.value<100);
    }
    assert(d.progressLogs==pages);
}
int main(){
    int n=0;uint64_t checkedPages=0;
    for(int model=0;model<3;++model){
        const auto &m=flashdevices[model];
        const int pages=m.fblocks[1].len/256;
        std::vector<uint8_t> data(m.romsize);
        for(size_t i=0;i<data.size();++i)data[i]=uint8_t(i*17+(i>>8)+(i>>16));
        for(bool direct:{true,false})for(auto fault:{FakeSerial::None,FakeSerial::PagePending,FakeSerial::ForeignThenAck}){
            FlashEcuSubaruHitachiSH72543rCan d;d.port.direct=direct;d.port.fault=fault;
            d.flashbytescount=m.fblocks[1].len;
            const bool fast=OPTIMIZED&&direct;
            assert(d.reflash_block(data.data(),&m,1)==STATUS_SUCCESS);
            assert(d.port.sent.size()==size_t(pages+2));
            assert(d.port.pageAckTimes.size()==size_t(pages)&&d.port.firstPageReadTimes.size()==size_t(pages));
            for(int i=0;i<pages;++i){const auto &f=d.port.sent[i];
                uint32_t addr=(uint32_t(uint8_t(f.at(5)))<<16)|(uint32_t(uint8_t(f.at(6)))<<8)|uint8_t(f.at(7));
                assert(uint8_t(f.at(4))==0xB6&&addr==m.fblocks[1].start+uint32_t(i)*256);
                for(int j=0;j<256;++j)assert(uint8_t(f.at(8+j))==data[addr+j]);
                assert(d.port.firstPageReadTimes[i]-d.port.sendTimes[i]==(fast?0:10));
                if(i){const auto gap=d.port.sendTimes[i]-d.port.pageAckTimes[i-1];
                    assert(gap==(fast?0:7));}
                assert(d.port.pageAckTimes[i]-d.port.firstPageReadTimes[i]==(fault==FakeSerial::None?10:fault==FakeSerial::PagePending?2040:20));
            }
            assert(uint8_t(d.port.sent[pages].at(4))==0x37);
            assert(d.port.sendTimes[pages]-d.port.pageAckTimes[pages-1]==7);
            assert(d.port.sent[pages+1].b==reply("000007E03101020201").b);
            assert(d.port.sendTimes[pages+1]-d.port.sendTimes[pages]==110);
            assert(d.progress==100);checkProgress(d,pages);
            checkedPages+=pages;++n;
        }
        for(auto fault:{FakeSerial::PageSendFailed,FakeSerial::PageTimeout,FakeSerial::PageForeign,
                        FakeSerial::PendingTimeout,FakeSerial::PageDenied,FakeSerial::WrongReply,FakeSerial::ReceiveError,FakeSerial::PendingReceiveError,
                        FakeSerial::CloseDenied,FakeSerial::VerifyWrong,FakeSerial::VerifyTimeout}){
            FlashEcuSubaruHitachiSH72543rCan d;d.port.fault=fault;d.flashbytescount=m.fblocks[1].len;
            assert(d.reflash_block(data.data(),&m,1)==STATUS_ERROR&&d.progress!=100);
            if(fault<=FakeSerial::PendingReceiveError){
                const int attempts=(fault==FakeSerial::PageSendFailed||fault==FakeSerial::PendingTimeout||fault==FakeSerial::ReceiveError||fault==FakeSerial::PendingReceiveError||model==2)?1:3;
                assert(d.port.count(0xB6)==attempts&&d.port.count(0x37)==0&&d.port.count(0x31)==0);
            }else{
                assert(d.port.count(0xB6)==pages&&d.port.count(0x37)==1);
                assert(d.port.count(0x31)==(fault==FakeSerial::CloseDenied?0:1));
            }
            assert(!d.updates.empty()&&d.updates.back().value<100);
            ++n;
        }
        // Force a failure after successful page reports.
        for(auto fault:{FakeSerial::PageSendFailed,FakeSerial::PageDenied,FakeSerial::PageTimeout}){
            FlashEcuSubaruHitachiSH72543rCan d;d.port.fault=fault;d.port.faultAfterPages=117;
            d.flashbytescount=m.fblocks[1].len;
            assert(d.reflash_block(data.data(),&m,1)==STATUS_ERROR);
            assert(d.port.pageAckTimes.size()==117&&d.port.count(0x37)==0&&d.port.count(0x31)==0);
            assert(d.updates.back().acknowledged==117&&d.updates.back().value==int(116.0f/float(pages)*100));
            assert(d.progressLogs==117&&d.updates.size()==118&&d.updates.back().value<100);
            if(fault==FakeSerial::PageSendFailed){
                assert(d.updates.size()>=3);
                assert(d.updates.back().time-d.updates[d.updates.size()-2].time<1000);
            }
            ++n;
        }
    }
    // Unknown geometry retains original pacing, even on the direct transport.
    const flashblock tiny[]={{0,0x6000},{0x6000,0x200}};const flashdev_t unknown={0x6200,2,tiny};
    std::vector<uint8_t> data(0x6200,0xA5);
    FlashEcuSubaruHitachiSH72543rCan d;d.flashbytescount=0x200;
    assert(d.reflash_block(data.data(),&unknown,1)==STATUS_SUCCESS);
    assert(d.port.firstPageReadTimes[0]-d.port.sendTimes[0]==10);
    assert(d.port.sendTimes[1]-d.port.pageAckTimes[0]==7);++n;
    std::cout<<"PASS "<<n<<" scenarios; "<<checkedPages<<" synthetic pages in complete successful transfers; per-page write logging\n";
}
'''

def run(root, no_sanitizers):
    source=(root/'modules/ecu/flash_ecu_subaru_hitachi_sh72543r_can.cpp').read_text(encoding='utf-8-sig', errors='surrogateescape')
    def extract(first,last=None):
        i=source.index(first)
        return source[i:source.index(last,i) if last else len(source)]
    methods=extract('bool FlashEcuSubaruHitachiSH72543rCan::send_checked_frame(', 'bool FlashEcuSubaruHitachiSH72543rCan::read_exchange(')
    methods+=extract('int FlashEcuSubaruHitachiSH72543rCan::reflash_block(', '\n/*\n * Erase Subaru Hitachi ECU CAN')
    methods+=extract('HitachiSh7254rReply::Result FlashEcuSubaruHitachiSH72543rCan::programming_exchange(', 'int FlashEcuSubaruHitachiSH72543rCan::erase_mem()')
    methods+=extract('void FlashEcuSubaruHitachiSH72543rCan::delay(', '\n}\n')+'\n}\n'
    with tempfile.TemporaryDirectory() as td:
        t=Path(td)
        (t/'qt_stubs.h').write_text(STUB)
        for name in ('QByteArray','QElapsedTimer','QString'):
            (t/name).write_text('#include "qt_stubs.h"\n')
        cpp=t/'test.cpp';exe=t/'test.exe'
        cpp.write_text(DRIVER+methods+CASES,encoding='utf-8',errors='surrogateescape')
        sanitizer_flags = [] if no_sanitizers else ['-fsanitize=undefined,float-cast-overflow','-fno-sanitize-recover=all']
        subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*sanitizer_flags,'-DOPTIMIZED=1','-I',str(t),'-I',str(root),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('source_root',type=Path)
    p.add_argument('--no-sanitizers',action='store_true',help='Use when the Windows compiler lacks UBSan')
    args=p.parse_args()
    run(args.source_root.resolve(),args.no_sanitizers)
