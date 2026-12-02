#ifndef FASTECU_ROM_DOCUMENT_HISTORY_H
#define FASTECU_ROM_DOCUMENT_HISTORY_H
#include <QByteArray>
#include <vector>
#include <utility>
// One journal per main-window document. Only the changed contiguous region is
// retained for each transaction; equal writes do not create history entries.
class RomDocumentHistory {
    struct Change {qint64 pos;QByteArray before,after;};
    std::vector<Change> entries;
    std::size_t cursor=0;
public:
    QByteArray saved;
    QByteArray current;
    bool initialized=false;
    bool hasSavedBaseline=false;
    quint64 revision=0;
    qint64 changedFirst=0,changedEnd=0;
    void initialize(const QByteArray &bytes,bool persisted=true){saved=current=bytes;hasSavedBaseline=persisted;entries.clear();cursor=0;initialized=true;++revision;changedFirst=0;changedEnd=bytes.size();}
    bool record(const QByteArray &bytes){
        if(!initialized){initialize(bytes);return false;}
        if(current==bytes)return false;
        qint64 first=0,limit=qMin<qint64>(current.size(),bytes.size());
        while(first<limit&&current.at(first)==bytes.at(first))++first;
        qint64 tail=0;while(tail<limit-first&&current.at(current.size()-1-tail)==bytes.at(bytes.size()-1-tail))++tail;
        Change c{first,current.mid(first,current.size()-first-tail),bytes.mid(first,bytes.size()-first-tail)};
        entries.resize(cursor);entries.push_back(std::move(c));++cursor;current=bytes;++revision;changedFirst=first;changedEnd=qMax<qint64>(current.size()-tail,first+entries.back().before.size());return true;
    }
    bool undo(){if(!cursor)return false;const auto &c=entries[--cursor];current.replace(c.pos,c.after.size(),c.before);++revision;changedFirst=c.pos;changedEnd=c.pos+qMax(c.before.size(),c.after.size());return true;}
    bool redo(){if(cursor>=entries.size())return false;const auto &c=entries[cursor++];current.replace(c.pos,c.before.size(),c.after);++revision;changedFirst=c.pos;changedEnd=c.pos+qMax(c.before.size(),c.after.size());return true;}
    bool modified()const{return initialized&&(!hasSavedBaseline||current!=saved);}
    bool canUndo()const{return cursor>0;}
    bool canRedo()const{return cursor<entries.size();}
    void markSaved(){saved=current;hasSavedBaseline=true;++revision;}
};
#endif
