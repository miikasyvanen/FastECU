#!/usr/bin/env python3
"""Offline C++11/UBSan tests of profiles, correction, and production document protocol adapter.
Optional: --templates read-templates.zip --fixture definition.xml image.bin
No real ROM or external XML is bundled. No Qt GUI or ECU is exercised.
"""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--templates', type=Path)
parser.add_argument('--fixture', nargs=2, type=Path, action='append', default=[])
args = parser.parse_args()
profiles = [('SH7059', 'sub_ecu_hitachi_sh7059_can', 'SH7059', 0x180000, 0x8000),
            ('SH72543R', 'sub_ecu_hitachi_sh72543r_can', 'SH72543R', 0x200000, 0x6000),
            ('SH72544R', 'sub_ecu_hitachi_sh72544r_can_2_5mb', 'SH72544R', 0x280000, 0x6000)]
root = ET.parse(ROOT / 'config/protocols.cfg').getroot()
protocols = {p.get('name'): p for p in root.findall('./protocols/protocol')}
vehicles = root.findall('./car_models/car_model')
for model, protocol, mcu, size, start in profiles:
    assert protocols[protocol].findtext('mcu') == mcu
    assert protocols[protocol].findtext('checksum') == 'yes'
    assert any(v.findtext('protocol') == protocol for v in vehicles)
    assert protocols[protocol].findtext('test_write') == 'yes'

source = (ROOT / 'file_actions.cpp').read_text()
start = source.index('static const rom_checksum_profile::Profile *document_hitachi_profile(')
adapter = source[start:source.index('FileActions::EcuCalDefStructure *FileActions::open_subaru_rom_file(', start)]
start = source.index('static bool confirm_uncorrected_save(')
adapter += source[start:source.index('FileActions::EcuCalDefStructure *FileActions::checksum_correction_for_protocol(', start)]
# Exercise the exact function rather than reimplementing its decisions in Python.
assert 'inspect_hitachi_checksum_profile(*ecuCalDef, *configValues);' in source
assert source.index('inspect_hitachi_checksum_profile(*ecuCalDef, *configValues);') < source.index('const int row = document_protocol_index(*ecuCalDef);')
assert 'rom_checksum_profile::definitionAliases(flash_protocol_alias.at(i).toStdString())' in source
assert 'Checksum (current ROM bytes)' in (ROOT / 'calibration_treewidget.cpp').read_text()
assert 'checksumProfileStatus' in (ROOT / 'file_actions.h').read_text()
assert 'rom_checksum_profile.h' in (ROOT / 'FastECU.pro').read_text()
opening = source[source.index('FileActions::EcuCalDefStructure *FileActions::open_subaru_rom_file('):source.index('static bool rom_range_may_overlap(')]
assert 'configValues->flash_protocol_selected_id =' not in opening
assert 'configValues->flash_protocol_selected_mcu =' not in opening
assert 'checksum_correction_for_protocol(&output, method,' in adapter
assert 'FullRomData.' in adapter

CPP = r'''
#include "rom_checksum_profile.h"
#include "kernelmemorymodels.h"
#include <algorithm>
#include <cassert>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <vector>
using namespace rom_checksum_profile;
static unsigned count=0;
static void check(bool b){++count;if(!b){std::cerr<<"Check "<<count<<" failed\n";std::abort();}}
static void put(std::string &a,std::size_t p,std::uint16_t v){a.at(p)=char(v>>8);a.at(p+1)=char(v);}
static std::uint16_t independent(const std::string &a,std::size_t start){std::uint64_t sum=0;for(auto i=start;i<a.size();i+=2)sum+=unsigned(static_cast<unsigned char>(a[i]))*256+static_cast<unsigned char>(a[i+1]);return std::uint16_t(sum);}
static std::string image(const Profile &p){
    std::string a(p.size,'\0');put(a,p.start,0x5555);put(a,a.size()-14,0xAAAA);
    a.replace(0x19040,8,"TEST1234");a.replace(0x2F675,8,"TEST1234");
    if(p.algorithm==Algorithm::Hitachi7059){put(a,0x400,0x1234);put(a,0x8010,0x1234);a.replace(0x404,11,"ABCDEFGHIJK");a.replace(0x8014,11,"ABCDEFGHIJK");}
    else{put(a,0x6C,0x0102);put(a,0x6010,0x0102);}
    put(a,a.size()-2,std::uint16_t(checksumTarget-independent(a,p.start)));return a;
}
static Result verify(const Profile &p,const std::string &a){return inspect(p,a.data(),a.size());}
static void core(){
    const std::string generic="subaruhitachi";
    check(definitionAliases("a,b")=="a,b");check(definitionAliases("a,subaruhitachi,b")=="a,b");
    check(definitionAliases("subaruhitachi")==std::string(1,'\x01'));
    check(definitionAliases("subaruhitachi,subaruhitachi")==std::string(1,'\x01'));
    check(definitionAliases("a,,b")=="a,,b");check(definitionAliases("")=="");
    for(const auto &p:profiles){
        check(knownMethod(p.protocol));check(knownMethod(generic));
        check(resolve("subaru",generic,p.memmodel,"",p.size)==&p);
        check(resolve("",p.protocol,p.mcu,p.protocol,p.size)==&p);
        check(resolve("subaru",generic,p.memmodel,generic,p.size)==&p);
        check(!resolve("mitsubishi",generic,p.memmodel,generic,p.size));
        check(!resolve("subaru",generic,"",generic,p.size));
        check(!resolve("subaru",generic,p.memmodel,"none",p.size));
        check(!resolve("subaru","subarucand",p.memmodel,"",p.size));
        check(!resolve("subaru",generic,p.memmodel,"",p.size+1));
        check(definitionAliases(std::string("a,")+p.protocol+",b")=="a,b");
        for(const auto &q:profiles){
            check((resolve("subaru",p.protocol,q.memmodel,"",q.size)==&p)==(&p==&q));
            check((resolve("subaru",generic,p.memmodel,q.protocol,p.size)==&p)==(&p==&q));
            check((resolve("subaru",generic,p.memmodel,"",q.size)==&p)==(&p==&q));
        }
        {bool geometry=false;for(const auto &d:flashdevices)if(d.name&&std::string(d.name)==p.mcu&&d.romsize==p.size)geometry=true;check(geometry);}
        auto a=image(p);const auto before=a;
        check(correct(p,&a[0],a.size())==Correction::Unchanged&&a==before);
        a[p.start+0x100]^=1;const auto modified=a;
        const auto correction=correct(p,&a[0],a.size());
        check(correction==Correction::Corrected);check(independent(a,p.start)==0x5AA5);check(a.substr(0,p.size-2)==modified.substr(0,p.size-2));check(correct(p,&a[0],a.size())==Correction::Unchanged);
        a=before;a[p.start]^=1;const auto invalid=a;
        check(correct(p,&a[0],a.size())==Correction::InvalidLayout&&a==invalid);a=before;
        check(verify(p,a).state==State::Pass);check(verify(p,a).sum==0x5AA5);check(a==before);
        check(matchesIdentity(a.data(),a.size(),"2f675","TEST1234"));check(matchesIdentity(a.data(),a.size(),"0X2F675","TEST1234"));
        for(const auto &bad:{"", "-1", "+2f675", "2f675z", "0x", "ffffffffffffffffffffffffffff", " 2f675", "280000"})check(!matchesIdentity(a.data(),a.size(),bad,"TEST1234"));
        check(!matchesIdentity(a.data(),a.size(),"2f675","WRONG123"));check(!matchesIdentity(a.data(),a.size(),"2f675","TEST123"));check(!matchesIdentity(nullptr,a.size(),"2f675","TEST1234"));
        check(!matchesIdentity(a.data(),0,"0","TEST1234"));
        for(auto pos:{p.start+0x100,p.size-1}){a[pos]^=1;check(verify(p,a).state==State::Fail);check(verify(p,a).sum==independent(a,p.start));a=before;}
        a[0x100]^=1;check(verify(p,a).state==State::Pass);a=before;
        std::vector<std::size_t> markers={p.start,p.size-14};
        if(p.algorithm==Algorithm::Hitachi7059)markers.insert(markers.end(),{0x400,0x8010,0x404,0x8014});else markers.insert(markers.end(),{0x6C,0x6010});
        for(auto pos:markers){a[pos]^=1;check(verify(p,a).state==State::InvalidLayout);a=before;}
        if(p.algorithm==Algorithm::Hitachi7059){
            a[0x19040]=0;check(verify(p,a).state==State::InvalidLayout);a=before;
            a.replace(0x19040,8,8,'\0');a.replace(0x18FC4,8,"TEST1234");
            check(correct(p,&a[0],a.size())==Correction::Corrected||verify(p,a).state==State::Pass);
            check(verify(p,a).state==State::Pass);a=before;
            check(resolve("subaru",generic,"SH7059_HITACHI",generic,p.size)==&p);
        }
        a.resize(p.size-1);check(verify(p,a).state==State::InvalidLayout);a=before;
        check(inspect(p,nullptr,p.size).state==State::InvalidLayout);
        check(inspect(p,a.data(),0).state==State::InvalidLayout);
        const ProtocolEntry correct{p.protocol,"subaru",p.mcu,"yes"};
        check(registration(p,{correct})==Registration::Available);check(registration(p,{correct,correct})==Registration::Available);
        check(registration(p,{})==Registration::Missing);
        {
            for(const auto &bad:{ProtocolEntry{p.protocol,"mitsubishi",p.mcu,"yes"},ProtocolEntry{p.protocol,"subaru","wrong","yes"},ProtocolEntry{p.protocol,"subaru",p.mcu,"no"}})check(registration(p,{correct,bad})==Registration::Conflict);
            check(registration(p,{{p.protocol,"subaru",p.mcu,"prewrite"}})==Registration::Available);
        }
    }
    check(!knownMethod("sub_ecu_denso_sh7059_can_diesel"));check(!knownMethod("subaruhitachi_se"));
    std::cout<<"PASS: "<<count<<" core profile, metadata, bounds, marker, alias and checksum assertions\n";
}

// Minimal Qt doubles for the exact adapter above; not a native Qt build.
using qulonglong=unsigned long long;
using QLatin1Char=char;
struct QStringList;
struct QString:std::string{
    using std::string::string;
    QString()=default;QString(const std::string&s):std::string(s){}
    static QString fromLatin1(const char*s){return s;}
    std::string toStdString()const{return *this;}
    bool isEmpty()const{return empty();}
    QString trimmed()const{auto a=find_first_not_of(" \t\r\n"),b=find_last_not_of(" \t\r\n");return a==npos?QString():QString(substr(a,b-a+1));}
    QString toLower()const{QString s=*this;for(auto &c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;}
    QString arg(const QString &v)const{QString s=*this;for(char c='1';c<='9';++c){auto key=std::string("%")+c;auto pos=s.find(key);if(pos!=npos){s.replace(pos,2,v);break;}}return s;}
    QString arg(qulonglong n,int width,int base,QLatin1Char fill=' ')const{std::ostringstream s;if(base==16)s<<std::hex;s<<std::setw(width)<<std::setfill(fill)<<n;return arg(QString(s.str()));}
    QStringList split(char c)const;
};
struct QStringList:std::vector<QString>{
    using std::vector<QString>::vector;
    int size()const{return int(std::vector<QString>::size());}
    QString value(int i)const{return i>=0&&i<size()?at(std::size_t(i)):QString();}
    bool contains(const QString &s)const{return std::find(begin(),end(),s)!=end();}
    void replace(int i,const QString &s){at(std::size_t(i))=s;}
};
QStringList QString::split(char c)const{QStringList out;std::size_t start=0;for(;;){auto end=find(c,start);out.push_back(substr(start,end==npos?end:end-start));if(end==npos)return out;start=end+1;}}
struct QByteArray{std::string bytes;std::size_t size()const{return bytes.size();}const char*constData()const{return bytes.data();}char*data(){return bytes.empty()?nullptr:&bytes[0];}};
struct QObject{static QString tr(const char *s){return s;}};
struct QWidget:QObject{};
struct QMessageBox{enum {Save=1,Cancel=2};static int answer,questions,warnings;static int question(QWidget*,QString,QString,int,int){++questions;return answer;}static void warning(QWidget*,QString,QString){++warnings;}};
int QMessageBox::answer=QMessageBox::Cancel;int QMessageBox::questions=0;int QMessageBox::warnings=0;
#define emit
struct FileActions:QWidget{
    enum {XmlId,InternalIdAddress,InternalIdString,EcuId,Make,Market,Model,SubModel,Transmission,Year,FlashMethod,MemModel,ChecksumModule,RomBase,FileSize,DefFile};
    struct EcuCalDefStructure{
        QStringList RomInfo=QStringList(16," ");
        QString RomId,definitionFlashMethod,definitionChecksumModule,checksumDocumentMethod,inspectorXmlMethod,inspectorXmlModule,checksumProfileProtocol,checksumProfileAlgorithm,checksumProfileStatus,McuType;
        QByteArray FullRomData;
        bool use_ecuflash_definition=true,use_romraider_definition=false,identity=true;
        bool inspectorIdentityValid(const QByteArray&)const{return identity;}
    };
    struct ConfigValuesStructure{
        QStringList flash_protocol_protocol_name,flash_protocol_original_alias,flash_protocol_make,flash_protocol_mcu,flash_protocol_checksum,flash_protocol_id,flash_protocol_read,flash_protocol_write,flash_protocol_test_write,flash_protocol_flash_transport,flash_protocol_log_transport,flash_protocol_log_protocol,flash_protocol_kernel,flash_protocol_kernel_addr;
        QString flash_protocol_selected_id,flash_protocol_selected_protocol_name,flash_protocol_selected_mcu,flash_protocol_selected_make,flash_protocol_selected_checksum;
    } ConfigValuesStruct;
    int legacyCalls=0,logs=0;QString legacyMethod,legacyMcu;
    void LOG_I(QString,bool,bool){++logs;}
    int document_protocol_index(const EcuCalDefStructure&)const;
    bool document_manual_protocol_allowed(const EcuCalDefStructure&,int)const;
    void refresh_document_checksum(EcuCalDefStructure&);
    bool checksum_document(EcuCalDefStructure&);
    EcuCalDefStructure*checksum_correction(EcuCalDefStructure*,bool=false);
    EcuCalDefStructure*checksum_correction_for_protocol(EcuCalDefStructure*cal,const QString&method,const QString&,const QString&,const QString&mcu,bool){++legacyCalls;legacyMethod=method;legacyMcu=mcu;return cal;}
};
'''
CPP += '\n' + adapter + '\n'
CPP += r'''
using Cal=FileActions::EcuCalDefStructure;using Cfg=FileActions::ConfigValuesStructure;
static void entry(Cfg &cfg,const std::string &name,const std::string &alias,const std::string &make,const std::string &mcu,const std::string &policy){
    cfg.flash_protocol_id.push_back(std::to_string(cfg.flash_protocol_protocol_name.size()));
    cfg.flash_protocol_protocol_name.push_back(name);cfg.flash_protocol_original_alias.push_back(alias);cfg.flash_protocol_make.push_back(make);cfg.flash_protocol_mcu.push_back(mcu);cfg.flash_protocol_checksum.push_back(policy);
}
static Cfg catalog(){Cfg c;
// CATALOG_ROWS
return c;}
static Cal document(const Profile &p){
    Cal cal;cal.RomId="TEST1234";cal.FullRomData.bytes=image(p);
    cal.RomInfo[FileActions::XmlId]="TEST1234";cal.RomInfo[FileActions::InternalIdAddress]="2f675";cal.RomInfo[FileActions::InternalIdString]="TEST1234";
    cal.RomInfo[FileActions::Make]="Subaru";cal.RomInfo[FileActions::MemModel]=p.memmodel;cal.RomInfo[FileActions::FlashMethod]="subaruhitachi";cal.RomInfo[FileActions::ChecksumModule]="subaruhitachi";return cal;
}
static bool contains(const std::string &s,const std::string &q){return s.find(q)!=std::string::npos;}
static void adapterTests(){unsigned prev=count;
    auto cfg=catalog();
    for(const auto &p:profiles){
        auto cal=document(p);const auto before=cal.FullRomData.bytes;
        inspect_hitachi_checksum_profile(cal,cfg);
        check(cal.definitionFlashMethod=="subaruhitachi");check(cal.definitionChecksumModule=="subaruhitachi");
        check(cal.checksumProfileProtocol==p.protocol);check(contains(cal.checksumProfileAlgorithm,"target 0x5AA5"));
        check(contains(cal.checksumProfileStatus,"PASS (0x5aa5)"));check(cal.FullRomData.bytes==before);
        check(cal.checksumDocumentMethod=="subaruhitachi");
        check(cal.RomInfo[FileActions::ChecksumModule]=="subaruhitachi");
        const int row=resolve_document_protocol(cal,cfg);
        check(row>=0);
        if(row>=0)check(cfg.flash_protocol_protocol_name.value(row)==p.protocol&&cfg.flash_protocol_mcu.value(row)==p.mcu);
        check(!contains(cal.checksumProfileStatus,"protocol not registered"));
        cal=document(p);cal.RomInfo[FileActions::FlashMethod]=p.protocol;inspect_hitachi_checksum_profile(cal,cfg);check(cal.checksumDocumentMethod==p.protocol);
        check(resolve_document_protocol(cal,cfg)==row);
        // Both XML formats must choose the same profile, not first/last alias.
        cal=document(p);cal.use_ecuflash_definition=false;cal.use_romraider_definition=true;inspect_hitachi_checksum_profile(cal,cfg);check(resolve_document_protocol(cal,cfg)==row);
        // Current status follows changes, undo-equivalent byte restore and correction.
        cal.FullRomData.bytes[p.start+0x100]^=1;refresh_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileStatus,"FAIL (0x"));check(resolve_document_protocol(cal,cfg)==row);
        cal.FullRomData.bytes=before;refresh_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileStatus,"PASS (0x5aa5)"));
        cal=document(p);cal.RomId="OTHER123";inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileStatus,"identity mismatch"));check(cal.checksumProfileProtocol.empty());check(resolve_document_protocol(cal,cfg)<0);
        cal=document(p);cal.RomInfo[FileActions::MemModel]="SH7058";inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileStatus,"conflicting XML"));
        cal=document(p);cal.RomInfo[FileActions::ChecksumModule]="no";inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileStatus,"conflicting XML"));
        cal=document(p);cal.FullRomData.bytes[p.start]^=1;inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileStatus,"invalid ROM markers"));check(resolve_document_protocol(cal,cfg)<0);
        cal=document(p);cal.FullRomData.bytes[p.start+0x100]^=1;inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileStatus,"FAIL (0x"));
        cal=document(p);cal.use_ecuflash_definition=false;inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileStatus,"no linked definition"));check(cal.RomInfo[FileActions::FlashMethod]=="subaruhitachi");
        cal=document(p);cal.RomInfo[FileActions::FlashMethod]="subarucand";cal.checksumProfileStatus="stale";inspect_hitachi_checksum_profile(cal,cfg);check(cal.checksumProfileStatus.empty());check(cal.RomInfo[FileActions::FlashMethod]=="subarucand");
        cal=document(p);inspect_hitachi_checksum_profile(cal,{});check(contains(cal.checksumProfileStatus,"protocol not registered"));check(resolve_document_protocol(cal,{})<0);
        {auto bad=cfg;entry(bad,p.protocol,"", "Subaru",p.mcu,"no");cal=document(p);inspect_hitachi_checksum_profile(cal,bad);check(contains(cal.checksumProfileStatus,"protocol metadata conflict"));check(resolve_document_protocol(cal,bad)<0);}
    }
    // Catalog resolution and legacy dispatch must not borrow the selected transport.
    FileActions fa;fa.ConfigValuesStruct=cfg;
    auto &config=fa.ConfigValuesStruct;
    auto a=document(profiles[1]),b=document(profiles[2]);
    inspect_hitachi_checksum_profile(a,config);inspect_hitachi_checksum_profile(b,config);
    const int rowA=fa.document_protocol_index(a),rowB=fa.document_protocol_index(b);
    check(rowA>=0&&rowB>=0&&rowA!=rowB);
    config.flash_protocol_selected_id=config.flash_protocol_id.value(rowB);
    config.flash_protocol_selected_protocol_name=profiles[2].protocol;config.flash_protocol_selected_mcu=profiles[2].mcu;
    a.FullRomData.bytes[profiles[1].start+0x100]^=1;const auto aBefore=a.FullRomData.bytes,bBefore=b.FullRomData.bytes;
    check(fa.checksum_document(a));check(independent(a.FullRomData.bytes,profiles[1].start)==checksumTarget);check(a.FullRomData.bytes.substr(0,aBefore.size()-2)==aBefore.substr(0,aBefore.size()-2));check(b.FullRomData.bytes==bBefore);check(config.flash_protocol_selected_protocol_name==profiles[2].protocol);
    a.FullRomData.bytes[profiles[1].start+0x100]^=1;const auto edited=a.FullRomData.bytes;
    check(!fa.checksum_correction(&a));check(a.FullRomData.bytes==edited);
    config.flash_protocol_selected_protocol_name=profiles[1].protocol;config.flash_protocol_selected_mcu=profiles[1].mcu;
    check(fa.checksum_correction(&a)==&a);check(independent(a.FullRomData.bytes,profiles[1].start)==checksumTarget);
    auto invalid=document(profiles[2]);inspect_hitachi_checksum_profile(invalid,config);invalid.FullRomData.bytes[0x6000]^=1;const auto badBytes=invalid.FullRomData.bytes;
    QMessageBox::answer=QMessageBox::Cancel;check(!fa.checksum_document(invalid)&&invalid.FullRomData.bytes==badBytes);
    QMessageBox::answer=QMessageBox::Save;check(fa.checksum_document(invalid)&&invalid.FullRomData.bytes==badBytes);
    auto sh7059=document(profiles[0]);inspect_hitachi_checksum_profile(sh7059,config);
    const int row7059=fa.document_protocol_index(sh7059);check(row7059>=0&&row7059!=rowA&&row7059!=rowB);
    check(!fa.document_manual_protocol_allowed(sh7059,rowA));
    check(fa.checksum_document(sh7059));sh7059.FullRomData.bytes[0x8100]^=1;const auto edited7059=sh7059.FullRomData.bytes;
    check(!fa.checksum_correction(&sh7059)&&sh7059.FullRomData.bytes==edited7059);
    check(fa.checksum_document(sh7059));check(independent(sh7059.FullRomData.bytes,profiles[0].start)==checksumTarget);
    check(sh7059.FullRomData.bytes.substr(0,edited7059.size()-2)==edited7059.substr(0,edited7059.size()-2));
    sh7059.FullRomData.bytes[0x8100]^=1;
    config.flash_protocol_selected_protocol_name=profiles[0].protocol;config.flash_protocol_selected_mcu=profiles[0].mcu;
    check(fa.checksum_correction(&sh7059)==&sh7059);check(independent(sh7059.FullRomData.bytes,profiles[0].start)==checksumTarget);
    QMessageBox::answer=QMessageBox::Cancel;
    auto unknown=Cal{};unknown.use_ecuflash_definition=false;inspect_hitachi_checksum_profile(unknown,config);check(fa.document_protocol_index(unknown)<0);check(!fa.checksum_document(unknown));check(fa.document_manual_protocol_allowed(unknown,rowA));
    // Synthetic legacy catalog: duplicate identical vehicle rows, exact names,
    // a size-disambiguated alias, and a same-size ambiguous transport alias.
    Cfg dummy;entry(dummy,"legacyA","family","Subaru","SH7058","yes");entry(dummy,"legacyA","family","Subaru","SH7058","yes");entry(dummy,"legacyB","family","Subaru","SH7059d","yes");
    auto legacy=Cal{};legacy.RomInfo[FileActions::Make]="Subaru";legacy.RomInfo[FileActions::FlashMethod]="legacyA";legacy.FullRomData.bytes.resize(0x100000);
    inspect_hitachi_checksum_profile(legacy,dummy);check(resolve_document_protocol(legacy,dummy)==0);dummy.flash_protocol_selected_id="1";check(resolve_document_protocol(legacy,dummy)==1);
    legacy.inspectorXmlMethod="family";legacy.RomInfo[FileActions::MemModel]="SH7059d";legacy.FullRomData.bytes.resize(0x180000);inspect_hitachi_checksum_profile(legacy,dummy);check(resolve_document_protocol(legacy,dummy)==2);
    fa.ConfigValuesStruct=dummy;fa.ConfigValuesStruct.flash_protocol_selected_protocol_name="legacyA";check(fa.checksum_document(legacy));check(fa.legacyMethod=="legacyB"&&fa.legacyMcu=="SH7059d");
    legacy.RomInfo[FileActions::MemModel]=" ";check(resolve_document_protocol(legacy,dummy)==2);
    entry(dummy,"legacyC","family","Subaru","SH7059d","yes");check(resolve_document_protocol(legacy,dummy)<0);
    fa.ConfigValuesStruct=dummy;check(!fa.checksum_document(legacy));check(fa.document_manual_protocol_allowed(legacy,2));
    legacy.identity=false;check(resolve_document_protocol(legacy,dummy)<0);check(!fa.document_manual_protocol_allowed(legacy,2));
    legacy.identity=true;legacy.inspectorXmlMethod="legacyA";legacy.FullRomData.bytes.resize(0x100000);inspect_hitachi_checksum_profile(legacy,dummy);dummy.flash_protocol_checksum[1]="no";check(resolve_document_protocol(legacy,dummy)<0);
    fa.ConfigValuesStruct=dummy;check(!fa.document_manual_protocol_allowed(legacy,0));

    std::cout<<"PASS: "<<count-prev<<" assertions of production adapter using Qt doubles\n";
}
int main(int argc,char **argv){
    core();adapterTests();
    check((argc-1)%9==0);
    for(int i=1;i<argc;i+=9){
        std::ifstream in(argv[i],std::ios::binary);check(bool(in));
        Cal cal;cal.FullRomData.bytes={std::istreambuf_iterator<char>(in),{}};
        cal.RomId=argv[i+1];cal.RomInfo[FileActions::XmlId]=argv[i+1];cal.RomInfo[FileActions::InternalIdAddress]=argv[i+2];cal.RomInfo[FileActions::InternalIdString]=argv[i+3];cal.RomInfo[FileActions::Make]=argv[i+4];cal.RomInfo[FileActions::FlashMethod]=argv[i+5];cal.RomInfo[FileActions::MemModel]=argv[i+6];cal.RomInfo[FileActions::ChecksumModule]=argv[i+7];
        const auto before=cal.FullRomData.bytes;
        inspect_hitachi_checksum_profile(cal,catalog());
        const auto *p=resolve(cal.RomInfo[FileActions::Make].toLower(),argv[i+5],argv[i+6],argv[i+7],before.size());check(p);
        check(cal.checksumProfileProtocol==p->protocol);check(verify(*p,before).sum==std::stoul(argv[i+8],nullptr,16));
        check(contains(cal.checksumProfileStatus,verify(*p,before).state==State::Pass?"PASS (0x":"FAIL (0x"));check(cal.FullRomData.bytes==before);
        cal.FullRomData.bytes[p->start+0x100]^=1;check(verify(*p,cal.FullRomData.bytes).sum!=verify(*p,before).sum);
        std::cout<<cal.RomId<<": "<<cal.checksumProfileStatus<<"\n";
    }
    std::cout<<"PASS: "<<count<<" total C++ assertions\n";
}
'''
# Cross-check with the real vehicle-expanded catalog, as used in FileActions.
rows = []
for v in vehicles:
    name = v.findtext('protocol') or ''
    p = protocols.get(name)
    if p is None:
        continue
    fields = [name, p.get('alias', 'No alias'), v.findtext('make') or '', p.findtext('mcu') or '', p.findtext('checksum') or '']
    rows.append('entry(c,' + ','.join(json.dumps(x) for x in fields) + ');')
CPP = CPP.replace('// CATALOG_ROWS', '\n'.join(rows))
if args.templates:
    matched = []
    with zipfile.ZipFile(args.templates) as z:
        for name in z.namelist():
            if not name.lower().endswith('.xml'):
                continue
            meta = ET.fromstring(z.read(name)).find('.//romid')
            if meta is not None and meta.findtext('flashmethod') == 'subaruhitachi':
                matched.append(meta.findtext('memmodel'))
    assert sorted(matched) == sorted(p[0] for p in profiles)
    print('PASS: three EcuFlash Hitachi read-template geometries (templates are not ROM identities)', flush=True)

hashes = {}
run_args = []
for xml_path, bin_path in args.fixture:
    hashes[xml_path] = hashlib.sha256(xml_path.read_bytes()).hexdigest()
    hashes[bin_path] = hashlib.sha256(bin_path.read_bytes()).hexdigest()
    rom = ET.parse(xml_path).getroot()
    meta = rom.find('.//romid')
    assert meta is not None
    keys = ['xmlid', 'internalidaddress', 'internalidstring', 'make', 'flashmethod', 'memmodel', 'checksummodule']
    values = [(meta.findtext(key) or '').strip() for key in keys]
    data = bin_path.read_bytes()
    p = next(p for p in profiles if p[0] == values[5] and p[3] == len(data))
    assert data[int(values[1], 16):int(values[1], 16)+len(values[2])] == values[2].encode('ascii')
    independent_sum = sum(v[0] for v in struct.iter_unpack('>H', memoryview(data)[p[4]:])) & 0xFFFF
    run_args.extend([str(bin_path), *values, f'{independent_sum:04x}'])
    print(f'{values[0]}: independent Python sum 0x{independent_sum:04X}', flush=True)
with tempfile.TemporaryDirectory() as d:
    cpp = Path(d) / 'test.cpp'
    exe = Path(d) / 'test'
    cpp.write_text(CPP)
    subprocess.run(['g++', '-std=c++11', '-O2', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe), *run_args], check=True)
for path, digest in hashes.items():
    assert hashlib.sha256(path.read_bytes()).hexdigest() == digest
if hashes:
    print('PASS: all original XML/BIN SHA-256 values unchanged')
