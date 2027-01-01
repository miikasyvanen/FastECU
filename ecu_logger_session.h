#ifndef ECU_LOGGER_SESSION_H
#define ECU_LOGGER_SESSION_H

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QTemporaryFile>
#include <QVector>
#include <QStringList>

// The graph has a bounded history. Keep completed polling cycles separately,
// on disk, until this logger window closes. A snapshot never pauses polling.
class LoggerSession {
    QTemporaryFile spool_;
    QElapsedTimer clock_;
    QHash<QString,int> columns_;
    QStringList labels_;
    QVector<QVector<int>> mappings_;
    int current_=-1;
    qint64 end_=0,position_=0,limit_=0;
    int width_=0;
    bool failed_=false;
    QFile output_;
public:
    bool saving() const { return output_.isOpen(); }
    bool hasData() const { return end_>0; }
    bool failed() const { return failed_; }
    void reset(){
        if(spool_.isOpen())spool_.remove();
        columns_.clear();labels_.clear();mappings_.clear();
        end_=0;failed_=false;current_=-1;
        clock_.start();
    }
    void begin(const QStringList &keys,const QStringList &names){
        if(!clock_.isValid())clock_.start();
        QVector<int> mapping;
        for(int i=0;i<keys.size();++i){
            if(!columns_.contains(keys[i])){
                columns_.insert(keys[i],labels_.size());
                auto name=names[i];
                for(int n=2;labels_.contains(name);++n)name=names[i]+" #"+QString::number(n);
                labels_.append(name);
            }
            mapping.append(columns_[keys[i]]);
        }
        current_=mappings_.indexOf(mapping);
        if(current_<0){current_=mappings_.size();mappings_.append(mapping);}
    }
    bool append(const QByteArray &values,QByteArray *timestamp=nullptr){
        if(failed_)return false;
        const auto time=QByteArray::number(clock_.elapsed()/1000.0,'f',3);
        if(timestamp)*timestamp=time;
        const QByteArray row=QByteArray::number(current_)+','+time+values+'\n';
        if((!spool_.isOpen()&&!spool_.open())||spool_.write(row)!=row.size()){
            failed_=true;
            return false;
        }
        end_+=row.size();
        return true;
    }
    bool startSave(const QString &path){
        if(!hasData()||saving()||!spool_.flush())return false;
        position_=0;limit_=end_;width_=labels_.size();
        output_.setFileName(path);
        if(!output_.open(QIODevice::WriteOnly|QIODevice::NewOnly))return false;
        QByteArray header="Time (s)";
        for(const auto &label:labels_)header+=",\""+label.toUtf8().replace("\"","\"\"")+"\"";
        header+='\n';
        if(output_.write(header)!=header.size()){output_.remove();return false;}
        return true;
    }
    // Read only the prefix present at the button click. Return to the append
    // position before yielding to the next GUI/adapter event.
    bool saveChunk(){
        QElapsedTimer timer;timer.start();
        bool ok=spool_.seek(position_);
        while(ok&&position_<limit_&&timer.elapsed()<5){
            const auto line=spool_.readLine();
            if(!line.endsWith('\n')){ok=false;break;}
            position_+=line.size();
            const auto fields=line.left(line.size()-1).split(',');
            bool valid=false;
            const int index=fields.first().toInt(&valid);
            if(!valid||index<0||index>=mappings_.size()){ok=false;break;}
            const auto &map=mappings_.at(index);
            if(fields.size()!=map.size()+2){ok=false;break;}
            QVector<QByteArray> values(width_);
            for(int i=0;i<map.size();++i)values[map[i]]=fields[i+2];
            QByteArray row=fields[1];
            for(const auto &value:values)row+=','+value;
            row+='\n';
            ok=output_.write(row)==row.size();
        }
        if(!spool_.seek(end_)){ok=false;failed_=true;}
        if(ok&&position_<limit_)return true;
        ok=ok&&output_.flush();
        output_.close();
        if(!ok||output_.error()!=QFileDevice::NoError){output_.remove();return false;}
        return true;
    }
};
#endif
