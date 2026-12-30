#ifndef ECU_LOG_GRID_H
#define ECU_LOG_GRID_H

#include "ecu_logger_history.h"
#include <QWidget>
#include <QStringList>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSettings;
class QTableWidget;

class EcuLogGrid : public QWidget {
public:
    EcuLogGrid(const ecu_logger::History &samples,QSettings *settings,QWidget *parent);
    void reset(const QStringList &names);
protected:
    void showEvent(QShowEvent *event) override;
private:
    const ecu_logger::History &samples_;
    QSettings *settings_;
    QComboBox *x_,*y_,*data_,*view_,*templates_,*mapping_;
    QLineEdit *columns_,*rows_;
    QPushButton *remove_;
    QLabel *status_;
    QTableWidget *table_;
    bool changing_=false,dirty_=false;
    void updateGrid();
    void autoAxes();
    void saveTemplate();
    void loadTemplate();
    void removeTemplate();
};
#endif
