#!/usr/bin/env python3
"""Exercise production XML normalization, conversion and compatibility helpers.
Qt strings/lists are narrow doubles; optional real fixtures stay outside the tree.
Usage: python tests/test_cross_definition_scaling.py [--fixtures BASE XML_A BIN_A XML_B BIN_B ROMRAIDER_XML]
"""
from pathlib import Path
import argparse
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--fixtures', nargs=6, type=Path)
args = parser.parse_args()
if args.fixtures:
    args.fixtures = [str(p.resolve(strict=True)) for p in args.fixtures]
source = (root/'hexedit/rom_inspector.cpp').read_text()
header = (root/'hexedit/rom_inspector_defs.h').read_text()
conversion = (root/'hexedit/rom_inspector_defs.cpp').read_text()

def function(text, prefix):
    start = text.index(prefix)
    pos = text.index('{', start)
    end, depth = pos+1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

maps = header[header.index('struct SeriesScaling {'):header.index('using Loader =')].replace('QVector<Map>', 'List<Map>')
convert = '\n'.join(function(conversion, s) for s in (
    'QString q(', 'QStringList strings(', 'SeriesScaling convertScale(', 'Series convertSeries(', 'DefinitionFields technicalFields('))
helpers = '\n'.join(function(source, s) for s in (
    'const Series &partSeries(', 'bool sameName(', 'int uniqueCounterpart(', 'bool sameScaling(',
    'std::pair<const SeriesScaling *,const SeriesScaling *> commonScaling(', 'QString seriesMismatch(', 'QString mapMismatch('))
helpers = helpers.replace('RomInspector::tr(', 'tr(')
assert 'mapMismatch(*maps[0],*maps[1],&common[0],&common[1])' in source
assert 'mapMismatch(original,compared,&a,&b)' in source
assert 'compareAxis(a.x,views[0],b.x,views[1],a.columns)' in source

stub = r'''
#define main prior_test_main
#include "tests/definition_resolver_test.cpp"
#undef main
namespace test_ui {
using rom_inspector::Span;using rom_inspector::DefinitionFields;using rom_inspector::definitionMismatch;
using qint64=std::int64_t;
struct QString {
    std::string s;QString()=default;QString(const char*v):s(v){}QString(std::string v):s(std::move(v)){}
    static QString fromStdString(const std::string&v){return v;}bool isEmpty()const{return s.empty();}void clear(){s.clear();}
    std::string toStdString()const{return s;}
    friend bool operator==(const QString&a,const QString&b){return a.s==b.s;}
    friend bool operator!=(const QString&a,const QString&b){return !(a==b);}
    friend QString operator+(const QString&a,const QString&b){return a.s+b.s;}
};
template<class T>struct List:std::vector<T>{using std::vector<T>::vector;bool isEmpty()const{return this->empty();}int size()const{return int(std::vector<T>::size());}List&operator<<(const T &t){this->push_back(t);return *this;}};
using QStringList=List<QString>;using QByteArray=std::string;
QString tr(const char *s){return s;}QString roleName(int p){return p==0?"Data":p==1?"X":"Y";}
'''
program = r'''
Map convertMap(const definition_resolver::Table &table,qint64 size){
    Map m;m.name=q(table.name);m.category=q(table.category);m.type=q(table.type);m.columns=int(table.columns);m.rows=int(table.rows);
    m.definition=technicalFields(table);m.data=convertSeries(table.data,size);m.x=convertSeries(table.x,size);m.y=convertSeries(table.y,size);return m;
}
void synthetic(){
    std::map<std::string,Node> ef,rr;
    parse(ef,R"XML(<rom><romid><xmlid>BASE</xmlid></romid><scaling name="C" storagetype="uint8" endian="big" units="degrees C" toexpr="x-50" frexpr="x+50"/><table name="Example" type="1D" scaling="C"/></rom>)XML");
    parse(ef,R"XML(<rom><romid><xmlid>A</xmlid></romid><include>BASE</include><table name="Example" address="10"/></rom>)XML");
    parse(rr,R"XML(<rom><romid><xmlid>B</xmlid></romid><table name="Example" type="1D" storageaddress="20" storagetype="uint8" endian="big"><scaling category="Default" units="degrees F" expression="(x-50)*1.8+32" to_byte="(x-32)/1.8+50"/><scaling category="C" units="degrees C" expression="x-50" to_byte="x+50"/><scaling category="Invalid" storagetype="uint16" units="degrees C" expression="x-50" to_byte="x+50"/></table></rom>)XML");
    Node a,b;std::string reason;check(resolve("A",false,lookup(ef),a,reason));check(resolve("B",true,lookup(rr),b,reason));
    auto x=convertMap(normalize(named(a,"table","Example"),a,false,256),256);
    auto y=convertMap(normalize(named(b,"table","Example"),b,true,256),256);
    check(x.data.unit=="degrees C"&&y.data.unit=="degrees F"&&y.data.alternatives.size()==1);
    check(!sameScaling(x.data,y.data));Map u,v;check(mapMismatch(x,y,&u,&v).isEmpty());
    check(sameScaling(u.data,v.data)&&v.data.unit=="degrees C"&&v.data.bytes.first==0x20);
    check(y.data.unit=="degrees F"&&x.data.bytes.first==0x10);
    y.data.alternatives.clear();check(!mapMismatch(x,y).isEmpty());
    std::cout<<"Synthetic normalization/common scaling checks: "<<checks<<" PASS\n";
}
Definitions collect(const std::map<std::string,Node> &nodes,const std::string &id,bool rr,const std::string &bytes){
    Definitions d;d.id=q(id);d.source=rr?"RomRaider":"EcuFlash";
    Node resolved;std::string error;check(resolve(id,rr,lookup(nodes),resolved,error));
    const auto *meta=resolved.child("romid");check(meta&&matchesIdentity(bytes,meta->childText("internalidaddress"),meta->childText("internalidstring")));
    for(const auto &n:resolved.children)if(n.tag=="table"){
        definition_resolver::Table t;if(!normalizeTable(n,resolved,rr,bytes.size(),t,error,true)){++d.rejected;continue;}
        auto m=convertMap(t,bytes.size());if(!m.data.valid()||(m.x.declared&&!m.x.valid())||(m.y.declared&&!m.y.valid())){++d.rejected;continue;}
        d.maps.push_back(m);
    }
    std::cout<<id<<" "<<d.source.s<<": "<<d.maps.size()<<" tables; "<<d.rejected<<" skipped\n";return d;
}
bool identicalAxes(const Series &a,const Series &b,const std::string &x,const std::string &y,int count){
    if(!a.valid()&&!b.valid())return count==1&&!a.declared&&!b.declared;
    if(!a.valid()||!b.valid()||count<1||count>16384)return false;
    if(!a.fixed.isEmpty()||!b.fixed.isEmpty())return a.fixed.size()==count&&a.fixed==b.fixed;
    if(a.bytes.count!=count||b.bytes.count!=count)return false;
    for(int i=0;i<count;++i){
        const auto get=[&](const Series &s,const std::string &bytes)->rom_inspector::Result<double>{
            const auto v=rom_inspector::decodeCell(s.bytes,i,reinterpret_cast<const unsigned char*>(bytes.data()+s.bytes.address(i)),s.endian=="little",s.storage.s.rfind("int",0)==0,s.storage=="float");
            return v?rom_inspector::scaled(s.expression.s,*v):rom_inspector::Result<double>();
        };
        const auto av=get(a,x),bv=get(b,y);if(!av||!bv||*av!=*bv)return false;
    }
    return true;
}
void audit(const Definitions &a,const Definitions &b,const std::string &x,const std::string &y){
    int pairs=0,strict=0,common=0,axes=0,eligible=0;
    for(int i=0;i<a.maps.size();++i){
        const auto peer=uniqueCounterpart(a,i,b);if(peer<0)continue;++pairs;
        auto u=a.maps.at(i),v=b.maps.at(peer);for(auto *p:{&u.data,&u.x,&u.y,&v.data,&v.x,&v.y})p->alternatives.clear();
        const bool old=mapMismatch(u,v).isEmpty();if(old)++strict;
        Map left,right;const bool ok=mapMismatch(a.maps.at(i),b.maps.at(peer),&left,&right).isEmpty();
        check(!old||ok);if(!ok)continue;++common;
        for(int p=0;p<3;++p){check(sameScaling(partSeries(left,p),partSeries(right,p)));check(rom_inspector::sameLayout(partSeries(left,p).bytes,partSeries(right,p).bytes));}
        if(left.data.storage=="bloblist")continue;
        if(!identicalAxes(left.x,right.x,x,y,left.columns)||!identicalAxes(left.y,right.y,x,y,left.rows))continue;
        ++axes;
        // Count only numeric maps with at least one differing stored cell.
        const auto &s=left.data.bytes,&t=right.data.bytes;bool different=false;
        for(qint64 j=0;j<s.count&&!different;++j)different=rom_inspector::cellDiffers(s,j,reinterpret_cast<const unsigned char*>(x.data()+s.address(j)),reinterpret_cast<const unsigned char*>(y.data()+t.address(j)));
        if(different)++eligible;
    }
    std::cout<<a.id.s<<"/"<<a.source.s<<" vs "<<b.id.s<<"/"<<b.source.s<<": pairs="<<pairs<<" default="<<strict<<" common="<<common<<" numeric-equal-axes="<<axes<<" changed-numeric-equal-axes="<<eligible<<"\n";
    check(common>=strict);
}
} // namespace test_ui
int main(int argc,char **argv){
    test_ui::synthetic();
    if(argc==7){
        std::map<std::string,Node> ef,rr;for(int i:{1,2,4})parse(ef,read(argv[i]));parse(rr,read(argv[6]));
        const auto a=read(argv[3]),b=read(argv[5]);
        const auto ea=test_ui::collect(ef,"LF76400Q",false,a),eb=test_ui::collect(ef,"LF76500Q",false,b);
        const auto ra=test_ui::collect(rr,"LF76400Q",true,a),rb=test_ui::collect(rr,"LF76500Q",true,b);
        test_ui::audit(ea,eb,a,b);test_ui::audit(ra,rb,a,b);test_ui::audit(ea,ra,a,a);test_ui::audit(ea,rb,a,b);test_ui::audit(ra,eb,a,b);
    }else check(argc==1);
    std::cout<<"Total cross-definition checks: "<<checks<<" PASS\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text('\n'.join([stub,maps,convert,helpers,program]))
    libxml = shlex.split(subprocess.check_output(['pkg-config','--cflags','--libs','libxml-2.0'],text=True))
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-O1','-fsanitize=undefined','-fno-sanitize-recover=all','-I',str(root),str(cpp),*libxml,'-o',str(exe)],check=True)
    subprocess.run([str(exe),*(args.fixtures or [])],check=True)
print('Native Qt/F11 integration NOT_RUN')
