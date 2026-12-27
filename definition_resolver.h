#ifndef FASTECU_DEFINITION_RESOLVER_H
#define FASTECU_DEFINITION_RESOLVER_H

#include <algorithm>
#include <functional>
#include <cstdlib>
#include <cerrno>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <utility>

// Format-independent inheritance. The Qt XML reader and tests use the same
// merge algorithm. Attributes present in a child override inherited ones.
namespace definition_resolver {
struct Node {
    std::string tag, text;
    std::map<std::string,std::string> attributes;
    std::vector<Node> children;
    std::string conflict; // unresolved conflicting definitions must never reach an editor
    bool staticPrefix=false; // inherited static labels shortened by an explicit elements override
    std::string attr(const std::string &key) const {
        const auto i=attributes.find(key);return i==attributes.end()?std::string():i->second;
    }
    const Node *child(const std::string &key) const {
        for(const auto &n:children)if(n.tag==key)return &n;
        return nullptr;
    }
    std::string childText(const std::string &key) const {const auto *n=child(key);return n?n->text:std::string();}
};
inline bool axis(const Node &n){return n.tag=="table"&&(n.attr("type").find("Axis")!=std::string::npos);}
// An axis override's role. `type` names it when present. When it is absent, the
// child's NAME names it: EcuFlash car files declare an axis override positionally,
// as <table name="X" address="..."/>, and leave `type` to the base. That form is not
// a malformed entry -- it is the format's own convention, used 48,248 times across
// 71% of the files in RomRaider's SubaruDefs. Without this fallback such a child
// matches no inherited axis (the base names axes semantically, "Boost Error", not
// "Y"), so the override is appended as an EXTRA axis, the table is then rejected as
// "unknown axis type" and does not reach the map tree. It is not silent -- the
// rejection is recorded with the table name and reason in the loader's diagnostics
// (definition_loader.cpp) and counted -- but a tuner sees only that the table is
// absent from the tree, and has no reason to go looking in a log for it.
inline std::string role(const Node &n){
    const auto t=n.attr("type");
    if(t.find("X Axis")!=std::string::npos)return "X";
    if(t.find("Y Axis")!=std::string::npos)return "Y";
    if(t.empty()){const auto name=n.attr("name");if(name=="X"||name=="Y")return name;}
    return "";
}
inline bool sameChild(const Node &a,const Node &b,const std::string &parent){
    if(a.tag!=b.tag)return false;
    if(a.tag=="table"){
        if(parent=="table"&&!role(a).empty()&&!role(b).empty())return role(a)==role(b);
        return !a.attr("name").empty()&&a.attr("name")==b.attr("name");
    }
    if(a.tag=="scaling"){
        if(parent=="rom")return a.attr("name")==b.attr("name");
        const auto key=[](const Node &n){auto s=n.attr("category");return s.empty()?std::string("Default"):s;};
        return key(a)==key(b);
    }
    return a.tag!="data"&&a.tag!="state"&&a.tag!="bit"&&a.tag!="include";
}
// A file name is an explicit EcuFlash include selector, not a CAL ID.
// A concrete ROM still has to be identified by its internal ID, never by its filename.
struct DefinitionCandidate { std::string path, xmlid, stem; };
inline bool chooseDefinitionFile(const std::string &key, bool include,
                                 const std::vector<DefinitionCandidate> &candidates,
                                 std::string &path, std::string &error) {
    std::set<std::string> byId, byName;
    for (const auto &candidate : candidates) {
        if (candidate.xmlid == key) byId.insert(candidate.path);
        if (include && candidate.stem == key) byName.insert(candidate.path);
    }
    const auto &matches = include && !byName.empty() ? byName : byId;
    if (matches.size() == 1) { path = *matches.begin(); return true; }
    error = (matches.empty() ? "Missing XML definition: " : "Ambiguous XML definition: ") + key;
    for (const auto &candidate : matches) error += "\n  " + candidate;
    return false;
}
inline bool sameNode(const Node &a, const Node &b) {
    if (a.tag != b.tag || a.text != b.text || a.attributes != b.attributes ||
        a.conflict != b.conflict || a.staticPrefix != b.staticPrefix || a.children.size() != b.children.size()) return false;
    for (std::size_t i = 0; i < a.children.size(); ++i)
        if (!sameNode(a.children[i], b.children[i])) return false;
    return true;
}
inline void diagnose(std::vector<std::string> *diagnostics, const std::string &message) {
    if (diagnostics) diagnostics->push_back(message);
}
// Do not let merge() silently choose one of several definitions. Identical
// duplicates are harmless; differing duplicates poison just that table/scale.
inline void cleanDuplicates(Node &node, const std::string &context,
                            std::vector<std::string> *diagnostics) {
    std::vector<Node> unique;
    for (auto child : node.children) {
        if (child.tag == "table" || child.tag == "scaling") {
            cleanDuplicates(child, context + "/" + child.attr("name"), diagnostics);
            auto old = std::find_if(unique.begin(), unique.end(), [&](const Node &n) {
                return sameChild(n, child, node.tag);
            });
            if (old != unique.end()) {
                const std::string key = context + "/" + child.tag + ": " + child.attr("name");
                if (sameNode(*old, child)) diagnose(diagnostics, "Identical duplicate ignored: " + key);
                else {
                    diagnose(diagnostics, "Conflicting duplicate excluded: " + key);
                    old->conflict = "conflicting duplicate: " + key;
                    if (node.tag != "rom") node.conflict = old->conflict;
                }
                continue;
            }
        }
        unique.push_back(std::move(child));
    }
    node.children = std::move(unique);
}
inline long staticCount(const std::string &s) {
    if (s.empty()) return -1;
    char *end = nullptr; errno = 0;
    const auto n = std::strtol(s.c_str(), &end, 10);
    return errno || end != s.c_str()+s.size() || n < 1 ? -1 : n;
}
inline Node merge(Node inherited,const Node &child){
    // Legacy EcuFlash static axes: a child can shorten the declared number
    // of elements without supplying new labels. FastECU historically reads
    // labels in declaration order up to the child dimension. Only truncate
    // a well-formed inherited list on an explicit reduction; never guess
    // labels for a malformed list or a newly supplied list.
    if (inherited.attr("type").find("Static")==0 && !child.child("data") &&
        !child.attr("elements").empty() &&
        (child.attr("type").empty() || child.attr("type")==inherited.attr("type"))) {
        const auto before=staticCount(inherited.attr("elements"));
        const auto after=staticCount(child.attr("elements"));
        const auto count=std::count_if(inherited.children.begin(),inherited.children.end(),[](const Node &n){return n.tag=="data";});
        if (after>0 && before>after && count==before) {
            long index=0;
            inherited.children.erase(std::remove_if(inherited.children.begin(),inherited.children.end(),[&](const Node &n){return n.tag=="data" && ++index>after;}),inherited.children.end());
            inherited.staticPrefix=true;
        }
    }
    if (child.child("data")) inherited.staticPrefix=child.staticPrefix;
    if (child.staticPrefix) inherited.staticPrefix=true;
    if (!child.conflict.empty()) inherited.conflict=child.conflict;
    inherited.tag=child.tag;
    for(const auto &a:child.attributes){
        // A positional axis override supplies an ADDRESS, never a label. Its name is the
        // slot it fills ("X"/"Y"); the base holds the real one ("Engine Speed"). Copying it
        // over would relabel the axis in the map window, which reads Table::x.name -- on
        // RomRaider's standard set that is 24,304 tables shown with axes named "X" and "Y".
        if(a.first=="name" && (a.second=="X"||a.second=="Y") && child.attr("type").empty()
           && !inherited.attr("name").empty() && inherited.attr("name")!=a.second) continue;
        inherited.attributes[a.first]=a.second;
    }
    if(!child.text.empty()||child.children.empty())inherited.text=child.text;
    for(const auto &tag:{std::string("data"),std::string("state"),std::string("bit")}){
        if(child.child(tag))inherited.children.erase(std::remove_if(inherited.children.begin(),inherited.children.end(),[&](const Node &n){return n.tag==tag;}),inherited.children.end());
    }
    for(const auto &n:child.children){
        if(n.tag=="include")continue;
        auto it=std::find_if(inherited.children.begin(),inherited.children.end(),[&](const Node &old){return sameChild(old,n,child.tag);});
        if(it==inherited.children.end())inherited.children.push_back(n);
        else if(n.tag=="description" || (child.tag=="romid")) *it=n;
        else *it=merge(*it,n);
    }
    return inherited;
}
// RomRaider BASE entries describe storage and scaling, not live addresses.
// A concrete descendant supplies addresses for its selected tables; a later
// concrete-to-concrete inheritance retains the parent's actual addresses.
inline void removeTemplateAddresses(Node &node) {
    if (node.tag=="table") node.attributes.erase("storageaddress");
    for (auto &child:node.children) removeTemplateAddresses(child);
}
inline bool concrete(const Node &rom){const auto *id=rom.child("romid");return id&&!id->childText("internalidstring").empty()&&!id->childText("internalidaddress").empty();}
using Lookup=std::function<bool(const std::string&,Node&,std::string&)>;
inline bool resolve(const std::string &id,bool rr,const Lookup &lookup,Node &out,std::string &error,std::vector<std::string> &stack,std::vector<std::string> *diagnostics){
    if(id.empty()||stack.size()>=64||std::find(stack.begin(),stack.end(),id)!=stack.end()){
        error="Cyclic, empty or excessively deep inheritance: "+id;return false;
    }
    Node leaf;if(!lookup(id,leaf,error))return false;
    if (std::count_if(leaf.children.begin(),leaf.children.end(),[](const Node &n){return n.tag=="romid";})>1) {
        error="Duplicate romid: "+id;return false;
    }
    if (const auto *meta = leaf.child("romid")) {
        std::set<std::string> keys;
        for (const auto &field : meta->children)
            if (!keys.insert(field.tag).second) { error="Duplicate romid field: "+id+"/"+field.tag; return false; }
    }
    cleanDuplicates(leaf,id,diagnostics);
    std::set<std::string> names;
    for (const auto &n:leaf.children) if(n.tag=="table") {
        if(n.attr("name").empty()){error="Unnamed table in "+id;return false;}
        names.insert(n.attr("name"));
    }
    stack.push_back(id);
    Node parent;parent.tag="rom";
    std::vector<std::string> refs;
    if(rr&&!leaf.attr("base").empty())refs.push_back(leaf.attr("base"));
    if(!rr)for(const auto &n:leaf.children)if(n.tag=="include"&&!n.text.empty())refs.push_back(n.text);
    for(const auto &ref:refs){
        Node p;if(!resolve(ref,rr,lookup,p,error,stack,diagnostics)){stack.pop_back();return false;}
        parent=merge(parent,p);
    }
    stack.pop_back();
    // In RomRaider, a non-concrete BASE is a template, not a ROM to copy
    // addresses from indiscriminately. Only tables named by the first real
    // child are enabled. Descendants of a concrete ROM inherit all its maps.
    if(rr&&concrete(leaf)&&!concrete(parent)){
        removeTemplateAddresses(parent);
        parent.children.erase(std::remove_if(parent.children.begin(),parent.children.end(),[&](const Node &n){return n.tag=="table"&&!names.count(n.attr("name"));}),parent.children.end());
    }
    out=merge(parent,leaf);
    // Never inherit another ROM's identity fields.
    auto *leafId=leaf.child("romid");
    for(auto &n:out.children)if(n.tag=="romid"){
        const std::set<std::string> identity={"xmlid","internalidaddress","internalidstring","ecuid"};
        n.children.erase(std::remove_if(n.children.begin(),n.children.end(),[&](const Node &v){return identity.count(v.tag)&&(!leafId||!leafId->child(v.tag));}),n.children.end());
    }
    return true;
}
inline void reportStaticPrefixes(const Node &node,const std::string &context,std::vector<std::string> *diagnostics){
    const auto name=node.attr("name");
    const auto path=name.empty()?context:context+"/"+name;
    if(node.staticPrefix)diagnose(diagnostics,"Inherited static axis shortened to "+node.attr("elements")+" labels (legacy FastECU prefix rule): "+path);
    for(const auto &child:node.children)reportStaticPrefixes(child,path,diagnostics);
}
inline bool resolve(const std::string &id,bool rr,const Lookup &lookup,Node &out,std::string &error,std::vector<std::string> *diagnostics=nullptr){
    std::vector<std::string> stack;
    const bool ok=resolve(id,rr,lookup,out,error,stack,diagnostics);
    if(ok&&diagnostics)reportStaticPrefixes(out,id,diagnostics);
    return ok;
}
// Try only enabled formats, using the secondary format only if the primary
// cannot resolve an identified ROM. The caller must commit a successful load
// atomically, so a failed attempt cannot leak partially parsed tables.
template<class Try>
inline bool selectDefinition(bool rr,bool ef,bool rrPrimary,Try attempt){
    return ((rrPrimary?rr:ef)&&attempt(rrPrimary)) ||
           ((rrPrimary?ef:rr)&&attempt(!rrPrimary));
}
} // namespace definition_resolver
#endif
