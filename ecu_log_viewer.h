#ifndef ECU_LOG_VIEWER_H
#define ECU_LOG_VIEWER_H
#include "ecu_logger_csv.h"
#include <QDialog>
#include <QFile>
#include <functional>

class EcuLogGrid;
class LoggerGraph;
class QLabel;
class QTimer;
class QTableView;
class LogTable;

class EcuLogViewer : public QDialog {
    Q_OBJECT
public:
    EcuLogViewer(const QString &directory,QWidget *parent,const QString &configDir,
                 const QString &tablesFile);
    static void openFile(const QString &directory,QWidget *parent,const QString &configDir,
                         const QString &tablesFile,std::function<void()> openSettings);
    void browse();
    void load(const QString &path);
    // Re-read permanent graph options from the shared storage after the
    // central Settings dialog saved; per-window state is preserved.
    void reloadSettings();
signals:
    void settingsRequested();
protected:
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
private:
    QString directory_;
    QFile input_;
    int line_=0;
    ecu_logger::LogReader reader_;
    QTimer *timer_;
    QLabel *status_;
    LoggerGraph *graph_;
    EcuLogGrid *grid_;
    LogTable *model_;
    void readChunk();
    void fail(const QString &message);
};
#endif
