#include "hexedit.h"
#include "window_fit.h"
#include <QEvent>
#include <QSaveFile>
#include <QFileInfo>
#include <QSettings>
#include <QDebug>
#include <QCloseEvent>
#include <QMimeData>
#include <QUrl>
#include <QDir>
#include <QSignalBlocker>
#include <QScrollBar>
#include <QPushButton>
#include <utility>

/*****************************************************************************/
/* Public methods */
/*****************************************************************************/
HexEdit::HexEdit(const QByteArray &data, const QString &fileName, QWidget *parent)
    : QMainWindow(parent, Qt::Window)
{
    setAcceptDrops(true);
    init();
    hexEdit->setData(data);
    inspector->primaryLoaded(fileName);
    updateEditorState();
    restoreWindowGeometry();
    WindowFit::attach(this);
    show();
}

/*****************************************************************************/
/* Protected methods */
/*****************************************************************************/
void HexEdit::closeEvent(QCloseEvent *event)
{
    // Check both before closing either. A cancelled Save As keeps the editor open.
    if (!inspector->confirmClose(0) || !inspector->confirmClose(1)) {
        event->ignore();
        return;
    }
    inspector->clearTableSearchSession();
    saveWindowGeometry();
    event->accept();
}


void HexEdit::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->accept();
}


void HexEdit::dropEvent(QDropEvent *event)
{
    if (event->mimeData()->hasUrls())
    {
        QList<QUrl> urls = event->mimeData()->urls();
        QString filePath = urls.at(0).toLocalFile();
        loadFile(filePath);
        event->accept();
    }
}

/*****************************************************************************/
/* Private Slots */
/*****************************************************************************/
void HexEdit::about()
{
   QMessageBox::about(this, tr("About QHexEdit"),
            tr("The QHexEdit example is a short Demo of the QHexEdit Widget."));
}



void HexEdit::enableRawCopyMode()
{
    inspector->enableRawCopyMode();
    openAct->setText(tr("Open Raw Binary..."));
    saveAct->setText(tr("Save Raw Copy..."));
    saveAsAct->setText(tr("Save Raw Copy As..."));
    updateEditorState();
}

bool HexEdit::confirmRawClose()
{
    return !inspector->isRawCopyMode() || (inspector->confirmClose(0) && inspector->confirmClose(1));
}

void HexEdit::open()
{
    const QString path = inspector->path(0);
    const QString directory = path.isEmpty() ? calibrationDirectory : QFileInfo(path).absolutePath();
    QString fileName = QFileDialog::getOpenFileName(this, inspector->isRawCopyMode()?tr("Open Raw Binary"):tr("Open Original ROM"), directory,
                                                  inspector->isRawCopyMode()?tr("All files (*)"):tr("ROM files (*.bin *.hex);;All files (*)"));
    if (!fileName.isEmpty()) loadFile(fileName);
}

void HexEdit::optionsAccepted()
{
    // Preferences are shared by every HEX Editor window.
    for (QWidget *widget : QApplication::allWidgets())
        if (auto *editor = qobject_cast<HexEdit *>(widget)) editor->readSettings();
}

void HexEdit::findNext()
{
    searchDialog->setEditor(activeView());
    searchDialog->findNext();
}

bool HexEdit::save()
{
    return inspector->saveRom(inspector->activeSide(), false);
}

bool HexEdit::saveAs()
{
    return inspector->saveRom(inspector->activeSide(), true);
}

void HexEdit::saveSelectionToReadableFile()
{
    QString fileName = QFileDialog::getSaveFileName(this, tr("Save To Readable File"));
    if (!fileName.isEmpty())
    {
        if (inspector->isRawCopyMode() && (QFileInfo::exists(fileName) || QFileInfo(fileName).isSymLink())) {
            QMessageBox::warning(this, tr("Raw Binary Editor"), tr("Choose a new output file."));return;
        }
        QFile file(fileName);
        if (!file.open(QFile::WriteOnly | QFile::Text)) {
            QMessageBox::warning(this, tr("QHexEdit"),
                                 tr("Cannot write file %1:\n%2.")
                                 .arg(fileName)
                                 .arg(file.errorString()));
            return;
        }

        QApplication::setOverrideCursor(Qt::WaitCursor);
        file.write(activeView()->selectionToReadableString().toLatin1());
        QApplication::restoreOverrideCursor();

        statusBar()->showMessage(tr("File saved"), 2000);
    }
}

void HexEdit::saveToReadableFile()
{
    QString fileName = QFileDialog::getSaveFileName(this, tr("Save To Readable File"));
    if (!fileName.isEmpty())
    {
        if (inspector->isRawCopyMode() && (QFileInfo::exists(fileName) || QFileInfo(fileName).isSymLink())) {
            QMessageBox::warning(this, tr("Raw Binary Editor"), tr("Choose a new output file."));return;
        }
        QFile file(fileName);
        if (!file.open(QFile::WriteOnly | QFile::Text)) {
            QMessageBox::warning(this, tr("QHexEdit"),
                                 tr("Cannot write file %1:\n%2.")
                                 .arg(fileName)
                                 .arg(file.errorString()));
            return;
        }

        QApplication::setOverrideCursor(Qt::WaitCursor);
        file.write(activeView()->toReadableString().toLatin1());
        QApplication::restoreOverrideCursor();

        statusBar()->showMessage(tr("File saved"), 2000);
    }
}

void HexEdit::setAddress(qint64 address)
{
    lbAddress->setText(QString("%1").arg(address, 1, 16));
}

void HexEdit::setOverwriteMode(bool mode)
{
    QSettings settings;
    settings.setValue("OverwriteMode", mode);
    if (mode)
        lbOverwriteMode->setText(tr("Overwrite"));
    else
        lbOverwriteMode->setText(tr("Insert"));
}

void HexEdit::setSize(qint64 size)
{
    lbSize->setText(QString("%1").arg(size));
}

void HexEdit::showOptionsDialog()
{
    optionsDialog->show();
}

void HexEdit::showSearchDialog()
{
    searchDialog->setEditor(activeView());
    searchDialog->show();
}

/*****************************************************************************/
/* Private Methods */
/*****************************************************************************/
void HexEdit::init()
{
    setAttribute(Qt::WA_DeleteOnClose);
    optionsDialog = new OptionsDialog(this);
    connect(optionsDialog, &QDialog::accepted, this, &HexEdit::optionsAccepted);
    connect(optionsDialog, &OptionsDialog::previewChanged, this, [this] {
        applyPreferences(optionsDialog->preferences());
    });
    connect(optionsDialog, &QDialog::rejected, this, &HexEdit::readSettings);

    hexEdit = new QHexEdit;
    inspector = new RomInspector(hexEdit, this);
    setCentralWidget(WindowFit::scrollable(inspector));
    connect(inspector, &RomInspector::editorStateChanged, this, &HexEdit::updateEditorState);

    for (int side=0;side<2;++side) {
        auto *view=inspector->view(side);
        connect(view,&QHexEdit::overwriteModeChanged,this,[this,view](bool mode){if(view==activeView())setOverwriteMode(mode);});
        connect(view,&QHexEdit::currentAddressChanged,this,[this,view](qint64 address){if(view==activeView())setAddress(address);});
        connect(view,&QHexEdit::currentSizeChanged,this,[this,view](qint64 size){if(view==activeView())setSize(size);});
    }
    searchDialog = new SearchDialog(hexEdit, this);

    createActions();
    createMenus();
    createToolBars();
    createStatusBar();

    readSettings();

    // Show only after the initial data and file name are ready.
}

void HexEdit::createActions()
{
    openAct = new QAction(QIcon(":/images/open.png"), tr("&Open Original ROM..."), this);
    openAct->setShortcuts(QKeySequence::Open);
    openAct->setStatusTip(tr("Open an existing file"));
    connect(openAct, SIGNAL(triggered()), this, SLOT(open()));

    saveAct = new QAction(QIcon(":/images/save.png"), tr("&Save"), this);
    saveAct->setShortcuts(QKeySequence::Save);
    saveAct->setStatusTip(tr("Save the document to disk"));
    connect(saveAct, SIGNAL(triggered()), this, SLOT(save()));

    saveAsAct = new QAction(tr("Save &As..."), this);
    saveAsAct->setShortcuts(QKeySequence::SaveAs);
    saveAsAct->setStatusTip(tr("Save the document under a new name"));
    connect(saveAsAct, SIGNAL(triggered()), this, SLOT(saveAs()));

    saveReadable = new QAction(tr("Save &Readable..."), this);
    saveReadable->setStatusTip(tr("Save document in readable form"));
    connect(saveReadable, SIGNAL(triggered()), this, SLOT(saveToReadableFile()));

    saveDifferencesAct = new QAction(tr("Save ECU Differences to TXT..."), this);
    saveDifferencesAct->setObjectName("saveEcuDifferences");
    saveDifferencesAct->setEnabled(false);
    connect(saveDifferencesAct, &QAction::triggered, inspector, &RomInspector::requestDifferenceExport);
    connect(inspector, &RomInspector::comparisonChanged, saveDifferencesAct, &QAction::setEnabled);

    exitAct = new QAction(tr("E&xit"), this);
    exitAct->setShortcuts(QKeySequence::Quit);
    exitAct->setStatusTip(tr("Close the HEX Editor"));
    connect(exitAct, SIGNAL(triggered()), this, SLOT(close()));

    undoAct = new QAction(QIcon(":/images/undo.png"), tr("&Undo"), this);
    undoAct->setShortcuts(QKeySequence::Undo);
    connect(undoAct, &QAction::triggered, this, [this]{if(!activeView()->isReadOnly())activeView()->undo();});

    redoAct = new QAction(QIcon(":/images/redo.png"), tr("&Redo"), this);
    redoAct->setShortcuts(QKeySequence::Redo);
    connect(redoAct, &QAction::triggered, this, [this]{if(!activeView()->isReadOnly())activeView()->redo();});

    saveSelectionReadable = new QAction(tr("&Save Selection Readable..."), this);
    saveSelectionReadable->setStatusTip(tr("Save selection in readable form"));
    connect(saveSelectionReadable, SIGNAL(triggered()), this, SLOT(saveSelectionToReadableFile()));

    aboutAct = new QAction(tr("&About"), this);
    aboutAct->setStatusTip(tr("Show the application's About box"));
    connect(aboutAct, SIGNAL(triggered()), this, SLOT(about()));

    aboutQtAct = new QAction(tr("About &Qt"), this);
    aboutQtAct->setStatusTip(tr("Show the Qt library's About box"));
    connect(aboutQtAct, SIGNAL(triggered()), qApp, SLOT(aboutQt()));

    findAct = new QAction(QIcon(":/images/find.png"), tr("&Find/Replace"), this);
    findAct->setShortcuts(QKeySequence::Find);
    findAct->setStatusTip(tr("Show the Dialog for finding and replacing"));
    connect(findAct, SIGNAL(triggered()), this, SLOT(showSearchDialog()));

    findNextAct = new QAction(tr("Find &next"), this);
    findNextAct->setShortcuts(QKeySequence::FindNext);
    findNextAct->setStatusTip(tr("Find next occurrence of the searched pattern"));
    connect(findNextAct, SIGNAL(triggered()), this, SLOT(findNext()));

    optionsAct = new QAction(tr("&Options"), this);
    optionsAct->setStatusTip(tr("Show the Dialog to select applications options"));
    connect(optionsAct, SIGNAL(triggered()), this, SLOT(showOptionsDialog()));
}

void HexEdit::createMenus()
{
    fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(openAct);
    fileMenu->addAction(saveAct);
    fileMenu->addAction(saveAsAct);
    fileMenu->addAction(saveReadable);
    fileMenu->addAction(saveDifferencesAct);
    fileMenu->addSeparator();
    fileMenu->addAction(exitAct);

    editMenu = menuBar()->addMenu(tr("&Edit"));
    editMenu->addAction(undoAct);
    editMenu->addAction(redoAct);
    editMenu->addAction(saveSelectionReadable);
    editMenu->addSeparator();
    editMenu->addAction(findAct);
    editMenu->addAction(findNextAct);
    editMenu->addSeparator();
    editMenu->addAction(optionsAct);

    helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(aboutAct);
    helpMenu->addAction(aboutQtAct);
}

void HexEdit::createStatusBar()
{
    // Address Label
    lbAddressName = new QLabel();
    lbAddressName->setText(tr("Address:"));
    statusBar()->addPermanentWidget(lbAddressName);
    lbAddress = new QLabel();
    lbAddress->setFrameShape(QFrame::Panel);
    lbAddress->setFrameShadow(QFrame::Sunken);
    lbAddress->setMinimumWidth(70);
    statusBar()->addPermanentWidget(lbAddress);

    // Size Label
    lbSizeName = new QLabel();
    lbSizeName->setText(tr("Size:"));
    statusBar()->addPermanentWidget(lbSizeName);
    lbSize = new QLabel();
    lbSize->setFrameShape(QFrame::Panel);
    lbSize->setFrameShadow(QFrame::Sunken);
    lbSize->setMinimumWidth(70);
    statusBar()->addPermanentWidget(lbSize);

    // Overwrite Mode Label
    lbOverwriteModeName = new QLabel();
    lbOverwriteModeName->setText(tr("Mode:"));
    statusBar()->addPermanentWidget(lbOverwriteModeName);
    lbOverwriteMode = new QLabel();
    lbOverwriteMode->setFrameShape(QFrame::Panel);
    lbOverwriteMode->setFrameShadow(QFrame::Sunken);
    lbOverwriteMode->setMinimumWidth(70);
    statusBar()->addPermanentWidget(lbOverwriteMode);
    lbOverwriteMode->setText(tr("Overwrite"));

    statusBar()->showMessage(tr("Ready"), 2000);
}

void HexEdit::createToolBars()
{
    fileToolBar = addToolBar(tr("File"));
    fileToolBar->addAction(openAct);
    fileToolBar->addAction(saveAct);
    fileToolBar->addWidget(inspector->closeOriginalButton());
    inspector->closeOriginalButton()->show();
    editToolBar = addToolBar(tr("Edit"));
    editToolBar->addAction(undoAct);
    editToolBar->addAction(redoAct);
    editToolBar->addAction(findAct);
}

void HexEdit::loadFile(const QString &fileName)
{
    if (inspector->openPrimaryFile(fileName)) statusBar()->showMessage(tr("File loaded"), 2000);
}

bool HexEdit::openComparison()
{
    return inspector->openComparison();
}

void HexEdit::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (inspector && (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange))
        refreshColors();
}

void HexEdit::refreshColors()
{
    const QPalette colors = QApplication::palette();
    for (int side=0; side<2; ++side) {
        auto *view = inspector->view(side);
        view->setHighlightingColor(preferences.color("HighlightingColor",colors));
        view->setAddressAreaColor(preferences.color("AddressAreaColor",colors));
        view->setSelectionColor(preferences.color("SelectionColor",colors));
        view->setAddressFontColor(preferences.color("AddressFontColor",colors));
        view->setAsciiAreaColor(preferences.color("AsciiAreaColor",colors));
        view->setAsciiFontColor(preferences.color("AsciiFontColor",colors));
        view->setBarAreaColor(preferences.color("BarAreaColor",colors));
        view->setBarFontColor(preferences.color("BarFontColor",colors));
        view->setHexFontColor(preferences.color("HexFontColor",colors));
        view->viewport()->update();
    }
}

void HexEdit::refreshTablePalette()
{
    inspector->refreshTablePalette();
}

void HexEdit::readSettings()
{
    applyPreferences(HexEditorPreferences::load());
}

void HexEdit::applyPreferences(const HexEditorPreferences &settings)
{
    const bool initial = !preferencesApplied;
    const bool geometryChanged = initial || preferences.addressArea != settings.addressArea ||
        preferences.asciiArea != settings.asciiArea || preferences.barArea != settings.barArea ||
        preferences.font != settings.font || preferences.addressWidth != settings.addressWidth ||
        preferences.bytesPerLine != settings.bytesPerLine;
    const bool tableFontChanged = initial || preferences.tableFont != settings.tableFont;
    preferences = settings;
    preferencesApplied = true;
    auto *first = inspector->view(0);
    auto *second = inspector->view(1);
    const qint64 topByte[2] = {
        qint64(first->verticalScrollBar()->value()) * first->bytesPerLine(),
        qint64(second->verticalScrollBar()->value()) * second->bytesPerLine()
    };
    // Geometry changes are not edits. Block cursor/mode signals while applying
    // both panels so a temporary preview cannot write settings or change maps.
    {
        const QSignalBlocker blockFirst(first), blockSecond(second);
        for (int side = 0; side < 2; ++side) {
            auto *view = inspector->view(side);
            if (geometryChanged) {
                view->setAddressArea(settings.addressArea);
                view->setAsciiArea(settings.asciiArea);
                view->setBarArea(settings.barArea);
                view->setFont(settings.font);
                view->setAddressWidth(settings.addressWidth);
                view->setDynamicBytesPerLine(false);
                view->setBytesPerLine(settings.bytesPerLine);
            }
            if (view->highlighting() != settings.highlighting) view->setHighlighting(settings.highlighting);
            if (view->overwriteMode() != settings.overwriteMode) view->setOverwriteMode(settings.overwriteMode);
            // Read-only state also depends on the selected document layout.
            if (view->hexCaps() != settings.hexCaps) view->setHexCaps(settings.hexCaps);
        }
        refreshColors();
        if (tableFontChanged) inspector->setTableFont(settings.tableFont);
        if (geometryChanged) {
            inspector->refreshStyle();
            // Restore the first visible byte, not the old row number, when columns change.
            for (int side = 0; side < 2; ++side) {
                auto *scroll = inspector->view(side)->verticalScrollBar();
                const int source = inspector->synchronizesScroll() ? inspector->activeSide() : side;
                scroll->setValue(int(qMin<qint64>(scroll->maximum(), topByte[source] / inspector->view(side)->bytesPerLine())));
            }
        }
    }
    inspector->setReadOnlyPreference(settings.readOnly);
    updateEditorState();
}

QString HexEdit::strippedName(const QString &fullFileName)
{
    return QFileInfo(fullFileName).fileName();
}

void HexEdit::restoreWindowGeometry()
{
    QSettings settings;
    // QWidget geometry includes screen, position, normal size and maximized
    // state. Old releases stored only pos/size; retain a one-time fallback.
    if (!restoreGeometry(settings.value("HexEditor/geometry").toByteArray())) {
        move(settings.value("pos", QPoint(200, 200)).toPoint());
        resize(settings.value("size", QSize(1200, 650)).toSize());
    }
}

void HexEdit::saveWindowGeometry()
{
    QSettings settings;
    settings.setValue("HexEditor/geometry", saveGeometry());
    settings.sync();
    if (settings.status() != QSettings::NoError)
        qWarning() << "Failed to save HEX Editor geometry:" << settings.status();
}

void HexEdit::setDocuments(RomDocumentBridge bridge,quint64 initial){inspector->setDocuments(std::move(bridge),initial);}
void HexEdit::refreshDocuments(){inspector->refreshDocuments();}
void HexEdit::setDefinitionLoader(rom_inspector::Loader loader)
{
    inspector->setLoader(std::move(loader));
}



QHexEdit *HexEdit::activeView() const
{
    return inspector->view(inspector->activeSide());
}

void HexEdit::updateEditorState()
{
    const int side=inspector->activeSide();
    const auto path=inspector->path(side);
    auto *view=activeView();
    const bool has=inspector->hasRom(side);
    const bool modified=inspector->view(0)->isModified()||inspector->view(1)->isModified();
    setWindowFilePath(path);
    if(inspector->isRawCopyMode())
        setWindowTitle(tr("%1[*] - Raw Binary Editor (offline copy)").arg(path.isEmpty()?tr("Untitled"):strippedName(path)));
    else
        setWindowTitle(tr("%1: %2[*] - HEX Editor").arg(inspector->comparing()?(side==0?tr("Original ROM"):tr("Compared ROM")):tr("ROM")).arg(path.isEmpty()?tr("Untitled"):strippedName(path)));
    setWindowModified(modified);
    setAddress(view->cursorPosition()/2);
    setSize(view->dataSize());
    lbOverwriteMode->setText(view->overwriteMode()?tr("Overwrite"):tr("Insert"));
    searchDialog->setEditor(view);
    if(!has)searchDialog->hide();
    for(QAction *action:{saveAct,saveAsAct,findAct,findNextAct,saveReadable,saveSelectionReadable})action->setEnabled(has);
    for(QAction *action:{undoAct,redoAct})action->setEnabled(has&&!view->isReadOnly());
    optionsAct->setEnabled(true);
}

void HexEdit::setCalibrationDirectory(const QString &directory)
{
    calibrationDirectory=directory;
    inspector->setCalibrationDirectory(directory);
}
