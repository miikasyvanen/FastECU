// Run against the actual bundled catalogs using a non-Qt XML input adapter.
#include "../resource_catalog.h"
#include <libxml/parser.h>
#include <cassert>
#include <iostream>
using namespace resource_catalog;
static unsigned count=0;
static void check(bool result){++count;assert(result);}
static std::string str(const xmlChar *p){return p?reinterpret_cast<const char*>(p):"";}
static Node convert(xmlNode *x){
    Node n;n.tag=str(x->name);
    for(auto *a=x->properties;a;a=a->next){auto *v=xmlNodeListGetString(x->doc,a->children,1);n.attributes[str(a->name)]=str(v);xmlFree(v);}
    for(auto *p=x->children;p;p=p->next)if(p->type==XML_ELEMENT_NODE)n.children.push_back(convert(p));else if(p->type==XML_TEXT_NODE||p->type==XML_CDATA_SECTION_NODE)n.text+=str(p->content);
    return n;
}
static Node read(const char *path){auto *d=xmlReadFile(path,nullptr,XML_PARSE_NONET);check(d!=nullptr);auto n=convert(xmlDocGetRootElement(d));xmlFreeDoc(d);return n;}
static Node &child(Node &n,const std::string &tag){for(auto &c:n.children)if(c.tag==tag)return c;std::abort();}
int main(int argc,char **argv){
    check(argc==3);const Node menu=read(argv[1]),protocols=read(argv[2]);std::string why;
    check(validateMenu(menu,menu,why));check(validateProtocols(protocols,protocols,why));
    auto m=menu;auto &items=m.children[0].children[0].children;
    std::swap(items[0],items[1]);check(validateMenu(m,menu,why));
    items[0].attributes["id"]="not_a_known_action";check(!validateMenu(m,menu,why));
    m=menu;m.children[0].children[0].children.push_back(m.children[0].children[0].children[0]);check(!validateMenu(m,menu,why));
    auto p=protocols;auto &first=p.children[0].children[0];child(first,"description").text="External description";check(validateProtocols(p,protocols,why));
    child(first,"mcu").text="Other MCU";check(!validateProtocols(p,protocols,why));
    p=protocols;p.children[0].children[0].attributes["alias"]="unsafe-alias";check(!validateProtocols(p,protocols,why));
    p=protocols;auto &ps=p.children[0].children;
    auto k=std::find_if(ps.begin(),ps.end(),[](const Node &n){return kernelName(n.childText("kernel"));});check(k!=ps.end());
    child(*k,"kernel").text="custom.bin";check(validateProtocols(p,protocols,why));child(*k,"kernel").text="../custom.bin";check(!validateProtocols(p,protocols,why));
    p=protocols;auto &write=child(p.children[0].children[0],"write");write.text="no";check(validateProtocols(p,protocols,why));
    p=protocols;auto &defs=p.children[0].children;auto disabled=std::find_if(defs.begin(),defs.end(),[](const Node &n){return n.childText("write")=="no";});check(disabled!=defs.end());child(*disabled,"write").text="yes";check(!validateProtocols(p,protocols,why));
    p=protocols;auto &cars=p.children[1].children;std::swap(cars[0],cars[1]);check(!validateProtocols(p,protocols,why));
    p=protocols;auto extra=p.children[1].children[0];child(extra,"make").text="Subaru";child(extra,"model").text="Custom alias";child(extra,"protocol").text=p.children[0].children[0].attr("name");p.children[1].children.push_back(extra);check(validateProtocols(p,protocols,why));
    child(p.children[1].children.back(),"protocol").text="unknown";check(!validateProtocols(p,protocols,why));
    check(kernelName("custom_v2.bin")&&!kernelName("../x.bin")&&!kernelName("C:x.bin")&&!kernelName("x/y.bin"));
    std::cout<<"PASS "<<count<<" catalog assertions\n";
}
