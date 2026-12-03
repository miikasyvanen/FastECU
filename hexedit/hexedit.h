#ifndef HEXEDIT_H
#define HEXEDIT_H

#include <QFileDialog>
#include <QMessageBox>
#include <QApplication>
#include <QStatusBar>
#include <QLabel>
#include <QAction>
#include <QMenuBar>
#include <QToolBar>
#include <QColorDialog>
#include <QFontDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QVBoxLayout>

#include "./qhexedit/qhexedit.h"
#include "optionsdialog.h"
#include "qmainwindow.h"
#include "searchdialog.h"
#include <memory>
#include <QFile>
#include "rom_inspector.h"

QT_BEGIN_NAMESPACE
class QAction;
class QMenu;
class QUndoStack;
class QLabel;
class QDragEnterEvent;
class QDropEvent;
QT_END_NAMESPACE

class HexEdit : public QMainWindow
{
    Q_OBJECT

public:
    HexEdit(const QByteArray &data, const QString &fileName, QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event);
    void dragEnterEvent(QDragEnterEvent *event);
    void dropEvent(QDropEvent *event);
    void changeEvent(QEvent *event) override;

private slots:
    void about();
    void open();
    void optionsAccepted();
    void findNext();
    bool save();
    bool saveAs();
    void saveSelectionToReadableFile();
    void saveToReadableFile();
    void setAddress(qint64 address);
    void setOverwriteMode(bool mode);
    void setSize(qint64 size);
    void showOptionsDialog();
    void showSearchDialog();

public:
    void loadFile(const QString &fileName);
    bool openComparison();
    void setDocuments(RomDocumentBridge bridge,quint64 initial);
    void refreshDocuments();
    void setDefinitionLoader(rom_inspector::Loader loader);
    void setCalibrationDirectory(const QString &directory);
    void setTableSearchConfigPath(const QString &path) { inspector->setTableSearchConfigPath(path); }
    void enableRawCopyMode();
    bool confirmRawClose();
    void refreshTablePalette();
    void saveWindowGeometry();

private:
    void init();
    void createActions();
    void createMenus();
    void createStatusBar();
    void createToolBars();
    void restoreWindowGeometry();
    void readSettings();
    void applyPreferences(const HexEditorPreferences &settings);
    void refreshColors();
    void updateEditorState();
    QHexEdit *activeView() const;
    QString strippedName(const QString &fullFileName);

    QString calibrationDirectory;
    HexEditorPreferences preferences;
    bool preferencesApplied = false;

    QMenu *fileMenu;
    QMenu *editMenu;
    QMenu *helpMenu;

    QToolBar *fileToolBar;
    QToolBar *editToolBar;

    QAction *openAct;
    QAction *saveAct;
    QAction *saveAsAct;
    QAction *saveReadable;
    QAction *saveDifferencesAct;
    QAction *closeAct;
    QAction *exitAct;

    QAction *undoAct;
    QAction *redoAct;
    QAction *saveSelectionReadable;

    QAction *aboutAct;
    QAction *aboutQtAct;
    QAction *optionsAct;
    QAction *findAct;
    QAction *findNextAct;

    QHexEdit *hexEdit;
    RomInspector *inspector = nullptr;

    OptionsDialog *optionsDialog;
    SearchDialog *searchDialog;
    QLabel *lbAddress, *lbAddressName;
    QLabel *lbOverwriteMode, *lbOverwriteModeName;
    QLabel *lbSize, *lbSizeName;
};

#endif
