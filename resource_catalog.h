#ifndef FASTECU_RESOURCE_CATALOG_H
#define FASTECU_RESOURCE_CATALOG_H

#include "definition_resolver.h"

// External files may configure existing functionality, not invent new
// flashing implementations or enable an operation disabled by this build.
namespace resource_catalog {
using definition_resolver::Node;
inline bool fail(std::string &reason, const std::string &message){reason=message;return false;}
inline bool kernelName(const std::string &name){
    if(name.size()<=4||name.size()>255||name.substr(name.size()-4)!=".bin")return false;
    return std::all_of(name.begin(),name.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.';});
}
inline const Node *single(const Node &node,const std::string &tag){
    const Node *result=nullptr;
    for(const auto &child:node.children)if(child.tag==tag){if(result)return nullptr;result=&child;}
    return result;
}
inline bool root(const Node &n){return n.tag=="config"&&n.attr("name")=="FastECU";}
inline void menuIds(const Node &n,std::map<std::string,std::string> &ids){
    for(const auto &c:n.children){
        if(c.tag=="menuitem"&&c.attr("name")!="Separator")ids.emplace(c.attr("id"),c.attr("checkable"));
        else if(c.tag=="menu")menuIds(c,ids);
    }
}
inline bool menuItems(const Node &n,const std::map<std::string,std::string> &allowed,std::set<std::string> &seen,std::string &reason,int depth){
    for(const auto &c:n.children){
        if(c.tag=="menu"&&depth<2){
            if(c.attr("name").empty()||!menuItems(c,allowed,seen,reason,depth+1))return fail(reason,"invalid menu: "+c.attr("name")+" "+reason);
        }else if(c.tag=="menuitem"&&depth>0){
            if(c.attr("name").empty()||!c.children.empty())return fail(reason,"invalid menu item");
            const auto id=c.attr("id");
            if(c.attr("name")=="Separator"){if(id!="separator")return fail(reason,"invalid separator");continue;}
            if(!allowed.count(id)||!seen.insert(id).second)return fail(reason,"unknown or duplicate menu action: "+id);
            if(c.attr("checkable")!=allowed.at(id))return fail(reason,"action checkable flag differs from this build: "+id);
            for(const auto &a:{"checkable","toolbar"})if(c.attr(a)!="true"&&c.attr(a)!="false")return fail(reason,"invalid menu flag: "+id);
        }else return fail(reason,"unsupported menu element or depth: "+c.tag);
    }
    return true;
}
inline bool validateMenu(const Node &external,const Node &bundled,std::string &reason){
    const auto *menus=single(external,"ecu_menu_definitions"),*stock=single(bundled,"ecu_menu_definitions");
    if(!root(external)||!menus||!stock)return fail(reason,"missing or duplicate menu catalog");
    std::map<std::string,std::string> allowed;std::set<std::string> seen;menuIds(*stock,allowed);
    if(!menuItems(*menus,allowed,seen,reason,0))return false;
    return !seen.empty()||fail(reason,"empty menu catalog");
}
inline bool fields(const Node &n,std::map<std::string,std::string> &values){
    for(const auto &c:n.children)if(!c.children.empty()||!values.emplace(c.tag,c.text).second)return false;
    return true;
}
inline bool protocolFields(const Node &external,const Node &stock,std::string &reason){
    std::map<std::string,std::string> a,b;
    if(external.attributes!=stock.attributes)return fail(reason,"protocol identity or alias changed");
    if(!fields(external,a)||!fields(stock,b))return fail(reason,"duplicate or nested protocol field");
    // Keep dispatch, MCU, checksum, addressing and transport contracts bound
    // to the executable. Descriptions may change and permissions may only
    // be narrowed. A named external kernel is an explicit operator choice.
    if(a.size()!=b.size())return fail(reason,"protocol field set differs from this build");
    for(const auto &entry:b){
        const auto i=a.find(entry.first);if(i==a.end())return fail(reason,"missing protocol field: "+entry.first);
        if(entry.first=="description")continue;
        if(entry.first=="kernel"&&kernelName(entry.second)&&kernelName(i->second))continue;
        if((entry.first=="read"||entry.first=="test_write"||entry.first=="write")&&i->second=="no")continue;
        if(i->second!=entry.second)return fail(reason,"unsupported change to protocol field: "+entry.first);
    }
    return true;
}
inline bool validateProtocols(const Node &external,const Node &bundled,std::string &reason){
    if(!root(external)||external.children.size()!=2||external.children[0].tag!="protocols"||external.children[1].tag!="car_models")
        return fail(reason,"expected protocols followed by car_models");
    const auto *stock=single(bundled,"protocols"),*stockModels=single(bundled,"car_models");
    if(!stock||!stockModels)return fail(reason,"invalid bundled protocol catalog");
    std::map<std::string,const Node *> known;
    for(const auto &p:stock->children)known.emplace(p.attr("name"),&p);
    std::set<std::string> included;
    for(const auto &p:external.children[0].children){
        const auto name=p.attr("name");const auto it=known.find(name);
        if(p.tag!="protocol"||it==known.end()||!included.insert(name).second)return fail(reason,"unknown or duplicate protocol: "+name);
        if(!protocolFields(p,*it->second,reason))return fail(reason,name+": "+reason);
    }
    // Persisted protocol_id is a vehicle index. Existing rows must keep
    // their identity and order, otherwise an older profile could select a
    // different ECU. Additional rows can reference an existing protocol.
    const auto &models=external.children[1].children;
    if(models.size()<stockModels->children.size())return fail(reason,"existing vehicle rows must be retained in order");
    const std::set<std::string> modelFields={"make","model","version","type","kw","hp","fuel","year","protocol"};
    for(std::size_t i=0;i<models.size();++i){
        const auto &m=models[i];std::map<std::string,std::string> values;
        if(m.tag!="car_model"||!fields(m,values)||values.size()!=modelFields.size())return fail(reason,"invalid vehicle row");
        for(const auto &key:modelFields)if(!values.count(key))return fail(reason,"missing vehicle field: "+key);
        const auto &protocol=values.at("protocol");
        if(i<stockModels->children.size()){
            const auto &old=stockModels->children[i];
            for(const auto &key:{"make","model","version","protocol"})if(values.at(key)!=old.childText(key))return fail(reason,"existing vehicle identity/order changed");
            // Two legacy bundled rows refer to missing protocol definitions;
            // preserve them only as-is, never accept a new unresolved row.
            if(!known.count(protocol)){
                if(!definition_resolver::sameNode(m,old))return fail(reason,"changed unresolved legacy vehicle");
                continue;
            }
        }else{
            if(values.at("make")!="Subaru"||values.at("model").empty())return fail(reason,"unsupported additional vehicle");
        }
        if(!included.count(protocol))return fail(reason,"vehicle references missing protocol: "+protocol);
    }
    return !included.empty()||fail(reason,"empty protocol catalog");
}
} // namespace resource_catalog
#endif
