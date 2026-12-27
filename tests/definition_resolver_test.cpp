// Exercise the exact production inheritance and linear normalization core.
// libxml2 provides an independent XML input adapter; this is not a Qt GUI test.
#include "../definition_normalized.h"
#include <libxml/parser.h>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <array>
#include <sstream>
using namespace definition_resolver;
static unsigned checks=0;
static void check(bool result){++checks;assert(result);}
static std::string str(const xmlChar *p){return p?reinterpret_cast<const char*>(p):"";}
static Node convert(xmlNode *x){
    Node n;n.tag=str(x->name);
    for(auto *a=x->properties;a;a=a->next){auto *v=xmlNodeListGetString(x->doc,a->children,1);n.attributes[str(a->name)]=str(v);xmlFree(v);}
    for(auto *p=x->children;p;p=p->next)if(p->type==XML_ELEMENT_NODE)n.children.push_back(convert(p));else if(p->type==XML_TEXT_NODE||p->type==XML_CDATA_SECTION_NODE)n.text+=str(p->content);
    const auto first=n.text.find_first_not_of(" \r\n\t"),last=n.text.find_last_not_of(" \r\n\t");
    n.text=first==std::string::npos?"":n.text.substr(first,last-first+1);return n;
}
static void insert(std::map<std::string,Node>& nodes,const Node& root){
    if(root.tag=="rom"){
        check(root.child("romid")!=nullptr);
        const auto id=root.child("romid")->childText("xmlid");
        check(!id.empty()&&nodes.emplace(id,root).second);
    }else for(const auto &n:root.children)if(n.tag=="rom")insert(nodes,n);
}
static void parse(std::map<std::string,Node>& nodes,const std::string& xml){
    auto *doc=xmlReadMemory(xml.data(),int(xml.size()),"synthetic.xml",nullptr,XML_PARSE_NONET);check(doc!=nullptr);
    auto root=convert(xmlDocGetRootElement(doc));xmlFreeDoc(doc);insert(nodes,root);
}
static std::string read(const char *path){std::ifstream f(path,std::ios::binary);check(bool(f));return {std::istreambuf_iterator<char>(f),{}};}
static const Node& named(const Node& parent,const std::string& tag,const std::string& name){
    for(const auto &n:parent.children)if(n.tag==tag&&n.attr("name")==name)return n;
    std::cerr<<"Missing "<<tag<<" "<<name<<'\n';std::abort();
}
static Lookup lookup(const std::map<std::string,Node>& nodes){return [&nodes](const std::string &id,Node &n,std::string &error){const auto it=nodes.find(id);if(it==nodes.end()){error="Missing: "+id;return false;}n=it->second;return true;};}
static Table normalize(const Node &n,const Node &rom,bool rr,Offset size){Table t;std::string reason;if(!normalizeTable(n,rom,rr,size,t,reason)){std::cerr<<n.attr("name")<<": "<<reason<<'\n';std::abort();}++checks;return t;}
static bool rejects(const Node &n,const Node &rom,bool rr,Offset size){Table t;std::string why;return !normalizeTable(n,rom,rr,size,t,why)&&!why.empty();}
static void identities(){
    const std::string bytes("\x00\x81\xFE" "ABC",6);
    check(matchesIdentity(bytes,"1","81fe"));check(matchesIdentity(bytes,"0x1","81FE"));
    check(matchesIdentity(bytes,"3","ABC"));check(matchesIdentity(bytes,"5","C"));
    check(!matchesIdentity(bytes,"6","C"));check(!matchesIdentity(bytes,"-1","C"));
    check(!matchesIdentity(bytes,"ZZ","81FE"));check(!matchesIdentity(bytes,"","ABC"));
    check(!matchesIdentity(bytes,"3",""));check(!matchesIdentity(bytes,"2","ABC"));
    check(!matchesIdentity(bytes,"5","4344"));check(!matchesIdentity(bytes,"ffffffffffffffff","ABC"));
    check(!matchesIdentity(bytes," 3","ABC"));check(!matchesIdentity(bytes,"1","81FG"));
    std::string path,error;
    std::vector<DefinitionCandidate> candidates={{"/a","BASE","first"},{"/b","BASE","second"},{"/c","CAL","CAL"}};
    check(!chooseDefinitionFile("BASE",false,candidates,path,error));
    check(chooseDefinitionFile("first",true,candidates,path,error)&&path=="/a");
    check(!chooseDefinitionFile("first",false,candidates,path,error));
    check(chooseDefinitionFile("CAL",false,candidates,path,error)&&path=="/c");
    candidates.push_back({"/d","OTHER","first"});check(!chooseDefinitionFile("first",true,candidates,path,error));
}
static void fallbackOrder(){
    for(bool rr:{false,true})for(bool ef:{false,true})for(bool preferRR:{false,true})
    for(bool rrSucceeds:{false,true})for(bool efSucceeds:{false,true}){
        std::vector<bool> expected,actual;
        bool expectedSuccess=false;
        for(bool format:{preferRR,!preferRR}){
            if(format?!rr:!ef)continue;
            expected.push_back(format);
            if(format?rrSucceeds:efSucceeds){expectedSuccess=true;break;}
        }
        const bool got=selectDefinition(rr,ef,preferRR,[&](bool format){actual.push_back(format);return format?rrSucceeds:efSucceeds;});
        check(got==expectedSuccess&&actual==expected);
    }
}
static void ecuflash(){
    std::map<std::string,Node> nodes;
    parse(nodes,R"XML(<rom><romid><xmlid>BASE</xmlid><make>Example</make><flashmethod>legacy</flashmethod><memmodel>MCU</memmodel></romid>
      <scaling name="word" storagetype="uint16" endian="big" units="rpm" toexpr="x*2" frexpr="x/2" format="%0.1f"/>
      <scaling name="blob" storagetype="bloblist"><data name="off" value="00 ff"/><data name="on" value="12 34"/></scaling>
      <table name="Surface" type="3D" scaling="word" category="Test"><description>base description</description><table name="Speed" type="X Axis" elements="3" scaling="word"/><table name="Load" type="Y Axis" elements="2" scaling="word"/></table>
      <table name="Curve" type="2D" scaling="word"><table name="Mode" type="Static X Axis" elements="3"><data>A</data><data>B</data><data>C</data></table></table>
      <table name="Flag" type="1D" scaling="blob"/>
      <table name="TemplateOnly" type="1D" scaling="word"/>
      <table name="Bad" type="1D" scaling="word" address="ff"/>
      <table name="Bad" type="1D" scaling="word" address="fe"/>
      </rom>)XML");
    parse(nodes,R"XML(<rom><romid><xmlid>INTERMEDIATE</xmlid><internalidaddress>04</internalidaddress><internalidstring>OLD</internalidstring><ecuid>OLD_ECU</ecuid></romid><include>BASE</include>
      <table name="Surface" address="30"><table name="Speed" address="10"/><table type="Y Axis" name="Renamed Load" address="20"/></table>
      <table name="Curve" address="50"/><table name="Flag" address="60"/>
      </rom>)XML");
    parse(nodes,R"XML(<rom><romid><xmlid>LEAF</xmlid><internalidaddress>08</internalidaddress><internalidstring>REAL</internalidstring></romid><include>INTERMEDIATE</include>
      <table name="Surface" address="40" startpos="0x02" interval="2"><description>child description</description><table name="Speed" address="12"/></table>
      <table name="Curve"><table name="Mode" elements="2"/></table>
      </rom>)XML");
    Node r;std::string error;std::vector<std::string> diagnostics;
    check(resolve("LEAF",false,lookup(nodes),r,error,&diagnostics));
    const auto *meta=r.child("romid");check(meta&&meta->childText("make")=="Example"&&meta->childText("flashmethod")=="legacy");
    check(meta->childText("xmlid")=="LEAF"&&meta->childText("internalidstring")=="REAL"&&meta->childText("internalidaddress")=="08"&&meta->childText("ecuid").empty());
    const auto map=named(r,"table","Surface");const auto t=normalize(map,r,false,256);
    check(t.description=="child description"&&t.category=="Test");check(t.columns==3&&t.rows==2&&t.x.address=="12"&&t.y.address=="20");
    check(t.data.layout.first==0x42&&t.data.layout.step==4&&t.data.layout.count==6&&t.data.scales[0].from=="x*2");
    check(t.x.scales[0].to=="x/2"&&t.y.name=="Renamed Load");
    const auto curve=normalize(named(r,"table","Curve"),r,false,256);check(curve.columns==2&&curve.x.fixed==std::vector<std::string>({"A","B"}));
    const auto flag=normalize(named(r,"table","Flag"),r,false,256);check(flag.type=="Selectable"&&flag.data.layout.width==2&&flag.data.scales[0].choices[1]=="1234");
    check(rejects(named(r,"table","TemplateOnly"),r,false,256));check(rejects(named(r,"table","Bad"),r,false,256));
    check(std::any_of(diagnostics.begin(),diagnostics.end(),[](const std::string &s){return s.find("shortened")!=std::string::npos;}));
    check(std::any_of(diagnostics.begin(),diagnostics.end(),[](const std::string &s){return s.find("Conflicting duplicate")!=std::string::npos;}));
    auto invalid=map;invalid.attributes["address"]="f0";check(rejects(invalid,r,false,256));
    invalid=map;invalid.attributes["startpos"]="0";check(rejects(invalid,r,false,256));
    invalid=map;invalid.attributes["interval"]="ffffffffffffffff";check(rejects(invalid,r,false,256));
    invalid=map;invalid.attributes["mask"]="ff";check(rejects(invalid,r,false,256));
    invalid=map;invalid.attributes["skipCells"]="1";check(rejects(invalid,r,false,256));
    invalid=map;invalid.attributes["scaling"]="unknown";check(rejects(invalid,r,false,256));
    invalid=map;invalid.children.push_back(named(map,"table","Speed"));check(rejects(invalid,r,false,256));
    auto badFlag=named(r,"table","Flag");badFlag.attributes["interval"]="2";check(rejects(badFlag,r,false,256));
    check(!resolve("absent",false,lookup(nodes),r,error));
    parse(nodes,R"XML(<rom><romid><xmlid>CYCLE_A</xmlid></romid><include>CYCLE_B</include></rom>)XML");
    parse(nodes,R"XML(<rom><romid><xmlid>CYCLE_B</xmlid></romid><include>CYCLE_A</include></rom>)XML");
    check(!resolve("CYCLE_A",false,lookup(nodes),r,error));
    parse(nodes,R"XML(<rom><romid><xmlid>EMPTY_INCLUDE</xmlid></romid><include/></rom>)XML");
    check(resolve("EMPTY_INCLUDE",false,lookup(nodes),r,error));
    parse(nodes,R"XML(<rom><romid><xmlid>DUP_META</xmlid><internalidaddress>1</internalidaddress><internalidaddress>2</internalidaddress></romid></rom>)XML");
    check(!resolve("DUP_META",false,lookup(nodes),r,error));
    parse(nodes,R"XML(<rom><romid><xmlid>IDENTICAL</xmlid></romid><table name="same"/><table name="same"/></rom>)XML");
    diagnostics.clear();check(resolve("IDENTICAL",false,lookup(nodes),r,error,&diagnostics));check(!diagnostics.empty()&&r.children.size()==2);
    Span spanResult;check(span(255,1,1,1,1,256,spanResult)&&spanResult.first==255);
    check(!span(255,2,1,1,1,256,spanResult));check(!span(0,4,std::numeric_limits<Offset>::max(),1,1,256,spanResult));
    check(!span(0,4,1,std::numeric_limits<Offset>::max(),1,256,spanResult));
    check(!span(0,1,1,1,65537,131072,spanResult));check(!span(-1,1,1,1,1,256,spanResult));
}
static void singletonsAndDirectAxis(){
    std::map<std::string,Node> nodes;
    parse(nodes,R"XML(<rom><romid><xmlid>SCALAR</xmlid></romid>
      <scaling name="S" storagetype="uint16" endian="big" toexpr="x*2" frexpr="x/2"/>
      <table name="Singleton" type="2D" address="20" scaling="S"><table name="Axis" type="Static X Axis" elements="1"><data>Limit</data></table></table>
      <table name="Dynamic" type="2D" address="22" scaling="S"><table name="Axis" type="X Axis" elements="1" address="40" scaling="S"/></table>
      <table name="Direct" type="2D" address="24" scaling="S"><data>A</data><data>B</data></table>
      <table name="Mixed" type="2D" address="28" scaling="S"><data>A</data><table name="Axis" type="X Axis" address="40" scaling="S" elements="1"/></table>
      <table name="NoInverse" type="1D" address="2a"><scaling storagetype="uint16" toexpr="x*2"/></table>
    </rom>)XML");
    Node r;std::string reason;check(resolve("SCALAR",false,lookup(nodes),r,reason));
    for(const char *name:{"Singleton","Dynamic"}){
        auto n=named(r,"table",name);const auto main=normalize(n,r,false,256);
        Table rich;check(normalizeTable(n,r,false,256,rich,reason,true));
        check(main.type=="1D"&&main.columns==1&&main.rows==1&&!main.x.present&&rich.type=="2D"&&rich.x.present);
        check(rom_inspector::sameLayout(main.data.layout,rich.data.layout)&&main.data.layout.count==1&&main.data.layout.width==2);
        // Offline storage edit uses exactly the scalar data address, not the axis.
        const auto v=rom_inspector::encodeScaled(main.data.scales[0].from,main.data.scales[0].to,100.,2,false,false,false);
        check(bool(v)&&(*v).size()==2&&(*v)[0]==0&&(*v)[1]==50);
        std::vector<unsigned char> original(256,0xff),bytes=original;
        std::copy((*v).begin(),(*v).end(),bytes.begin()+main.data.layout.first);
        for(std::size_t i=0;i<bytes.size();++i)if(Offset(i)<main.data.layout.first||Offset(i)>=main.data.layout.end())check(bytes[i]==original[i]);
        if(name==std::string("Dynamic")){n.children[0].attributes["address"]="ff";check(rejects(n,r,false,256));}
        else{n.children[0].children.clear();check(rejects(n,r,false,256));}
    }
    auto direct=named(r,"table","Direct");const auto t=normalize(direct,r,false,256);
    check(t.type=="2D"&&t.columns==2&&t.x.fixed==std::vector<std::string>({"A","B"}));
    direct.children[1].text="";check(rejects(direct,r,false,256));
    check(rejects(named(r,"table","Mixed"),r,false,256));
    check(rejects(named(r,"table","NoInverse"),r,false,256));
    Table rich;check(normalizeTable(named(r,"table","NoInverse"),r,false,256,rich,reason,true));
    check(rich.data.scales[0].to.empty());
}
static void romraider(){
    std::map<std::string,Node> nodes;
    parse(nodes,R"XML(<roms>
    <rom><romid><xmlid>BASE</xmlid><make>Example</make><memmodel>MCU</memmodel></romid>
      <table name="Map" type="2D" storagetype="uint16" endian="big" sizey="3" category="Test"><scaling category="Other" units="other" expression="x*3" to_byte="x/3"/><scaling category="Default" units="default" expression="x*2" to_byte="x/2"/><table name="Speed" type="Y Axis" storagetype="uint8" storageaddress="0" logparam="P1"><scaling expression="x" to_byte="x"/></table></table>
      <table name="NotInLeaf" type="1D" storagetype="uint8" storageaddress="0"><scaling expression="x"/></table>
      <table name="MissingAxis" type="2D" storagetype="uint8" sizey="2"><scaling expression="x"/><table name="Speed" type="Y Axis" storageaddress="0" storagetype="uint8"><scaling expression="x"/></table></table>
      <table name="Switch" type="Switch"><state name="Off" data="00 ff"/><state name="On" data="12 34"/></table>
    </rom>
    <rom base="BASE"><romid><xmlid>R1</xmlid><internalidaddress>4</internalidaddress><internalidstring>ID1</internalidstring></romid>
      <table name="Map" storageaddress="30"><table name="Speed" storageaddress="20"/></table>
      <table name="MissingAxis" storageaddress="50"/><table name="Switch" storageaddress="70"/>
    </rom>
    <rom base="R1"><romid><xmlid>R2</xmlid><internalidaddress>4</internalidaddress><internalidstring>ID2</internalidstring></romid><table name="Map" storageaddress="40"/></rom>
    </roms>)XML");
    Node r;std::string error;check(resolve("R2",true,lookup(nodes),r,error));
    check(r.child("romid")->childText("internalidstring")=="ID2");
    check(std::none_of(r.children.begin(),r.children.end(),[](const Node& n){return n.attr("name")=="NotInLeaf";}));
    const auto node=named(r,"table","Map");const auto t=normalize(node,r,true,256);
    check(t.columns==3&&t.rows==1&&t.data.address=="40"&&t.x.address=="20"&&t.x.logparam=="P1");
    check(t.data.scales.front().unit=="default"&&t.data.scales.front().from=="x*2");
    check(rejects(named(r,"table","MissingAxis"),r,true,256));
    const auto flag=normalize(named(r,"table","Switch"),r,true,256);check(flag.type=="Selectable"&&flag.data.layout.width==2&&flag.data.scales[0].choices[1]=="1234");
    for(const auto &attr:{"swapxy","flipx","flipy"}){auto n=node;n.attributes[attr]="true";check(rejects(n,r,true,256));}
    auto n=node;n.attributes["type"]="BitwiseSwitch";check(rejects(n,r,true,256));
    n=node;n.attributes["endian"]="little";n.attributes["storagetype"]="float";check(rejects(n,r,true,256));
    n=node;for(auto &c:n.children)if(c.tag=="scaling")c.attributes.erase("to_byte");check(rejects(n,r,true,256));
    parse(nodes,R"XML(<rom><romid><xmlid>MISSING</xmlid></romid></rom>)XML");
    nodes["MISSING"].attributes["base"]="DOES_NOT_EXIST";check(!resolve("MISSING",true,lookup(nodes),r,error));
    nodes["MISSING"].attributes["base"]="MISSING";check(!resolve("MISSING",true,lookup(nodes),r,error));
}
static void metric(const char *base,const char *xmlA,const char *binA,const char *xmlB,const char *binB){
    std::map<std::string,Node> nodes;for(const char* path:{base,xmlA,xmlB})parse(nodes,read(path));
    std::size_t count[2]={0,0};int side=0;std::map<std::string,Table> first;
    std::array<std::string,2> images;std::array<std::map<std::string,Table>,2> extended;
    for(const auto &pair:{std::make_pair(std::string("LF76400Q"),binA),std::make_pair(std::string("LF76500Q"),binB)}){
        const auto bytes=read(pair.second);images[side]=bytes;Node r;std::string error;check(resolve(pair.first,false,lookup(nodes),r,error));
        const auto *meta=r.child("romid");check(meta&&matchesIdentity(bytes,meta->childText("internalidaddress"),meta->childText("internalidstring")));
        check(bytes.size()==0x200000);std::map<std::string,unsigned> rejected;
        for(const auto &n:r.children)if(n.tag=="table"){
            Table rich;std::string richReason;
            if(normalizeTable(n,r,false,bytes.size(),rich,richReason,true)){
                for(const auto *part:{&rich.data,&rich.x,&rich.y})if(part->present&&part->fixed.empty())check(part->layout.first>=0&&part->layout.end()<=Offset(bytes.size()));
                check(extended[side].emplace(rich.name,rich).second);
            }
            Table t;std::string why;if(!normalizeTable(n,r,false,bytes.size(),t,why)){++rejected[why];continue;}
            ++count[side];for(const auto *s:{&t.data,&t.x,&t.y})if(s->present&&s->fixed.empty())check(s->layout.first>=0&&s->layout.first+(s->layout.count-1)*s->layout.step+s->layout.width<=Offset(bytes.size()));
            if(side==0)check(first.emplace(t.name,t).second);else{
                const auto it=first.find(t.name);check(it!=first.end());const auto &old=it->second;
                check(t.columns==old.columns&&t.rows==old.rows&&t.data.address==old.data.address&&t.x.address==old.x.address&&t.y.address==old.y.address);
            }
        }
        auto injector=normalize(named(r,"table","Injector Scaling"),r,false,bytes.size());check(injector.data.layout.first==0x1c4ce);
        std::cout<<pair.first<<": "<<count[side]<<" tables\n";for(const auto &entry:rejected)std::cout<<"  excluded "<<entry.second<<": "<<entry.first<<'\n';++side;
    }
    check(count[0]==count[1]&&count[0]>1000);
    check(extended[0].size()==extended[1].size()&&extended[0].size()>=count[0]);
    const auto readBlock=[&](int side,Offset pos,Offset n){return images[side].substr(std::size_t(pos),std::size_t(n));};
    const Offset aSize=images[0].size(),bSize=images[1].size();
    std::vector<rom_inspector::DifferenceRange> ranges;
    for(Offset pos=0;pos<std::max(aSize,bSize);pos+=rom_inspector::blockSize){
        const auto n=std::min(rom_inspector::blockSize,std::max(aSize,bSize)-pos);
        check(rom_inspector::uncoveredDifferenceBlock(readBlock,aSize,bSize,pos,n,{},ranges).ok);
    }
    std::size_t expected=0,actual=0;for(Offset p=0;p<aSize;++p)if(images[0][p]!=images[1][p])++expected;
    std::string report;const auto write=[&](const std::string &text){report+=text;return true;};
    for(const auto &range:ranges){actual+=range.end-range.first;check(rom_inspector::writeDifferenceRange(readBlock,aSize,bSize,range,[](Offset p){return p;},[](int,Offset p){return p;},write));}
    check(actual==expected);
    std::istringstream lines(report);std::string line;
    for(Offset p=0;p<aSize;++p){if(images[0][p]==images[1][p])continue;check(bool(std::getline(lines,line)));
        std::istringstream row(line);std::string addr,offA,offB,valueA,valueB,extra;
        check(bool(row>>addr>>offA>>offB>>valueA>>valueB)&&!(row>>extra));
        check(std::stoll(addr,nullptr,16)==p&&std::stoll(offA,nullptr,16)==p&&std::stoll(offB,nullptr,16)==p);
        check(std::stoi(valueA,nullptr,16)==static_cast<unsigned char>(images[0][p])&&std::stoi(valueB,nullptr,16)==static_cast<unsigned char>(images[1][p]));
    }
    check(!std::getline(lines,line));
    std::size_t checkedSeries=0,changedSeries=0;
    for(const auto &entry:extended[0]){
        const auto it=extended[1].find(entry.first);check(it!=extended[1].end());
        const auto &a=entry.second,&b=it->second;
        const definition_resolver::Series *pa[]={&a.data,&a.x,&a.y},*pb[]={&b.data,&b.x,&b.y};
        for(int i=0;i<3;++i){const auto &x=pa[i]->layout,&y=pb[i]->layout;if(!x.count||!rom_inspector::sameLayout(x,y))continue;
            bool changed=false;for(Offset rel=0;rel<x.end()-x.first;){const auto result=rom_inspector::seriesDifferenceBlock(readBlock,x,y,rel);check(result.ok);changed|=result.count!=0;}
            bool reference=false;for(Offset j=0;j<x.count;++j)for(Offset k=0;k<x.width;++k){const auto px=x.address(j)+k,py=y.address(j)+k;reference|=bool((static_cast<unsigned char>(images[0][px])^static_cast<unsigned char>(images[1][py]))&x.maskByte(x.cellMask(j),k));}
            check(changed==reference);++checkedSeries;changedSeries+=changed;
        }
    }
    std::cout<<"Inspector tables: "<<extended[0].size()<<" / "<<extended[1].size()<<"; geometry-matched stored series: "<<checkedSeries<<"; changed: "<<changedSeries<<"\n";
    std::cout<<"Raw comparison: "<<actual<<" different bytes, "<<ranges.size()<<" ranges; exact TXT byte rows verified\n";
}
// An EcuFlash car file names an axis override POSITIONALLY and omits `type`:
// <table name="X" address="..."/>. The base names the same axis semantically
// ("Load"), so neither `type` nor `name` matched; the override was appended as an
// EXTRA axis, the table was then rejected as "unknown axis type", and it never
// reached the map tree. The rejection IS recorded -- definition_loader.cpp logs the
// table name and reason and counts it -- but the tuner sees only an absent table.
// Measured on RomRaider's published A2WC412D, unmodified: 204 of its 288 tables
// loaded; 287 after the role fallback. Across RomRaider's standard set, 331 ROMs:
// 71,010 tables loading before, 95,337 after. The form appears 24,124 times in that
// set and 24,124 more in the metric set -- 48,248 across 476 of the 666 files in both
// -- so refusing it rejects the corpus the loader exists to read.
// The second half of the fix matters as much: merge() must NOT copy the positional
// name onto the inherited axis, or the table loads with its axes relabelled "X"/"Y"
// -- 24,304 tables in that set. This case asserts both.
static void positionalAxisOverride(){
    std::map<std::string,Node> nodes;
    parse(nodes,R"XML(<rom><romid><xmlid>PBASE</xmlid><make>Example</make><flashmethod>legacy</flashmethod><memmodel>MCU</memmodel></romid>
      <scaling name="word" storagetype="uint16" endian="big" units="rpm" toexpr="x*2" frexpr="x/2" format="%0.1f"/>
      <table name="Boost" type="3D" scaling="word" category="Test"><table name="Engine Speed" type="X Axis" elements="3" scaling="word"/><table name="Load" type="Y Axis" elements="2" scaling="word"/></table>
      </rom>)XML");
    parse(nodes,R"XML(<rom><romid><xmlid>PLEAF</xmlid><internalidaddress>08</internalidaddress><internalidstring>REAL</internalidstring></romid><include>PBASE</include>
      <table name="Boost" address="300"><table name="X" address="100"/><table name="Y" address="200"/></table>
      </rom>)XML");
    Node r;std::string error;std::vector<std::string> diagnostics;
    check(resolve("PLEAF",false,lookup(nodes),r,error,&diagnostics));
    const auto map=named(r,"table","Boost");const auto t=normalize(map,r,false,4096);
    // The positional overrides must land on the inherited axes, not append new ones.
    check(t.columns==3&&t.rows==2);
    check(t.x.address=="100"&&t.y.address=="200");
    // The inherited semantic names survive: an override supplies the address, not the name.
    check(t.x.name=="Engine Speed"&&t.y.name=="Load");
}

int main(int argc,char **argv){
    identities();fallbackOrder();ecuflash();singletonsAndDirectAxis();positionalAxisOverride();romraider();std::cout<<"Synthetic checks: "<<checks<<" PASS\n";
    if(argc==6)metric(argv[1],argv[2],argv[3],argv[4],argv[5]);else check(argc==1);
    std::cout<<"Total checks: "<<checks<<" PASS\n";
    return 0;
}
