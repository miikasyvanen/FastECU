#pragma once
#include <QStringList>
#include <QByteArray>
class SerialPortActions {
public:
    bool open=false,readError=false;
    int opens=0,releases=0,reads=0;
    QByteArray request;
    struct RawIso15765Replies {explicit RawIso15765Replies(SerialPortActions &){}};
    bool isDirectConnection()const{return true;}
    bool is_serial_port_open()const{return open;}
    bool get_is_comm_busy()const{return false;}
    bool open_serial_port_checked(QString &){++opens;open=true;return true;}
    bool release_serial_port_checked(){++releases;open=false;return true;}
    bool write_serial_frame_checked(const QByteArray &frame){request=frame;return open;}
    bool read_serial_frame_checked(uint16_t,QByteArray &reply){
        if(readError)return false;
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
    template<class T> void set_iso15765_destination_address(const T &){}
    template<class T> void set_iso15765_source_address(const T &){}
    template<class T> void set_serial_port_baudrate(const T &){}
    template<class T> void set_serial_port_list(const T &){}
    template<class T> void set_serial_port_parity(const T &){}
};
