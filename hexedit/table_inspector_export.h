#ifndef FASTECU_TABLE_INSPECTOR_EXPORT_H
#define FASTECU_TABLE_INSPECTOR_EXPORT_H
#include "../definition_normalized.h"
#include <array>
#include <iomanip>

namespace rom_inspector {
// This is an export of the discovery result, not a save of the open ROM or
// a claim that a candidate is an independently verified calibration map.
struct ResearchSeries {
    Offset address=-1,count=0;
    std::string name,storage,endian,unit,forward,inverse,format,minimum,maximum;
    ResearchSeries()=default;
    ResearchSeries(Offset a,Offset n,const std::string &name_,const std::string &storage_,const std::string &endian_,
            const std::string &unit_,const std::string &forward_,const std::string &inverse_,const std::string &format_,
            const std::string &minimum_,const std::string &maximum_):address(a),count(n),name(name_),storage(storage_),endian(endian_),
        unit(unit_),forward(forward_),inverse(inverse_),format(format_),minimum(minimum_),maximum(maximum_){}
};
struct ResearchTable {
    int columns=0,rows=0;
    std::string name,category="Research",description,source,issue;
    std::array<ResearchSeries,3> series;
};
inline std::string researchHex(Offset n){
    if(n<0)return {};
    std::ostringstream s;s<<std::hex<<n;return s.str();
}
inline std::string researchNumber(double n){
    std::ostringstream s;s.imbue(std::locale::classic());s<<std::setprecision(std::numeric_limits<double>::max_digits10)<<n;return s.str();
}
inline ResearchTable researchTable(const DescriptorMap &m,const std::string &storage,bool little){
    ResearchTable t;t.columns=m.columns;t.rows=m.rows;
    t.name="Research_"+researchHex(m.data)+"_"+std::to_string(m.columns)+"x"+std::to_string(m.rows)+"_X"+researchHex(m.x);
    if(m.rows>1)t.name+="_Y"+researchHex(m.y);
    t.series={{{m.data,Offset(m.columns)*m.rows,"Data",storage,little?"little":"big","raw","x","x","%0.6f","",""},
        {m.x,m.columns,"X Axis",storage,little?"little":"big","raw","x","x","%0.6f","",""},
        {m.y,m.rows>1?m.rows:0,"Y Axis",storage,little?"little":"big","raw","x","x","%0.6f","",""}}};
    return t;
}
inline void researchDensoScaling(ResearchTable &t,const DescriptorCandidate &c){
    for(auto &s:t.series){s.storage="float";s.endian="big";s.unit="raw";s.forward=s.inverse="x";}
    auto &data=t.series[0];
    if(c.storage==DescriptorStorage::UInt8)data.storage="uint8";
    else if(c.storage==DescriptorStorage::UInt16)data.storage="uint16";
    if(c.multiplier!=1||c.addition!=0){
        const auto m=researchNumber(c.multiplier),a=researchNumber(c.addition);
        data.forward="x*("+m+")+("+a+")";data.inverse="(x-("+a+"))/("+m+")";
    }
    t.source="Denso descriptor storage/linear conversion; float32 axes; purpose and units unverified";
}
inline ResearchTable researchDescriptorTable(const DescriptorMap &map,const DescriptorSearch &found,
        const std::string &storage,bool little,bool denso){
    auto t=researchTable(map,storage,little);
    t.source=denso?"Denso descriptor metadata unavailable or conflicting":"Hitachi descriptor geometry; storage/endian are search assumptions; raw identity scaling";
    const auto typed=descriptorTypedMetadata(found,map);
    if(typed)researchDensoScaling(t,*typed);
    else if(denso)t.issue="Conflicting descriptor storage/conversion";
    return t;
}
inline void researchProvenance(ResearchTable &t,const DescriptorMap &map,const DescriptorSearch &found){
    if(!map.references.empty()){
        t.source+=". Descriptor references:";
        for(auto ref:map.references){const auto &r=found.rows.at(ref);t.source+=" 0x"+researchHex(r.candidate.address)+" ("+descriptorLayoutName(r.candidate.layout)+")";}
    }
}
// Check the full footprint and the same per-cell reversibility rule as the
// single-table export. An invalid hypothesis must still be represented in
// the report, but never emitted as a seemingly valid EcuFlash table.
template<class Read>
std::string researchIssue(const ResearchTable &t,Offset imageSize,Read read){
    if(!t.issue.empty())return t.issue;
    if(t.columns<2||t.columns>descriptorMaxPoints||t.rows<1||t.rows>descriptorMaxPoints)return "Invalid dimensions";
    const Offset counts[]={Offset(t.columns)*t.rows,t.columns,t.rows>1?t.rows:0};
    for(int i=0;i<3;++i){
        const auto &s=t.series[std::size_t(i)];if(!counts[i])continue;
        const int width=definition_resolver::width(s.storage);
        if(s.count!=counts[i]||!width||(s.endian!="big"&&s.endian!="little")||
           !span(s.address,width,1,1,s.count,imageSize))return s.name+": storage or extent outside ROM";
        const auto bytes=read(s.address,s.count*width);
        if(Offset(bytes.size())!=s.count*width)return s.name+": incomplete ROM read";
        const auto preview=previewCandidateSeries(reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size(),0,s.count,width,
            s.endian=="little",s.storage.compare(0,3,"int")==0,s.storage=="float"||s.storage=="float32",s.forward,s.inverse);
        if(preview.error!=CandidatePreviewError::None||!preview.reversible)return s.name+": invalid value or non-reversible formula";
    }
    return {};
}
// Standard EcuFlash table nodes are self-contained; research-only nodes
// deliberately have no nested table/scaling tags, even for recursive readers.
// They retain the discovered geometry and the reason for omission.
inline definition_resolver::Node researchXmlNode(const ResearchTable &t,const std::string &status,const std::string &issue){
    using definition_resolver::Node;
    Node n;n.tag=issue.empty()?"table":"researchcandidate";
    n.attributes={{"name",t.name},{"category",t.category},{"type",t.rows>1?"3D":"2D"},
        {"address",researchHex(t.series[0].address)},{"research_status",status}};
    if(!issue.empty()){n.attributes["reason"]=issue;n.attributes["columns"]=std::to_string(t.columns);n.attributes["rows"]=std::to_string(t.rows);}
    Node description;description.tag="description";description.text="UNVERIFIED research candidate. "+t.source;
    if(!t.description.empty())description.text+="\n"+t.description;
    n.children.push_back(std::move(description));
    auto scale=[&issue](const ResearchSeries &s){
        Node x;x.tag=issue.empty()?"scaling":"researchscaling";x.attributes={{"storagetype",s.storage},{"endian",s.endian},{"units",s.unit},
            {"toexpr",s.forward},{"frexpr",s.inverse},{"format",s.format.empty()?"%0.6f":s.format}};
        if(!s.minimum.empty())x.attributes["min"]=s.minimum;
        if(!s.maximum.empty())x.attributes["max"]=s.maximum;
        return x;
    };
    n.children.push_back(scale(t.series[0]));
    for(int i=1;i<3;++i){const auto &s=t.series[std::size_t(i)];if(!s.count)continue;
        Node axis;axis.tag=issue.empty()?"table":"researchaxis";axis.attributes={{"name",s.name},{"type",i==1?"X Axis":"Y Axis"},
            {"address",researchHex(s.address)},{"elements",std::to_string(s.count)}};
        axis.children.push_back(scale(s));n.children.push_back(std::move(axis));
    }
    return n;
}
// EcuFlash's usual top-level named scales, deduplicated by all attributes.
// A scale is emitted before its first use; no dependency on the source XML.
class ResearchXmlScales {
    using Attributes=std::map<std::string,std::string>;
    std::map<Attributes,std::string> names;
public:
    template<class Emit> void apply(definition_resolver::Node &n,Emit writeScale){
        if(n.tag!="table")return; // preserve the full hypothesis on research-only records
        for(auto i=n.children.begin();i!=n.children.end();){
            if(i->tag=="scaling"){
                auto found=names.find(i->attributes);
                if(found==names.end()){
                    const auto name="TI_scale_"+std::to_string(names.size()+1);
                    found=names.emplace(i->attributes,name).first;
                    auto definition=*i;definition.attributes["name"]=name;writeScale(definition);
                }
                n.attributes["scaling"]=found->second;i=n.children.erase(i);
            }else{if(i->tag=="table")apply(*i,writeScale);++i;}
        }
    }
    std::size_t size() const{return names.size();}
};
} // namespace rom_inspector
#endif
