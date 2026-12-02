#!/usr/bin/env python3
"""Exercise actual undo commands, byte navigation and clipboard parsing.
The small doubles below do not implement native Qt keyboard dispatch or painting.
See hex_editor_test.pro for the integration test of those behaviors.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
widget = (root / 'hexedit/qhexedit/qhexedit.cpp').read_text()
commands = (root / 'hexedit/qhexedit/commands.cpp').read_text()


def method(source, signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2]


assert 'QEvent::ShortcutOverride' in method(widget, 'bool QHexEdit::event(')
assert 'event->matches(QKeySequence::Copy)' in method(widget, 'void QHexEdit::keyPressEvent(')
assert 'length > 0 ? getSelectionBegin() : _bPosCurrent' in widget
assert 'bytes.size() > _chunks->size() - begin' in widget
assert 'event->key() == Qt::Key_Y' in widget
assert 'setCursorPosition(2 * address)' in method(widget, 'void QHexEdit::gotoByte(')

stub = r'''
#include <algorithm>
#include <cassert>
#include <cctype>
#include <cstdint>
#include <iostream>
#include <functional>
#include <memory>
#include <string>
#include <vector>
using qint64 = int64_t; using ushort = unsigned short;
struct QChar {char c;bool isSpace()const{return std::isspace((unsigned char)c);}ushort unicode()const{return (unsigned char)c;}};
struct QByteArray {std::string s;QByteArray()=default;QByteArray(const char*v):s(v){};
    qint64 size()const{return s.size();}bool isEmpty()const{return s.empty();}char at(qint64 i)const{return s.at(i);}void append(char c){s+=c;}
    bool operator==(const QByteArray&o)const{return s==o.s;}
    static QByteArray fromHex(const QByteArray &hex){QByteArray b;for(qint64 i=0;i<hex.size();i+=2)b.s+=char(std::stoi(hex.s.substr(i,2),nullptr,16));return b;}
};
struct QString {std::string s;QString(const char*v):s(v){};QString arg(qint64)const{return *this;}
    struct Iterator {std::string::const_iterator i;QChar operator*()const{return {*i};}void operator++(){++i;}bool operator!=(const Iterator&o)const{return i!=o.i;}};
    Iterator begin()const{return {s.begin()};}Iterator end()const{return {s.end()};}
};
struct QObject{};
struct Chunks {std::string bytes,marks;explicit Chunks(std::string s):bytes(s),marks(s.size(),0){}
    qint64 size()const{return bytes.size();}char operator[](qint64 p)const{return bytes.at(p);}bool dataChanged(qint64 p)const{return marks.at(p);}
    void setDataChanged(qint64 p,bool b){marks.at(p)=char(b);}void insert(qint64 p,char c){bytes.insert(p,1,c);marks.insert(p,1,1);}
    void removeAt(qint64 p){bytes.erase(p,1);marks.erase(p,1);}void overwrite(qint64 p,char c){bytes.at(p)=c;marks.at(p)=1;}
    QByteArray data(qint64 p,qint64 n){QByteArray b;b.s=bytes.substr(p,n);return b;}
};
class QUndoCommand {public:
    std::vector<std::unique_ptr<QUndoCommand>> kids;explicit QUndoCommand(QUndoCommand* =nullptr){}virtual ~QUndoCommand()=default;
    virtual void undo(){for(auto i=kids.rbegin();i!=kids.rend();++i)(*i)->undo();}virtual void redo(){for(auto &k:kids)k->redo();}
    virtual bool mergeWith(const QUndoCommand*){return false;}virtual int id()const{return -1;}
    int childCount()const{return int(kids.size());}const QUndoCommand *child(int i)const{return kids.at(i).get();}
};
class QUndoStack {std::vector<std::unique_ptr<QUndoCommand>> stack;std::vector<QUndoCommand*> macros;int pos=0;
    void append(QUndoCommand*c){if(macros.empty()){stack.resize(pos);stack.emplace_back(c);++pos;}else macros.back()->kids.emplace_back(c);}
public:
    explicit QUndoStack(QObject*){}void setUndoLimit(int){}static QString tr(const char*s){return s;}
    void beginMacro(const QString&){auto*c=new QUndoCommand;append(c);macros.push_back(c);}void endMacro(){macros.pop_back();}
    void push(QUndoCommand*c){c->redo();auto &v=macros.empty()?stack:macros.back()->kids;int count=macros.empty()?pos:int(v.size());
        if(count&&v.at(count-1)->id()!=-1&&v.at(count-1)->id()==c->id()&&v.at(count-1)->mergeWith(c)){delete c;return;}append(c);}
    bool canUndo()const{return pos>0;}bool canRedo()const{return pos<int(stack.size());}int index()const{return pos;}
    const QUndoCommand*command(int i)const{return i>=0&&i<int(stack.size())?stack.at(i).get():nullptr;}
    void undo(){if(canUndo())stack.at(--pos)->undo();}void redo(){if(canRedo())stack.at(pos++)->redo();}
};
class UndoStack:public QUndoStack {Chunks*_chunks;QObject*_parent;public:
    UndoStack(Chunks*,QObject* =nullptr);void insert(qint64,char);void insert(qint64,const QByteArray&);void removeAt(qint64,qint64);
    void overwrite(qint64,char);void overwrite(qint64,qint64,const QByteArray&);qint64 commandPosition(int)const;
};
struct QHexEdit {UndoStack*_undoStack;bool _readOnly=false,_documentMode=false;std::function<bool(bool)> _documentHistory;qint64 _cursorPosition=0;int refreshes=0;
    explicit QHexEdit(UndoStack*s):_undoStack(s){}void setCursorPosition(qint64 p){_cursorPosition=p;}void resetSelection(qint64){}void ensureVisible(){}void refresh(){++refreshes;}
    void gotoByte(qint64);void undo();void redo();
};
'''
implementation = '\n'.join(line for line in commands.splitlines() if not line.startswith('#include'))
implementation += '\n' + '\n'.join(method(widget, s) for s in (
    'QByteArray clipboardBytes(', 'void QHexEdit::gotoByte(', 'void QHexEdit::undo(', 'void QHexEdit::redo('))
cases = r'''
int main(){
    assert(clipboardBytes("12 34\n56\t78").s==std::string("\x12\x34\x56\x78",4));
    assert(clipboardBytes("abc").isEmpty()&&clipboardBytes("12xz").isEmpty()&&clipboardBytes(" ").isEmpty());
    Chunks c(std::string(0x10000,'x'));UndoStack stack(&c);QHexEdit view(&stack);constexpr qint64 addr=0x6082;
    view.gotoByte(addr+16);view.undo();assert(view._cursorPosition==2*(addr+16)&&view.refreshes==0);
    stack.overwrite(addr,4,QByteArray("1234"));assert(c.bytes.substr(addr,4)=="1234"&&stack.index()==1);
    view.undo();assert(c.bytes.substr(addr,4)=="xxxx"&&view._cursorPosition==2*addr&&!stack.canUndo());
    view.redo();assert(c.bytes.substr(addr,4)=="1234"&&view._cursorPosition==2*addr&&!stack.canRedo());
    stack.overwrite(addr,4,QByteArray("1234"));assert(stack.index()==1);
    view._readOnly=true;view.undo();assert(c.bytes.substr(addr,4)=="1234");view._readOnly=false;
    stack.overwrite(addr,4,QByteArray("YZ"));assert(c.bytes.substr(addr,2)=="YZ"&&c.size()==0xfffe);
    view.undo();assert(c.bytes.substr(addr,4)=="1234"&&c.size()==0x10000&&view._cursorPosition==2*addr);
    view.redo();assert(c.bytes.substr(addr,2)=="YZ"&&view._cursorPosition==2*addr);
    view.undo();view.undo();assert(c.bytes.substr(addr,4)=="xxxx"&&stack.index()==0);
    stack.overwrite(addr,'1');stack.overwrite(addr,'2');assert(stack.index()==1&&c.bytes.at(addr)=='2');
    view.undo();assert(c.bytes.at(addr)=='x'&&!c.dataChanged(addr)&&view._cursorPosition==2*addr);
    view.redo();assert(c.bytes.at(addr)=='2'&&view._cursorPosition==2*addr);
    int undo=0,redo=0;view._documentMode=true;view._documentHistory=[&](bool r){if(r)++redo;else ++undo;return true;};
    view.undo();view.redo();assert(undo==1&&redo==1&&c.bytes.at(addr)=='2');
    view._readOnly=true;view.undo();assert(undo==1);view._readOnly=false;view._documentMode=false;
    std::cout<<"PASS clipboard validation, byte-address undo/redo, empty history, no-op overwrite, grouped replacement and merged edits (C++ doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / 'shortcuts.cpp', Path(tmp) / 'shortcuts'
    cpp.write_text(stub + implementation + cases)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined', '-fno-sanitize-recover=all', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS source wiring; Qt keyboard dispatch and painting NOT RUN')
