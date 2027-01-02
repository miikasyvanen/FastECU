#pragma once
#include <QStringList>
#include <QByteArray>
class SerialPortActions {
public:
    bool open=false,readError=false,tcuFilter=false;
    int tcuReads=0;
    int opens=0,releases=0,reads=0;
    QByteArray request;
    bool wrongPid=false,badVin=false,noOptionalIds=false;
    int batches=0,extraFilters=0,clears=0;
    uint32_t tx=0,rx=0;
    bool add_iso15765_filter_checked(uint32_t source,uint32_t destination){
        ++extraFilters;
        if(open&&tx==0x7e0&&rx==0x7e8&&source==0x7e1&&destination==0x7e9)return tcuFilter=true;
        return open&&tx==0x7a2&&rx==0x7aa&&source==0x7e0&&destination==0x7e8;
    }
    struct RawIso15765Replies {explicit RawIso15765Replies(SerialPortActions &){}};
    bool isDirectConnection()const{return true;}
    bool stopSsmStream(bool &lost){lost=false;return open;}
    bool hasJ2534Route(const QString &port)const{return port!="Serial only";}
    bool is_serial_port_open()const{return open;}
    bool get_is_comm_busy()const{return false;}
    bool open_serial_port_checked(QString &){++opens;open=true;tcuFilter=false;return true;}
    bool release_serial_port_checked(){++releases;open=false;return true;}
    QList<QByteArray> scripted;
    bool ambiguousSsm=false;
    int clearWrites=0,storedReads=0;
    bool write_serial_frame_checked(const QByteArray &frame){request=frame;
        if(frame.mid(4)==QByteArray::fromHex("04")||frame.mid(4)==QByteArray::fromHex("14ffffff"))++clearWrites;
        if(frame.mid(4)==QByteArray::fromHex("03"))++storedReads;
        if(frame.left(4)==QByteArray::fromHex("000007E1"))return open&&(tx==0x7e1||tcuFilter);
        if(tx==0x7e1)return false;
        const bool identity=frame.mid(4,1)==QByteArray::fromHex("09")||frame.mid(4)==QByteArray::fromHex("22F190");
        const auto address=identity?0x7e0:tx;
        return open&&frame.left(4)==QByteArray::fromHex(address==0x7a2?"000007A2":"000007E0");}
    bool read_serial_frame_checked(uint16_t,QByteArray &reply){
        if(readError)return false;
        if(!scripted.isEmpty()){
            if(scripted.first()=="timeout"){reply.clear();return true;}
            reply=scripted.takeFirst();return reply!="failure";
        }
        const auto cmd=request.mid(4);
        const bool transmission=request.left(4)==QByteArray::fromHex("000007E1");
        const auto prefix=QByteArray::fromHex(transmission?"000007E9":"000007E8");
        if(cmd==QByteArray::fromHex("03")){reply=prefix+QByteArray::fromHex(transmission?"43010715":"43010171");return true;}
        if(cmd==QByteArray::fromHex("07")){reply=prefix+QByteArray::fromHex("4700");return true;}
        if(cmd==QByteArray::fromHex("0a")){reply=prefix+QByteArray::fromHex("4a00");return true;}
        if(cmd==QByteArray::fromHex("0101")){reply=prefix+QByteArray::fromHex("410181010000");return true;}
        if(cmd==QByteArray::fromHex("020000")){reply=prefix+QByteArray::fromHex("42000040000000");return true;}
        if(cmd==QByteArray::fromHex("020200")){reply=prefix+QByteArray::fromHex("4202000171");return true;}
        if(request.left(4)==QByteArray::fromHex("000007E1")){
            const auto body=request.mid(4);
            if(body==QByteArray::fromHex("AA"))reply=QByteArray::fromHex("000007E9EAA3100F92045C7018");
            else if(body==QByteArray::fromHex("A80000000E00000F")){reply=QByteArray::fromHex("000007E9E80FA0");++tcuReads;}
            else if(body==QByteArray::fromHex("0100"))reply=QByteArray::fromHex("000007E9410000100000");
            else if(body==QByteArray::fromHex("010C")){reply=QByteArray::fromHex("000007E9410C0FA0");++tcuReads;}
            else if(body.startsWith(char(9)))reply=QByteArray::fromHex("000007E97F0912");
            else return false;
            return true;
        }
        if(noOptionalIds&&request.mid(4,1)==QByteArray::fromHex("09")){
            reply=QByteArray::fromHex("000007E87F0912");return true;
        }
        if(request.endsWith(QByteArray::fromHex("0904"))){
            reply=QByteArray::fromHex("000007E8490401")+"LF9B200U"+QByteArray(8,0);return true;
        }
        if(request.endsWith(QByteArray::fromHex("0906"))){
            reply=QByteArray::fromHex("000007E84906010123ABCD");return true;
        }
        const auto service=request.mid(4);
        if(service==QByteArray::fromHex("22F190")){
            reply=QByteArray::fromHex("000007E862F190")+"TESTABC1234567890";return true;
        }
        if(service==QByteArray::fromHex("0902")){
            reply=QByteArray::fromHex("000007E8490201")+(badVin?"TESTABC123456789I":"TESTABC1234567890");return true;
        }
        const auto header=QByteArray::fromHex(rx==0x7aa?"000007AA":"000007E8");
        if(service==QByteArray::fromHex("1902ff")){reply=header+QByteArray::fromHex("5902ff0003350c");return true;}
        if(service==QByteArray::fromHex("14ffffff")){++clears;reply=header+QByteArray::fromHex("54");return true;}
        if(service==QByteArray::fromHex("04")){++clears;reply=header+QByteArray::fromHex("44");return true;}
        if(service==QByteArray::fromHex("a80000008e0000ae")){reply=header+QByteArray::fromHex(ambiguousSsm?"e8ffff":"e80101");return true;}
        if(service==QByteArray::fromHex("AA")){reply=header+QByteArray::fromHex("EAA3100F92045C7007");return true;}
        if(service==QByteArray::fromHex("A80000000E00000F")){reply=header+QByteArray::fromHex("E81F40");++reads;return true;}
        if(service==QByteArray::fromHex("1003")){reply=header+QByteArray::fromHex("5003003201F4");return true;}
        if(service==QByteArray::fromHex("22F182")){reply=header+QByteArray::fromHex("62F18292045C7007");return true;}
        if(service==QByteArray::fromHex("2C03")){reply=header+QByteArray::fromHex("6C03");return true;}
        if(service.startsWith(QByteArray::fromHex("2C02F300"))){reply=header+QByteArray::fromHex("6C02F300");return true;}
        if(service==QByteArray::fromHex("22F300")){reply=header+QByteArray::fromHex("62F30064");++batches;return true;}
        if(wrongPid){wrongPid=false;reply=QByteArray::fromHex("000007E8410D00");return true;}
        if(request.endsWith(QByteArray::fromHex("0100")))reply=QByteArray::fromHex("000007E8410000300000");
        else if(request.endsWith(QByteArray::fromHex("010b")))reply=QByteArray::fromHex("000007E8410b64");
        else if(request.endsWith(QByteArray::fromHex("010c")))reply=QByteArray::fromHex("000007E8410c1f40");
        else return false;
        ++reads;return true;
    }
    template<class T> void set_add_iso14230_header(const T &){}
    template<class T> void set_add_iso9141_header(const T &){}
    template<class T> void set_add_ssm_header(const T &){}
    template<class T> void set_can_speed(const T &){}
    template<class T> void set_is_29_bit_id(const T &){}
    template<class T> void set_is_can_connection(const T &){}
    template<class T> void set_is_iso14230_connection(const T &){}
    template<class T> void set_is_iso15765_connection(const T &){}
    void set_iso15765_destination_address(uint32_t value){rx=value;}
    void set_iso15765_source_address(uint32_t value){tx=value;}
    template<class T> void set_serial_port_baudrate(const T &){}
    template<class T> void set_serial_port_list(const T &){}
    template<class T> void set_serial_port_parity(const T &){}
};
