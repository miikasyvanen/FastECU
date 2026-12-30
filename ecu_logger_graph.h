#ifndef ECU_LOGGER_GRAPH_H
#define ECU_LOGGER_GRAPH_H

#include "ecu_logger_history.h"
#include <QWidget>
#include <QStringList>

class QListWidget;
class QPainter;

class LoggerGraph : public QWidget {
public:
    explicit LoggerGraph(bool live,QWidget *parent=nullptr);
    void reset(const QStringList &names,ecu_logger::History points={});
    void append(ecu_logger::LogPoint point);
    const ecu_logger::History &points() const { return data_; }
private:
    class Canvas;
    Canvas *canvas_;
    QListWidget *channels_;
    ecu_logger::History data_,snapshot_;
    bool paused_=false,dirty_=false;
    double zoomFrom_=0,zoomTo_=0;
    void fullRange();
    const ecu_logger::History &visibleData() const { return paused_?snapshot_:data_; }
};
#endif
