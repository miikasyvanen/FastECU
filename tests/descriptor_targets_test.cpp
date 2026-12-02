// Real descriptor-target discovery, XML identity/normalization and matching.
// libxml2 is an independent test adapter; FastECU itself still uses Qt XML.
#include "../definition_normalized.h"
#include <libxml/parser.h>
#include <array>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
using namespace rom_inspector;
namespace dr=definition_resolver;
static unsigned checks=0;
static void check(bool result){++checks;assert(result);}
static Span area(Offset address,int width,int count,int start=1,int interval=1){
    const auto s=span(address,width,start,interval,count,0x100000);check(bool(s));return *s;
}
static DescriptorMap target(Offset data,Offset x,int nx,Offset y=-1,int ny=1){return {data,x,y,nx,ny,{}};}
static void synthetic(){
    using Layout=DescriptorLayout;
    DescriptorSearch records;
    records.rows={{{0x100,0x500,-1,0x300,4,1,12,Layout::Leading12},0,0},
                  {{0x10c,0x500,-1,0x300,4,1,12,Layout::Trailing12},1,1},
                  {{0x118,0x501,-1,0x300,4,1,12,Layout::Leading12},1,0},
                  {{0x124,0x500,0x600,0x200,4,2,20,Layout::Leading20},1,0},
                  {{0x138,0x500,0x600,0x200,4,2,16,Layout::Trailing16},1,0},
                  {{0x148,0x500,0x600,0x200,2,4,20,Layout::Leading20},1,0}};
    const auto maps=collectDescriptorMaps(records);
    check(maps.size()==4&&maps[0].data==0x200&&maps[1].data==0x200&&maps[2].data==0x300);
    check(maps[0].columns==2&&maps[0].rows==4&&maps[0].references==std::vector<std::size_t>{5});
    check(maps[1].columns==4&&maps[1].rows==2&&maps[1].references==std::vector<std::size_t>({3,4}));
    check(maps[2].x==0x500&&maps[2].references==std::vector<std::size_t>({0,1}));
    check(maps[3].x==0x501&&maps[3].references==std::vector<std::size_t>{2});
    check(collectDescriptorMaps(DescriptorSearch{}).empty());
    using S=DescriptorXmlStatus;using F=DescriptorXmlFilter;
    DescriptorXmlIndex xml;
    xml.add(3,area(0x200,2,8),area(0x500,1,4),area(0x600,1,2),4,2,0x200,true);
    xml.add(4,area(0x300,1,4),area(0x500,2,4),{},4,1,0x300);
    // Sparse data and startpos: declared base is not the first stored byte.
    xml.add(8,area(0x700,2,2,2,4),area(0x900,1,2),{},2,1,0x700);
    // Multiple aliases for exactly the same geometry.
    xml.add(5,area(0x300,1,4),area(0x500,2,4),{},4,1,0x300);
    xml.add(9,area(0xa00,1,4),{}, {},4,1,0xa00); // static axis, not a stored pointer
    xml.add(10,area(0x100,1,256),area(0x600,1,2),{},256,1,0x100); // large earlier overlap
    xml.finish();
    check(xml.find(maps[0]).status==S::Partial); // same data, wrong shape
    check(xml.find(maps[1]).status==S::Defined&&xml.find(maps[1]).uniqueDefinedMap()==3);
    const auto aliases=xml.find(maps[2]);check(aliases.status==S::Defined&&aliases.maps==std::vector<int>({4,5})&&aliases.uniqueDefinedMap()==-1);
    check(xml.find(maps[3]).status==S::Partial);
    check(xml.find(target(0x301,0x500,2)).status==S::Overlap);
    check(xml.find(target(0x500,0x500,2)).status==S::Unknown); // shared X axis alone
    check(xml.find(target(0x700,0x900,2)).status==S::Partial); // declared base only
    check(xml.find(target(0x702,0x900,2)).status==S::Defined); // effective address
    check(xml.find(target(0x704,0x900,2)).status==S::Unknown); // gap in physical span
    check(xml.find(target(0x709,0x900,2)).status==S::Overlap); // straddles next element
    check(xml.find(target(0xa00,0x900,4)).status==S::Partial);
    check(xml.find(target(0x1f0,0x900,2)).status==S::Overlap);
    check(descriptorPreviewLayout(area(0x300,1,4))&&!descriptorPreviewLayout(area(0x700,2,2,2,4)));
    const bool expected[4][4]={{true,true,true,true},{false,true,true,true},{false,false,false,true},{false,true,true,false}};
    for(int f=0;f<4;++f)for(int s=0;s<4;++s)check(descriptorXmlVisible(static_cast<S>(s),static_cast<F>(f))==expected[f][s]);
    // Target bytes outside the directory, different widths in axis and data.
    std::vector<unsigned char> image(0x30000,0xff);
    auto word=[&](Offset p,unsigned value){for(int i=0;i<4;++i)image[std::size_t(p+i)]=static_cast<unsigned char>(value>>(24-i*8));};
    const Offset directory=0x10000,data=0x21000,axis=0x22000;
    word(directory,3u<<24);word(directory+4,axis);word(directory+8,data);
    word(directory+12,data);word(directory+16,axis);word(directory+20,3u<<24);
    image[data]=9;image[data+1]=20;image[data+2]=31;
    for(int i=0;i<3;++i){image[axis+2*i]=0;image[axis+2*i+1]=static_cast<unsigned char>(i+1);}
    const auto found=findDescriptorClusters(image.data()+directory,24,directory,image.size(),0x10000);
    const auto dedup=collectDescriptorMaps(found);
    check(found.clusters==1&&found.rows.size()==2&&dedup.size()==1&&dedup[0].references.size()==2);
    const auto &m=dedup[0];check(m.data==data&&m.x==axis&&m.y<0&&m.columns==3&&m.rows==1);
    const auto values=previewCandidateSeries(image.data(),image.size(),m.data,m.columns,1,false,false,false,"x*2","x/2");
    const auto axisValues=previewCandidateSeries(image.data(),image.size(),m.x,m.columns,2,false,false,false,"x","x");
    check(values.error==CandidatePreviewError::None&&values.reversible&&values.values==std::vector<double>({18,40,62}));
    check(axisValues.error==CandidatePreviewError::None&&axisValues.values==std::vector<double>({1,2,3}));
    std::cout<<"Synthetic target/alias/XML/filter/preview checks: "<<checks<<" PASS\n";
}
static std::string read(const char *path){std::ifstream in(path,std::ios::binary);check(bool(in));return {std::istreambuf_iterator<char>(in),{}};}
static std::string str(const xmlChar *p){return p?reinterpret_cast<const char*>(p):"";}
static dr::Node convert(xmlNode *x){
    dr::Node n;n.tag=str(x->name);
    for(auto *a=x->properties;a;a=a->next){auto *v=xmlNodeListGetString(x->doc,a->children,1);n.attributes[str(a->name)]=str(v);xmlFree(v);}
    for(auto *p=x->children;p;p=p->next)if(p->type==XML_ELEMENT_NODE)n.children.push_back(convert(p));else if(p->type==XML_TEXT_NODE||p->type==XML_CDATA_SECTION_NODE)n.text+=str(p->content);
    const auto first=n.text.find_first_not_of(" \r\n\t"),last=n.text.find_last_not_of(" \r\n\t");
    n.text=first==std::string::npos?"":n.text.substr(first,last-first+1);return n;
}
static void insert(std::map<std::string,dr::Node>& nodes,const dr::Node &n){
    if(n.tag=="rom"){const auto *meta=n.child("romid");check(meta&&!meta->childText("xmlid").empty());check(nodes.emplace(meta->childText("xmlid"),n).second);}
    else for(const auto &child:n.children)if(child.tag=="rom")insert(nodes,child);
}
static void external(int argc,char **argv){
    check(argc>=4);const std::string id=argv[1],binary=read(argv[2]);const auto *bytes=reinterpret_cast<const unsigned char*>(binary.data());
    std::map<std::string,dr::Node> nodes;
    for(int i=3;i<argc;++i){auto *doc=xmlReadFile(argv[i],nullptr,XML_PARSE_NONET);check(doc!=nullptr);insert(nodes,convert(xmlDocGetRootElement(doc)));xmlFreeDoc(doc);}
    auto lookup=[&](const std::string &key,dr::Node &n,std::string &error){const auto it=nodes.find(key);if(it==nodes.end()){error="Missing: "+key;return false;}n=it->second;return true;};
    dr::Node resolved;std::string error;check(dr::resolve(id,false,lookup,resolved,error));
    const auto *meta=resolved.child("romid");check(meta&&dr::matchesIdentity(binary,meta->childText("internalidaddress"),meta->childText("internalidstring")));
    DescriptorXmlIndex index;std::vector<dr::Table> tables;std::size_t rejected=0;
    for(const auto &n:resolved.children)if(n.tag=="table"){
        dr::Table t;std::string reason;if(!dr::normalizeTable(n,resolved,false,binary.size(),t,reason,true)){++rejected;continue;}
        index.add(int(tables.size()),t.data.layout,t.x.layout,t.y.layout,int(t.columns),int(t.rows),dr::integer(t.data.address,16),t.y.present);
        tables.push_back(std::move(t));
    }
    index.finish();check(!tables.empty());
    check(binary.size()>0x10000);const auto found=findDescriptorClusters(bytes+0x10000,std::min<Offset>(binary.size(),0x80000)-0x10000,0x10000,binary.size(),0x10000);
    const auto maps=collectDescriptorMaps(found);std::array<std::size_t,4> counts{};std::size_t refs=0,ambiguous=0,typed=0,golden=0;
    std::set<int> matchedDefinitions;std::map<Offset,std::size_t> addresses;
    for(const auto &m:maps){
        ++addresses[m.data];refs+=m.references.size();check(!m.references.empty());
        for(auto ref:m.references){const auto &c=found.rows.at(ref).candidate;check(c.data==m.data&&c.x==m.x&&c.y==m.y&&c.columns==m.columns&&c.rows==m.rows);}
        auto match=index.find(m);++counts[std::size_t(match.status)];
        if(match.status==DescriptorXmlStatus::Defined){
            matchedDefinitions.insert(match.maps.begin(),match.maps.end());
            if(match.uniqueDefinedMap()<0){++ambiguous;continue;}
            const auto &t=tables[std::size_t(match.uniqueDefinedMap())];
            if(descriptorPreviewLayout(t.data.layout)&&descriptorPreviewLayout(t.x.layout)&&(t.rows==1||descriptorPreviewLayout(t.y.layout)))++typed;
        }
        // Independent, real-ROM golden geometry/width/value assertions from
        // the LF9F000R research XML. Known names are reference hints, not proof.
        if(id=="LF9F000R"&&((m.data==0x4106a&&m.x==0x44afc&&m.columns==21&&m.rows==1)||(m.data==0x28734&&m.x==0x28730&&m.y==0x2872a&&m.columns==4&&m.rows==6))){
            ++golden;check(match.status==DescriptorXmlStatus::Defined);
            auto definition=std::find_if(match.maps.begin(),match.maps.end(),[&](int i){const auto &t=tables[std::size_t(i)];return m.data==0x4106a?t.data.layout.width==1&&t.x.layout.width==2:t.data.layout.width==2&&t.x.layout.width==1&&t.y.layout.width==1;});
            check(definition!=match.maps.end());const auto &t=tables[std::size_t(*definition)];
            const auto v=previewCandidateSeries(bytes,binary.size(),m.data,m.columns*m.rows,int(t.data.layout.width),false,false,false,"x","x");
            const auto x=previewCandidateSeries(bytes,binary.size(),m.x,m.columns,int(t.x.layout.width),false,false,false,"x","x");
            check(v.error==CandidatePreviewError::None&&x.error==CandidatePreviewError::None&&v.reversible&&x.reversible);
            if(m.data==0x4106a)check(v.values.size()==21&&v.values.front()==9&&v.values.back()==54&&x.values[1]==2048);
            else {
                const auto y=previewCandidateSeries(bytes,binary.size(),m.y,m.rows,int(t.y.layout.width),false,false,false,"x","x");
                check(v.values.size()==24&&v.values.front()==100&&v.values.back()==70&&x.values.size()==4&&y.error==CandidatePreviewError::None&&y.values.size()==6);
            }
            std::cout<<"  golden target=0x"<<std::hex<<m.data<<" x=0x"<<m.x<<" y=0x"<<m.y<<std::dec<<" shape="<<m.columns<<'x'<<m.rows<<" widths="<<t.data.layout.width<<'/'<<t.x.layout.width<<'/'<<t.y.layout.width<<" first="<<v.values.front()<<" last="<<v.values.back()<<" PASS\n";
        }
    }
    check(refs==found.rows.size());check(std::is_sorted(maps.begin(),maps.end(),[](const DescriptorMap &a,const DescriptorMap &b){return a.data<b.data;}));
    if(id=="LF9F000R")check(found.clusters==16&&refs==2375&&maps.size()==2056&&counts[0]>0&&golden==2);
    std::cout<<id<<": XML usable="<<tables.size()<<" rejected="<<rejected<<" clusters="<<found.clusters<<" descriptors="<<refs<<" unique_maps="<<maps.size()<<" unique_data_addresses="<<addresses.size()<<" defined="<<counts[0]<<" partial="<<counts[1]<<" overlap="<<counts[2]<<" unknown="<<counts[3]<<" ambiguous_defined="<<ambiguous<<" simple_geometry_unique_xml="<<typed<<" matched_xml_definitions="<<matchedDefinitions.size()<<"\n";
}
int main(int argc,char **argv){synthetic();if(argc>1)external(argc,argv);std::cout<<"PASS: "<<checks<<" target/geometry checks\n";}
