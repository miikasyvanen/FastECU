// Standalone regression test for Denso discovery and bulk XML entry generation.
// Real-ROM tests optionally compare to the supplied XML + inherited base.
// The production Qt writer traverses the same nodes; libxml2 is only a test adapter.
// Qt defines emit as an empty macro before this header is included by rom_inspector.cpp.
// Reproduce that environment in the standalone regression test, without Qt SDK.
#ifndef emit
#define emit
#endif
#include "../hexedit/table_inspector_export.h"
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
using namespace rom_inspector;
namespace dr=definition_resolver;
static unsigned checks=0;
static void check(bool b){++checks;assert(b);}
static std::string read(const char *p){std::ifstream in(p,std::ios::binary);check(bool(in));return {std::istreambuf_iterator<char>(in),{}};}
static std::string str(const xmlChar *p){return p?reinterpret_cast<const char*>(p):"";}
static dr::Node readNode(xmlNode *x){
    dr::Node n;n.tag=str(x->name);
    for(auto *a=x->properties;a;a=a->next){auto *v=xmlNodeListGetString(x->doc,a->children,1);n.attributes[str(a->name)]=str(v);xmlFree(v);}
    for(auto *p=x->children;p;p=p->next)if(p->type==XML_ELEMENT_NODE)n.children.push_back(readNode(p));else if(p->type==XML_TEXT_NODE||p->type==XML_CDATA_SECTION_NODE)n.text+=str(p->content);
    const auto first=n.text.find_first_not_of(" \r\n\t"),last=n.text.find_last_not_of(" \r\n\t");n.text=first==std::string::npos?"":n.text.substr(first,last-first+1);return n;
}
static xmlNode *writeNode(const dr::Node &n){
    auto *x=xmlNewNode(nullptr,BAD_CAST n.tag.c_str());check(x!=nullptr);
    for(const auto &a:n.attributes)check(xmlNewProp(x,BAD_CAST a.first.c_str(),BAD_CAST a.second.c_str())!=nullptr);
    if(!n.text.empty())xmlNodeAddContent(x,BAD_CAST n.text.c_str());
    for(const auto &c:n.children)xmlAddChild(x,writeNode(c));
    return x;
}
static void save(const dr::Node &n,const char *path){auto *doc=xmlNewDoc(BAD_CAST "1.0");xmlDocSetRootElement(doc,writeNode(n));check(xmlSaveFormatFileEnc(path,doc,"UTF-8",1)>0);xmlFreeDoc(doc);}
static dr::Node load(const char *p){auto *doc=xmlReadFile(p,nullptr,XML_PARSE_NONET);check(doc!=nullptr);auto node=readNode(xmlDocGetRootElement(doc));xmlFreeDoc(doc);return node;}
static ResearchTable applyXml(ResearchTable t,const dr::Table &m){
    t.name=m.name;t.category=m.category.empty()?"Research":m.category;t.description=m.description;
    const dr::Series *parts[]={&m.data,&m.x,&m.y};
    for(int i=0;i<(t.rows>1?3:2);++i){const auto &s=*parts[i];auto &r=t.series[std::size_t(i)];
        if(!descriptorPreviewLayout(s.layout)||s.scales.empty()||!s.fixed.empty()){t.issue="Unsupported XML layout";return t;}
        const auto &v=s.scales.front();
        if(!v.labels.empty()||!v.choices.empty()||v.from.empty()||v.from.size()>256||v.to.size()>256||v.unit.size()>64){t.issue="Unsupported XML scaling";return t;}
        if(!s.name.empty())r.name=s.name;
        r.storage=v.storage;r.endian=v.endian;r.unit=v.unit;r.forward=v.from;r.inverse=v.to;r.format=v.format;r.minimum=v.minimum;r.maximum=v.maximum;
    }
    t.source="Unique resolved XML match; default scaling; purpose not independently verified";t.issue.clear();return t;
}
static void synthetic(){
    std::vector<unsigned char> b(0x2000,0xff);
    auto word=[&](Offset p,unsigned value){for(int i=0;i<4;++i)b[std::size_t(p+i)]=static_cast<unsigned char>(value>>(24-i*8));};
    // Two curves (typed integer + float) followed by a uint16 surface.
    const Offset a=0x100;
    word(a,0x00030400);word(a+4,0x1000);word(a+8,0x1200);word(a+12,0x3f000000);word(a+16,0xc0000000);
    word(a+20,0x00030000);word(a+24,0x1000);word(a+28,0x1300);
    word(a+32,0x00030002);word(a+36,0x1000);word(a+40,0x1100);word(a+44,0x1400);word(a+48,0x08000000);word(a+52,0x3e800000);word(a+56,0x3f800000);
    for(int i=0;i<3;++i){word(0x1000+4*i,0x3f800000+0x800000*i);word(0x1300+4*i,0x3f000000+0x800000*i);b[0x1200+i]=static_cast<unsigned char>(i+6);}
    word(0x1100,0x40000000);word(0x1104,0x40800000);
    for(int i=0;i<6;++i){b[0x1400+2*i]=0;b[0x1401+2*i]=static_cast<unsigned char>(4+i);}
    auto scan=[&](Offset size){return findDensoDescriptorClusters(b.data()+a,size,a,b.size(),0x800);};
    auto found=scan(60);auto maps=collectDescriptorMaps(found);
    check(found.clusters==1&&found.rows.size()==3&&maps.size()==3&&found.transitions==1);
    check(found.rows[0].candidate.size==20&&found.rows[1].candidate.size==12&&found.rows[2].candidate.size==28);
    check(maps[2].columns==3&&maps[2].rows==2&&maps[2].x==0x1000&&maps[2].y==0x1100&&maps[2].data==0x1400);
    check(scan(59).rows.size()==2);check(scan(19).rows.empty());
    auto meta=descriptorTypedMetadata(found,maps[0]);check(bool(meta)&&(*meta).storage==DescriptorStorage::UInt8&&(*meta).multiplier==0.5&&(*meta).addition==-2);
    auto t=researchDescriptorTable(maps[0],found,"uint16",true,true);researchProvenance(t,maps[0],found);
    check(t.series[0].storage=="uint8"&&t.series[1].storage=="float"&&t.series[0].endian=="big");
    check(*scaled(t.series[0].forward,6)==1&&*scaled(t.series[0].inverse,1)==6);
    auto get=[&](Offset p,Offset n){return std::vector<unsigned char>(b.begin()+p,b.begin()+p+n);};
    check(researchIssue(t,b.size(),get).empty());
    t.name="Map <&\"\n test";t.description="Actual data & axis";
    dr::Node root;root.tag="rom";ResearchXmlScales scales;
    auto node=researchXmlNode(t,"unknown","");scales.apply(node,[&](const dr::Node &scale){root.children.push_back(scale);});root.children.push_back(node);
    check(scales.size()==2&&node.tag=="table"&&node.attr("scaling")=="TI_scale_1");
    dr::Table m;std::string reason;check(dr::normalizeTable(node,root,false,b.size(),m,reason,true));
    check(m.name==t.name&&m.data.layout.first==0x1200&&m.x.layout.first==0x1000&&m.columns==3&&m.rows==1&&m.data.scales[0].storage=="uint8"&&m.x.scales[0].storage=="float");
    auto duplicate=researchXmlNode(t,"unknown","");scales.apply(duplicate,[&](const dr::Node &){check(false);});check(scales.size()==2);
    t.series[0].address=b.size()-1;auto issue=researchIssue(t,b.size(),get);check(!issue.empty());auto unresolved=researchXmlNode(t,"unknown",issue);scales.apply(unresolved,[&](const dr::Node &){check(false);});check(unresolved.tag=="researchcandidate"&&unresolved.attr("reason")==issue&&unresolved.attr("columns")=="3"&&unresolved.child("researchaxis")&&unresolved.child("researchscaling")&&!unresolved.child("table")&&!unresolved.child("scaling"));
    t.series[0].address=0x1200;t.series[0].inverse="x";check(!researchIssue(t,b.size(),get).empty());
    // Same geometry, differing storage and linear conversion must not be collapsed into a typed assertion.
    auto other=found.rows[0];other.candidate.multiplier=0.25;found.rows.push_back(other);auto duplicates=collectDescriptorMaps(found);check(!descriptorTypedMetadata(found,duplicates[0]));
    auto bad=researchDescriptorTable(duplicates[0],found,"uint16",false,true);check(!bad.issue.empty());
    // Matching Denso widths alone is insufficient: sign/type/endian conflicts are partial.
    DescriptorXmlIndex index;const auto d=*span(0x1200,1,1,1,3,b.size()),x=*span(0x1000,4,1,1,3,b.size());
    index.add(0,d,x,{},3,1,0x1200,false,DescriptorStorage::Unknown,true);
    index.add(1,d,x,{},3,1,0x1200,false,DescriptorStorage::UInt8,true);index.finish();
    check(index.find(maps[0],1,4,DescriptorStorage::UInt8).uniqueDefinedMap()==1);
    check(index.find(maps[0],1,4,DescriptorStorage::Float32).status==DescriptorXmlStatus::Partial);
    // A Guided scan must be complete across page boundaries, not only page one.
    std::vector<unsigned char> guided(300*8,0);for(int i=0;i<300;++i){auto at=std::size_t(i*8);for(int j=0;j<4;++j)guided[at+j]=static_cast<unsigned char>(j+1);guided[at+4]=8;guided[at+5]=7;guided[at+6]=6;guided[at+7]=5;}
    std::set<Offset> starts;std::size_t pages=0;for(Offset base=0;base>=0&&base<Offset(guided.size());){auto r=findCandidateTables(guided.data()+base,guided.size()-base,1,false,false,false,4,1);++pages;for(auto &c:r.candidates)check(starts.insert(base+c.x).second);if(r.nextStart<0)break;check(r.nextStart>0);base+=r.nextStart;}
    auto complete=findCandidateTables(guided.data(),guided.size(),1,false,false,false,4,1,100000);check(starts.size()==complete.candidates.size()&&pages>1);for(auto &c:complete.candidates)check(starts.count(c.x));
    std::cout<<"Synthetic Denso, XML, and Guided pagination: "<<checks<<" checks PASS\n";
}
static void real(const char *id,const char *bin,const char *xmlFile,const char *baseFile,const char *outFile,bool denso){
    const auto b=read(bin);const auto *bytes=reinterpret_cast<const unsigned char*>(b.data());
    const auto child=load(xmlFile),base=load(baseFile);std::map<std::string,dr::Node> nodes;
    nodes.emplace(child.child("romid")->childText("xmlid"),child);nodes.emplace(base.child("romid")->childText("xmlid"),base);
    dr::Node resolved;std::string reason;check(dr::resolve(id,false,[&](const std::string &key,dr::Node &n,std::string &e){auto it=nodes.find(key);if(it==nodes.end()){e=key;return false;}n=it->second;return true;},resolved,reason));
    const auto *meta=resolved.child("romid");check(meta&&dr::matchesIdentity(b,meta->childText("internalidaddress"),meta->childText("internalidstring")));
    DescriptorXmlIndex index;std::vector<dr::Table> known;std::size_t rejected=0;
    auto storage=[](const dr::Series &s){return s.scales.empty()?DescriptorStorage::Unknown:descriptorXmlType(s.scales.front().storage,s.scales.front().endian);};
    for(const auto &n:resolved.children)if(n.tag=="table"){
        dr::Table t;if(!dr::normalizeTable(n,resolved,false,b.size(),t,reason,true)){++rejected;continue;}
        index.add(int(known.size()),t.data.layout,t.x.layout,t.y.layout,int(t.columns),int(t.rows),dr::integer(t.data.address,16),t.y.present,storage(t.data),storage(t.x)==DescriptorStorage::Float32&&(t.rows==1||storage(t.y)==DescriptorStorage::Float32));known.push_back(std::move(t));
    }
    index.finish();check(!known.empty());
    const auto found=denso?findDensoDescriptorClusters(bytes,b.size(),0,b.size(),0x10000):findDescriptorClusters(bytes+0x10000,0x70000,0x10000,b.size(),0x10000);
    const auto maps=collectDescriptorMaps(found);check(!maps.empty());if(denso)check(maps.size()==648);else check(maps.size()==2056);
    dr::Node root;root.tag="rom";dr::Node identity;identity.tag="romid";
    for(const auto &key:{"xmlid","internalidaddress","internalidstring","make","memmodel"})if(const auto *field=meta->child(key))identity.children.push_back(*field);
    root.children.push_back(identity);dr::Node notes;notes.tag="notes";notes.text="UNVERIFIED; test adapter from Table Inspector R11 discovery core, not a flash-ready definition. Review and merge separately; do not install alongside an existing definition with the same CAL ID. No programming metadata is exported.";root.children.push_back(notes);
    ResearchXmlScales scales;std::array<std::size_t,4> statuses{};std::size_t exported=0,researchOnly=0,rawTyped=0;std::map<std::string,std::size_t> issues;
    std::set<std::string> names;const char *statusNames[]={"defined","partial","overlap","unknown"};
    auto getter=[&](Offset a,Offset n){return b.substr(std::size_t(a),std::size_t(n));};
    for(const auto &m:maps){
        auto t=researchDescriptorTable(m,found,"uint16",false,denso);const auto typed=descriptorTypedMetadata(found,m);if(typed)++rawTyped;
        auto match=typed?index.find(m,descriptorStorageWidth((*typed).storage),4,(*typed).storage):index.find(m);++statuses[std::size_t(match.status)];
        if(match.uniqueDefinedMap()>=0)t=applyXml(std::move(t),known[std::size_t(match.uniqueDefinedMap())]);
        else if(match.status==DescriptorXmlStatus::Defined)t.issue="Multiple matching XML definitions; no scaling chosen automatically";
        researchProvenance(t,m,found);
        if(!names.insert(t.name).second){const auto name=t.name;for(unsigned i=2;;++i){t.name=name+" #"+std::to_string(i);if(names.insert(t.name).second)break;}}
        const auto issue=researchIssue(t,b.size(),getter);if(issue.empty())++exported;else{++researchOnly;++issues[issue];}
        auto n=researchXmlNode(t,statusNames[std::size_t(match.status)],issue);scales.apply(n,[&](const dr::Node &s){root.children.push_back(s);});root.children.push_back(n);
    }
    check(exported+researchOnly==maps.size());
    dr::Node summary;summary.tag="researchsummary";summary.attributes={{"candidates",std::to_string(maps.size())},{"tables",std::to_string(exported)},{"research_only",std::to_string(researchOnly)},{"scales",std::to_string(scales.size())}};root.children.push_back(summary);
    save(root,outFile);const auto reread=load(outFile);std::size_t parsed=0,unresolved=0;std::set<std::string> tableNames;
    for(const auto &n:reread.children){if(n.tag=="researchcandidate"){++unresolved;check(!n.attr("reason").empty()&&!n.child("table")&&!n.child("scaling"));continue;}if(n.tag!="table")continue;
        dr::Table t;reason.clear();if(!dr::normalizeTable(n,reread,false,b.size(),t,reason,true)){std::cerr<<n.attr("name")<<": "<<reason<<'\n';check(false);}
        check(tableNames.insert(t.name).second);++parsed;
    }
    check(parsed==exported&&unresolved==researchOnly);
    std::cout<<id<<": usable XML="<<known.size()<<" rejected="<<rejected<<" clusters="<<found.clusters<<" descriptors="<<found.rows.size()<<" unique="<<maps.size()<<" typed="<<rawTyped<<" defined="<<statuses[0]<<" partial="<<statuses[1]<<" overlap="<<statuses[2]<<" unknown="<<statuses[3]<<" exported="<<exported<<" research_only="<<researchOnly<<" named_scales="<<scales.size()<<" roundtrip_normalized="<<parsed<<'\n';
    for(const auto &i:issues)std::cout<<"  "<<i.first<<": "<<i.second<<'\n';
}
int main(int argc,char **argv){synthetic();if(argc==7)real(argv[1],argv[2],argv[3],argv[4],argv[5],std::string(argv[6])=="denso");else check(argc==1);std::cout<<"PASS "<<checks<<" checks\n";}
