#include "ecu_logger_subuds.h"
#include "ecu_logger_history.h"
#include "ecu_logger_csv.h"
#include "ecu_logger_debuglog.h"
#include "ecu_logger_partfiles.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
using namespace ecu_logger;
int main() {
    int n=0;
    auto check=[&](bool ok){++n;if(!ok){std::cerr<<"Check "<<n<<" failed\n";std::abort();}};
    auto calc=[&](const std::string &e,double x,double expected){double v=0;check(evaluate(e,x,v)&&std::abs(v-expected)<1e-8);};
    auto invalid=[&](const std::string &e,double x){double v=0;check(!evaluate(e,x,v));};
    calc("x/4",8000,2000);calc("(x-40)*1.8+32",100,140);calc("x*0.08",150,12);
    calc("(x>>16)/32768",0x80000000u,1);calc("(x&65535)/256-128",0x80008000u,0);
    calc("(x>>8)/200",0x647f,0.5);calc("x/2-64",150,11);calc("x*100/255",255,100);
    calc("x*1e-3",12000,12);calc("x+-2",5,3);calc("-(x+2)",1,-3);calc("x/2/2",8,2);
    calc("2*(x+3)/5",7,4);calc("(x&0xFF)>>2",0x1234,13);calc("x|0x10",1,17);calc("x^3",7,4);calc("x<<31",1,2147483648.0);
    calc("x%4",9,1);calc("1 + 2 * 3",0,7);calc("(x>>4)&1",16,1);
    for(auto e:{"", "x/0", "x<<32", "x>>-1", "x&&1", "x||1", "x**2", "x;exit()", "1..2", "x+", "(x", "x)", "1e", "0x", "0x100000000", "x&1.2", "2/0", "1e309", "foo(x)", "x<1"})invalid(e,1);
    invalid(std::string(300,'1'),1);invalid(std::string(40,'(')+"x"+std::string(40,')'),1);invalid("x&1",-1);invalid("x",std::numeric_limits<double>::infinity());
    double v=0;check(decode(Bytes{0x1f,0x40},storage("uint16",1),v)&&v==8000);check(decode(Bytes{0xff},storage("int8",1),v)&&v==-1);check(decode(Bytes{0xff,0xff},storage("int16",2),v)&&v==-1);check(decode(Bytes{0x80,0,0},storage("int24",3),v)&&v==-8388608);check(decode(Bytes{0xff,0xff,0xff,0xff},storage("uint32",4),v)&&v==4294967295.0);check(decode(Bytes{0x80,0,0,0},storage("int32",4),v)&&v==-2147483648.0);check(decode(Bytes{0x3f,0x80,0,0},storage("float",4),v)&&v==1);check(!decode(Bytes{0x7f,0x80,0,0},storage("float",4),v));check(!decode(Bytes{1},storage("uint16",2),v));check(!decode(Bytes{1},storage("unknown",1),v));check(decode(Bytes{1,2},storage("",2),v)&&v==258);
    // <address bit="N">: single-bit test on the raw bytes read big-endian unsigned.
    {double bv=-1;
     check(bitTest(Bytes{0x80},7,bv)&&bv==1);check(bitTest(Bytes{0x7f},7,bv)&&bv==0);
     check(bitTest(Bytes{0x01},0,bv)&&bv==1);check(bitTest(Bytes{0x00},0,bv)&&bv==0);
     check(bitTest(Bytes{0x00,0x80},7,bv)&&bv==1);check(bitTest(Bytes{0x80,0,0,0},31,bv)&&bv==1);
     check(bitTest(Bytes{0x7f,0xff,0xff,0xff},31,bv)&&bv==0);check(bitTest(Bytes{},7,bv)&&bv==0);
     check(!bitTest(Bytes{0xff},-1,bv));check(!bitTest(Bytes{0xff},32,bv));check(!bitTest(Bytes{0xff},-8,bv));}
    check(ssmRequest({0xe,0xf})==Bytes({0xa8,0,0,0,0xe,0,0,0xf}));check(ssmRequest({}).empty());check(ssmRequest({0x1000000}).empty());check(ssmRequest({1,2,3,4,5}).empty());
    // A KKL may echo any prefix, including a header with a misleading length.
    const auto tx=ssmFrame(0x10,0xf0,{0xa8,1,0,0,0xe,0,0,0xf});
    const auto first=ssmFrame(0xf0,0x10,{0xe8,0x80,0x01});
    const auto second=ssmFrame(0xf0,0x10,{0xe8,0x20,0x02});
    for(std::size_t echo=0;echo<=tx.size();++echo){
        for(std::size_t split=0;split<first.size();++split){
            Bytes input(tx.begin(),tx.begin()+echo),out;
            input.insert(input.end(),first.begin(),first.begin()+split);
            check(!ssmPayload(input,0x10,0xf0,out));
            input.insert(input.end(),first.begin()+split,first.end());
            input.insert(input.end(),second.begin(),second.end());
            check(ssmPayload(input,0x10,0xf0,out)&&out==Bytes({0xe8,0x80,1}));
            check(ssmPayload(input,0x10,0xf0,out)&&out==Bytes({0xe8,0x20,2})&&input.empty());
        }
    }
    Bytes p;auto request=ssmFrame(0x10,0xf0,{0xa8,0,0,0,0xe});auto reply=ssmFrame(0xf0,0x10,{0xe8,0x19,0x00});Bytes stream{0,1};stream.insert(stream.end(),request.begin(),request.end());stream.insert(stream.end(),reply.begin(),reply.begin()+4);check(!ssmPayload(stream,0x10,0xf0,p));stream.insert(stream.end(),reply.begin()+4,reply.end());check(ssmPayload(stream,0x10,0xf0,p)&&p==Bytes({0xe8,0x19,0})&&stream.empty());reply.back()^=1;stream=reply;check(!ssmPayload(stream,0x10,0xf0,p));
    check(canPayload(canFrame(0x7e8,{0x41,0x0c,0x1f,0x40}),0x7e8,p)&&p==Bytes({0x41,0x0c,0x1f,0x40}));check(!canPayload(canFrame(0x7e9,{0x41,0x0c,0x1f,0x40}),0x7e8,p));check(!canPayload(Bytes{0,0,7,0xe8},0x7e8,p));
    check(obdSupported(Bytes{0x41,0,0x80,0x10,0,1},0,1));check(obdSupported(Bytes{0x41,0,0x80,0x10,0,1},0,12));check(obdSupported(Bytes{0x41,0,0x80,0x10,0,1},0,32));check(!obdSupported(Bytes{0x41,0,0x80,0x10,0,1},0,11));check(!obdSupported(Bytes{0x41,0,0x80,0x10,0},0,1));check(!obdSupported(Bytes{0x41,0x20,0xff,0xff,0xff,0xff},0,1));check(obdSupported(Bytes{0x41,0x20,0x80,0,0,0},32,33));check(!obdSupported(Bytes{0x41,0x20,0x80,0,0,0},32,32));
    check(valueBytes(Bytes{0x41,0x0c,0x1f,0x40},true,0x0c,2,p)&&p==Bytes({0x1f,0x40}));check(!valueBytes(Bytes{0x41,0x0c,0x1f},true,0x0c,2,p));check(!valueBytes(Bytes{0x41,0x0d,0x1f,0x40},true,0x0c,2,p));check(!valueBytes(Bytes{0x41,0x0c,0x1f,0x40,0},true,0x0c,2,p));
    check(valueBytes(Bytes{0x41,0x44,0x7e,0xac},true,0x44,2,p)&&p==Bytes({0x7e,0xac}));
    check(!valueBytes(Bytes{0x41,0x44,0x80},true,0x44,2,p));
    check(!valueBytes(Bytes{0x41,0x44,0x80,0,0x12,0x34},true,0x44,2,p));
    check(valueBytes(Bytes{0x41,0x24,0x80,0,0x12,0x34},true,0x24,2,p)&&p==Bytes({0x80,0}));
    check(valueBytes(Bytes{0x41,0x34,0x80,0,0x12,0x34},true,0x34,4,p)&&p.size()==4);check(valueBytes(Bytes{0xe8,1,2,3,4},false,0,4,p)&&p==Bytes({1,2,3,4}));check(!valueBytes(Bytes{0xe8,1,2},false,0,4,p));check(!valueBytes(Bytes{0xe7,1},false,0,1,p));check(!valueBytes(Bytes{},false,0,1,p));
    const Bytes init{0xea,0xa3,0x10,0x0f,0x92,0x04,0x5c,0x70,0x07,0xf3,0xfa,0xc9,0x8c,0x0b,0x83,0xfe};
    check(ssmEcuId(init,true)=="92045C7007");check(ssmEcuId(init,false).empty());
    auto kline=init;kline[0]=0xff;check(ssmEcuId(kline,false)=="92045C7007");
    for(std::size_t n=0;n<9;++n)check(ssmEcuId(Bytes(init.begin(),init.begin()+n),true).empty());
    auto bad=init;std::fill(bad.begin()+4,bad.begin()+9,0);check(ssmEcuId(bad,true).empty());std::fill(bad.begin()+4,bad.begin()+9,255);check(ssmEcuId(bad,true).empty());
    check(validEcuId("92045C7007"));check(!validEcuId("92045C700"));check(!validEcuId("92045c7007"));check(!validEcuId("92045X7007"));check(!validEcuId("0000000000"));check(!validEcuId("FFFFFFFFFF"));
    check(obdCvn({0x49,6,1,0x01,0x23,0xab,0xcd})=="0123ABCD");
    check(obdCvn({0x49,6,2,0,0,0,1,0xde,0xad,0xbe,0xef})=="00000001, DEADBEEF");
    for(const Bytes &invalid:std::vector<Bytes>{{},{0x49,6,0},{0x49,6,1,1,2,3},{0x49,6,2,1,2,3,4},{0x49,4,1,1,2,3,4}})
        check(obdCvn(invalid).empty());
    Bytes pair{0x49,4,2,'A'};pair.resize(19,0);pair.push_back('B');pair.resize(35,0);
    const std::string vinText="TESTABC1234567890";
    Bytes vin{0x49,2,1};vin.insert(vin.end(),vinText.begin(),vinText.end());
    check(vehicleVin(vin)==vinText&&vehicleVin(vin,true).empty());
    for(auto c:Bytes{0,0xff,'I','O','Q',' ','a'}){
        Bytes bad=vin;bad[7]=c;check(vehicleVin(bad).empty());
    }
    Bytes blank(20,'0');blank[0]=0x49;blank[1]=2;blank[2]=1;check(vehicleVin(blank).empty());
    vin[2]=2;check(vehicleVin(vin).empty());
    vin[0]=0x62;vin[1]=0xf1;vin[2]=0x90;
    check(vehicleVin(vin,true)==vinText&&vehicleVin(vin).empty());
    vin[2]=0x82;check(vehicleVin(vin,true).empty());vin[2]=0x90;
    vin.push_back(0);check(vehicleVin(vin,true).empty());
    vin.resize(19);check(vehicleVin(vin,true).empty());
    check(obdCalId(pair)=="A, B");
    check(obdCalId({0x49,4,1,'L','F','6','A','2','0','0','A',0,0,0,0,0})=="LF6A200A");
    check(obdCalId({0x49,4,1,'L','F','9','D','0','0','0','d',' ',' '})=="LF9D000d");
    for(const Bytes &invalid:std::vector<Bytes>{{},{0x49,4,1},{0x49,4,1,0},{0x49,4,1,'A',0,'B'},{0x49,4,2,'A'},{0x49,5,1,'A'},{0x49,4,1,0x80}})check(obdCalId(invalid).empty());
    check(ssmAdvertised(init,8,7));check(!ssmAdvertised(init,8,2));check(ssmAdvertised(init,9,1));
    check(!ssmAdvertised(init,7,0));check(!ssmAdvertised(init,8,8));check(!ssmAdvertised(init,8,-1));check(!ssmAdvertised(init,100,0));
    check(ssmAvailable(init,"92045C7007",{},-1,-1));check(ssmAvailable(init,"92045C7007",{"C000A04007","92045C7007"},-1,-1));
    check(!ssmAvailable(init,"92045C7007",{"C000A04007"},-1,-1));check(!ssmAvailable(init,"",{},-1,-1));check(!ssmAvailable(init,"92045C7007",{},8,-1));check(!ssmAvailable(init,"92045C7007",{},8,2));check(ssmAvailable(init,"92045C7007",{},8,7));
    check(csvCell("a,b\"c")=="\"a,b\"\"c\"");
    check(subudsEcuId({0x62,0xf1,0x82,0xbb,0x2c,0xa0,0x71,7,0})=="BB2CA07107");
    check(subudsEcuId({0x62,0xf1,0x82,0,0,0,0,0}).empty());
    check(subudsEcuId({0x62,0xf1,0x81,1,2,3,4,5}).empty());
    auto le=storage("float",4);le.littleEndian=true;
    check(decode({0,0,0x80,0x3f},le,v)&&v==1);
    SubudsPlan plan;
    std::vector<Bytes> out;
    check(plan.build({{0xffffffff},{0x51802394,0x51802395},{0x51802395}},false));
    check(plan.unpack({0x62,0xf3,0,0xaa,0xbb,0xcc},out)&&out==std::vector<Bytes>{{0xcc},{0xaa,0xbb},{0xbb}});
    std::vector<std::vector<uint32_t>> channels;
    for(unsigned i=0;i<11;++i)channels.push_back({i*4});
    check(plan.build(channels,false)&&plan.request==Bytes{0x22,0xf3,0,0xf3,1});
    Bytes batchReply={0x62,0xf3,0,0,1,2,3,4,5,6,7,8,9,0xf3,1,10};
    check(plan.unpack(batchReply,out)&&out[10]==Bytes{10});
    batchReply[14]=0;check(!plan.unpack(batchReply,out)&&out.empty());
    for(unsigned i=11;i<111;++i)channels.push_back({i*4});
    check(!plan.build(channels,true)&&plan.request.empty());
    check(plan.build(channels,false)&&plan.definitions.size()==12);
    channels.clear();for(unsigned i=0;i<101;++i)channels.push_back({i});
    check(plan.build(channels,false)&&plan.definitions[0][9]==100&&plan.definitions[0][14]==1);
    History history;
    for(int i=0;i<3500;++i)appendLive(history,{i/100.,{double(i)}});
    check(history.size()==3000&&history.front().seconds==5);
    check(nearest(history,6.001)==100&&nearest(history,-1)==0&&nearest(history,40)==2999);
    appendLive(history,{150,{42}});
    check(history.front().seconds==30&&history.size()==501);
    ChannelStats stats;
    stats.add(std::numeric_limits<double>::quiet_NaN());stats.add(-1);stats.add(3);
    check(stats.count==2&&stats.low==-1&&stats.high==3&&stats.mean==1);
    LogReader csv;
    check(csv.read("\xef\xbb\xbfTime (s),\"Speed, RPM\",\"A\"\"B\"\r\n")&&csv.names[1]=="A\"B");
    check(csv.read("0.125,1200,")&&csv.points.front().seconds==0.125&&std::isnan(csv.points[0].values[1]));
    check(!csv.read("0.100,1300,1")&&!csv.read("0.150,1300")&&!csv.read("0.150,inf,2"));
    check(!csv.read("0.15,\"unclosed,1")&&csv.points.size()==1);
    LogReader rr;
    check(rr.read("Time (msec);RPM;Boost")&&rr.read("125;1234;-0,34"));
    check(rr.points.front().seconds==0.125&&rr.points.front().values[1]==-0.34);
    LogReader clock;
    check(clock.read("Time\tRPM")&&clock.read("23:59:59.950\t1000")&&clock.read("00:00:00.050\t1024"));
    check(std::abs(clock.points.back().seconds-0.1)<1e-8);
    check(!clock.read("25:10:01.000\t50"));
    LogReader subaru;
    check(subaru.read("Time,RPM,Load,\r\n")&&subaru.names.size()==2);
    check(subaru.read("0, 700, 0.3,")&&subaru.read("250, 800, 0.4,"));
    check(subaru.points.back().seconds==0.25&&subaru.points.back().values[1]==0.4);
    check(!subaru.read("500,900,0.5,999")&&!subaru.read("500,900,"));
    check(subaru.read("500,900,,")&&std::isnan(subaru.points.back().values[1]));
    check(!subaru.read("00:00:01.000,900,0.6,"));
    LogReader ambiguous;
    check(ambiguous.read("Time,RPM")&&!ambiguous.read("250,800"));
    LogReader invalidCsv;
    check(!invalidCsv.read("Time (minutes),RPM")&&!invalidCsv.read(std::string(65537,'z')));
    // Debug log sink: capped appends with rotation, flattened newlines,
    // silence after close, and drops only when rotation is disabled.
    {
        const std::string path="ecu_logger_debuglog_core_test.tmp";
        for(const std::string &s:{path,path+".1",path+".2",path+".3"})std::remove(s.c_str());
        DebugLog log;
        check(!log.open("/nonexistent-directory-xyz/debug.log"));
        check(!log.open(path,0));
        check(!log.open(path,200,-1));
        check(log.open(path,200));
        check(log.isOpen()&&log.dropped()==0&&log.rotations()==0&&!log.failed()&&log.path()==path);
        log.write("[00:00:00.000] event: first");
        log.write("line with\nembedded newline");
        check(log.dropped()==0);
        log.close();
        check(!log.isOpen());
        log.write("after close");
        std::ifstream in(path);
        const std::string content((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
        check(content=="[00:00:00.000] event: first\nline with embedded newline\n");
        // Overflow rotates the full file to .1 and starts a fresh one.
        check(log.open(path,30));
        log.write("01234567890123456789");
        log.write("abcdefghijklmnopqrst");
        check(log.rotations()==1&&log.dropped()==0&&!log.failed()&&log.bytes()==21);
        log.close();
        std::ifstream rotated(path+".1");
        const std::string old((std::istreambuf_iterator<char>(rotated)),std::istreambuf_iterator<char>());
        check(old=="01234567890123456789\n");
        std::ifstream fresh(path);
        const std::string text((std::istreambuf_iterator<char>(fresh)),std::istreambuf_iterator<char>());
        check(text=="abcdefghijklmnopqrst\n");
        for(const std::string &s:{path,path+".1",path+".2",path+".3"})std::remove(s.c_str());
        // With rotation disabled (maxBackups 0) an overflow drops the record.
        check(log.open(path,30,0));
        log.write("01234567890123456789");
        log.write("01234567890123456789");
        check(log.dropped()==1&&log.bytes()==21&&log.rotations()==0);
        log.close();
        std::ifstream again(path);
        const std::string last((std::istreambuf_iterator<char>(again)),std::istreambuf_iterator<char>());
        check(last=="01234567890123456789\n");
        for(const std::string &s:{path,path+".1",path+".2",path+".3"})std::remove(s.c_str());
        // Review P0-1: a failed rotation must never destroy the original.
        {
            // The move of the current file to .1 fails: the original stays intact.
            const std::string p1="ecu_logger_debuglog_movefail.tmp";
            DebugLog log;
            DebugLog::Ops bad;
            bad.rename=[p1](const std::string &from,const std::string &){
                return from==p1?-1:1;   // backup shift: missing (normal); main move: error
            };
            check(log.open(p1,30,3,bad));
            log.write("01234567890123456789");
            log.write("abcdefghijklmnopqrst");   // overflow -> rotation aborts
            check(log.dropped()==1&&log.failed()&&log.rotations()==0&&!log.isOpen());
            log.close();
            std::ifstream in(p1);
            const std::string kept((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
            check(kept=="01234567890123456789\n");   // not truncated
            std::remove(p1.c_str());
            // A backup-shift error (other than missing) also aborts before the
            // current file is touched.
            const std::string p2="ecu_logger_debuglog_shiftfail.tmp";
            DebugLog log2;
            DebugLog::Ops bad2;
            bad2.rename=[](const std::string&,const std::string&){return -1;};
            check(log2.open(p2,30,3,bad2));
            log2.write("01234567890123456789");
            log2.write("abcdefghijklmnopqrst");
            check(log2.dropped()==1&&log2.failed()&&log2.rotations()==0);
            log2.close();
            std::ifstream in2(p2);
            const std::string kept2((std::istreambuf_iterator<char>(in2)),std::istreambuf_iterator<char>());
            check(kept2=="01234567890123456789\n");
            std::remove(p2.c_str());
            // The move succeeds but the fresh file cannot be opened: the data
            // survives in .1 instead of being truncated away. The first sink
            // (the initial open) works; every later one fails.
            const std::string p3="ecu_logger_debuglog_reopenfail.tmp";
            DebugLog log3;
            DebugLog::Ops bad3;
            int sinkCalls=0;
            bad3.createSink=[&sinkCalls] {
                ++sinkCalls;
                if(sinkCalls==1)return static_cast<DebugLogSink*>(new StdFileSink());
                struct Failing : DebugLogSink {
                    bool open(const std::string&,bool){return false;}
                    bool write(const std::string&){return false;}
                    bool close(){return true;}
                };
                return static_cast<DebugLogSink*>(new Failing());
            };
            check(log3.open(p3,30,3,bad3));
            log3.write("01234567890123456789");
            log3.write("abcdefghijklmnopqrst");   // move OK, fresh open fails
            check(log3.rotations()==1&&log3.dropped()==1&&log3.failed()&&!log3.isOpen());
            log3.close();
            std::ifstream in3(p3+".1");
            const std::string saved((std::istreambuf_iterator<char>(in3)),std::istreambuf_iterator<char>());
            check(saved=="01234567890123456789\n");
            std::remove(p3.c_str());std::remove((p3+".1").c_str());
            // Review tail: a record larger than the whole cap is kept after
            // rotation (never dropped for size); the fresh file may exceed the
            // cap by exactly that record. With rotation disabled it is dropped
            // and counted like any other record that cannot fit.
            const std::string p4="ecu_logger_debuglog_oversize.tmp";
            const std::string big(100,'X');
            {
                DebugLog log4;
                check(log4.open(p4,30,3));
                log4.write(big);
                check(log4.rotations()==1&&!log4.failed()&&log4.dropped()==0);
                // close() flushes the sink; the kept record is on disk after it.
                log4.close();
                std::ifstream in4(p4);
                const std::string saved4((std::istreambuf_iterator<char>(in4)),std::istreambuf_iterator<char>());
                check(saved4==big+"\n");
                std::remove(p4.c_str());
                for(int i=1;i<=3;++i)std::remove((p4+"."+std::to_string(i)).c_str());
            }
            {
                DebugLog log5;
                check(log5.open(p4,30,0));
                log5.write(big);
                check(log5.dropped()==1&&!log5.failed()&&log5.rotations()==0);
                log5.close();
                std::remove(p4.c_str());
                for(int i=1;i<=3;++i)std::remove((p4+"."+std::to_string(i)).c_str());
            }
            // Review S04: the final flush result is checked and latched, the
            // sink is owned exclusively (no copies; the destructor flushes).
            static_assert(!std::is_copy_constructible<DebugLog>::value,"DebugLog must not be copyable");
            static_assert(!std::is_copy_assignable<DebugLog>::value,"DebugLog must not be copy-assignable");
            {
                const std::string p6="ecu_logger_debuglog_flushfail.tmp";
                struct FlushFailing : DebugLogSink {
                    bool open(const std::string&,bool){return true;}
                    bool write(const std::string&){return true;}
                    bool close(){return false;}   // buffered records lost
                };
                DebugLog::Ops ops6;
                ops6.createSink=[] { return static_cast<DebugLogSink*>(new FlushFailing()); };
                DebugLog log6;
                check(log6.open(p6,1000,3,ops6));
                log6.write("buffered record");
                check(!log6.failed());
                check(!log6.close());          // flush failure reported
                check(log6.failed());          // ... and latched for the UI
                // A closed-again call stays honest and does not crash.
                check(!log6.close()||log6.failed());
                std::remove(p6.c_str());
            }
            {
                // The destructor flushes what close() was not asked for.
                const std::string p7="ecu_logger_debuglog_dtorflush.tmp";
                {
                    DebugLog log7;
                    check(log7.open(p7,1000,3));
                    log7.write("flushed by destructor");
                }
                std::ifstream in7(p7);
                const std::string saved7((std::istreambuf_iterator<char>(in7)),std::istreambuf_iterator<char>());
                check(saved7=="flushed by destructor\n");
                std::remove(p7.c_str());
            }
        }
    }
    // Partial log recovery naming.
    {
        const auto none=[](const std::string&){return false;};
        const auto exists=[](const std::string&p){return p=="C:\\logs\\X.csv"||p=="/logs/Y.csv";};
        check(partialRecoveryName("C:\\logs\\X.csv.part","STAMP",none)=="C:\\logs\\X.csv");
        check(partialRecoveryName("X.part","STAMP",none)=="X.csv");
        check(partialRecoveryName("X.CSV.PART","STAMP",none)=="X.csv");
        check(partialRecoveryName("logs/backup.part","STAMP",none)=="logs/backup.csv");
        check(partialRecoveryName("/logs/Y.csv.part","STAMP",exists)=="/logs/Y.recovered_STAMP.csv");
        check(partialRecoveryName("X.csv","STAMP",none).empty());
        check(partialRecoveryName("X.txt","STAMP",none).empty());
        check(partialRecoveryName(".part","STAMP",none).empty());
        check(partialRecoveryName("part","STAMP",none).empty());
        check(partialRecoveryName("","STAMP",none).empty());
    }
    // Backup naming for recovered originals: never overwrite an existing one.
    {
        const auto none=[](const std::string&){return false;};
        const auto hasFirst=[](const std::string&p){return p=="X.csv.part.recovered";};
        const auto hasFirstTwo=[](const std::string&p){return p=="X.csv.part.recovered"||p=="X.csv.part.recovered.1";};
        check(uniqueBackupName("X.csv.part",none)=="X.csv.part.recovered");
        check(uniqueBackupName("C:\\logs\\X.csv.part",none)=="C:\\logs\\X.csv.part.recovered");
        check(uniqueBackupName("X.CSV.PART",none)=="X.CSV.PART.recovered");
        check(uniqueBackupName("X.csv.part",hasFirst)=="X.csv.part.recovered.1");
        check(uniqueBackupName("X.csv.part",hasFirstTwo)=="X.csv.part.recovered.2");
        check(uniqueBackupName("X.csv",none).empty());
        check(uniqueBackupName(".part",none).empty());
        check(uniqueBackupName("",none).empty());
        // Review R15: the recovered CSV name stays unique too - repeated
        // recovery within one second (same stamp) walks .1, .2, ...
        const auto hasTarget=[](const std::string&p){return p=="X.csv";};
        const auto hasStamp=[](const std::string&p){return p=="X.csv"||p=="X.recovered_STAMP.csv";};
        const auto hasStamp1=[](const std::string&p){return p=="X.csv"||p=="X.recovered_STAMP.csv"||p=="X.recovered_STAMP.1.csv";};
        check(partialRecoveryName("X.csv.part","STAMP",hasTarget)=="X.recovered_STAMP.csv");
        check(partialRecoveryName("X.csv.part","STAMP",hasStamp)=="X.recovered_STAMP.1.csv");
        check(partialRecoveryName("X.csv.part","STAMP",hasStamp1)=="X.recovered_STAMP.2.csv");
        const auto hasDirTarget=[](const std::string&p){return p=="C:/logs/X.csv";};
        check(partialRecoveryName("C:/logs/X.csv.part","STAMP",none)=="C:/logs/X.csv");
        check(partialRecoveryName("C:/logs/X.csv.part","STAMP",hasDirTarget)=="C:/logs/X.recovered_STAMP.csv");
    }
    // Partial log recovery: CSV structure validation, corrupt-tail removal,
    // header quoting and explicit malformed-interior reporting (review H10).
    {
        std::string cleaned;int dropped=0,rows=0,malformed=0;
        // A clean file is kept verbatim.
        check(sanitizePartialCsv("Time (s),RPM\n0.0,800\n0.5,900\n",cleaned,dropped,rows,malformed));
        check(cleaned=="Time (s),RPM\n0.0,800\n0.5,900\n"&&dropped==0&&rows==2&&malformed==0);
        // An unterminated last line is a partial write: drop it.
        check(sanitizePartialCsv("Time (s),RPM\n0.0,800\n0.5,9",cleaned,dropped,rows,malformed));
        check(cleaned=="Time (s),RPM\n0.0,800\n"&&dropped==1&&rows==1&&malformed==0);
        // A trailing line with the wrong field count is dropped.
        check(sanitizePartialCsv("h1,h2\n1,2\n3,4,5\n",cleaned,dropped,rows,malformed));
        check(cleaned=="h1,h2\n1,2\n"&&dropped==1&&rows==1&&malformed==0);
        // Header only (no data rows) is valid.
        check(sanitizePartialCsv("Time (s),RPM\n",cleaned,dropped,rows,malformed));
        check(cleaned=="Time (s),RPM\n"&&dropped==0&&rows==0&&malformed==0);
        // Empty input, a blank header and an unbalanced (cut mid-field) header
        // are rejected.
        check(!sanitizePartialCsv("",cleaned,dropped,rows,malformed));
        check(!sanitizePartialCsv("\n",cleaned,dropped,rows,malformed));
        check(!sanitizePartialCsv("Time (s),\"RPM\n0.0,800\n",cleaned,dropped,rows,malformed));
        // CRLF endings are normalised; a quoted header field containing a comma counts as one.
        check(sanitizePartialCsv("Time (s),\"Bank 1, A/F\"\r\n0.0,14.7\r\n",cleaned,dropped,rows,malformed));
        check(cleaned=="Time (s),\"Bank 1, A/F\"\n0.0,14.7\n"&&dropped==0&&rows==1&&malformed==0);
        // Interior malformed lines are kept so the time sequence survives, but
        // they are reported: wrong field count or unbalanced quoting.
        check(sanitizePartialCsv("h1,h2\n1,2,3\n4,5\n",cleaned,dropped,rows,malformed));
        check(cleaned=="h1,h2\n1,2,3\n4,5\n"&&dropped==0&&rows==2&&malformed==1);
        check(sanitizePartialCsv("h1,h2\n1,\"2\n4,5\n",cleaned,dropped,rows,malformed));
        check(cleaned=="h1,h2\n1,\"2\n4,5\n"&&dropped==0&&rows==2&&malformed==1);
        // An unterminated tail plus a wrong-count last complete line are both removed.
        check(sanitizePartialCsv("h1,h2\n1,2\n3,4,5\n6",cleaned,dropped,rows,malformed));
        check(cleaned=="h1,h2\n1,2\n"&&dropped==2&&rows==1&&malformed==0);
    }
    std::cout<<"PASS "<<n<<" logger conversion, framing, bitmap, CSV, debug log and partial log assertions\n";
}
