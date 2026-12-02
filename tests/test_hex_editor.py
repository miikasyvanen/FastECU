#!/usr/bin/env python3
"""Compile actual viewport and chunk I/O methods with narrow C++ doubles.
No Qt rendering, Windows GUI or full application build is exercised.
For the real Qt widget smoke test see hex_editor_test.pro.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
widget = (root/'hexedit/qhexedit/qhexedit.cpp').read_text()
header = (root/'hexedit/qhexedit/qhexedit.h').read_text()
chunks = (root/'hexedit/qhexedit/chunks.cpp').read_text()
editor = (root/'hexedit/hexedit.cpp').read_text()
options = (root/'hexedit/optionsdialog.cpp').read_text()
menu = (root/'menu_actions.cpp').read_text()
inspector = (root/'hexedit/rom_inspector.cpp').read_text()
def method(src, sig):
    a = src.index(sig)
    return src[a:src.index('\n}\n', a)+3]

assert 'new HexEdit(QByteArray(),QString(),this)' in menu
assert 'bridge.state=' in menu and 'state.bytes=cal->FullRomData' in menu
assert 'bridge.definition=' in menu and 'fromCalibration(*ecuCalDef[i])' in menu
assert 'editor->setDocuments(std::move(bridge),initial)' in menu
ctor = method(editor, 'HexEdit::HexEdit(')
assert ctor.index('init();') < ctor.index('hexEdit->setData(data);') < ctor.index('show();')
assert 'this->show()' not in method(editor, 'void HexEdit::init()')
assert 'QSaveFile output(fileName)' in inspector and 'output.commit()' in inspector
assert 'QFile::remove(fileName)' not in editor
assert 'confirmClose(0)' in method(editor, 'void HexEdit::closeEvent(') and 'confirmClose(1)' in method(editor, 'void HexEdit::closeEvent(')
assert 'return saveRom(side,true)' in inspector
assert 'optionsAct->setEnabled(true)' in editor
assert not any('setReadOnly(true)' in line and 'romInformation->setReadOnly(true)' not in line for line in inspector.splitlines())
assert 'openSecond->setEnabled(opened[0]||opened[1])' in inspector
assert 'settings.value("BytesPerLine", 16)' in options
assert 'settings.value("AddressArea", true)' in options
assert 'setCalibrationDirectory(configValues->calibration_files_directory)' in menu
assert 'setChecksumCorrector' not in menu and 'save_document(i,saveAs)' in menu
assert 'new CalibrationMaps(details)' in inspector
assert '_bPosFirst = 0;' in header and '_adjusting = false;' in header
assert 'int _pxCharWidth = 1, _pxCharHeight = 1;' in header
assert 'int _rowsShown = 1;' in header
assert 'qBound(1, count, 4096)' in widget
assert 'if (!_chunks->setIODevice(iODevice))' in widget

stub = r'''
#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdint>
#include <iostream>
#include <functional>
#include <limits>
#include <string>
#include <vector>
using qint64 = int64_t;
using std::size_t;
template<class T>T qMin(T a,T b){return std::min(a,b);}
template<class T>T qMax(T a,T b){return std::max(a,b);}
template<class T>T qBound(T a,T b,T c){return qMax(a,qMin(b,c));}
template<class T> struct QScopedValueRollback {T &ref,old; QScopedValueRollback(T &r,T v):ref(r),old(r){r=v;}~QScopedValueRollback(){ref=old;}};
struct QByteArray {
    std::string b;
    QByteArray(){} QByteArray(qint64 n,char c):b(size_t(n),c){}
    qint64 size() const{return b.size();} bool isEmpty()const{return b.empty();}
    void clear(){b.clear();} char at(qint64 i)const{return b.at(i);} char &operator[](int i){return b.at(i);}
    QByteArray mid(qint64 p,qint64 n)const{QByteArray a;if(p>=0&&p<size())a.b=b.substr(p,n);return a;}
    QByteArray &operator+=(const QByteArray&a){b+=a.b;return *this;}
    QByteArray toHex()const{QByteArray a;a.b.resize(2*b.size());return a;}
};
struct QIODevice {
    enum {ReadOnly=1,WriteOnly=2}; qint64 capacity=0,cursor=0,readTotal=0,maxRead=0,writeTotal=0;
    int mode=0;bool failOpen=false,failSeek=false,shortRead=false,shortWrite=false,sequential=false;
    std::string saved;
    explicit QIODevice(qint64 n=0):capacity(n){}
    bool open(int m){if(failOpen||mode)return false;mode=m;cursor=0;return true;}
    void close(){mode=0;} bool isOpen()const{return mode!=0;} bool isWritable()const{return mode==WriteOnly;}
    bool isSequential()const{return sequential;} qint64 size()const{return capacity;}
    bool seek(qint64 p){if(failSeek||p<0||p>capacity)return false;cursor=p;return true;}
    static char at(qint64 p){return char((p*37+11)%251);}
    QByteArray read(qint64 n){assert(mode==ReadOnly&&n>=0);n=qMin(n,capacity-cursor);if(shortRead&&n>0)--n;maxRead=qMax(maxRead,n);readTotal+=n;QByteArray a(n,0);for(qint64 i=0;i<n;i++)a.b[i]=at(cursor+i);cursor+=n;return a;}
    qint64 write(const QByteArray&a){if(!isWritable())return -1;auto n=a.size()-(shortWrite&&!a.isEmpty()?1:0);saved.append(a.b,0,n);writeTotal+=n;return n;}
};
struct Chunk {QByteArray data,dataChanged;qint64 absPos=0;};
struct ChunkList:std::vector<Chunk>{int count()const{return int(size());}};
struct Chunks {
    QIODevice *_ioDevice=nullptr;qint64 _size=0,_pos=0;ChunkList _chunks;
    bool setIODevice(QIODevice &);qint64 size()const{return _size;}
    QByteArray data(qint64 pos=0,qint64 maxSize=-1,QByteArray*highlighted=nullptr);
    bool readOriginal(qint64 pos,qint64 count,QByteArray &bytes);
    bool write(QIODevice&,qint64 pos=0,qint64 count=-1);
};
#define NORMAL 0
#define BUFFER_SIZE 0x10000
#define CHUNK_SIZE 0x1000
struct ScrollBar {int v=0,upper=0,page=0;std::function<void()> changed;
    int value()const{return v;}
    void setRange(int min,int max){assert(min==0&&max>=0);upper=max;setValue(v);}
    void setPageStep(int n){assert(n>=1);page=n;}
    void setValue(int n){n=qBound(0,n,upper);if(n!=v){v=n;if(changed)changed();}}
};
struct View {int w=800,h=480;int width()const{return w;}int height()const{return h;}};
struct QHexEdit {
    Chunks c,*_chunks=&c;View view;ScrollBar vert,hor;
    bool _adjusting=false,_addressArea=true,_asciiArea=true,_barArea=true;
    int _addrDigits=4,_pxGapAdr=4,_pxCharWidth=8,_pxCharHeight=16,_pxGapAdrHex=8,_pxGapHexAscii=16,_pxGapAsciiBar=16;
    int _pxPosHexX=0,_pxPosAdrX=0,_pxPosAsciiX=0,_pxPosBarX=0,_hexCharsInLine=47,_bytesPerLine=16,_rowsShown=1;
    qint64 _bPosFirst=0,_cursorPosition=0;QByteArray _dataShown,_markedShown,_hexDataShown,_documentSaved;bool _documentMode=false;
    int cursorUpdates=0,callbacks=0; bool modified=false; bool isModified(){return modified;}
    QHexEdit(){vert.changed=hor.changed=[&]{++callbacks;adjust();};}
    int addressWidth(){return 8;} View*viewport(){return &view;}ScrollBar*verticalScrollBar(){return &vert;}ScrollBar*horizontalScrollBar(){return &hor;}
    void setCursorPosition(qint64){++cursorUpdates;}
    void adjust();void readBuffers();
};
'''
implementation = '\n'.join(method(chunks,s) for s in ['bool Chunks::setIODevice(', 'QByteArray Chunks::data(', 'bool Chunks::readOriginal(', 'bool Chunks::write(']) + '\n' + '\n'.join(method(widget,s) for s in ['void QHexEdit::adjust()', 'void QHexEdit::readBuffers()'])
cases = r'''
int main(){
    int tests=0;
    auto check=[](const QByteArray &a,qint64 p,qint64 n){assert(a.size()==n);for(qint64 i=0;i<n;i++)assert(a.at(i)==QIODevice::at(p+i));};
    for(qint64 size : {0LL,1LL,0x180000LL,0x280000LL,0x800000LL,0x1000000LL,0x4000000LL,0x10000000LL}){
        QIODevice source(size); QHexEdit w; assert(w.c.setIODevice(source));
        for(int height : {0,1,3,16,480,1080}){
            w.view.h=height;w.adjust();assert(w._rowsShown>=1);assert(w._bPosFirst>=0);assert(w._dataShown.size()<=qint64(w._rowsShown+1)*w._bytesPerLine);check(w._dataShown,w._bPosFirst,qMin(size-w._bPosFirst,qint64(w._rowsShown+1)*w._bytesPerLine));assert(w._markedShown.size()==w._dataShown.size());assert(w._hexDataShown.size()==2*w._dataShown.size());
            w.vert.setValue(w.vert.upper);assert(w._bPosFirst<=size);check(w._dataShown,w._bPosFirst,qMin(size-w._bPosFirst,qint64(w._rowsShown+1)*w._bytesPerLine));
            w.vert.setValue(0);++tests;
        }
        assert(source.maxRead<=16*69); // bounded viewport read for every ROM size
        // Reload a smaller image while scrolled to the end; scrollbar callbacks are synchronous.
        w.vert.setValue(w.vert.upper);QIODevice tiny(3);assert(w.c.setIODevice(tiny));w.adjust();assert(w._bPosFirst==0);check(w._dataShown,0,3);++tests;
    }
    QIODevice source(0x800000),bad(5);Chunks c;assert(c.setIODevice(source));bad.failOpen=true;assert(!c.setIODevice(bad));check(c.data(0,16),0,16);++tests;
    assert(c.data(-1,1).isEmpty());assert(c.data(0,-2).isEmpty());assert(c.data(0,0).isEmpty());check(c.data(source.size()-3,-1),source.size()-3,3);++tests;
    QByteArray highlights;source.shortRead=true;assert(c.data(0,16,&highlights).isEmpty()&&highlights.isEmpty());source.shortRead=false;source.failSeek=true;assert(c.data(0,16).isEmpty());source.failSeek=false;++tests;
    // 8 MiB save, streamed in fixed blocks, output matches every byte.
    QIODevice dest;assert(dest.open(QIODevice::WriteOnly));assert(c.write(dest));assert(dest.isOpen());assert(dest.saved.size()==size_t(source.size()));for(qint64 i=0;i<source.size();i++)assert(dest.saved[i]==QIODevice::at(i));assert(source.maxRead<=0x10000);++tests;
    // Actual Chunks::data/write over a modified full source chunk, including
    // a one-byte insertion. The output must stay aligned after the edit.
    Chunk edited;edited.absPos=0x1000;edited.data=c.data(0x1000,0x1000);edited.data.b.insert(edited.data.b.begin()+4,char(0x91));edited.dataChanged=QByteArray(edited.data.size(),0);c._chunks.push_back(edited);++c._size;
    QIODevice modified;assert(c.write(modified));assert(modified.saved.size()==size_t(source.size()+1));for(qint64 i=0;i<c._size;i++)assert(modified.saved[i]==(i==0x1004?char(0x91):QIODevice::at(i-(i>0x1004))));++tests;
    c._chunks.clear();--c._size;
    QIODevice range;assert(c.write(range,7,66001));assert(!range.isOpen()&&range.saved.size()==66001);for(int i=0;i<66001;i++)assert(range.saved[i]==QIODevice::at(i+7));++tests;
    QIODevice rest;assert(c.write(rest,source.size()-3));assert(rest.saved.size()==3);assert(!c.write(rest,source.size()-3,4));++tests;
    QIODevice shortOut;shortOut.shortWrite=true;assert(!c.write(shortOut));++tests;
    QIODevice failedOut;failedOut.failOpen=true;assert(!c.write(failedOut));source.shortRead=true;QIODevice goodOut;assert(!c.write(goodOut));++tests;
    // Exact dirty marks are based on the last loaded file, not whether a byte
    // happened to be touched. An inserted tail has no saved counterpart.
    QIODevice base(16);QHexEdit w;assert(w.c.setIODevice(base));w.modified=true;
    Chunk overlay;overlay.absPos=0;overlay.data=w.c.data(0,16);overlay.dataChanged=QByteArray(16,1);
    overlay.data[3]=char(QIODevice::at(3)^0x55);overlay.data.b.push_back('x');overlay.dataChanged.b.push_back(1);
    w.c._chunks.push_back(overlay);w.c._size=17;w.adjust();
    assert(w._markedShown.size()==17&&w._markedShown.at(3)==1&&w._markedShown.at(16)==1);
    for(int i=0;i<16;++i) { if(i!=3)assert(w._markedShown.at(i)==0); } ++tests;
    w.c._chunks[0].data[3]=QIODevice::at(3);w.readBuffers();assert(w._markedShown.at(3)==0&&w._markedShown.at(16)==1);++tests;
    w._documentMode=true;w._documentSaved=w.c.data(0,17);w._documentSaved[3]=char(w._documentSaved.at(3)^0x55);w.readBuffers();
    assert(w._markedShown.at(3)==1&&w._markedShown.at(16)==0);++tests;
    w._documentSaved=w.c.data(0,17);w.readBuffers();assert(w._markedShown.at(3)==0);++tests;
    QByteArray original;assert(w.c.readOriginal(14,8,original)&&original.size()==2);assert(w.c.readOriginal(16,8,original)&&original.isEmpty());++tests;
    base.failSeek=true;assert(!w.c.readOriginal(0,4,original));base.failSeek=false;base.shortRead=true;assert(!w.c.readOriginal(0,4,original));++tests;
    std::cout<<"PASS "<<tests<<" viewport, resize, scroll, failed read and exact streamed write scenarios (C++ doubles)\n";
}
'''
with tempfile.TemporaryDirectory() as tmp:
    cpp = Path(tmp)/'test.cpp'
    exe = Path(tmp)/'test'
    cpp.write_text(stub+implementation+cases)
    subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS source wiring; real Qt rendering and Windows execution NOT RUN')
