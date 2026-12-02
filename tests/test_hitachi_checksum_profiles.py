#!/usr/bin/env python3
"""Offline C++11/UBSan tests of read-only profiles and the production adapter.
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
profiles = [('SH7059', 'sub_ecu_hitachi_sh7059_can', 'SH7059_HITACHI', 0x180000, 0x8000),
            ('SH72543R', 'sub_ecu_hitachi_sh72543r_can', 'SH72543R', 0x200000, 0x6000),
            ('SH72544R', 'sub_ecu_hitachi_sh72544r_can_2_5mb', 'SH72544R', 0x280000, 0x6000)]
root = ET.parse(ROOT / 'config/protocols.cfg').getroot()
protocols = {p.get('name'): p for p in root.findall('./protocols/protocol')}
vehicles = root.findall('./car_models/car_model')
for model, protocol, mcu, size, start in profiles:
    if model == 'SH7059':
        # There must not be a claim of factory transport support in this PR.
        assert protocol not in protocols
        continue
    assert protocols[protocol].findtext('mcu') == mcu
    assert protocols[protocol].findtext('checksum') == 'yes'
    assert any(v.findtext('protocol') == protocol for v in vehicles)

source = (ROOT / 'file_actions.cpp').read_text()
start = source.index('static void inspect_hitachi_checksum_profile(')
adapter = source[start:source.index('\n}', start) + 2]
# Exercise the exact function rather than reimplementing its decisions in Python.
assert 'inspect_hitachi_checksum_profile(*ecuCalDef, *configValues);' in source
assert source.index('inspect_hitachi_checksum_profile(*ecuCalDef, *configValues);') < source.index('QString checksum_module = ecuCalDef->RomInfo.at(FlashMethod);', source.index('FileActions::EcuCalDefStructure *FileActions::open_subaru_rom_file('))
assert 'rom_checksum_profile::definitionAliases(flash_protocol_alias.at(i).toStdString())' in source
assert 'Checksum on open (not live)' in (ROOT / 'calibration_treewidget.cpp').read_text()
assert 'checksumProfileAtOpen' in (ROOT / 'file_actions.h').read_text()
assert 'rom_checksum_profile.h' in (ROOT / 'FastECU.pro').read_text()
assert 'checksum_correction(' not in adapter and 'FullRomData.' in adapter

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
        if(p.algorithm!=Algorithm::Hitachi7059){bool geometry=false;for(const auto &d:flashdevices)if(d.name&&std::string(d.name)==p.mcu&&d.romsize==p.size)geometry=true;check(geometry);}
        auto a=image(p);const auto before=a;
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
        if(p.algorithm==Algorithm::Hitachi7059){a[0x19040]=0;check(verify(p,a).state==State::InvalidLayout);a=before;}
        a.resize(p.size-1);check(verify(p,a).state==State::InvalidLayout);a=before;
        check(inspect(p,nullptr,p.size).state==State::InvalidLayout);
        check(inspect(p,a.data(),0).state==State::InvalidLayout);
        const ProtocolEntry correct{p.protocol,"subaru",p.mcu,"yes"};
        const auto expected=p.algorithm==Algorithm::Hitachi7059?Registration::OfflineOnly:Registration::Available;
        check(registration(p,{correct})==expected);check(registration(p,{correct,correct})==expected);
        check(registration(p,{})==(p.algorithm==Algorithm::Hitachi7059?Registration::OfflineOnly:Registration::Missing));
        if(p.algorithm!=Algorithm::Hitachi7059){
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
struct QByteArray{std::string bytes;std::size_t size()const{return bytes.size();}const char*constData()const{return bytes.data();}};
struct QObject{static QString tr(const char *s){return s;}};
struct FileActions{
    enum {XmlId,InternalIdAddress,InternalIdString,EcuId,Make,Market,Model,SubModel,Transmission,Year,FlashMethod,MemModel,ChecksumModule,RomBase,FileSize,DefFile};
    struct EcuCalDefStructure{
        QStringList RomInfo=QStringList(16," ");
        QString RomId,definitionFlashMethod,definitionChecksumModule,checksumProfileProtocol,checksumProfileAlgorithm,checksumProfileAtOpen;
        QByteArray FullRomData;
        bool use_ecuflash_definition=true,use_romraider_definition=false;
    };
    struct ConfigValuesStructure{QStringList flash_protocol_protocol_name,flash_protocol_original_alias,flash_protocol_make,flash_protocol_mcu,flash_protocol_checksum;};
};
'''
CPP += '\n' + adapter + '\n'
CPP += r'''
using Cal=FileActions::EcuCalDefStructure;using Cfg=FileActions::ConfigValuesStructure;
static void entry(Cfg &cfg,const std::string &name,const std::string &alias,const std::string &make,const std::string &mcu,const std::string &policy){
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
        check(contains(cal.checksumProfileAtOpen,"PASS (0x5aa5)"));check(cal.FullRomData.bytes==before);
        check(cal.RomInfo[FileActions::FlashMethod]==profiles[1].protocol); // preserve the upstream alias mapping
        check(cal.RomInfo[FileActions::ChecksumModule]=="subaruhitachi");
        check(contains(cal.checksumProfileAtOpen,"legacy flash method differs")==(&p!=&profiles[1]));
        check(contains(cal.checksumProfileAtOpen,"offline only")==(&p==&profiles[0]));
        cal=document(p);cal.RomInfo[FileActions::FlashMethod]=p.protocol;inspect_hitachi_checksum_profile(cal,cfg);check(cal.RomInfo[FileActions::FlashMethod]==p.protocol);check(!contains(cal.checksumProfileAtOpen,"legacy flash method differs"));
        cal=document(p);cal.RomId="OTHER123";inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileAtOpen,"identity mismatch"));check(cal.checksumProfileProtocol.empty());
        cal=document(p);cal.RomInfo[FileActions::MemModel]="SH7058";inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileAtOpen,"conflicting XML"));
        cal=document(p);cal.RomInfo[FileActions::ChecksumModule]="no";inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileAtOpen,"conflicting XML"));
        cal=document(p);cal.FullRomData.bytes[p.start]^=1;inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileAtOpen,"invalid ROM markers"));
        cal=document(p);cal.FullRomData.bytes[p.start+0x100]^=1;inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileAtOpen,"FAIL (0x"));
        cal=document(p);cal.use_ecuflash_definition=false;inspect_hitachi_checksum_profile(cal,cfg);check(contains(cal.checksumProfileAtOpen,"no linked definition"));check(cal.RomInfo[FileActions::FlashMethod]=="subaruhitachi");
        cal=document(p);cal.RomInfo[FileActions::FlashMethod]="subarucand";cal.checksumProfileAtOpen="stale";inspect_hitachi_checksum_profile(cal,cfg);check(cal.checksumProfileAtOpen.empty());check(cal.RomInfo[FileActions::FlashMethod]=="subarucand");
        cal=document(p);inspect_hitachi_checksum_profile(cal,{});check(contains(cal.checksumProfileAtOpen,p.algorithm==Algorithm::Hitachi7059?"offline only":"protocol not registered"));
        if(p.algorithm!=Algorithm::Hitachi7059){auto bad=cfg;entry(bad,p.protocol,"", "Subaru",p.mcu,"no");cal=document(p);inspect_hitachi_checksum_profile(cal,bad);check(contains(cal.checksumProfileAtOpen,"protocol metadata conflict"));}
    }
    // Exhaust the actual configured aliases and both legacy lookup orders.
    std::vector<std::string> methods={"", "No alias", "unrelated"};
    for(int i=0;i<cfg.flash_protocol_protocol_name.size();++i){
        methods.push_back(cfg.flash_protocol_protocol_name.at(i));
        for(const auto &alias:cfg.flash_protocol_original_alias.at(i).split(','))
            methods.push_back(alias);
    }
    for(const auto &p:profiles)methods.push_back(p.protocol);
    methods.push_back("subaruhitachi");
    std::sort(methods.begin(),methods.end());methods.erase(std::unique(methods.begin(),methods.end()),methods.end());
    const auto legacy=[&](const std::string &method,bool rr,bool deferred){
        std::string selected=method;
        for(int i=0;i<cfg.flash_protocol_protocol_name.size();++i){
            const auto aliases=cfg.flash_protocol_original_alias.at(i);
            if(QString(deferred?definitionAliases(aliases):std::string(aliases)).split(',').contains(method)){
                selected=cfg.flash_protocol_protocol_name.at(i);if(!rr)break;
            }
        }
        return selected;
    };
    for(const auto &method:methods)for(bool rr:{false,true}){
        const auto expected=legacy(method,rr,false);
        Cal cal;cal.RomInfo[FileActions::FlashMethod]=legacy(method,rr,true);
        cal.use_romraider_definition=rr;cal.use_ecuflash_definition=!rr;
        inspect_hitachi_checksum_profile(cal,cfg);
        check(cal.RomInfo[FileActions::FlashMethod]==expected);
    }
    auto duplicate=cfg;entry(duplicate,profiles[2].protocol,"subaruhitachi","Subaru",profiles[2].mcu,"yes");
    auto cal=document(profiles[2]);inspect_hitachi_checksum_profile(cal,duplicate);check(cal.RomInfo[FileActions::FlashMethod]==profiles[1].protocol);
    cal=document(profiles[2]);cal.use_ecuflash_definition=false;cal.use_romraider_definition=true;inspect_hitachi_checksum_profile(cal,duplicate);check(cal.RomInfo[FileActions::FlashMethod]==profiles[2].protocol);check(!contains(cal.checksumProfileAtOpen,"legacy flash method differs"));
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
        check(contains(cal.checksumProfileAtOpen,verify(*p,before).state==State::Pass?"PASS (0x":"FAIL (0x"));check(cal.FullRomData.bytes==before);
        cal.FullRomData.bytes[p->start+0x100]^=1;check(verify(*p,cal.FullRomData.bytes).sum!=verify(*p,before).sum);
        std::cout<<cal.RomId<<": "<<cal.checksumProfileAtOpen<<"\n";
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
