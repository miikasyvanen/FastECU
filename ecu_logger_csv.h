#ifndef ECU_LOGGER_CSV_H
#define ECU_LOGGER_CSV_H

#include "ecu_logger_history.h"
#include <locale>
#include <sstream>
#include <string>

namespace ecu_logger {
// Single-line CSV records from FastECU, RomRaider and subaruEdit. Never guess a time unit
// or shift columns when a row is incomplete.
class LogReader {
    char separator_=',';
    bool trailingSeparator_=false;
    enum class Time { Seconds,Milliseconds,Clock } mode_=Time::Seconds;
    double origin_=0,day_=0;
    static std::string trim(const std::string &value)
    {
        const auto start=value.find_first_not_of(" \t");
        if(start==std::string::npos)return {};
        return value.substr(start,value.find_last_not_of(" \t")-start+1);
    }
    bool split(const std::string &line,std::vector<std::string> &fields) const
    {
        std::string cell;
        bool quoted=false,closed=false;
        for(std::size_t i=0;i<line.size();++i){
            const auto c=line[i];
            if(quoted){
                if(c!='"')cell+=c;
                else if(i+1<line.size()&&line[i+1]=='"'){cell+='"';++i;}
                else{quoted=false;closed=true;}
            }else if(c==separator_){
                fields.push_back(trim(cell));cell.clear();closed=false;
                if(fields.size()>512)return false;
            }else if(closed){
                if(c!=' '&&c!='\t')return false;
            }else if(c=='"'){
                if(!cell.empty())return false;
                quoted=true;
            }else cell+=c;
        }
        fields.push_back(trim(cell));
        return !quoted;
    }
    bool number(std::string text,double &out) const
    {
        if(separator_!=',')std::replace(text.begin(),text.end(),',','.');
        std::istringstream input(text);
        input.imbue(std::locale::classic());
        return (input>>out)&&input.eof()&&std::isfinite(out)&&std::abs(out)<=1e100;
    }
    bool timestamp(const std::string &text,double &seconds)
    {
        if(mode_!=Time::Clock){
            if(!number(text,seconds)||seconds<0)return false;
            if(mode_==Time::Milliseconds)seconds/=1000.;
        }else{
            if(text.size()!=12||text[2]!=':'||text[5]!=':'||text[8]!='.')return false;
            for(unsigned i=0;i<12;++i)
                if(i!=2&&i!=5&&i!=8&&(text[i]<'0'||text[i]>'9'))return false;
            const auto pair=[&](unsigned pos){return 10*(text[pos]-'0')+text[pos+1]-'0';};
            const int h=pair(0),m=pair(3),s=pair(6);
            if(h>=24||m>=60||s>=60)return false;
            const double wall=h*3600+m*60+s+(pair(9)*10+text[11]-'0')/1000.;
            if(points.empty())origin_=wall;
            seconds=day_+wall-origin_;
            if(!points.empty()&&seconds<points.back().seconds-43200){
                day_+=86400;seconds+=86400;
            }
        }
        return points.empty()||seconds>=points.back().seconds;
    }
public:
    std::vector<std::string> names;
    History points;
    bool read(std::string line)
    {
        if(line.size()>65536||line.find('\0')!=std::string::npos)return false;
        while(!line.empty()&&(line.back()=='\r'||line.back()=='\n'))line.pop_back();
        if(line.empty())return true;
        if(names.empty()){
            if(line.compare(0,3,"\xef\xbb\xbf")==0)line.erase(0,3);
            const auto sep=line.find_first_of(",;\t");
            if(sep==std::string::npos)return false;
            separator_=line[sep];
        }
        std::vector<std::string> fields;
        if(!split(line,fields))return false;
        if(names.empty()){
            // subaruEdit SSM terminates both the header and each record with a comma.
            trailingSeparator_=fields[0]=="Time"&&separator_==','&&line.back()==',';
            if(trailingSeparator_)fields.pop_back();
            if(fields.size()<2)return false;
            if(fields[0]=="Time (s)")mode_=Time::Seconds;
            else if(fields[0]=="Time (msec)"||fields[0]=="Time (ms)")mode_=Time::Milliseconds;
            else if(fields[0]=="Time")mode_=Time::Clock;
            else return false;
            for(std::size_t i=1;i<fields.size();++i)if(fields[i].empty())return false;
            names.assign(fields.begin()+1,fields.end());
            return true;
        }
        if(trailingSeparator_){
            if(line.back()!=separator_||!fields.back().empty())return false;
            fields.pop_back();
            // Lock the time format on the first sample. Never reinterpret later rows.
            if(points.empty()&&fields[0].find(':')==std::string::npos)mode_=Time::Milliseconds;
        }
        if(fields.size()!=names.size()+1||points.size()>=500000||
           (points.size()+1)*fields.size()>8000000)return false;
        LogPoint point{};
        if(!timestamp(fields[0],point.seconds))return false;
        for(std::size_t i=1;i<fields.size();++i){
            double value=std::numeric_limits<double>::quiet_NaN();
            if(!fields[i].empty()&&fields[i]!="--"&&fields[i]!="NaN"&&!number(fields[i],value))return false;
            point.values.push_back(value);
        }
        points.push_back(std::move(point));
        return true;
    }
};
}
#endif
