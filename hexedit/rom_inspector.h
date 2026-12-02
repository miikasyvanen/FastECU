#ifndef ROM_INSPECTOR_H
#define ROM_INSPECTOR_H
#include "rom_inspector_defs.h"
#include <QWidget>
#include <QFile>
#include <QFont>
#include <QMap>
#include <QPointer>
#include <memory>
#include <utility>
class QHexEdit;
class CalibrationMaps;
class QSplitter;
class QLabel;
class QComboBox;
class QTableView;
class QPushButton;
class QTimer;
class QLineEdit;
class QListView;
class QModelIndex;
class QStackedWidget;
class QTabWidget;
class QDialog;
class QAction;
class QPlainTextEdit;
class EcuDifferenceModel;
class AddressDifferenceModel;

// Linked editors use the main-window document as the authoritative owner.
// Standalone HEX widgets retain their own backing and history.
struct RomDocumentEntry {quint64 id; QString name,path; bool modified;};
struct RomDocumentState {
    quint64 id=0,revision=0,definitionRevision=0;
    QString path;QByteArray bytes,saved;bool modified=false,readOnlyLayout=false;
};
struct RomDocumentBridge {
    std::function<QVector<RomDocumentEntry>()> list;
    std::function<quint64(const QString &)> open;
    std::function<RomDocumentState(quint64)> state;
    std::function<rom_inspector::Definitions(quint64)> definition;
    std::function<bool(quint64,const QByteArray &)> edit;
    std::function<qint64(quint64,bool)> history;
    std::function<bool(quint64,bool)> save;
};
class RomInspector : public QWidget {
    Q_OBJECT
public:
    explicit RomInspector(QHexEdit *primary,QWidget *parent=nullptr);
    ~RomInspector() override;
    QPushButton *closeOriginalButton() const {return closeFirst;}
    void setDocuments(RomDocumentBridge bridge,quint64 initial);
    void refreshDocuments();
    void setLoader(rom_inspector::Loader loader);
    // Set on a new, empty standalone inspector before loading a file.
    void enableRawCopyMode() { rawCopyMode=true; }
    bool isRawCopyMode() const { return rawCopyMode; }
    void primaryLoaded(const QString &path);
    bool openPrimaryFile(const QString &path);
    void setCalibrationDirectory(const QString &directory) { calibrationDirectory=directory; }
    // Optional explicit profile file; the standard Documents profile is the default.
    void setTableSearchConfigPath(const QString &path) { tableSearchConfigPath=path; }
    void clearTableSearchSession();
    QHexEdit *view(int side) const { return views[side]; }
    int activeSide() const { return active; }
    QString path(int side) const { return paths[side]; }
    bool hasRom(int side) const;
    bool confirmClose(int side);
    bool saveRom(int side,bool saveAs);
    void fitPanels();
    bool openSecondFile(const QString &path);
    bool openComparison();
    void requestDifferenceExport();
    bool writeDifferenceReport(const QString &path, QString &error) const;
    bool comparing() const {return secondOpen;}
    bool synchronizesScroll() const {return secondOpen&&!tableNavigation;}
    void refreshStyle();
    void setTableFont(const QFont &font);
    void refreshTablePalette();
    void refreshEditability();
    void setReadOnlyPreference(bool value) {readOnlyPreference=value;refreshEditability();}
signals:
    void comparisonChanged(bool active);
    void editorStateChanged();
protected:
    bool eventFilter(QObject *object,QEvent *event) override;
private:
    using Definitions=rom_inspector::Definitions;
    using Match=rom_inspector::Match;
    QHexEdit *views[2];
    QWidget *panels[2],*romHeaders[2],*unopenedPickers;
    QWidget *rightPanel=nullptr,*comparisonPages=nullptr,*comparisonModes=nullptr;
    QLabel *romHeadings[2];
    QAction *tablePanelAction=nullptr;
    bool choosingComparison=false;
    QSplitter *split;
    QLabel *names[2],*fileNames[2],*summary,*mapInfo,*tableTitle,*mapDescription;
    QTableView *table=nullptr;
    CalibrationMaps *mapWidget;
    QComboBox *matches,*documentSelectors[2];
    RomDocumentBridge documents;
    quint64 documentIds[2]={0,0},definitionRevisions[2]={0,0},documentRevisions[2]={0,0};
    bool publishing=false,readOnlyPreference=false;
    bool rawCopyMode=false;
    bool layoutReadOnly[2]={false,false},identityInvalid[2]={false,false};
    QMap<quint64,qint64> documentCursors;
    bool selectDocument(int side,quint64 id,bool confirm=true);
    void detachDocument(int side);
    void updateDocumentSelectors();
    void updateRomHeaders();
    void updateComparisonControls();
    bool documentUndo(int side,bool redo);
    QPushButton *modeButtons[3],*applyButton;
    int mapMode=0,hitSide=0;
    bool keepMapAfterEdit=false, updatingTable=false, applyCompatible=false, applyAxes=false, tableDialogActive=false;
    QPushButton *openSecond,*closeFirst,*closeSecond,*compareButton,*previous,*next,*cancelScan;
    QLineEdit *offset;
    QTimer *scanTimer,*editTimer,*differenceTimer=nullptr;
    QStackedWidget *rightPages;
    QPushButton *tablePageButton,*differencesPageButton;
    QLabel *differenceStatus;
    QDialog *dataPanel=nullptr;
    // One last search per HEX Editor; the modeless dialog owns its complete state.
    QPointer<QDialog> candidateResults;
    quint64 searchImageRevisions[2]={0,0},candidateRevision=0;
    int candidateSide=-1;
    bool candidateUsesDefinitions=false;
    qint64 candidateLastAddress=-1;
    void invalidateTableSearch(int side);
    bool tableSearchCurrent() const;
    void gotoCandidateAddress(int side,qint64 address);
    QComboBox *dataEndian=nullptr;
    QLabel *dataValues=nullptr;
    QTabWidget *differenceTabs;
    QPlainTextEdit *romInformation;
    QLabel *navigationStatus;
    QListView *differenceList;
    QTableView *addressDifferenceList;
    EcuDifferenceModel *differenceModel;
    AddressDifferenceModel *addressDifferenceModel;
    bool tableNavigation=false;
    bool differencesDirty=true;
    bool exportPending=false;
    quint64 differenceRevision=0;
    void saveDifferenceReportDialog();
    struct TableChange {int map,peer,part;rom_inspector::Offset first,second;QString name,category,reason;bool changed;};
    std::vector<TableChange> tableChanges;
    std::vector<rom_inspector::DifferenceRange> rawChanges;
    int differenceMap=0,differencePart=-1,differencePeer=-1;
    QString differenceMismatch;
    rom_inspector::Offset differenceRelative=0,differenceRawPosition=0;
    friend class EcuDifferenceModel;
    friend class AddressDifferenceModel;
    std::unique_ptr<QFile> backing[2];
    QString calibrationDirectory,tableSearchConfigPath;
    qint64 lastSize[2]={0,0};
    bool invalidGeometry[2]={false,false};
    bool opened[2]={false,false};
    QString paths[2];
    Definitions defs[2];
    rom_inspector::AddressIndex indices[2];
    rom_inspector::Loader loader;
    std::vector<Match> hits;
    bool secondOpen=false, synchronizing=false, loading=false;
    int active=0, shownSide=-1, shownMap=-1, shownMode=-1;
    qint64 shownAddress=-1,lastHexAddresses[2]={-1,-1};
    // Direction 0 = count; +/-1 = next/previous different byte. No per-byte list.
    int scanDirection=0;
    qint64 scanPosition=0,scanCount=0,scanFirst=-1;
    void loadDefinitions(int side);
    bool imageEdited(int side);
    void hexAddressChanged(int side,qint64 address);
    void imageLoaded(int side,const QString &path);
    bool openFile(int side,const QString &path);
    void closePrimary();
    void refreshAfterEdit();
    void refreshComparison();
    bool chooseSecondFile();
    void refreshRomInformation();
    void updatePairState();
    void closeRom(int side);
    void resetSide(int side);
    QString initialDirectory(int side) const;
    void updateLabel(int side);
    void closeComparison();
    void selectAddress(int side,qint64 address,int preferredMap=-1);
    void showMap(int selection,bool refreshValues=false);
    void setMapMode(int mode);
    void updateModeButtons();
    void applyMap();
    void tableCellSelected(const QModelIndex &index);
    void editTableCell(const QModelIndex &index);
    void stepTableCells(bool increase,bool fine);
    bool tableClipboard(bool paste);
    void activateTableSide(int side);
    bool commitTableEdit(int side,QVector<QPair<qint64,QByteArray>> patches,const QString &label);
    void updateApplyAvailability();
    void refreshDataInspector();
    void showChecksum();
    void showStructure();
    void findTables();
    void exportSelectionXml();
    QString checksumText(int side,const QByteArray &bytes) const;
    void selectTableBytes(int side);
    bool editingTable() const;
    void clearTables();
    void startScan(int direction);
    void scanStep();
    void stopScan(const QString &message=QString());
    bool logicalWrx02() const;
    void configureComparisonPeers();
    void updateTableComparison(int side,int map);
    void setTableNavigation(bool enabled);
    qint64 comparisonSize(int side) const;
    QByteArray comparisonRead(int side,qint64 offset,qint64 length) const;
    qint64 comparisonOffset(int side,qint64 fileOffset) const;
    qint64 comparisonFileOffset(int side,qint64 offset) const;
    void gotoComparisonOffset(qint64 address);
    void gotoOffset(qint64 address);
    void syncScroll(int side,int value);
    void invalidateDifferences();
    void startDifferenceScan();
    void differenceStep();
    void cancelDifferenceScan(const QString &message);
    void selectDifferencePage(bool differences);
    void jumpToDifference(int row);
    void jumpToAddressDifference(int row);
    void selectMapPair(int ownMap,int peerMap,qint64 original,qint64 compared);
};
#endif
