#ifndef ECU_LOG_GRID_H
#define ECU_LOG_GRID_H

#include "ecu_logger_history.h"
#include "ecu_log_templates.h"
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
    EcuLogGrid(const ecu_logger::History &samples,QSettings *settings,const QString &tablesFile,QWidget *parent);
    void reset(const QStringList &names);
protected:
    void showEvent(QShowEvent *event) override;
private:
    const ecu_logger::History &samples_;
    QSettings *settings_;
    log_templates::Catalog catalog_;
    QLabel *catalogError_;
    QPushButton *save_;
    void reloadTemplates(const QString &preferred);
    void showCatalogError(const QString &error);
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
