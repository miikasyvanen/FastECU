#!/usr/bin/env python3
"""Compile actual Hitachi read methods with Qt/transport doubles, no ECU access."""
import argparse
from pathlib import Path
import subprocess
import tempfile

STUB = r'''
#include "modules/ecu/hitachi_sh7254r_reply.h"
#include "rom_checksum_profile.h"
#include <cassert>
#include <cstdint>
#include <functional>
#include <fstream>
#include <iterator>
#include <iostream>
#include <string>
#include <vector>
using std::uint8_t; using std::uint16_t; using std::uint32_t; using std::uint64_t;
#define emit
#define STATUS_SUCCESS 0
#define STATUS_ERROR 1
struct QByteArray {
    std::string b;
    static QByteArray fromHex(const char *s){
        QByteArray a;std::string v(s);assert(v.size()%2==0);
        for(size_t i=0;i<v.size();i+=2)a.b+=char(std::stoi(v.substr(i,2),nullptr,16));
        return a;
    }
    int size()const{return int(b.size());}
    bool isEmpty()const{return b.empty();}
    char at(int i)const{return b.at(i);}
    char &operator[](int i){return b.at(i);}
    bool operator!=(const QByteArray &v)const{return b!=v.b;}
    bool operator==(const QByteArray &v)const{return b==v.b;}
    const char *constData()const{return b.data();}
    QByteArray mid(int from,int count=-1)const{return {b.substr(from,count<0?std::string::npos:size_t(count))};}
    void append(const QByteArray &v){b+=v.b;}
    void reserve(int n){b.reserve(n);}
};
struct QString {
    std::string b;
    QString(const char *s):b(s){}
    QString()=default;
    static QString fromLatin1(const char *s){return QString(s);}
    template<class... T> QString arg(T...)const{return *this;}
};
static char QLatin1Char(char c){return c;}
static int64_t clockMs=0;
static int eventPumps=0;
static std::function<void()> pumpHook;
struct QEventLoop {enum {AllEvents=0};};
struct QCoreApplication {
    static void processEvents(int,int){++clockMs;++eventPumps;if(pumpHook)pumpHook();}
};
struct QElapsedTimer {
    int64_t since=-1;
    void start(){since=clockMs;}
    int64_t elapsed()const{assert(since>=0);return clockMs-since;}
    int64_t restart(){auto elapsedMs=elapsed();start();return elapsedMs;}
};
struct Device {uint32_t romsize;};
static const Device flashdevices[]={{0x200000},{0x280000},{0x180000}};
struct Cal {QByteArray FullRomData;QString McuType,FlashMethod;};
static QByteArray reply(const char *hex){return QByteArray::fromHex(hex);}
struct FakeSerial {
    enum Fault {None, Pending, ForeignThenGood, ShortPage, LongPage, WrongService,
                Negative, Timeout, ReceiveError, SendFailure, PendingTimeout, InvalidAfterPending, CleanupTimeout, WrongReadbackId,
                SessionDenied, ShortSeed, KeyDenied} fault=None;
    bool sh7059=false,direct=true,open=true;
    int confirmed=0,perRequest=0,legacySends=0,failAfter=17;
    // Optional real-size fixture, for nonsequential read-only probes and boundary mismatches.
    std::string fixture;int boundaryNrc=0x31;uint32_t faultAddr=0xFFFFFFFFu;
    std::vector<QByteArray> sent;
    bool is_serial_port_open(){return open;}
    bool receiveFailed=false;
    bool last_receive_failed(){return receiveFailed;}
    bool isDirectConnection(){return direct;}
    bool write_serial_frame_checked(const QByteArray &frame){
        sent.push_back(frame);perRequest=0;
        return !(fault==SendFailure&&uint8_t(frame.at(4))==0x23&&confirmed>=failAfter);
    }
    QByteArray write_serial_data_echo_check(const QByteArray &frame){++legacySends;write_serial_frame_checked(frame);return {};}
    QByteArray read_serial_data(uint16_t ms){
        assert(!sent.empty());receiveFailed=false;++perRequest;clockMs+=10;
        const auto &f=sent.back();const auto service=uint8_t(f.at(4));
        if(service==0x10){
            if(uint8_t(f.at(5))==1){
                if(fault==CleanupTimeout){clockMs+=ms;return {};}
                return reply("000007E85001");
            }
            return fault==SessionDenied?reply("000007E87F1022"):reply("000007E85003");
        }
        if(service==0x27){
            if(uint8_t(f.at(5))==1)return fault==ShortSeed?reply("000007E86701AB"):reply("000007E8670101020304");
            return fault==KeyDenied?reply("000007E87F2735"):reply("000007E86702");
        }
        assert(service==0x23&&f.size()==12);
        const uint32_t addr=(uint32_t(uint8_t(f.at(7)))<<16)|(uint32_t(uint8_t(f.at(8)))<<8)|uint8_t(f.at(9));
        assert(uint8_t(f.at(10))==4&&uint8_t(f.at(11))==0);
        if(!fixture.empty()){
            if(addr==faultAddr){
                if(fault==ReceiveError){receiveFailed=true;return {};}
                if(fault==Timeout){clockMs+=ms;return {};}
                if(fault==PendingTimeout){if(perRequest==1)return reply("000007E87F2378");clockMs+=ms;return {};}
                if(fault==ShortPage)return reply("000007E86300");
            }
            if(addr+0x400>fixture.size()){
                auto denied=reply("000007E87F2300");denied[6]=char(boundaryNrc);return denied;
            }
            auto result=reply("000007E863");result.b+=fixture.substr(addr,0x400);++confirmed;return result;
        }
        assert(addr==uint32_t(confirmed)*0x400);
        assert(uint8_t(f.at(10))==4&&uint8_t(f.at(11))==0);
        if(addr==0&&perRequest==1){
            if(fault==Pending)return reply("000007E87F2378");
            if(fault==ForeignThenGood)return reply("000007E963");
        }
        if(addr==0&&fault==Pending&&perRequest==2){assert(ms==10000);clockMs+=1200;return reply("000007E87F2378");}
        if(addr==0&&fault==Pending&&perRequest==3){clockMs+=500;return {};}
        if(addr==0&&fault==Pending&&perRequest==4)return reply("000007E87F2378");
        auto result=reply("000007E863");
        result.b+=std::string(0x400,char(confirmed&0xff));
        if(sh7059&&addr==0x19000)result.b.replace(5+0x40,8,fault==WrongReadbackId?"OTHER123":"TEST1234");
        if(confirmed>=failAfter){
            if(fault==ShortPage){result.b.pop_back();return result;}
            if(fault==LongPage){result.b.push_back(0);return result;}
            if(fault==WrongService){result[4]=char(0x64);return result;}
            if(fault==Negative)return reply("000007E87F2331");
            if(fault==Timeout){clockMs+=ms;return {};}
            if(fault==ReceiveError){receiveFailed=true;return {};}
            if(fault==PendingTimeout||fault==InvalidAfterPending){
                if(perRequest==1)return reply("000007E87F2378");
                if(fault==PendingTimeout){clockMs+=ms;return {};}
                return reply("000007E864");
            }
        }
        ++confirmed;return result;
    }
};
struct FlashEcuSubaruHitachiSH72543rCan {
    Cal cal; Cal *ecuCalDef=&cal;FakeSerial port;FakeSerial *serial=&port;
    bool kill_process=false,kernel_alive=false,read_cleanup_ok=true,sh7059_identity_confirmed=false;
    bool cancelAtEnd=false,diagnostic_unresolved=false,sh7059_geometry_confirmed=false;
    QByteArray sh7059_cal_id;
    int mcu_type_index=0,read_timeout_ms=2000,read_pending_ms=10000;
    int progress=0,warnings=0,errors=0,progressLogs=0,seedCalls=0,stopAfter=-1;
    struct Update {int64_t time;int value,confirmed;};
    std::vector<Update> updates;
    explicit FlashEcuSubaruHitachiSH72543rCan(int model=0){
        clockMs=0;eventPumps=0;mcu_type_index=model;
        if(model==2){port.sh7059=true;sh7059_identity_confirmed=true;sh7059_cal_id.b="TEST1234";}
        pumpHook=[this]{if(stopAfter>=0&&port.confirmed>=stopAfter)kill_process=true;};
    }
    ~FlashEcuSubaruHitachiSH72543rCan(){pumpHook=nullptr;}
    template<class T> void LOG_E(T,bool,bool){++errors;}
    template<class T> void LOG_W(T,bool,bool){++warnings;}
    void LOG_I(const QString &s,bool,bool){if(s.b.find("Kernel read addr:")==0){assert(port.confirmed==progressLogs+1);++progressLogs;}}
    void LOG_I(const char *,bool,bool){}
    void delay(int ms){clockMs+=ms;}
    void set_progressbar_value(int p){
        progress=p;updates.push_back({clockMs,p,port.confirmed});
        if(cancelAtEnd&&p==100)kill_process=true;
        QCoreApplication::processEvents(QEventLoop::AllEvents,100);
    }
    QByteArray generate_can_seed_key(const QByteArray &seed){assert(seed.size()==4);++seedCalls;return reply("01020304");}
    bool send_checked_frame(const QByteArray &,bool=false);
    bool read_exchange(const QByteArray &,QByteArray &,uint8_t,std::initializer_list<uint8_t>,int=0,int=0,bool=false,bool=false);
    bool finish_read_session();
    bool begin_read_session();
    bool confirm_sh7059_geometry();
    int read_mem(uint32_t,uint32_t);
    int read_image(uint32_t,QByteArray &);
};
'''
CASES = r'''
static bool cleanup(const FlashEcuSubaruHitachiSH72543rCan &d){
    return !d.port.sent.empty()&&d.port.sent.back().b==reply("000007E01001").b;
}
static void full(int model,FakeSerial::Fault fault=FakeSerial::None,bool direct=true){
    FlashEcuSubaruHitachiSH72543rCan d(model);d.port.fault=fault;d.port.direct=direct;
    const uint32_t size=flashdevices[model].romsize;const int pages=int(size/0x400);
    assert(d.read_mem(0,size)==STATUS_SUCCESS&&d.cal.FullRomData.size()==int(size));
    assert(d.port.confirmed==pages&&d.port.sent.size()==size_t(pages+4)&&cleanup(d));
    assert(d.progress==100&&d.seedCalls==1);
    assert(d.read_cleanup_ok==(fault!=FakeSerial::CleanupTimeout));
    assert(d.warnings==(fault==FakeSerial::CleanupTimeout?1:0));
    if(!direct)assert(d.port.legacySends==int(d.port.sent.size()));
    for(uint32_t i=0;i<size;++i){
        const auto expected=model==2&&i>=0x19040&&i<0x19048?uint8_t("TEST1234"[i-0x19040]):uint8_t((i/0x400)&0xff);
        assert(uint8_t(d.cal.FullRomData.at(i))==expected);
    }
    assert(d.updates.size()==size_t(pages));
    assert(d.progressLogs==int(d.updates.size()));
    for(size_t i=0;i<d.updates.size();++i){
        const auto &v=d.updates[i];assert(v.value==v.confirmed*100/pages);
        if(i){
            assert(v.confirmed==d.updates[i-1].confirmed+1);
        }
    }
    assert(eventPumps>=pages);
}
static std::string imageFor(int model,bool alt=false){
    const auto &p=rom_checksum_profile::profiles[model];
    std::string image(p.size,0);
    image[p.start]=image[p.start+1]=char(0x55);
    image[p.size-14]=image[p.size-13]=char(0xAA);
    image.replace(model==0?(alt?0x18FC4:0x19040):0x802a,8,"TEST1234");
    assert(rom_checksum_profile::correct(p,&image[0],image.size())==rom_checksum_profile::Correction::Corrected);
    return image;
}
int main(int argc,char **argv){
    int n=0;uint64_t pages=0;
    for(int model=0;model<3;++model){
        for(bool direct:{true,false})for(auto fault:{FakeSerial::None,FakeSerial::Pending,FakeSerial::ForeignThenGood,FakeSerial::CleanupTimeout}){
            full(model,fault,direct);pages+=flashdevices[model].romsize/0x400;++n;
        }
        for(auto fault:{FakeSerial::ShortPage,FakeSerial::LongPage,FakeSerial::WrongService,FakeSerial::Negative,FakeSerial::Timeout,FakeSerial::ReceiveError,FakeSerial::SendFailure,FakeSerial::PendingTimeout,FakeSerial::InvalidAfterPending}){
            FlashEcuSubaruHitachiSH72543rCan d(model);d.port.fault=fault;
            const uint32_t size=flashdevices[model].romsize;
            const bool unresolved=fault==FakeSerial::ReceiveError||fault==FakeSerial::SendFailure||fault==FakeSerial::PendingTimeout||fault==FakeSerial::InvalidAfterPending;
            assert(d.read_mem(0,size)==STATUS_ERROR&&d.cal.FullRomData.isEmpty());
            assert(cleanup(d)==!unresolved&&d.read_cleanup_ok==!unresolved&&d.diagnostic_unresolved==unresolved);
            assert(d.port.confirmed==17&&d.updates.back().confirmed==17&&d.progressLogs==17);
            assert(d.progress==17*100/int(size/0x400)&&d.progress<100&&d.errors>0);
            if(fault!=FakeSerial::Timeout)assert(d.updates.back().time<1000);
            ++n;
        }
        // Stop is processed at a safe page boundary, not deferred to the next report.
        {FlashEcuSubaruHitachiSH72543rCan d(model);d.stopAfter=3;
         assert(d.read_mem(0,flashdevices[model].romsize)==STATUS_ERROR&&d.cal.FullRomData.isEmpty()&&cleanup(d));
         assert(d.port.confirmed==3&&d.updates.size()==3&&d.progressLogs==3&&d.updates.back().confirmed==3&&d.updates.back().time<1000);++n;}
        {FlashEcuSubaruHitachiSH72543rCan d(model);d.cancelAtEnd=true;
         assert(d.read_mem(0,flashdevices[model].romsize)==STATUS_ERROR&&d.cal.FullRomData.isEmpty()&&cleanup(d));++n;}
        for(auto fault:{FakeSerial::SessionDenied,FakeSerial::ShortSeed,FakeSerial::KeyDenied}){
            FlashEcuSubaruHitachiSH72543rCan d(model);d.port.fault=fault;
            assert(d.read_mem(0,flashdevices[model].romsize)==STATUS_ERROR&&d.cal.FullRomData.isEmpty()&&cleanup(d));
            assert(d.port.confirmed==0&&d.updates.empty()&&d.errors>0);++n;
        }
    }
    {FlashEcuSubaruHitachiSH72543rCan d(2);d.port.fault=FakeSerial::WrongReadbackId;
     assert(d.read_mem(0,0x180000)==STATUS_ERROR&&d.cal.FullRomData.isEmpty()&&cleanup(d)&&d.errors>0);++n;}
    {FlashEcuSubaruHitachiSH72543rCan d(2);d.sh7059_identity_confirmed=false;
     assert(d.read_mem(0,0x180000)==STATUS_ERROR&&d.port.sent.empty());++n;}
    // Wrong larger selection: the observed exact boundary NRC plus verified
    // complete smaller image must survive read_mem and preserve raw bytes.
    for(int smaller:{0,1})for(int selected:{0,1}) {
        if(flashdevices[selected].romsize<=rom_checksum_profile::profiles[smaller].size)continue;
        FlashEcuSubaruHitachiSH72543rCan d(selected);d.port.fixture=imageFor(smaller);d.sh7059_cal_id.b="TEST1234";
        assert(d.read_mem(0,flashdevices[selected].romsize)==STATUS_SUCCESS);
        assert(d.cal.FullRomData.b==d.port.fixture&&cleanup(d)&&d.progress==100);
        assert(d.cal.McuType.b==rom_checksum_profile::profiles[smaller].mcu&&d.cal.FlashMethod.b==rom_checksum_profile::profiles[smaller].protocol);
        assert(d.progressLogs==int(d.port.fixture.size()/0x400));++n;
    }
    for(int fault=0;fault<9;++fault){
        FlashEcuSubaruHitachiSH72543rCan d(0);d.port.fixture=imageFor(0);d.sh7059_cal_id.b="TEST1234";
        if(fault==0)d.port.boundaryNrc=0x22;
        if(fault==1)d.port.fixture.back()^=1;
        if(fault==2)d.port.fixture[0x8000]^=1;
        if(fault==3)d.sh7059_cal_id.b="OTHER123";
        if(fault==4)d.sh7059_cal_id.b.clear();
        if(fault>=5){d.port.faultAddr=0x180000;d.port.fault=fault==5?FakeSerial::Timeout:fault==6?FakeSerial::ReceiveError:fault==7?FakeSerial::PendingTimeout:FakeSerial::ShortPage;}
        assert(d.read_mem(0,0x200000)==STATUS_ERROR&&d.cal.FullRomData.isEmpty());
        assert(d.progress<100&&d.cal.McuType.b.empty()&&d.errors>0);++n;
    }
    // Fresh geometry evidence: four read-only page requests, standard
    // diagnostic cleanup, and a calibration match. No programming command.
    for(bool alt:{false,true}){
        FlashEcuSubaruHitachiSH72543rCan d(2);d.port.fixture=imageFor(0,alt);d.cal.FullRomData.b=d.port.fixture;
        assert(d.confirm_sh7059_geometry()&&d.sh7059_geometry_confirmed&&cleanup(d));
        assert(d.port.sent.size()==8&&d.port.confirmed==3&&d.seedCalls==1);
        for(const auto &f:d.port.sent)assert(uint8_t(f.at(4))==0x10||uint8_t(f.at(4))==0x27||uint8_t(f.at(4))==0x23);
        ++n;
    }
    for(int fault=0;fault<12;++fault){
        FlashEcuSubaruHitachiSH72543rCan d(2);d.port.fixture=imageFor(0);d.cal.FullRomData.b=d.port.fixture;d.sh7059_geometry_confirmed=true;
        if(fault==0)d.port.fixture.resize(0x200000,0);
        if(fault==1)d.port.boundaryNrc=0x22;
        if(fault==2)d.port.fixture[0x8000]^=1;
        if(fault==3)d.port.fixture[0x180000-14]^=1;
        if(fault==4)d.port.fixture[0x19040]^=1;
        if(fault==5)d.port.fault=FakeSerial::SessionDenied;
        if(fault==6)d.port.fault=FakeSerial::ShortSeed;
        if(fault==7)d.port.fault=FakeSerial::KeyDenied;
        if(fault==8)d.port.fault=FakeSerial::CleanupTimeout;
        if(fault>=9){d.port.faultAddr=0x180000;d.port.fault=fault==9?FakeSerial::ReceiveError:fault==10?FakeSerial::PendingTimeout:FakeSerial::Timeout;}
        assert(!d.confirm_sh7059_geometry()&&!d.sh7059_geometry_confirmed);
        assert(cleanup(d)==(fault!=9&&fault!=10));
        for(const auto &f:d.port.sent)assert(uint8_t(f.at(4))==0x10||uint8_t(f.at(4))==0x27||uint8_t(f.at(4))==0x23);
        ++n;
    }
    for(bool missing:{false,true}){
        FlashEcuSubaruHitachiSH72543rCan d(2);d.port.fixture=imageFor(0);d.cal.FullRomData.b=d.port.fixture;d.sh7059_geometry_confirmed=true;
        d.sh7059_cal_id.b=missing?"":"OTHER123";
        assert(d.confirm_sh7059_geometry()&&!d.sh7059_geometry_confirmed&&d.port.sent.empty());++n;
    }
    if(argc>1){
        std::ifstream input(argv[1],std::ios::binary);
        assert(input);
        std::string image((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
        const auto &p=rom_checksum_profile::profiles[0];
        assert(rom_checksum_profile::inspect(p,image.data(),image.size()).state==rom_checksum_profile::State::Pass);
        std::string id=image.substr(0x19040,8);
        if(!rom_checksum_profile::asciiCalId(id.data()))id=image.substr(0x18FC4,8);
        assert(rom_checksum_profile::asciiCalId(id.data()));
        // Replay the real-size, exact-NRC scenario using a previously read
        // image. Do not copy it into the public package or change its bytes.
        FlashEcuSubaruHitachiSH72543rCan d(0);d.port.fixture=image;d.sh7059_cal_id.b=id;
        assert(d.read_mem(0,0x200000)==STATUS_SUCCESS&&d.cal.FullRomData.b==image&&d.cal.McuType.b=="SH7059"&&d.progress==100&&cleanup(d));
        assert(d.errors==0&&d.progressLogs==1536);++n;
        FlashEcuSubaruHitachiSH72543rCan proof(2);proof.port.fixture=image;proof.cal.FullRomData.b=image;proof.sh7059_cal_id.b=id;
        assert(proof.confirm_sh7059_geometry()&&proof.sh7059_geometry_confirmed&&cleanup(proof));++n;
        std::cout<<"PASS 2 additional readback/geometry replays using the supplied SH7059 BIN (simulated transport)\n";
    }
    std::cout<<"PASS "<<n<<" read scenarios; "<<pages<<" synthetic pages in complete successful reads; per-page read logging and Stop\n";
}
'''

def run(root, no_sanitizers, rom=None):
    source=(root/'modules/ecu/flash_ecu_subaru_hitachi_sh72543r_can.cpp').read_text(encoding='utf-8-sig', errors='surrogateescape')
    names=[('bool','send_checked_frame'),('bool','read_exchange'),('bool','finish_read_session'),('bool','begin_read_session'),('bool','confirm_sh7059_geometry'),('int','read_mem'),('int','read_image')]
    methods=[]
    for kind,name in names:
        start=source.index(f'{kind} FlashEcuSubaruHitachiSH72543rCan::{name}(')
        end=source.index('\n}',start)+2
        methods.append(source[start:end])
    with tempfile.TemporaryDirectory() as td:
        t=Path(td);cpp=t/'read.cpp';exe=t/'read.exe'
        cpp.write_text(STUB+'\n'.join(methods)+CASES,encoding='utf-8',errors='surrogateescape')
        flags=[] if no_sanitizers else ['-fsanitize=undefined,float-cast-overflow','-fno-sanitize-recover=all']
        subprocess.run(['g++','-std=c++14','-Wall','-Wextra','-Werror',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)]+([str(rom.resolve())] if rom else []),check=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('source_root',type=Path)
    p.add_argument('--no-sanitizers',action='store_true')
    p.add_argument('--bin',type=Path,help='Optional valid SH7059 BIN, read-only')
    a=p.parse_args();run(a.source_root.resolve(),a.no_sanitizers,a.bin)
