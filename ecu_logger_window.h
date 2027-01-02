#ifndef ECU_LOGGER_WINDOW_H
#define ECU_LOGGER_WINDOW_H

#include "ecu_logger_definitions.h"
#include "ecu_logger_subuds.h"
#include "ecu_logger_session.h"
#include "ecu_logger_scheme.h"
#include "ecu_logger_debuglog.h"
#include "ecu_dtc.h"
#include <QDialog>
#include <QElapsedTimer>
#include <QDateTime>
#include <QHash>
#include <QFile>
#include <QTextStream>
#include <QTimer>
#include <QVector>
#include <functional>

class QAction;
class QMenu;
class LoggerGraph;
class SerialPortActions;
class QComboBox;
class QCheckBox;
class QSettings;
class QTableWidget;
class QGridLayout;
class QLineEdit;
class QLabel;
class QPushButton;
class QTimer;
class QTabWidget;
class QPlainTextEdit;
class QCloseEvent;

// One diagnostic owner. MainWindow is responsible for preventing
// any other transport operation while this dialog owns/is acquiring it.
class EcuLoggerWindow : public QDialog {
    Q_OBJECT
public:
    explicit EcuLoggerWindow(SerialPortActions *serial, QWidget *parent=nullptr);
    void setSource(const QString &xml,const QString &transport,const QString &preferred,
                   const QString &port,const QString &datalogDirectory,const QString &profileFile,
                   const QStringList &subudsFiles=QStringList(),int subudsInterval=10,
                   const QStringList &additionalFiles=QStringList());
    QString transportForVehicle(const QString &vehicleId,const QString &configured);
    void bindAdapters(QComboBox *ports,QPushButton *refresh);
    void setLogTablesFile(const QString &path) { logTablesFile_=path; }
    void setAcquireGuard(std::function<QString()> guard) { acquireGuard_=guard; }
    // The central Settings dialog opened on the Logger page (installed by the
    // main window); the Logger window itself no longer owns an options dialog.
    void setSettingsOpener(std::function<void()> opener) { settingsOpener_=std::move(opener); }
    // Re-read the stored preferences (written by Settings or the quick
    // switches) and apply them to this window at the safe moment.
    void applyStoredPreferences();
    bool ownsTransport() const { return owned_||busy_; }
    bool connected() const { return connected_; }
    bool polling() const { return polling_; }
    bool recording() const { return csv_.isOpen(); }
    QString ecuId() const { return ecuId_; }
protected:
    void closeEvent(QCloseEvent *event) override;
    void reject() override;
signals:
    void stateChanged();
    void LOG_I(QString message,bool timestamp,bool linefeed);
    void LOG_W(QString message,bool timestamp,bool linefeed);
private:
    struct Sample { bool valid=false,seen=false;double value=0,minimum=0,maximum=0; QLabel *current=nullptr,*minLabel=nullptr,*maxLabel=nullptr; };
    enum class Reply { Waiting, Positive, Negative, Fault };
    SerialPortActions *serial_;
    std::function<QString()> acquireGuard_;
    std::function<void()> settingsOpener_;
    QString xml_, transport_, port_, datalogDirectory_, profileFile_, statusText_, ecuId_, calId_;
    QString logTablesFile_,cvn_,vin_,lastCanReason_;
    QTabWidget *tabs_;
    QPlainTextEdit *console_,*diagnosticText_;
    bool installPlan(const ecu_logger::SubudsPlan &plan,QString &error);
    QElapsedTimer lastCanWarning_;
    int suppressedWarnings_=0;
    bool timedOut_=false;
    void logEvent(const QString &message);
    void logStart();
    void logCanProblem(const QString &reason,const ecu_logger::Bytes &payload);
    bool readVehicleInfo(QString &error);
    QStringList sources_,standardFiles_;
    QVector<QDateTime> modified_;
    unsigned revision_=0;
    int subudsInterval_=10;
    ecu_logger::SubudsPages pages_;
    QVector<ecu_logger::Definition> definitions_;
    // Review S05: the definition XML hash is fixed when a file is loaded,
    // never re-read from disk later - the log must describe the exact
    // content the loaded definitions were built from.
    QHash<QString,QString> sourceShas_;
    QStringList unsupported_;
    QVector<Sample> samples_;
    QVector<bool> available_;
    QVector<int> selected_, units_, cycle_;
    ecu_logger::Bytes rx_;
    QVector<int> wire_;
    QVector<ecu_logger::Bytes> replies_;
    // Exact raw bytes convertValue() consumed per row, captured only while the
    // debug log is open, for the independent RAW -> CSV verification trail.
    QVector<ecu_logger::Bytes> verifyRaw_;
    int csvRows_=0;
    void planInputs();
    void filterCalculated();
    void calculateRows();
    QString outputPath_;
    QString recordingPath(const QString &path);
    bool publishRecording();
    void saveConsole(const QString &path);
    bool closing_=false;
    void finishClose(bool released);
    void restoreLoggerSize();
    int cursor_=0;
    bool awaiting_=false,pending_=false,skipCsvCycle_=false,stopRequested_=false;
    int requestSid_=0,expected_=0,expectedPid_=-1,expectedDidLow_=-1;
    std::uint32_t requestRx_=0;
    QElapsedTimer requestClock_;
    bool owned_=false,busy_=false,connected_=false,polling_=false,fault_=false,rebuilding_=false,selectionEdited_=false;
    QComboBox *protocol_,*sort_,*adapter_;
    QPushButton *refreshAdapter_;
    QLabel *metrics_;
    QElapsedTimer statsClock_,cycleClock_;
    qint64 txNs_=0,rxNs_=0,waitNs_=0,decodeNs_=0,uiNs_=0,waitStartNs_=0;
    int slowCycles_=0;
    void finishCycleTiming(qint64 csvNs);
    void showStoppedRate();
    void traceVin(const ecu_logger::Bytes &request,const ecu_logger::Bytes &response,const QString &error);
    void beginConsoleSession();
    // Build/definition banner (XML, session identity, Git revision, version,
    // XML SHA-256). Emitted when the debug log opens and re-emitted after
    // every rotation so each rotated file stays self-describing.
    void logBuildBanner();
    void beginConsoleRecording();
    QString consoleHeader_;
    int windowOffset_=0,sessionOffset_=0,recordOffset_=0;
    QString snapshotConsole_;
    qint64 sessionCycle_=0;
    // Ring-log failure reporting latches (review R13): the RAW trace stays
    // independent, but the user must learn when ring data is incomplete.
    bool ringFailedReported_=false;
    std::size_t ringDroppedReported_=0;
    // Review S02: the detailed verification record for a recording whose RAW
    // capture started mid-session is emitted with the first CSV row written
    // after the trace opened - with that cycle's RAW data, never a stale or
    // empty snapshot.
    bool pendingVerify_=false;
    // Review S05: the rotation banner is never re-emitted from inside its own
    // emission, so a banner write that triggers another rotation cannot
    // recurse.
    bool bannerBuilding_=false;
    QFile trace_;
    QVector<int> traceOrder_;
    void traceRow(const QString &time);
    int cycles_=0,errors_=0,reqs_=0,groupCount_=1,lastNrc_=0;
    qint64 statsCycleNs_=0;
    bool recovered_=false,absoluteTime_=false;
    unsigned connectionEpoch_=0;
    int ssmInitLength_[2]={0,0};
    bool diagnosticsOnly_=false;
    bool noApplicableSelection_=false;
    bool temporarilyExcluded_=false;
    bool tcuOffline_=false;
    QVector<int> beforeConnect_;
    int requestedModules_=0;
    QComboBox *diagModule_=nullptr,*diagFilter_=nullptr;
    QLineEdit *diagSearch_=nullptr;
    QTableWidget *diagTable_=nullptr;
    QPlainTextEdit *diagDetails_=nullptr,*learningText_=nullptr;
    QAction *diagConnect_=nullptr;
    QPushButton *diagRead_=nullptr,*diagClear_=nullptr,*diagInfo_=nullptr;
    QVector<ecu_dtc::Record> dtcs_[2];
    QString diagSummary_[2],infoSummary_[2];
    bool infoStale_[2]={true,true};
    bool stale_[2]={true,true};
    void buildDiagnostics();
    void updateDiagnostics();
    void renderDiagnostics();
    bool readDiagnostics(QString &error);
    int diagnostic_=0,flkcRows_=0,flkcCols_=0,flkcIndex_=-1;
    uint32_t flkcBase_=0;
    bool singleSsm_=false;
    void updateStats(bool cycle);
    bool recoverSession(QString &error);
    bool runDiagnostic(QString &error);
    void queueDiagnostic(int operation);
    QAction *learn_,*readCodes_,*clearCodes_;
    QString csvName() const;
    QString csvTime() const;
    QPushButton *selectAll_,*unselectAll_,*saveSession_;
    QCheckBox *autoRecord_,*ecuTarget_,*tcuTarget_;
    QComboBox *transportSelector_;
    QString vehicleId_;
    QStringList subudsFiles_,additionalFiles_;
    QString preferred_,tcuId_,reconnectTcuId_;
    int loadedTargets_=0;
    QSettings *preferences_=nullptr;
    QAction *connectAction_,*disconnectAction_,*autoConnect_,*autoWrite_,*exitAction_,*openAction_,*saveAction_,*batchPollingAction_,*debugLogAction_;
    QMenu *recent_;
    // Batch Polling: combine several SSM addresses into one A8 request. The
    // persisted option key is "batchPolling"; a legacy "fastPoll" value from
    // earlier builds is honoured as a fallback (see app_settings::batchPolling).
    bool batchPolling_=true;
    QAction *streamAction_=nullptr;
    bool streamRequested_=false,streamActive_=false,streamEligible_=false;
    bool canStream() const;
    bool stopStream();
    ecu_logger::DebugLog debugLog_;
    bool debugLogEnabled_=false;
    int debugCycles_=0;
    QElapsedTimer debugStatsClock_;
    void debugLog(const QString &category,const QString &message);
    void openDebugLog();
    // SHA-256 of the active definition's XML file, pinning exactly which
    // conversion table produced a recording (empty when unavailable).
    QString definitionXmlSha() const;
    void closeDebugLog();
    ecu_logger::LoggerScheme scheme_;
    bool schemeGraphPending_=false;
    int gaugeColumns_=3,gaugeSize_=24;
    bool showExtrema_=true;
    void createMenus();
    void updateMenus();
    void restoreOptions();
    void refreshRecent(const QString &path=QString());
    void chooseScheme(bool save);
    void openScheme(const QString &path);
    void saveScheme(const QString &path);
    void recoverPartialLogs();
    QString partialRecoveryName(const QString &path) const;
    bool partialScanDone_=false;
    QAction *partialAction_;
    bool reviewScheme(ecu_logger::LoggerScheme &candidate);
    void schemeError(const QString &error);
    void schemeSuccess(const QString &path,const QString &message);
    LoggerSession session_;
    QString snapshotPath_;
    QString group() const;
    void saveSelection();
    void selectVisible(bool checked);
    void sortParameters();
    void saveSession();
    void saveSessionChunk();
    void updateSessionControls();
    void beginSessionCycle(const QStringList &names);
    void captureSession(const QString &csvStamp);
    void startAutoRecording();
    void showEvent(QShowEvent *event) override;
    QTableWidget *parameters_;
    QLineEdit *filter_;
    QGridLayout *gauges_;
    class FooterMessage;
    FooterMessage *status_,*recordingLabel_;
    QLabel *identityLabel_;
    QPushButton *start_,*stop_,*record_,*reset_;
    QTimer *pollTimer_;
    LoggerGraph *graph_;
    QElapsedTimer graphClock_;
    void startGraph();
    void appendGraph();
    QFile csv_;
    QTextStream csvStream_;
    QElapsedTimer csvClock_;
    const ecu_logger::Definition *definition() const;
    bool connectEcu();
    bool openAndInitialize(QString &error);
    void scheduleReconnect();
    void attemptReconnect();
    int autoReconnectAttempts_=0;
    int autoReconnectMax_=3;
    int reconnectBackoffMs_=1000;
    // Cancellable member timer for the backoff (a detached singleShot could
    // fire after a cancel or consume a newly scheduled attempt). Rescheduling
    // restarts it; close, reject and disconnect stop it.
    QTimer reconnectTimer_;
    // True while a reconnect attempt is scheduled or running. Cleared on
    // close, reject and disconnect - before any ownership check - so a stale
    // timer can never reopen the adapter after the logger stopped owning the
    // session, even when a failed attempt already released ownership.
    bool reconnectPending_=false;
    // The attempt counter only resets after the link proved stable (several
    // fully successful poll cycles), so a connection that initializes but keeps
    // dropping cannot reconnect forever.
    bool reconnectStabilizing_=false;
    int reconnectStableCycles_=0;
    int reconnectStableNeeded_=5;
    // Errors counted at the start of the current poll cycle; a cycle whose
    // error count grew is not a successful cycle for the stabilizing reset.
    int cycleStartErrors_=0;
    // Session identity preserved across ALL auto-reconnect attempts: a failed
    // initialization clears ecuId_/calId_/cvn_/vin_, so the expected values are
    // captured once before the first attempt and every result is validated
    // against them (including before temporary SUBUDS DIDs are installed).
    QString reconnectEcuId_,reconnectCalId_,reconnectCvn_,reconnectVin_;
    // Recording state captured at a transport fault, resumed after reconnect.
    bool recordingBeforeFault_=false;
    void disconnectEcu();
    void startPolling();
    void stopPolling();
    void toggleRecording();
    void updateControls();
    void setStatus(const QString &status);
    void populateParameters();
    void rebuildGauges();
    void refreshSample(int row);
    void resetData();
    void clearSamples();
    void filterParameters();
    void pollOne();
    bool stopRecording(bool writeFailed=false);
    void appendCsvRow(const QString &time);
    void logCsvVerifyRow(const ecu_logger::Definition *d,const QString &time);
    bool beginExchange(const ecu_logger::Bytes &request,std::uint8_t expected,int expectedPid,QString &error,ecu_logger::LoggerRoute route=ecu_logger::LoggerRoute::Primary);
    Reply receiveStep(ecu_logger::Bytes &response,QString &error);
    ecu_logger::Bytes valueRequest(int row) const;
    int convertValue(int row,const ecu_logger::Bytes &response,double &value,QString &error) const;
    // convertValue with an explicit conversion unit: the verification trail
    // needs the value a calculated dependency actually references (row, unit
    // pair), which may differ from the unit displayed for that channel.
    int convertValueAt(int row,int unit,const ecu_logger::Bytes &response,double &value,QString &error) const;
    Reply exchange(const ecu_logger::Bytes &request,std::uint8_t expected,int expectedPid,ecu_logger::Bytes &response,QString &error,ecu_logger::LoggerRoute route=ecu_logger::LoggerRoute::Primary);
    void updateAvailability();
    QString identityText() const;
    void clearIdentity();
    bool initializeEcu(QString &error);
    bool configureSubuds(QString &error);
};
#endif
