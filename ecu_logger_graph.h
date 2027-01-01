#ifndef ECU_LOGGER_GRAPH_H
#define ECU_LOGGER_GRAPH_H

#include "ecu_logger_history.h"
#include <QWidget>
#include <functional>
#include <QStringList>
#include <QMap>
#include <QSet>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSettings;
class QSpinBox;

class LoggerGraph : public QWidget {
public:
    explicit LoggerGraph(bool live,QWidget *parent=nullptr,QSettings *profile=nullptr);
    void reset(const QStringList &names,ecu_logger::History points={});
    void append(ecu_logger::LogPoint point);
    std::function<void(const QVector<int>&)> liveSelectionChanged;
    void setLiveLayout(const QVector<QVector<int>> &groups,const QSet<int> &checked,
                       const QMap<int,QPair<double,double>> &limits);
    const QVector<int> &checkedChannels() const { return selected_; }
    const ecu_logger::History &points() const { return data_; }
    // Re-read the permanent graph options (label size, traces per plot,
    // sorting) from the shared log_viewer.ini after the Settings dialog saved.
    void refreshSettings();
private:
    class Canvas;
    Canvas *canvas_;
    QListWidget *channels_;
    QSettings *profile_;
    QLineEdit *search_=nullptr;
    QLabel *summary_=nullptr;
    QComboBox *sort_=nullptr;
    QSpinBox *groupSize_=nullptr;
    void applyLabelSize();
    QCheckBox *pause_=nullptr;
    QStringList names_,keys_;
    QVector<int> selected_,bandOffsets_;
    QVector<QVector<int>> liveGroups_;
    int maxTraces_=1;
    QMap<int,QPair<double,double>> limits_;
    ecu_logger::History data_,snapshot_;
    bool paused_=false,dirty_=false;
    double zoomFrom_=0,zoomTo_=0;
    void fullRange();
    void filter();
    void sortChannels();
    void setVisibleChecks(bool checked);
    void syncSelection(bool save);
    void editScale();
    int groupSize() const;
    const ecu_logger::History &visibleData() const { return paused_?snapshot_:data_; }
};
#endif
