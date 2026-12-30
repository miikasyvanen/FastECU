#ifndef ECU_LOG_VIEWER_H
#define ECU_LOG_VIEWER_H
#include "ecu_logger_csv.h"
#include <QDialog>
#include <QFile>

class LoggerGraph;
class QLabel;
class QTimer;
class QTableView;
class LogTable;

class EcuLogViewer : public QDialog {
public:
    EcuLogViewer(const QString &directory,QWidget *parent);
    static void openFile(const QString &directory,QWidget *parent);
    void browse();
    void load(const QString &path);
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
    LogTable *model_;
    void readChunk();
    void fail(const QString &message);
};
#endif
