#ifndef CALIBRATION_MAPS_H
#define CALIBRATION_MAPS_H

#include <QMainWindow>
#include <QDebug>
#include <QWidget>
#include <QString>
#include <QMdiSubWindow>
#include <QComboBox>
#include <QCheckBox>
#include <QColor>
#include <QFont>

class QTableView;
class QLabel;

#include <file_actions.h>
#include <verticallabel.h>

QT_BEGIN_NAMESPACE
namespace Ui
{
    class CalibrationMaps;
}
QT_END_NAMESPACE

class CalibrationMaps : public QWidget
{
    Q_OBJECT

public:
    explicit CalibrationMaps(FileActions::EcuCalDefStructure *ecuCalDef, quint64 romIndex, int mapIndex, QRect mdiAreaSize, QWidget *parent = nullptr);
    ~CalibrationMaps();
    void refreshValues(FileActions::EcuCalDefStructure *ecuCalDef, int mapIndex);
    void refreshMapPalette(const FileActions::EcuCalDefStructure *definition, int mapIndex);
    // Embedded lazy inspector model; the existing main-window map editor is unchanged.
    explicit CalibrationMaps(QWidget *parent);
    QTableView *inspectorTable() const { return embeddedTable; }
    QLabel *inspectorTitle() const;
    void setInspectorLabels(const QString &x, const QString &y, const QString &units);
    void resizeInspectorCells();
    void setInspectorFont(const QFont &font);
    static QString formatValue(double value, const QString &format);
    static QColor rangeColor(double value, const QString &minimum, const QString &maximum);

    int mapCellWidthSelectable = 240;
    int mapCellWidth1D = 96;
    int mapCellWidth = 54;
    int mapCellHeight = 26;
    int cellFontSize = mapCellHeight / 2.35;

    int startCol = 0;
    int startRow = 0;
    int xSize = 0;
    int ySize = 0;
    int xSizeOffset = 0;
    int ySizeOffset = 0;

private:
    enum RomInfoEnum {
        XmlId,
        InternalIdAddress,
        Make,
        Model,
        SubModel,
        Market,
        Transmission,
        Year,
        EcuId,
        InternalIdString,
        MemModel,
        ChecksumModule,
        RomBase,
        FlashMethod,
        FileSize,
    };

    void setMapTableWidgetSize(int maxWidth, int maxHeight, int sizeX);
    void setMapTableWidgetItems(FileActions::EcuCalDefStructure *ecuCalDef, int mapIndex);
    int getMapValueDecimalCount(QString valueFormat);
    static QColor mapCellColor(const FileActions::EcuCalDefStructure *definition, double value, int mapIndex);

private slots:
    //void fetchFromEcu();
    //void storeToEcu();
    void cellClicked(int row, int col);
    void cellPressed(int row, int col);
    void cellChanged(int curRow, int curCol, int prevRow, int prevCol);

signals:
    void fetchFromEcuButtonClicked();
    void storeToEcuButtonClicked();
    void selectable_combobox_item_changed(QString);
    void checkbox_state_changed(int);

private:
    Ui::CalibrationMaps *ui;
    QTableView *embeddedTable = nullptr;
    VerticalLabel *embeddedYAxis = nullptr;
};

#endif // CALIBRATION_MAPS_H
