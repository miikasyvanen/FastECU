#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QEvent>
#include <QPainter>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <limits>

#include "qhexedit.h"
#include "../../wrx02_layout.h"
#include <algorithm>


// ********************************************************************** Constructor, destructor

static auto const bars = QStringLiteral (
    " ▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁"
    "▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂▂"
    "▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃▃"
    "▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄▄"
    "▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅▅"
    "▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆"
    "▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇▇"
    "████████████████████████████████");

static inline QChar decode_bars(char ch) { return bars[uchar(ch)]; }

QHexEdit::QHexEdit(QWidget *parent) : QAbstractScrollArea(parent)
    , _addressArea(true)
    , _addressWidth(4)
    , _asciiArea(true)
    , _barArea(true)
    , _bytesPerLine(16)
    , _hexCharsInLine(47)
    , _highlighting(true)
    , _overwriteMode(true)
    , _readOnly(false)
    , _hexCaps(false)
    , _dynamicBytesPerLine(false)
    , _editAreaIsAscii(false)
    , _editAreaIsBar(false)
    , _chunks(new Chunks(this))
    , _cursorPosition(0)
    , _lastEventSize(0)
    , _undoStack(new UndoStack(_chunks, this))
{
#ifdef Q_OS_WIN
    setFont(QFont("Courier", 10));
#else
    setFont(QFont("Monospace", 10));
#endif
    setAddressAreaColor(this->palette().alternateBase().color());
    setHighlightingColor(QColor(139, 225, 188));
    setSelectionColor(this->palette().highlight().color());
    setAddressFontColor(palette().color(QPalette::Text));
    setAsciiAreaColor(this->palette().alternateBase().color());
    setAsciiFontColor(palette().color(QPalette::Text));
    setBarAreaColor(this->palette().alternateBase().color());
    setBarFontColor(palette().color(QPalette::Text));
    setHexFontColor(palette().color(QPalette::Text));

    connect(&_cursorTimer, SIGNAL(timeout()), this, SLOT(updateCursor()));
    connect(verticalScrollBar(), SIGNAL(valueChanged(int)), this, SLOT(adjust()));
    connect(horizontalScrollBar(), SIGNAL(valueChanged(int)), this, SLOT(adjust()));
    connect(_undoStack, SIGNAL(indexChanged(int)), this, SLOT(dataChangedPrivate(int)));

    _cursorTimer.setInterval(500);
    _cursorTimer.start();

    setAddressWidth(4);
    setAddressArea(true);
    setAsciiArea(true);
    setBarArea(true);
    setOverwriteMode(true);
    setHighlighting(true);
    setReadOnly(false);

    init();

}

QHexEdit::~QHexEdit()
{
}

// ********************************************************************** Properties

void QHexEdit::setAddressArea(bool addressArea)
{
    _addressArea = addressArea;
    adjust();
    setCursorPosition(_cursorPosition);
    viewport()->update();
}

bool QHexEdit::addressArea()
{
    return _addressArea;
}

void QHexEdit::setAddressAreaColor(const QColor &color)
{
    _addressAreaColor = color;
    viewport()->update();
}

QColor QHexEdit::addressAreaColor()
{
    return _addressAreaColor;
}

void QHexEdit::setAddressFontColor(const QColor &color)
{
    _addressFontColor = color;
    viewport()->update();
}

QColor QHexEdit::addressFontColor()
{
    return _addressFontColor;
}

void QHexEdit::setAsciiAreaColor(const QColor &color)
{
    _asciiAreaColor = color;
    viewport()->update();
}

QColor QHexEdit::asciiAreaColor()
{
    return _asciiAreaColor;
}

void QHexEdit::setAsciiFontColor(const QColor &color)
{
    _asciiFontColor = color;
    viewport()->update();
}

QColor QHexEdit::asciiFontColor()
{
    return _asciiFontColor;
}

void QHexEdit::setBarAreaColor(const QColor &color)
{
    _barAreaColor = color;
    viewport()->update();
}

QColor QHexEdit::barAreaColor()
{
    return _barAreaColor;
}

void QHexEdit::setBarFontColor(const QColor &color)
{
    _barFontColor = color;
    viewport()->update();
}

QColor QHexEdit::barFontColor()
{
    return _barFontColor;
}

void QHexEdit::setHexFontColor(const QColor &color)
{
    _hexFontColor = color;
    viewport()->update();
}

QColor QHexEdit::hexFontColor()
{
    return _hexFontColor;
}

void QHexEdit::setAddressOffset(qint64 addressOffset)
{
    _addressOffset = addressOffset;
    adjust();
    setCursorPosition(_cursorPosition);
    viewport()->update();
}

qint64 QHexEdit::addressOffset()
{
    return _addressOffset;
}

void QHexEdit::setAddressWidth(int addressWidth)
{
    _addressWidth = qBound(1, addressWidth, 16);
    adjust();
    setCursorPosition(_cursorPosition);
    viewport()->update();
}

int QHexEdit::addressWidth()
{
    qint64 size = _chunks->size();
    int n = 1;
    if (size > Q_INT64_C(0x100000000)){ n += 8; size /= Q_INT64_C(0x100000000);}
    if (size > 0x10000){ n += 4; size /= 0x10000;}
    if (size > 0x100){ n += 2; size /= 0x100;}
    if (size > 0x10){ n += 1;}

    if (n > _addressWidth)
        return n;
    else
        return _addressWidth;
}

void QHexEdit::setAsciiArea(bool asciiArea)
{
    if (!asciiArea)
        _editAreaIsAscii = false;
    _asciiArea = asciiArea;
    adjust();
    setCursorPosition(_cursorPosition);
    viewport()->update();
}

bool QHexEdit::asciiArea()
{
    return _asciiArea;
}

void QHexEdit::setBarArea(bool barArea)
{
    if (!barArea)
        _editAreaIsBar = false;
    _barArea = barArea;
    adjust();
    setCursorPosition(_cursorPosition);
    viewport()->update();
}

bool QHexEdit::barArea()
{
    return _barArea;
}

void QHexEdit::setBytesPerLine(int count)
{
    _requestedBytesPerLine = qBound(1, count, 4096);
    _bytesPerLine = rom_inspector::displayBytesPerLine(_requestedBytesPerLine,_displayBytes);
    _hexCharsInLine = _bytesPerLine * charsPerByte() - (_displayBytes ? 0 : 1);

    adjust();
    setCursorPosition(_cursorPosition);
    viewport()->update();
}

void QHexEdit::setDisplayFormat(int width,bool littleEndian)
{
    if(width!=0&&width!=1&&width!=2&&width!=4)return;
    if(_displayBytes==width&&_displayLittle==littleEndian)return;
    const qint64 top=qint64(verticalScrollBar()->value())*_bytesPerLine;
    _displayBytes=width;
    _displayLittle=littleEndian;
    if(_displayBytes)_cursorPosition&=~qint64(1);
    setBytesPerLine(_requestedBytesPerLine);
    verticalScrollBar()->setValue(int(qMin<qint64>(top/_bytesPerLine,verticalScrollBar()->maximum())));
    ensureVisible();
    viewport()->update();
}

int QHexEdit::preferredViewWidth() const
{
    int width = _pxPosHexX + _hexCharsInLine * _pxCharWidth;
    if (_asciiArea) width = _pxPosAsciiX + _bytesPerLine * _pxCharWidth;
    if (_barArea) width = _pxPosBarX + _bytesPerLine * _pxCharWidth;
    return width + 2 * frameWidth() + verticalScrollBar()->sizeHint().width() + 4;
}

int QHexEdit::bytesPerLine()
{
    return _bytesPerLine;
}

void QHexEdit::setCursorPosition(qint64 position)
{
    // 1. delete old cursor
    _blink = false;
    if(_displayBytes)viewport()->update();else viewport()->update(_cursorRect);

    // 2. Check, if cursor in range?
    if (position > (_chunks->size() * 2 - 1))
        position = _chunks->size() * 2  - (_overwriteMode ? 1 : 0);

    if (position < 0)
        position = 0;

    // 3. Calc new position of cursor
    _bPosCurrent = position / 2;
    _pxCursorY = ((position / 2 - _bPosFirst) / _bytesPerLine + 1) * _pxCharHeight;
    int x = (position % (2 * _bytesPerLine));
    if (_editAreaIsBar)
    {
        _pxCursorX = x / 2 * _pxCharWidth + _pxPosBarX;
        _cursorPosition = position & 0xFFFFFFFFFFFFFFFE;
    }
    else if (_editAreaIsAscii)
    {
        _pxCursorX = x / 2 * _pxCharWidth + _pxPosAsciiX;
        _cursorPosition = position & 0xFFFFFFFFFFFFFFFE;
    }
    else {
        _pxCursorX = ((x / 2) * charsPerByte() + (_displayBytes ? 0 : x % 2)) * _pxCharWidth + _pxPosHexX;
        _cursorPosition = _displayBytes ? position & ~qint64(1) : position;
    }

    if (_overwriteMode)
        _cursorRect = QRect(_pxCursorX - horizontalScrollBar()->value(), _pxCursorY + _pxCursorWidth, _pxCharWidth, _pxCursorWidth);
    else
        _cursorRect = QRect(_pxCursorX - horizontalScrollBar()->value(), _pxCursorY - _pxCharHeight + 4, _pxCursorWidth, _pxCharHeight);

    // 4. Immediately draw new cursor
    _blink = true;
    viewport()->update(_cursorRect);
    emit currentAddressChanged(_bPosCurrent);
}

qint64 QHexEdit::cursorPosition(QPoint pos)
{
    // Calc cursor position depending on a graphical position
    qint64 result = -1;
    int posX = pos.x() + horizontalScrollBar()->value();
    int posY = pos.y() - 3;
    if ((posX >= _pxPosHexX) && (posX < (_pxPosHexX + ((_displayBytes?0:1) + _hexCharsInLine) * _pxCharWidth)))
    {
        _editAreaIsAscii = false;
        _editAreaIsBar = false;
        int x = (posX - _pxPosHexX) / _pxCharWidth;
        x = _displayBytes ? (x / charsPerByte()) * 2 : (x / 3) * 2 + x % 3;
        int y = (posY / _pxCharHeight) * 2 * _bytesPerLine;
        result = _bPosFirst * 2 + x + y;
    }
    else if (_asciiArea && (posX >= _pxPosAsciiX) && (posX < (_pxPosAsciiX + (1 + _bytesPerLine) * _pxCharWidth)))
    {
        _editAreaIsAscii = true;
        _editAreaIsBar = false;
        int x = 2 * ((posX - _pxPosAsciiX) / _pxCharWidth);
        int y = (posY / _pxCharHeight) * 2 * _bytesPerLine;
        result = _bPosFirst * 2 + x + y;
    }
    else if (_barArea && (posX >= _pxPosBarX) && (posX < (_pxPosBarX + (1 + _bytesPerLine) * _pxCharWidth)))
    {
        _editAreaIsAscii = false;
        _editAreaIsBar = true;
        int x = 2 * ((posX - _pxPosBarX) / _pxCharWidth);
        int y = (posY / _pxCharHeight) * 2 * _bytesPerLine;
        result = _bPosFirst * 2 + x + y;
    }
    return result;
}

qint64 QHexEdit::cursorPosition()
{
    return _cursorPosition;
}

void QHexEdit::setData(const QByteArray &ba)
{
    _data = ba;
    _bData.setData(_data);
    setData(_bData);
}

QByteArray QHexEdit::data()
{
    return _chunks->data(0, -1);
}

void QHexEdit::setHighlighting(bool highlighting)
{
    _highlighting = highlighting;
    viewport()->update();
}

bool QHexEdit::highlighting()
{
    return _highlighting;
}

void QHexEdit::setHighlightingColor(const QColor &color)
{
    _brushHighlighted = QBrush(color);
    _penHighlighted = QPen(color.lightness() >= 128 ? Qt::black : Qt::white);
    viewport()->update();
}

QColor QHexEdit::highlightingColor()
{
    return _brushHighlighted.color();
}

void QHexEdit::setDocumentMode(bool enabled,std::function<bool(bool)> history,
                               std::function<bool(qint64,const QByteArray &)> replaceMatch)
{
    _documentMode=enabled;_documentHistory=std::move(history);
    _documentReplaceMatch=std::move(replaceMatch);
    if(enabled){setOverwriteMode(true);if(_undoStack->count()==0)_undoStack->setUndoLimit(1);}else {_documentSaved.clear();_documentModified=false;}
}
void QHexEdit::setDocumentBaseline(const QByteArray &saved,bool modified)
{
    _documentSaved=saved;_documentModified=modified;readBuffers();viewport()->update();
}
void QHexEdit::setOverwriteMode(bool overwriteMode)
{
    overwriteMode=overwriteMode||_documentMode;
    _overwriteMode = overwriteMode;
    setCursorPosition(_cursorPosition);
    viewport()->update();
    emit overwriteModeChanged(overwriteMode);
}

bool QHexEdit::overwriteMode()
{
    return _overwriteMode;
}

void QHexEdit::setSelectionColor(const QColor &color)
{
    _brushSelection = QBrush(color);
    _penSelection = QPen(color.lightness() >= 128 ? Qt::black : Qt::white);
    viewport()->update();
}

QColor QHexEdit::selectionColor()
{
    return _brushSelection.color();
}

bool QHexEdit::isReadOnly()
{
    return _readOnly;
}

void QHexEdit::setReadOnly(bool readOnly)
{
    _readOnly = readOnly;
    viewport()->update();
}

void QHexEdit::setHexCaps(const bool isCaps)
{
    if (_hexCaps != isCaps)
    {
        _hexCaps = isCaps;
        viewport()->update();
    }
}

bool QHexEdit::hexCaps()
{
    return _hexCaps;
}

void QHexEdit::setDynamicBytesPerLine(const bool isDynamic)
{
    _dynamicBytesPerLine = isDynamic;
    resizeEvent(NULL);
}

bool QHexEdit::dynamicBytesPerLine()
{
    return _dynamicBytesPerLine;
}

// ********************************************************************** Access to data of qhexedit
bool QHexEdit::setData(QIODevice &iODevice)
{
    if (!_chunks->setIODevice(iODevice))
        return false;
    init();
    return true;
}

QByteArray QHexEdit::dataAt(qint64 pos, qint64 count)
{
    return _chunks->data(pos, count);
}

void QHexEdit::setComparisonPeer(QHexEdit *peer, bool logicalWrx02)
{
    _comparisonPeer = peer == this ? nullptr : peer;
    _logicalWrx02Comparison=logicalWrx02;
    _tableComparisonPairs.clear();
    viewport()->update();
}

void QHexEdit::setTableComparisonPeer(QHexEdit *peer, const std::vector<rom_inspector::SeriesPair> &pairs)
{
    _comparisonPeer = peer && peer!=this && !pairs.empty() ? peer : nullptr;
    _logicalWrx02Comparison=false;
    _tableComparisonPairs=pairs;
    viewport()->update();
}

bool QHexEdit::write(QIODevice &iODevice, qint64 pos, qint64 count)
{
    return _chunks->write(iODevice, pos, count);
}

// ********************************************************************** Char handling
void QHexEdit::insert(qint64 index, char ch)
{
    if(_documentMode)return;
    _undoStack->insert(index, ch);
    refresh();
}

void QHexEdit::remove(qint64 index, qint64 len)
{
    if(_documentMode)return;
    _undoStack->removeAt(index, len);
    refresh();
}

void QHexEdit::replace(qint64 index, char ch)
{
    _undoStack->overwrite(index, ch);
    refresh();
}

// ********************************************************************** ByteArray handling
void QHexEdit::insert(qint64 pos, const QByteArray &ba)
{
    if(_documentMode)return;
    _undoStack->insert(pos, ba);
    refresh();
}

void QHexEdit::replace(qint64 pos, qint64 len, const QByteArray &ba)
{
    if(_documentMode&&len!=ba.size())return;
    _undoStack->overwrite(pos, len, ba);
    refresh();
}

bool QHexEdit::replaceMatch(qint64 pos,const QByteArray &before,const QByteArray &after)
{
    if(isReadOnly()||before.isEmpty()||pos<0||pos>dataSize()||before.size()>dataSize()-pos||
       dataAt(pos,before.size())!=before||before==after)return false;
    if(_documentMode)
        return before.size()==after.size()&&_documentReplaceMatch&&_documentReplaceMatch(pos,after);
    const qint64 oldSize=dataSize();
    replace(pos,before.size(),after);
    return dataSize()==oldSize-before.size()+after.size()&&dataAt(pos,after.size())==after;
}

// ********************************************************************** Utility functions
void QHexEdit::ensureVisible()
{
    if (_cursorPosition < (_bPosFirst * 2))
        verticalScrollBar()->setValue((int)(_cursorPosition / 2 / _bytesPerLine));
    if (_cursorPosition >= ((_bPosFirst + qint64(_rowsShown)*_bytesPerLine) * 2))
        verticalScrollBar()->setValue((int)(_cursorPosition / 2 / _bytesPerLine) - _rowsShown + 1);
    if (_pxCursorX < horizontalScrollBar()->value())
        horizontalScrollBar()->setValue(_pxCursorX);
    if ((_pxCursorX + _pxCharWidth) > (horizontalScrollBar()->value() + viewport()->width()))
        horizontalScrollBar()->setValue(_pxCursorX + _pxCharWidth - viewport()->width());
    viewport()->update();
}

bool QHexEdit::overwriteBatch(QVector<QPair<qint64,QByteArray>> patches, const QString &label, bool *bytesChanged)
{
    if (bytesChanged) *bytesChanged = false;
    if (isReadOnly() || patches.isEmpty()) return false;
    std::sort(patches.begin(), patches.end(), [](const QPair<qint64,QByteArray> &a,const QPair<qint64,QByteArray> &b){return a.first<b.first;});
    qint64 end=0;
    QVector<QPair<qint64,QByteArray>> changed;
    qint64 changedBytes=0;
    for (const auto &patch:patches) {
        const auto pos=patch.first;const auto length=patch.second.size();
        if (pos<end || pos>dataSize() || length<=0 || length>dataSize()-pos) return false;
        end=pos+length;
        const auto before=dataAt(pos,length);
        if(before.size()!=length)return false;
        if(before!=patch.second){
            changedBytes+=length;if(changedBytes>262144)return false;
            if(!changed.isEmpty()&&changed.last().first+changed.last().second.size()==pos)changed.last().second.append(patch.second);
            else changed.append(patch);
        }
    }
    if(changed.isEmpty())return true;
    _undoStack->beginMacro(label);
    for(const auto &patch:changed)_undoStack->overwrite(patch.first,patch.second.size(),patch.second);
    _undoStack->endMacro();
    if (bytesChanged) *bytesChanged = true;
    refresh();
    viewport()->update();
    if (_comparisonPeer) _comparisonPeer->viewport()->update();
    return true;
}

void QHexEdit::selectBytes(qint64 address,qint64 length)
{
    if(address<0||length<=0||address>=dataSize()||length>dataSize()-address)return;
    gotoByte(address);
    setSelection(2*(address+length));
    viewport()->update();
}

void QHexEdit::gotoByte(qint64 address)
{
    setCursorPosition(2 * address);
    resetSelection(_cursorPosition);
    ensureVisible();
}

void QHexEdit::gotoByteAtTop(qint64 address)
{
    if (address < 0 || address >= dataSize()) return;
    gotoByte(address);
    // QScrollBar clamps naturally at the last available page.
    verticalScrollBar()->setValue(int(qMin<qint64>(address / _bytesPerLine, verticalScrollBar()->maximum())));
    viewport()->update();
}

void QHexEdit::setResearchAddress(qint64 address)
{
    _researchAddress = address >= 0 && address < dataSize() ? address : -1;
    viewport()->update();
}

qint64 QHexEdit::indexOf(const QByteArray &ba, qint64 from)
{
    qint64 pos = _chunks->indexOf(ba, from);
    if (pos > -1)
    {
        qint64 curPos = pos*2;
        setCursorPosition(curPos + ba.length()*2);
        resetSelection(curPos);
        setSelection(curPos + ba.length()*2);
        ensureVisible();
    }
    return pos;
}

bool QHexEdit::isModified()
{
    return _documentMode?_documentModified:!_undoStack->isClean();
}

qint64 QHexEdit::lastIndexOf(const QByteArray &ba, qint64 from)
{
    qint64 pos = _chunks->lastIndexOf(ba, from);
    if (pos > -1)
    {
        qint64 curPos = pos*2;
        setCursorPosition(curPos - 1);
        resetSelection(curPos);
        setSelection(curPos + ba.length()*2);
        ensureVisible();
    }
    return pos;
}

void QHexEdit::redo()
{
    if(_documentMode){if(!_readOnly&&_documentHistory)_documentHistory(true);return;}
    if (_readOnly || !_undoStack->canRedo())
        return;
    const qint64 address = _undoStack->commandPosition(_undoStack->index());
    _undoStack->redo();
    gotoByte(address);
    refresh();
}

QString QHexEdit::selectionToReadableString()
{
    QByteArray ba = _chunks->data(getSelectionBegin(), getSelectionEnd() - getSelectionBegin());
    return toReadable(ba);
}

QString QHexEdit::selectedData()
{
    QByteArray ba = _chunks->data(getSelectionBegin(), getSelectionEnd() - getSelectionBegin()).toHex();
    return ba;
}

void QHexEdit::setFont(const QFont &font)
{
    QFont theFont(font);
    theFont.setStyleHint(QFont::Monospace);
    QWidget::setFont(theFont);
    QFontMetrics metrics = fontMetrics();
#if QT_VERSION > QT_VERSION_CHECK(5, 11, 0)
    _pxCharWidth = metrics.horizontalAdvance(QLatin1Char('2'));
#else
    _pxCharWidth = metrics.width(QLatin1Char('2'));
#endif
    _pxCharWidth = qMax(1, _pxCharWidth);
    _pxCharHeight = qMax(1, metrics.height());
    _pxGapAdr = _pxCharWidth / 2;
    _pxGapAdrHex = _pxCharWidth;
    _pxGapHexAscii = 2 * _pxCharWidth;
    _pxGapAsciiBar = 2 * _pxCharWidth;
    _pxCursorWidth = qMax(1, _pxCharHeight / 7);
    _pxSelectionSub = _pxCharHeight / 5;
    adjust();
    viewport()->update();
}

QString QHexEdit::toReadableString()
{
    QByteArray ba = _chunks->data();
    return toReadable(ba);
}

void QHexEdit::undo()
{
    if(_documentMode){if(!_readOnly&&_documentHistory)_documentHistory(false);return;}
    if (_readOnly || !_undoStack->canUndo())
        return;
    const qint64 address = _undoStack->commandPosition(_undoStack->index() - 1);
    _undoStack->undo();
    gotoByte(address);
    refresh();
}

// ********************************************************************** Handle events
namespace {
bool redoShortcut(const QKeyEvent *event)
{
    return event->matches(QKeySequence::Redo) ||
           (event->key() == Qt::Key_Y && event->modifiers() == Qt::ControlModifier);
}

// The clipboard format is hexadecimal bytes, with optional whitespace.
// QByteArray::fromHex alone silently drops invalid characters and odd nibbles.
QByteArray clipboardBytes(const QString &text)
{
    QByteArray hex;
    for (const QChar ch : text) {
        if (ch.isSpace())
            continue;
        const ushort c = ch.unicode();
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')))
            return {};
        hex.append(char(c));
    }
    if (hex.size() % 2)
        return {};
    return QByteArray::fromHex(hex);
}
}

bool QHexEdit::event(QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->matches(QKeySequence::Undo) || redoShortcut(key) ||
            key->matches(QKeySequence::Copy) || key->matches(QKeySequence::Paste)) {
            // Consume these in the focused pane, not a window-level QAction.
            event->accept();
            return true;
        }
    }
    return QAbstractScrollArea::event(event);
}

void QHexEdit::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Undo)) {
        undo();
        event->accept();
        return;
    }
    if (redoShortcut(event)) {
        redo();
        event->accept();
        return;
    }
    if (event->matches(QKeySequence::Copy)) {
        const qint64 begin = getSelectionBegin(), length = getSelectionEnd() - begin;
        if (length > 0) {
            const QByteArray bytes = _chunks->data(begin, length);
            if (bytes.size() == length) {
                QByteArray hex = bytes.toHex();
                for (qint64 i = 32; i < hex.size(); i += 33)
                    hex.insert(i, "\n");
                QApplication::clipboard()->setText(QString::fromLatin1(hex));
            }
        }
        event->accept();
        return;
    }
    if (event->matches(QKeySequence::Paste)) {
        if (!_readOnly && !_displayBytes) {
            const QByteArray bytes = clipboardBytes(QApplication::clipboard()->text());
            const qint64 length = getSelectionEnd() - getSelectionBegin();
            const qint64 begin = length > 0 ? getSelectionBegin() : _bPosCurrent;
            if (!bytes.isEmpty() && begin >= 0 && begin <= _chunks->size()) {
                if (_overwriteMode) {
                    // Never shift offsets or silently truncate a ROM transfer.
                    if (bytes.size() > _chunks->size() - begin) {
                        QApplication::beep();
                        event->accept();
                        return;
                    }
                    replace(begin, bytes.size(), bytes);
                } else if (length > 0) {
                    replace(begin, length, bytes);
                } else {
                    insert(begin, bytes);
                }
                setCursorPosition(2 * (begin + bytes.size()));
                resetSelection(_cursorPosition);
                refresh();
            }
        }
        event->accept();
        return;
    }
    // Cursor movements
    if (event->matches(QKeySequence::MoveToNextChar))
    {
        qint64 pos = _cursorPosition + 1;
        if (_editAreaIsAscii || (_displayBytes && !_editAreaIsBar))
            pos += 1;
        if (_editAreaIsBar)
            pos += 2;
        setCursorPosition(pos);
        resetSelection(pos);
    }
    if (event->matches(QKeySequence::MoveToPreviousChar))
    {
        qint64 pos = _cursorPosition - 1;
        if (_editAreaIsAscii || (_displayBytes && !_editAreaIsBar))
            pos -= 1;
        if (_editAreaIsBar)
            pos -= 2;
        setCursorPosition(pos);
        resetSelection(pos);
    }
    if (event->matches(QKeySequence::MoveToEndOfLine))
    {
        qint64 pos = _cursorPosition - (_cursorPosition % (2 * _bytesPerLine)) + (2 * _bytesPerLine) - 1;
        setCursorPosition(pos);
        resetSelection(_cursorPosition);
    }
    if (event->matches(QKeySequence::MoveToStartOfLine))
    {
        qint64 pos = _cursorPosition - (_cursorPosition % (2 * _bytesPerLine));
        setCursorPosition(pos);
        resetSelection(_cursorPosition);
    }
    if (event->matches(QKeySequence::MoveToPreviousLine))
    {
        setCursorPosition(_cursorPosition - (2 * _bytesPerLine));
        resetSelection(_cursorPosition);
    }
    if (event->matches(QKeySequence::MoveToNextLine))
    {
        setCursorPosition(_cursorPosition + (2 * _bytesPerLine));
        resetSelection(_cursorPosition);
    }
    if (event->matches(QKeySequence::MoveToNextPage))
    {
        setCursorPosition(_cursorPosition + (((_rowsShown - 1) * 2 * _bytesPerLine)));
        resetSelection(_cursorPosition);
    }
    if (event->matches(QKeySequence::MoveToPreviousPage))
    {
        setCursorPosition(_cursorPosition - (((_rowsShown - 1) * 2 * _bytesPerLine)));
        resetSelection(_cursorPosition);
    }
    if (event->matches(QKeySequence::MoveToEndOfDocument))
    {
        setCursorPosition(_chunks->size() * 2 );
        resetSelection(_cursorPosition);
    }
    if (event->matches(QKeySequence::MoveToStartOfDocument))
    {
        setCursorPosition(0);
        resetSelection(_cursorPosition);
    }

    // Select commands
    if (event->matches(QKeySequence::SelectAll))
    {
        resetSelection(0);
        setSelection(2 * _chunks->size() + 1);
    }
    if (event->matches(QKeySequence::SelectNextChar))
    {
        qint64 pos = _cursorPosition + 1;
        if (_editAreaIsAscii || (_displayBytes && !_editAreaIsBar))
            pos += 1;
        if (_editAreaIsBar)
            pos += 2;
        setCursorPosition(pos);
        setSelection(pos);
    }
    if (event->matches(QKeySequence::SelectPreviousChar))
    {
        qint64 pos = _cursorPosition - 1;
        if (_editAreaIsAscii || (_displayBytes && !_editAreaIsBar))
            pos -= 1;
        if (_editAreaIsBar)
            pos -= 2;
        setSelection(pos);
        setCursorPosition(pos);
    }
    if (event->matches(QKeySequence::SelectEndOfLine))
    {
        qint64 pos = _cursorPosition - (_cursorPosition % (2 * _bytesPerLine)) + (2 * _bytesPerLine) - 1;
        setCursorPosition(pos);
        setSelection(pos);
    }
    if (event->matches(QKeySequence::SelectStartOfLine))
    {
        qint64 pos = _cursorPosition - (_cursorPosition % (2 * _bytesPerLine));
        setCursorPosition(pos);
        setSelection(pos);
    }
    if (event->matches(QKeySequence::SelectPreviousLine))
    {
        qint64 pos = _cursorPosition - (2 * _bytesPerLine);
        setCursorPosition(pos);
        setSelection(pos);
    }
    if (event->matches(QKeySequence::SelectNextLine))
    {
        qint64 pos = _cursorPosition + (2 * _bytesPerLine);
        setCursorPosition(pos);
        setSelection(pos);
    }
    if (event->matches(QKeySequence::SelectNextPage))
    {
        qint64 pos = _cursorPosition + (((viewport()->height() / _pxCharHeight) - 1) * 2 * _bytesPerLine);
        setCursorPosition(pos);
        setSelection(pos);
    }
    if (event->matches(QKeySequence::SelectPreviousPage))
    {
        qint64 pos = _cursorPosition - (((viewport()->height() / _pxCharHeight) - 1) * 2 * _bytesPerLine);
        setCursorPosition(pos);
        setSelection(pos);
    }
    if (event->matches(QKeySequence::SelectEndOfDocument))
    {
        qint64 pos = _chunks->size() * 2;
        setCursorPosition(pos);
        setSelection(pos);
    }
    if (event->matches(QKeySequence::SelectStartOfDocument))
    {
        qint64 pos = 0;
        setCursorPosition(pos);
        setSelection(pos);
    }

    // Edit Commands (decimal display is inspection only)
    if (!_readOnly && !_displayBytes)
    {
        /* Cut */
        if (event->matches(QKeySequence::Cut))
        {
            QByteArray ba = _chunks->data(getSelectionBegin(), getSelectionEnd() - getSelectionBegin()).toHex();
            for (qint64 idx = 32; idx < ba.size(); idx +=33)
                ba.insert(idx, "\n");
            QClipboard *clipboard = QApplication::clipboard();
            clipboard->setText(ba);
            if (_overwriteMode)
            {
                qint64 len = getSelectionEnd() - getSelectionBegin();
                replace(getSelectionBegin(), (int)len, QByteArray((int)len, char(0)));
            }
            else
            {
                remove(getSelectionBegin(), getSelectionEnd() - getSelectionBegin());
            }
            setCursorPosition(2 * getSelectionBegin());
            resetSelection(2 * getSelectionBegin());
        } else

        /* Delete char */
        if (event->matches(QKeySequence::Delete))
        {
            if (getSelectionBegin() != getSelectionEnd())
            {
                _bPosCurrent = getSelectionBegin();
                if (_overwriteMode)
                {
                    QByteArray ba = QByteArray(getSelectionEnd() - getSelectionBegin(), char(0));
                    replace(_bPosCurrent, ba.size(), ba);
                }
                else
                {
                    remove(_bPosCurrent, getSelectionEnd() - getSelectionBegin());
                }
            }
            else
            {
                if (_overwriteMode)
                    replace(_bPosCurrent, char(0));
                else
                    remove(_bPosCurrent, 1);
            }
            setCursorPosition(2 * _bPosCurrent);
            resetSelection(2 * _bPosCurrent);
        } else

        /* Backspace */
        if ((event->key() == Qt::Key_Backspace) && (event->modifiers() == Qt::NoModifier))
        {
            if (getSelectionBegin() != getSelectionEnd())
            {
                _bPosCurrent = getSelectionBegin();
                setCursorPosition(2 * _bPosCurrent);
                if (_overwriteMode)
                {
                    QByteArray ba = QByteArray(getSelectionEnd() - getSelectionBegin(), char(0));
                    replace(_bPosCurrent, ba.size(), ba);
                }
                else
                {
                    remove(_bPosCurrent, getSelectionEnd() - getSelectionBegin());
                }
                resetSelection(2 * _bPosCurrent);
            }
            else
            {
                bool behindLastByte = false;
                if ((_cursorPosition / 2) == _chunks->size())
                    behindLastByte = true;

                _bPosCurrent -= 1;
                if (_overwriteMode)
                    replace(_bPosCurrent, char(0));
                else
                    remove(_bPosCurrent, 1);

                if (!behindLastByte)
                    _bPosCurrent -= 1;

                setCursorPosition(2 * _bPosCurrent);
                resetSelection(2 * _bPosCurrent);
            }
        } else

        if ((QApplication::keyboardModifiers() == Qt::NoModifier) ||
            (QApplication::keyboardModifiers() == Qt::KeypadModifier) ||
            (QApplication::keyboardModifiers() == Qt::ShiftModifier) ||
            (QApplication::keyboardModifiers() == (Qt::AltModifier | Qt::ControlModifier)) ||
            (QApplication::keyboardModifiers() == Qt::GroupSwitchModifier))
        {
            /* Hex and ascii input */
            int key = 0;
            QString text = event->text();
            if (!text.isEmpty())
            {
                if (_editAreaIsAscii)
                    key = (uchar)text.at(0).toLatin1();
                else if (_editAreaIsBar)
                    key = (uchar)text.at(0).toLatin1();
                else
                    key = int(text.at(0).toLower().toLatin1());
            }

            if ((((key >= '0' && key <= '9') || (key >= 'a' && key <= 'f')) && _editAreaIsAscii == false && _editAreaIsBar == false)
                || (key >= ' ' && _editAreaIsAscii && !_editAreaIsBar))
            {
                if (getSelectionBegin() != getSelectionEnd())
                {
                    if (_overwriteMode)
                    {
                        qint64 len = getSelectionEnd() - getSelectionBegin();
                        replace(getSelectionBegin(), (int)len, QByteArray((int)len, char(0)));
                    } else
                    {
                        remove(getSelectionBegin(), getSelectionEnd() - getSelectionBegin());
                        _bPosCurrent = getSelectionBegin();
                    }
                    setCursorPosition(2 * _bPosCurrent);
                    resetSelection(2 * _bPosCurrent);
                }

                // In ASCII mode a keystroke is a whole byte. HEX input is a nibble.
                if (!_overwriteMode && (_cursorPosition % 2) == 0)
                    insert(_bPosCurrent, char(0));

                if (_bPosCurrent >= 0 && _bPosCurrent < _chunks->size())
                {
                    char ch = char(key);
                    if (!_editAreaIsAscii) {
                        QByteArray hexValue = _chunks->data(_bPosCurrent, 1).toHex();
                        if (hexValue.size() != 2) return;
                        hexValue[int(_cursorPosition % 2)] = char(key);
                        ch = QByteArray::fromHex(hexValue).at(0);
                    }
                    replace(_bPosCurrent, ch);
                    if (_editAreaIsAscii)
                        setCursorPosition(_cursorPosition + 2);
                    else
                        setCursorPosition(_cursorPosition + 1);
                    resetSelection(_cursorPosition);
                }
            }
        }


    }

    // Switch between insert/overwrite mode
    if (!_displayBytes && (event->key() == Qt::Key_Insert) && (event->modifiers() == Qt::NoModifier))
    {
        setOverwriteMode(!overwriteMode());
        setCursorPosition(_cursorPosition);
    }

    // switch from hex to ascii edit
    if (event->key() == Qt::Key_Tab && !_editAreaIsAscii && !_editAreaIsBar){
        _editAreaIsAscii = true;
        _editAreaIsBar = false;
        setCursorPosition(_cursorPosition);
    }

    // switch from ascii to bar edit
    if (event->key() == Qt::Key_Tab && _editAreaIsAscii && !_editAreaIsBar){
        _editAreaIsAscii = false;
        _editAreaIsBar = true;
        setCursorPosition(_cursorPosition);
    }

    // switch from bar to ascii edit
    if (event->key() == Qt::Key_Backtab && !_editAreaIsAscii && _editAreaIsBar){
        _editAreaIsAscii = true;
        _editAreaIsBar = false;
        setCursorPosition(_cursorPosition);
    }
    // switch from ascii to hex edit
    if (event->key() == Qt::Key_Backtab && _editAreaIsAscii && !_editAreaIsBar){
        _editAreaIsAscii = false;
        _editAreaIsBar = false;
        setCursorPosition(_cursorPosition);
    }

    refresh();
}

void QHexEdit::mouseMoveEvent(QMouseEvent * event)
{
    _blink = false;
    viewport()->update();
    qint64 actPos = cursorPosition(event->pos());
    if (actPos >= 0)
    {
        setCursorPosition(actPos);
        setSelection(actPos);
    }
}

void QHexEdit::mousePressEvent(QMouseEvent * event)
{
    _blink = false;
    viewport()->update();
    qint64 cPos = cursorPosition(event->pos());
    if (cPos >= 0)
    {
        if (event->button() != Qt::RightButton)
            resetSelection(cPos);
        setCursorPosition(cPos);
    }
}

void QHexEdit::paintEvent(QPaintEvent *event)
{
    QPainter painter(viewport());
    painter.setFont(font());
    int pxOfsX = horizontalScrollBar()->value();

    if (_displayBytes || event->rect() != _cursorRect)
    {
        int pxPosStartY = _pxCharHeight;
        // Read only the peer's visible range. A short I/O read is not a difference.
        QByteArray peerBytes;
        std::vector<unsigned char> logicalDifferences;
        bool compare = false;
        if (_comparisonPeer && !_dataShown.isEmpty())
        {
            if (!_tableComparisonPairs.empty()) {
                const auto read=[this](qint64 pos,qint64 count){return _comparisonPeer->dataAt(pos,count);};
                logicalDifferences=rom_inspector::visibleTableDifferences(_dataShown,_bPosFirst,_tableComparisonPairs,read);
            }else if (_logicalWrx02Comparison && wrx02_layout::validSize(dataSize()) &&
                wrx02_layout::validSize(_comparisonPeer->dataSize())) {
                // The expanded panel still displays its actual bytes, including
                // RAM. RAM has no counterpart and is not highlighted as changed.
                const auto read=[this](qint64 pos,qint64 count){return _comparisonPeer->dataAt(pos,count);};
                logicalDifferences=wrx02_layout::visibleDifferences(_dataShown,_bPosFirst,dataSize(),_comparisonPeer->dataSize(),read);
            }else{
                const qint64 n = qMin<qint64>(_dataShown.size(), qMax<qint64>(0, _comparisonPeer->dataSize() - _bPosFirst));
                if (n) peerBytes = _comparisonPeer->dataAt(_bPosFirst, n);
                compare = peerBytes.size() == n;
            }
        }

        // draw some patterns if needed
        painter.fillRect(event->rect(), viewport()->palette().color(QPalette::Base));
        if (_addressArea)
            painter.fillRect(QRect(-pxOfsX, event->rect().top(), _pxPosHexX - _pxGapAdrHex/2, height()), _addressAreaColor);
        if (_asciiArea)
        {
            int linePos = _pxPosAsciiX - (_pxGapHexAscii / 2);
            painter.setPen(Qt::gray);
            painter.drawLine(linePos - pxOfsX, event->rect().top(), linePos - pxOfsX, height());
        }
        if (_barArea)
        {
            int linePos = _pxPosBarX - (_pxGapAsciiBar / 2);
            painter.setPen(Qt::gray);
            painter.drawLine(linePos - pxOfsX, event->rect().top(), linePos - pxOfsX, height());
        }

        painter.setPen(viewport()->palette().color(QPalette::WindowText));

        // paint address area
        if (_addressArea)
        {
            QString address;
            for (int row=0, pxPosY = _pxCharHeight; (row * _bytesPerLine) < _dataShown.size(); row++, pxPosY +=_pxCharHeight)
            {
                address = QString("%1").arg(_bPosFirst + row*_bytesPerLine + _addressOffset, _addrDigits, 16, QChar('0'));
                const qint64 first=_bPosFirst+qint64(row)*_bytesPerLine;
                const bool researchRow=_researchAddress>=first&&_researchAddress-first<_bytesPerLine;
                painter.setPen(QPen(researchRow?QColor(177,91,222):_addressFontColor));
                painter.drawText(_pxPosAdrX - pxOfsX, pxPosY, hexCaps() ? address.toUpper() : address);
            }
        }

        // paint hex, ascii and bar area
        QPen colStandard = QPen(viewport()->palette().color(QPalette::WindowText));

        painter.setBackgroundMode(Qt::TransparentMode);

        const QFont textFont = painter.font();
        QFont barFont(textFont);
        barFont.setFamily("fastecu_bars_128");
        for (int row = 0, pxPosY = pxPosStartY; row <= _rowsShown; row++, pxPosY +=_pxCharHeight)
        {
            QByteArray hex;
            int pxPosX = _pxPosHexX  - pxOfsX;
            int pxPosAsciiX2 = _pxPosAsciiX  - pxOfsX;
            int pxPosBarX2 = _pxPosBarX  - pxOfsX;
            qint64 bPosLine = row * _bytesPerLine;
            for (int colIdx = 0; ((bPosLine + colIdx) < _dataShown.size() && (colIdx < _bytesPerLine)); colIdx++)
            {
                QColor c = viewport()->palette().color(QPalette::Base);
                painter.setPen(QPen(_hexFontColor));

                qint64 posBa = _bPosFirst + bPosLine + colIdx;
                const qint64 relative = posBa - _bPosFirst;
                const bool differs = !logicalDifferences.empty() ? logicalDifferences.at(static_cast<std::size_t>(relative))!=0 :
                    compare && (relative >= peerBytes.size() || peerBytes.at(relative) != _dataShown.at(relative));
                const bool dirty = _highlighting && relative < _markedShown.size() && _markedShown.at(relative);
                const bool selected = getSelectionBegin() <= posBa && getSelectionEnd() > posBa;
                // Keep the ROM-to-ROM background visible when both states apply.
                const bool research = posBa == _researchAddress;
                const bool dirtyMarker = dirty && (differs || selected);
                const auto fillByte = [&](const QRect &rect, const QColor &background) {
                    painter.fillRect(rect, background);
                    if (dirtyMarker) {
                        const int markerHeight = qBound(1, rect.height() / 5, 3);
                        painter.fillRect(QRect(rect.left(), rect.bottom() - markerHeight + 1,
                                               rect.width(), markerHeight), _brushHighlighted.color());
                    }
                    if (research) {
                        painter.save();
                        painter.setPen(QPen(QColor(177, 91, 222), 2));
                        painter.drawRect(rect.adjusted(0,0,-1,-1));
                        painter.restore();
                    }
                };
                if (selected)
                {
                    c = _brushSelection.color();
                    painter.setPen(_penSelection);
                }
                else
                {
                    if (differs)
                    {
                        c = QColor(255, 220, 150);
                        painter.setPen(Qt::black);
                    }
                    else if (dirty)
                    {
                        c = _brushHighlighted.color();
                        painter.setPen(_penHighlighted);
                    }
                }

                if (research && !dirty && !differs && !selected) {
                    c = QColor(132, 66, 180);
                    painter.setPen(Qt::white);
                }
                // render hex value
                QRect r;
                if (_displayBytes) {
                    const int stride=charsPerByte()*_pxCharWidth;
                    r.setRect(pxPosX,pxPosY-_pxCharHeight+_pxSelectionSub,stride,_pxCharHeight);
                    fillByte(r,c);
                    const int group=colIdx-colIdx%_displayBytes;
                    const qint64 pos=bPosLine+group;
                    const auto available=qMin<qint64>(_bytesPerLine-group,_dataShown.size()-pos);
                    const auto word=rom_inspector::displayUnsigned(
                        reinterpret_cast<const unsigned char*>(_dataShown.constData()+pos),available,_displayBytes,_displayLittle);
                    const int digits=_displayBytes==1?3:_displayBytes==2?5:10;
                    const int visibleDigits=qMin(digits,int(available)*charsPerByte()-1);
                    const QString number=(word?QString::number(*word):QStringLiteral("--")).rightJustified(visibleDigits,QLatin1Char(' '));
                    // Each physical byte retains its own difference/dirty/selection
                    // colour. Clip the common decimal word to that byte's segment.
                    painter.save();
                    painter.setClipRect(r,Qt::IntersectClip);
                    painter.drawText(pxPosX-(colIdx-group)*stride,pxPosY,number);
                    painter.restore();
                    pxPosX+=stride;
                } else {
                    if (colIdx == 0)
                        r.setRect(pxPosX, pxPosY - _pxCharHeight + _pxSelectionSub, 2*_pxCharWidth, _pxCharHeight);
                    else
                        r.setRect(pxPosX - _pxCharWidth, pxPosY - _pxCharHeight + _pxSelectionSub, 3*_pxCharWidth, _pxCharHeight);
                    fillByte(r, c);
                    hex = _hexDataShown.mid((bPosLine + colIdx) * 2, 2);
                    painter.drawText(pxPosX, pxPosY, hexCaps()?hex.toUpper():hex);
                    pxPosX += 3*_pxCharWidth;
                }

                const bool coloredByte = c != viewport()->palette().color(QPalette::Base);
                const QPen bytePen = painter.pen();
                // render ascii value
                if (_asciiArea)
                {
                    const QColor asciiBackground = coloredByte ? c : _asciiAreaColor;
                    int ch = (uchar)_dataShown.at(bPosLine + colIdx);
                    if ( ch < ' ' || ch > '~' )
                        ch = '.';
                    r.setRect(pxPosAsciiX2, pxPosY - _pxCharHeight + _pxSelectionSub, _pxCharWidth, _pxCharHeight);
                    fillByte(r, asciiBackground);
                    painter.setPen(coloredByte ? bytePen : QPen(_asciiFontColor));
                    painter.drawText(pxPosAsciiX2, pxPosY, QChar(ch));
                    pxPosAsciiX2 += _pxCharWidth;
                }
                // render bar value
                if (_barArea)
                {
                    const QColor barBackground = coloredByte ? c : _barAreaColor;
                    int ch = (uchar)_dataShown.at(bPosLine + colIdx) / 2 + 0x30;
                    //QChar ch = decode_bars((uchar)_dataShown.at(bPosLine + colIdx));
                    //if ( ch < ' ' || ch > '~' )
                    //    ch = '.';
                    r.setRect(pxPosBarX2, pxPosY - _pxCharHeight + _pxSelectionSub, _pxCharWidth, _pxCharHeight);
                    fillByte(r, barBackground);
                    painter.setFont(barFont);
                    painter.setPen(coloredByte ? bytePen : QPen(_barFontColor));
                    painter.drawText(pxPosBarX2, pxPosY, QChar(ch));
                    pxPosBarX2 += _pxCharWidth;
                    painter.setFont(textFont);
                }
            }
        }
        painter.setBackgroundMode(Qt::TransparentMode);
        painter.setPen(viewport()->palette().color(QPalette::WindowText));
    }

    // _cursorPosition counts in 2, _bPosFirst counts in 1
    qint64 hexPositionInShowData = _cursorPosition - 2 * _bPosFirst;

    // due to scrolling the cursor can go out of the currently displayed data
    if ((hexPositionInShowData >= 0) && (hexPositionInShowData < _hexDataShown.size()))
    {
        // Numeric display has a physical-byte cursor, not a hex nibble.
        if (_displayBytes && !_editAreaIsAscii && !_editAreaIsBar) {
            painter.save();
            painter.setPen(QPen(viewport()->palette().color(QPalette::WindowText),1));
            painter.drawRect(QRect(_pxCursorX-pxOfsX,_pxCursorY-_pxCharHeight+_pxSelectionSub,
                charsPerByte()*_pxCharWidth,_pxCharHeight).adjusted(0,0,-1,-1));
            painter.restore();
        } else {
        // paint cursor
        if (_readOnly || _displayBytes)
        {
            QColor color = viewport()->palette().dark().color();
            painter.fillRect(QRect(_pxCursorX - pxOfsX, _pxCursorY - _pxCharHeight + _pxSelectionSub, _pxCharWidth, _pxCharHeight), color);
        }
        else
        {
            if (_blink && hasFocus())
                painter.fillRect(_cursorRect, this->palette().color(QPalette::WindowText));
        }
        if (_editAreaIsAscii)
        {
            // every 2 hex there is 1 ascii
            int asciiPositionInShowData = hexPositionInShowData / 2;
            int ch = (uchar)_dataShown.at(asciiPositionInShowData);
            if (ch < ' ' || ch > '~')
                ch = '.';

            painter.drawText(_pxCursorX - pxOfsX, _pxCursorY, QChar(ch));
        }
        else if (_editAreaIsBar)
        {
            // every 2 hex there is 1 bar
            int barPositionInShowData = hexPositionInShowData / 2;
            int ch = (uchar)_dataShown.at(barPositionInShowData);
            if (ch < ' ' || ch > '~')
                ch = '.';

            painter.drawText(_pxCursorX - pxOfsX, _pxCursorY, QChar(ch));
        }
        else
        {
            painter.drawText(_pxCursorX - pxOfsX, _pxCursorY, hexCaps() ? _hexDataShown.mid(hexPositionInShowData, 1).toUpper() : _hexDataShown.mid(hexPositionInShowData, 1));
        }
        }
    }

    // emit event, if size has changed
    if (_lastEventSize != _chunks->size())
    {
        _lastEventSize = _chunks->size();
        emit currentSizeChanged(_lastEventSize);
    }
}

void QHexEdit::resizeEvent(QResizeEvent *)
{
    if (_dynamicBytesPerLine)
    {
        int pxFixGaps = 0;
        if (_addressArea)
            pxFixGaps = addressWidth() * _pxCharWidth + _pxGapAdr;
        pxFixGaps += _pxGapAdrHex;
        if (_asciiArea)
            pxFixGaps += _pxGapHexAscii;
        if (_barArea)
            pxFixGaps += _pxGapAsciiBar;

        // +1 because the last hex value do not have space. so it is effective one char more
        int charWidth = (viewport()->width() - pxFixGaps ) / _pxCharWidth + 1;

        // 2 hex alfa-digits 1 space 1 ascii per byte = 4; if ascii is disabled then 3
        // to prevent devision by zero use the min value 1
        if (_displayBytes)
            setBytesPerLine(std::max(charWidth/(charsPerByte()+int(_asciiArea)+int(_barArea)),1));
        else if (_asciiArea && _barArea)
            setBytesPerLine(std::max(charWidth / 6,1));
        else if (_asciiArea || _barArea)
            setBytesPerLine(std::max(charWidth / 4,1));
        else
            setBytesPerLine(std::max(charWidth / 3,1));
    }
    adjust();
}

bool QHexEdit::focusNextPrevChild(bool next)
{
    if (_addressArea)
    {
        if ( (next && _editAreaIsAscii) || (!next && !_editAreaIsAscii ))
            return QWidget::focusNextPrevChild(next);
        else if ( (next && _editAreaIsBar) || (!next && !_editAreaIsBar ))
            return QWidget::focusNextPrevChild(next);
        else
            return false;
    }
    else
    {
        return QWidget::focusNextPrevChild(next);
    }
}

// ********************************************************************** Handle selections
void QHexEdit::resetSelection()
{
    _bSelectionBegin = _bSelectionInit;
    _bSelectionEnd = _bSelectionInit;
}

void QHexEdit::resetSelection(qint64 pos)
{
    pos = pos / 2 ;
    if (pos < 0)
        pos = 0;
    if (pos > _chunks->size())
        pos = _chunks->size();

    const bool changed=_bSelectionBegin!=pos||_bSelectionEnd!=pos;
    _bSelectionInit = pos;
    _bSelectionBegin = pos;
    _bSelectionEnd = pos;
    if(changed)emit byteSelectionChanged();
}

void QHexEdit::setSelection(qint64 pos)
{
    pos = pos / 2;
    if (pos < 0)
        pos = 0;
    if (pos > _chunks->size())
        pos = _chunks->size();

    const auto oldBegin=_bSelectionBegin,oldEnd=_bSelectionEnd;
    if (pos >= _bSelectionInit)
    {
        _bSelectionEnd = pos;
        _bSelectionBegin = _bSelectionInit;
    }
    else
    {
        _bSelectionBegin = pos;
        _bSelectionEnd = _bSelectionInit;
    }
    if(oldBegin!=_bSelectionBegin||oldEnd!=_bSelectionEnd)emit byteSelectionChanged();
}

qint64 QHexEdit::getSelectionBegin()
{
    return _bSelectionBegin;
}

qint64 QHexEdit::getSelectionEnd()
{
    return _bSelectionEnd;
}

// ********************************************************************** Private utility functions
void QHexEdit::init()
{
    {
        QScopedValueRollback<bool> guard(_adjusting, true);
        _undoStack->clear();
        _researchAddress = -1;
        _addressOffset = 0;
        resetSelection(0);
        _cursorPosition = 0;
        _bPosFirst = 0;
        verticalScrollBar()->setValue(0);
        horizontalScrollBar()->setValue(0);
    }
    adjust();
    viewport()->update();
}

void QHexEdit::adjust()
{
    if (_adjusting)
        return;
    QScopedValueRollback<bool> guard(_adjusting, true);
    // recalc Graphics
    if (_addressArea)
    {
        _addrDigits = addressWidth();
        _pxPosHexX = _pxGapAdr + _addrDigits*_pxCharWidth + _pxGapAdrHex;
    }
    else
        _pxPosHexX = _pxGapAdrHex;
    _pxPosAdrX = _pxGapAdr;
    _pxPosAsciiX = _pxPosHexX + _hexCharsInLine * _pxCharWidth + _pxGapHexAscii;
    _pxPosBarX = (_asciiArea ? _pxPosAsciiX + _bytesPerLine * _pxCharWidth : _pxPosHexX + _hexCharsInLine * _pxCharWidth) + _pxGapAsciiBar;

    // Include every enabled column; only the viewport is rendered.
    int pxWidth = _pxPosHexX + _hexCharsInLine * _pxCharWidth;
    if (_asciiArea)
        pxWidth = _pxPosAsciiX + _bytesPerLine * _pxCharWidth;
    if (_barArea)
        pxWidth = _pxPosBarX + _bytesPerLine * _pxCharWidth;
    horizontalScrollBar()->setRange(0, qMax(0, pxWidth - viewport()->width()));
    horizontalScrollBar()->setPageStep(qMax(1, viewport()->width()));

    _rowsShown = qMax(1, (viewport()->height() - 4) / _pxCharHeight);
    const qint64 lineCount = _chunks->size() / _bytesPerLine + 1;
    const qint64 lastPage = qMax<qint64>(0, lineCount - _rowsShown);
    verticalScrollBar()->setRange(0, int(qMin<qint64>(lastPage, std::numeric_limits<int>::max())));
    verticalScrollBar()->setPageStep(_rowsShown);
    _bPosFirst = qint64(verticalScrollBar()->value()) * _bytesPerLine;
    readBuffers();
    setCursorPosition(_cursorPosition);
}

void QHexEdit::dataChangedPrivate(int)
{
    adjust();
    viewport()->update();
    if (_comparisonPeer)
        _comparisonPeer->viewport()->update();
    emit dataChanged();
}

void QHexEdit::refresh()
{
    ensureVisible();
    readBuffers();
}

void QHexEdit::readBuffers()
{
    // Never pass a negative count (which means "read all" to Chunks).
    const qint64 remaining = qMax<qint64>(0, _chunks->size() - _bPosFirst);
    const qint64 count = qMin(remaining, (qint64(_rowsShown) + 1) * _bytesPerLine);
    _dataShown = _chunks->data(_bPosFirst, count, &_markedShown);
    // Compare the visible bytes with the backing image, not the edit history:
    // typing the saved value back must remove the local highlight as well.
    if(_documentMode){
        _markedShown=QByteArray(_dataShown.size(),char(0));
        for(qint64 i=0;i<_dataShown.size();++i)if(_bPosFirst+i>=_documentSaved.size()||_dataShown.at(i)!=_documentSaved.at(_bPosFirst+i))_markedShown[int(i)]=char(1);
    } else if (isModified() && !_dataShown.isEmpty()) {
        QByteArray original;
        if (_chunks->readOriginal(_bPosFirst, _dataShown.size(), original)) {
            _markedShown = QByteArray(_dataShown.size(), char(0));
            for (qint64 i = 0; i < _dataShown.size(); ++i)
                if (i >= original.size() || _dataShown.at(i) != original.at(i))
                    _markedShown[int(i)] = char(1);
        }
    }
    _hexDataShown = _dataShown.toHex();
}

QString QHexEdit::toReadable(const QByteArray &ba)
{
    QString result;

    for (int i=0; i < ba.size(); i += 16)
    {
        QString addrStr = QString("%1").arg(_addressOffset + i, addressWidth(), 16, QChar('0'));
        QString hexStr;
        QString ascStr;
        for (int j=0; j<16; j++)
        {
            if ((i + j) < ba.size())
            {
                hexStr.append(" ").append(ba.mid(i+j, 1).toHex());
                char ch = ba[i + j];
                if ((ch < 0x20) || (ch > 0x7e))
                        ch = '.';
                ascStr.append(QChar(ch));
            }
        }
        result += addrStr + " " + QString("%1").arg(hexStr, -48) + "  " + QString("%1").arg(ascStr, -17) + "\n";
    }
    return result;
}

void QHexEdit::updateCursor()
{
    if (_blink)
        _blink = false;
    else
        _blink = true;
    viewport()->update(_cursorRect);
}
