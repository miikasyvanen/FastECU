#include "calibration_maps.h"
#include "appearance.h"
#include <ui_calibration_map_table.h>
#include <QSignalBlocker>
#include <QScrollBar>
#include <QTableView>
#include <QHeaderView>
#include <QRegularExpression>
#include <QFontMetrics>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QStyle>
#include <QVector>
#include <cmath>

namespace {
// Preserve the normal cell palette, adding a contrast-independent border.
class CalibrationSelectionDelegate final : public QStyledItemDelegate
{
public:
    explicit CalibrationSelectionDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyledItemDelegate::paint(painter, option, index);
        if (!(option.state & QStyle::State_Selected) || option.rect.width() < 7 || option.rect.height() < 7)
            return;
        painter->save();
        painter->setClipRect(option.rect, Qt::IntersectClip);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(Qt::black, 2));
        painter->drawRect(option.rect.adjusted(1, 1, -2, -2));
        painter->setPen(QPen(Qt::white, 1));
        painter->drawRect(option.rect.adjusted(3, 3, -4, -4));
        painter->restore();
    }
};
}

CalibrationMaps::CalibrationMaps(FileActions::EcuCalDefStructure *ecuCalDef, quint64 romIndex, int mapIndex, QRect mdiAreaSize, QWidget *parent)
    : QWidget(parent),
      ui(new Ui::CalibrationMaps)
{
    ui->setupUi(this);

    this->setParent(parent);
    this->setAttribute(Qt::WA_DeleteOnClose);

    QString mapWindowObjectName = QString::number(romIndex) + "," + QString::number(mapIndex) + "," + ecuCalDef->NameList.at(mapIndex);

    this->setObjectName(mapWindowObjectName);
    this->setWindowTitle(ecuCalDef->NameList.at(mapIndex) + " - " + ecuCalDef->FileName);

    QString xScaleUnitsTitle = "";
    if (ecuCalDef->XScaleNameList.at(mapIndex) != " ")
    {
        if (ecuCalDef->XScaleUnitsList.at(mapIndex) != " ")
            xScaleUnitsTitle = ecuCalDef->XScaleNameList.at(mapIndex) + " (" + ecuCalDef->XScaleUnitsList.at(mapIndex) + ")";
        else
            xScaleUnitsTitle = ecuCalDef->XScaleNameList.at(mapIndex);
    }
    ui->xScaleUnitsLabel->setText(xScaleUnitsTitle);

    if (mapIndex < ecuCalDef->UnitsList.length())
        ui->mapDataUnitsLabel->setText(ecuCalDef->UnitsList.at(mapIndex));

    if (ecuCalDef->TypeList.at(mapIndex) == "Switch")
    {
        //qDebug() << "Switchable map";
        mapWindowObjectName = mapWindowObjectName + "," + "Switch";
        mapCellWidth = mapCellWidthSelectable;
        xSize = 1;
        ySize = 1;
        ui->xScaleUnitsLabel->setFixedHeight(0);
    }
    if (ecuCalDef->TypeList.at(mapIndex) == "MultiSelectable")
    {
        //qDebug() << "MultiSelectable map";
        mapWindowObjectName = mapWindowObjectName + "," + "MultiSelectable";
        mapCellWidth = mapCellWidthSelectable;
        xSize = 1;
        ySize = 1;
        ui->xScaleUnitsLabel->setFixedHeight(0);
    }
    if (ecuCalDef->TypeList.at(mapIndex) == "Selectable")
    {
        //qDebug() << "Selectable map";
        mapWindowObjectName = mapWindowObjectName + "," + "Selectable";
        mapCellWidth = mapCellWidthSelectable;
        xSize = 1;
        ySize = 1;
        ui->xScaleUnitsLabel->setFixedHeight(0);
    }
    if (ecuCalDef->TypeList.at(mapIndex) == "1D")
    {
        qDebug() << "1D map";
        mapWindowObjectName = mapWindowObjectName + "," + "1D";
        mapCellWidth = mapCellWidth1D;
        xSize = 1;
        ySize = 1;
        ui->xScaleUnitsLabel->setFixedHeight(0);
    }
    if (ecuCalDef->TypeList.at(mapIndex) == "2D")
    {
        //qDebug() << "2D map" << ecuCalDef->NameList.at(mapIndex) << ecuCalDef->XSizeList.at(mapIndex).toInt() << ecuCalDef->YSizeList.at(mapIndex).toInt();
        if (ecuCalDef->YSizeList.at(mapIndex).toInt() > 1 || ecuCalDef->XSizeList.at(mapIndex).toInt() > 1)
            this->setWindowIcon(QIcon(":/icons/2D-64-W.png"));
        else
            this->setWindowIcon(QIcon(":/icons/1D-64-W.png"));
        if (ecuCalDef->XScaleTypeList.at(mapIndex) == "Static Y Axis")
            mapWindowObjectName = mapWindowObjectName + "," + "Static Y Axis";
        if (ecuCalDef->XScaleTypeList.at(mapIndex) == "Static X Axis")
            mapWindowObjectName = mapWindowObjectName + "," + "Static X Axis";
        else if (ecuCalDef->YSizeList.at(mapIndex).toInt() > 1)
            mapWindowObjectName = mapWindowObjectName + "," + "Y Axis";
        else if (ecuCalDef->XSizeList.at(mapIndex).toInt() > 1)
            mapWindowObjectName = mapWindowObjectName + "," + "X Axis";
        else
            mapWindowObjectName = mapWindowObjectName + "," + "X Axis";
        xSizeOffset = 0;
        ySizeOffset = 0;
        if (ecuCalDef->YSizeList.at(mapIndex).toInt() > 1)
            xSizeOffset = 1;
        if (ecuCalDef->XSizeList.at(mapIndex).toInt() > 1 || ecuCalDef->XScaleTypeList.at(mapIndex) == "Static Y Axis" || ecuCalDef->XScaleTypeList.at(mapIndex) == "Static X Axis")
            ySizeOffset = 1;
        xSize = ecuCalDef->XSizeList.at(mapIndex).toInt() + xSizeOffset;
        ySize = ecuCalDef->YSizeList.at(mapIndex).toInt() + ySizeOffset;
    }
    if (ecuCalDef->TypeList.at(mapIndex) == "3D")
    {
        //qDebug() << "3D map" << ecuCalDef->NameList.at(mapIndex) << ecuCalDef->XSizeList.at(mapIndex).toInt() << ecuCalDef->YSizeList.at(mapIndex).toInt();
        this->setWindowIcon(QIcon(":/icons/3D-64-W.png"));
        mapWindowObjectName = mapWindowObjectName + "," + "3D";
        xSizeOffset = 0;
        ySizeOffset = 0;
        if (ecuCalDef->YSizeList.at(mapIndex).toInt() > 1)
            xSizeOffset = 1;
        if (ecuCalDef->XSizeList.at(mapIndex).toInt() > 1)
            ySizeOffset = 1;
        xSize = ecuCalDef->XSizeList.at(mapIndex).toInt() + xSizeOffset;
        ySize = ecuCalDef->YSizeList.at(mapIndex).toInt() + ySizeOffset;

        VerticalLabel *yScaleUnitsLabel = new VerticalLabel();
        yScaleUnitsLabel->setAlignment(Qt::AlignCenter);
        yScaleUnitsLabel->setSizePolicy( QSizePolicy::Maximum, QSizePolicy::Maximum );
        ui->horizontalLayout_2->insertWidget(0, yScaleUnitsLabel);
        QString yScaleUnitsTitle = ecuCalDef->YScaleNameList.at(mapIndex) + " (" + ecuCalDef->YScaleUnitsList.at(mapIndex) + ")";
        yScaleUnitsLabel->setText(yScaleUnitsTitle);

    }

    //qDebug() << "Create map" << mapWindowObjectName;
    this->setObjectName(mapWindowObjectName);
    ui->mapDataTableWidget->setObjectName(mapWindowObjectName);
    ui->mapDataTableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->mapDataTableWidget->setColumnCount(xSize);
    ui->mapDataTableWidget->setRowCount(ySize);
    ui->mapDataTableWidget->setStyleSheet("QTableWidget::item { padding: 3px }");
    ui->mapDataTableWidget->setItemDelegate(new CalibrationSelectionDelegate(ui->mapDataTableWidget));
    ui->mapNameLabel->setText(ecuCalDef->NameList.at(mapIndex));

    if (ecuCalDef->TypeList.at(mapIndex) == "3D")
    {
        QTableWidgetItem *cellItem = new QTableWidgetItem;
        cellItem->setFlags(Qt::NoItemFlags);
        cellItem->setBackground(QBrush(QColor(0xf0, 0xf0, 0xf0, 255)));
        ui->mapDataTableWidget->setItem(0, 0, cellItem);
    }

    setMapTableWidgetItems(ecuCalDef, mapIndex);
    ui->mapDataTableWidget->horizontalHeader()->resizeSections(QHeaderView::ResizeToContents);
    ui->mapDataTableWidget->verticalHeader()->resizeSections(QHeaderView::ResizeToContents);
/*
    if (ui->mapDataTableWidget->horizontalHeader()->width() < mapCellWidth)
    {
        for (int col = 0; col < ui->mapDataTableWidget->columnCount(); col++)
            ui->mapDataTableWidget->horizontalHeader()->resizeSection(col, mapCellWidth);
    }

    if (ui->mapDataTableWidget->verticalHeader()->height() < mapCellHeight)
    {
        for (int row = 0; row < ui->mapDataTableWidget->rowCount(); row++)
            ui->mapDataTableWidget->verticalHeader()->resizeSection(row, mapCellHeight);
    }
*/
    setMapTableWidgetSize(mdiAreaSize.width()-15, mdiAreaSize.height()-15, xSize);

    if (ecuCalDef->TypeList.at(mapIndex) != "Selectable" && ecuCalDef->TypeList.at(mapIndex) != "Switch")
    {
        connect(ui->mapDataTableWidget, SIGNAL(cellClicked(int, int)), this, SLOT (cellClicked(int, int)));
        connect(ui->mapDataTableWidget, SIGNAL(cellPressed(int, int)), this, SLOT (cellPressed(int, int)));
        ///connect(ui->mapDataTableWidget, SIGNAL(cellEntered(int, int)), this, SLOT (cellActivated(int, int)));
        connect(ui->mapDataTableWidget, SIGNAL(currentCellChanged(int, int, int, int)), this, SLOT (cellChanged(int, int, int, int)));
    }
}

CalibrationMaps::~CalibrationMaps()
{
    delete ui;
}

namespace {
Qt::CheckState switchState(const FileActions::EcuCalDefStructure *cal, int map)
{
    const QStringList states = cal->StateList.value(map).split(',');
    bool ok = false;
    quint64 address = cal->AddressList.value(map).toULongLong(&ok, 16);
    // Use the same existing WRX02 write address mapping as MainWindow.
    if (cal->RomInfo.value(FileActions::FlashMethod) == "wrx02" && cal->FileSize.toUInt() < (170 * 1024) && address > 0x27FFF)
        address -= 0x8000;
    if (!ok) return Qt::PartiallyChecked;
    for (int i = 0; i + 1 < states.size(); i += 2)
    {
        const QStringList tokens = states.at(i + 1).simplified().split(' ');
        QByteArray bytes;
        for (const auto &token : tokens)
        {
            const uint byte = token.toUInt(&ok, 16);
            if (!ok || byte > 255) { ok = false; break; }
            bytes.append(char(byte));
        }
        if (ok && !bytes.isEmpty() && address <= (quint64)cal->FullRomData.size() &&
            (quint64)bytes.size() <= (quint64)cal->FullRomData.size() - address &&
            cal->FullRomData.mid(address, bytes.size()) == bytes)
        {
            const QString name = states.at(i);
            if (name == "on" || name == "enabled") return Qt::Checked;
            if (name == "off" || name == "disabled") return Qt::Unchecked;
        }
    }
    return Qt::PartiallyChecked;
}

int selectionIndex(const FileActions::EcuCalDefStructure *cal, int map)
{
    const QStringList names = cal->SelectionsNameList.value(map).split(',');
    const QStringList values = cal->SelectionsValueList.value(map).split(',');
    int item = 0;
    for (int i = 0; i < names.size() && i < values.size(); ++i)
    {
        if (names.at(i).isEmpty()) continue;
        if (values.at(i).compare(cal->MapData.value(map), Qt::CaseInsensitive) == 0) return item;
        ++item;
    }
    return -1;
}
}

void CalibrationMaps::refreshValues(FileActions::EcuCalDefStructure *ecuCalDef, int mapIndex)
{
    QTableWidget *table = ui->mapDataTableWidget;
    const QSignalBlocker widgetSignals(this);
    const QSignalBlocker tableSignals(table);
    const QString type = ecuCalDef->TypeList.value(mapIndex);
    if (type == "Switch")
    {
        if (auto *box = qobject_cast<QCheckBox *>(table->cellWidget(0, 0)))
        {
            QSignalBlocker guard(box);
            const auto state = switchState(ecuCalDef, mapIndex);
            box->setTristate(state == Qt::PartiallyChecked);
            box->setCheckState(state);
        }
    }
    else if (type == "Selectable")
    {
        if (auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, 0)))
        {
            QSignalBlocker guard(combo);
            combo->setCurrentIndex(selectionIndex(ecuCalDef, mapIndex));
        }
    }
    else if (type != "MultiSelectable")
    {
        const auto ranges = table->selectedRanges();
        const int row = table->currentRow();
        const int col = table->currentColumn();
        const int horizontal = table->horizontalScrollBar()->value();
        const int vertical = table->verticalScrollBar()->value();
        // Refresh changes values, not the geometry or the permitted selection.
        QVector<int> columnWidths, rowHeights;
        QVector<Qt::ItemFlags> flags;
        for (int c = 0; c < table->columnCount(); ++c)
            columnWidths.append(table->columnWidth(c));
        for (int r = 0; r < table->rowCount(); ++r)
        {
            rowHeights.append(table->rowHeight(r));
            for (int c = 0; c < table->columnCount(); ++c)
            {
                const auto *item = table->item(r, c);
                flags.append(item ? item->flags() : Qt::ItemFlags(Qt::NoItemFlags));
            }
        }
        setMapTableWidgetItems(ecuCalDef, mapIndex);
        for (int c = 0; c < columnWidths.size(); ++c)
            table->setColumnWidth(c, columnWidths.at(c));
        for (int r = 0; r < rowHeights.size(); ++r)
        {
            table->setRowHeight(r, rowHeights.at(r));
            for (int c = 0; c < columnWidths.size(); ++c)
                if (auto *item = table->item(r, c))
                {
                    item->setFlags(flags.at(r * columnWidths.size() + c));
                    item->setToolTip(item->text());
                }
        }
        table->clearSelection();
        if (row >= 0 && col >= 0)
            table->setCurrentCell(row, col, QItemSelectionModel::NoUpdate);
        for (const auto &range : ranges) table->setRangeSelected(range, true);
        table->horizontalScrollBar()->setValue(horizontal);
        table->verticalScrollBar()->setValue(vertical);
    }
    setWindowTitle(ecuCalDef->NameList.at(mapIndex) + " - " + ecuCalDef->FileName);
}

void CalibrationMaps::setMapTableWidgetSize(int maxWidth, int maxHeight, int xSize)
{
    Q_UNUSED(xSize)
    auto *table = ui->mapDataTableWidget;
    const auto margins = table->contentsMargins();
    const int frame = 2 * table->frameWidth();
    const int w = qMax(frame, margins.left() + margins.right())
        + table->horizontalHeader()->length()
        + (table->verticalHeader()->isHidden() ? 0 : table->verticalHeader()->width());
    const int h = qMax(frame, margins.top() + margins.bottom())
        + table->verticalHeader()->length()
        + (table->horizontalHeader()->isHidden() ? 0 : table->horizontalHeader()->height());
    // Leave room for the enclosing map window and its labels.
    const int availableWidth = qMax(1, maxWidth - 40);
    const int availableHeight = qMax(1, maxHeight - 40);
    const int verticalExtent = table->verticalScrollBar()->sizeHint().width();
    const int horizontalExtent = table->horizontalScrollBar()->sizeHint().height();
    bool horizontal = w > availableWidth;
    bool vertical = h > availableHeight;
    // One scrollbar can cause the other to appear. Account for both.
    for (int i = 0; i < 2; ++i)
    {
        horizontal = horizontal || w + (vertical ? verticalExtent : 0) > availableWidth;
        vertical = vertical || h + (horizontal ? horizontalExtent : 0) > availableHeight;
    }
    table->setFixedSize(qMin(availableWidth, w + (vertical ? verticalExtent : 0)),
                        qMin(availableHeight, h + (horizontal ? horizontalExtent : 0)));
}

void CalibrationMaps::setMapTableWidgetItems(FileActions::EcuCalDefStructure *ecuCalDef, int mapIndex)
{
    int xSize = ecuCalDef->XSizeList.at(mapIndex).toInt();
    int ySize = ecuCalDef->YSizeList.at(mapIndex).toInt();
    int mapSize = xSize * ySize;
    int maxWidth = 0;
    //qDebug() << "Map size:" << xSize << "x" << ySize << "=" << mapSize;

    QFont cellFont = ui->mapDataTableWidget->font();
    cellFont.setPointSize(cellFontSize);
    //cellFont.setBold(true);
    cellFont.setFamily("Franklin Gothic");
    //qDebug() << "Cell font size =" << cellFont.pointSize();

    if (ecuCalDef->TypeList.at(mapIndex) == "Switch")
    {
        QCheckBox *checkbox = new QCheckBox("On/Off");
        const auto state = switchState(ecuCalDef, mapIndex);
        checkbox->setTristate(state == Qt::PartiallyChecked);
        checkbox->setCheckState(state);
        ui->mapDataTableWidget->setCellWidget(0, 0, checkbox);
        connect(checkbox, SIGNAL(stateChanged(int)), this, SIGNAL(checkbox_state_changed(int)));
    }
    else if (ecuCalDef->TypeList.at(mapIndex) == "MultiSelectable")
    {
        //qDebug() << "Map:" << ecuCalDef->NameList.at(mapIndex) << "type 'MultiSelectable'";
        QStringList mapDataCellText = ecuCalDef->MapData.at(mapIndex).split(",");
        QStringList selectionsList = ecuCalDef->SelectionsNameList.at(mapIndex).split(",");
        QStringList yScaleCellText = ecuCalDef->YScaleUnitsList.at(mapIndex).split(",");

        for (int i = 0; i < yScaleCellText.length(); i++)
        {
            QTableWidgetItem *cellItem = new QTableWidgetItem;
            cellItem->setTextAlignment(Qt::AlignCenter);
            cellItem->setFont(cellFont);
            cellItem->setText(yScaleCellText.at(i));
            ui->mapDataTableWidget->setItem(i, 0, cellItem);

            QComboBox *selectableComboBox = new QComboBox();
            selectableComboBox->setFont(cellFont);
            selectableComboBox->setFixedWidth(mapCellWidthSelectable);
            for (int j = 0; j < selectionsList.length(); j++){
                selectableComboBox->addItem(selectionsList.at(j));
            }
            selectableComboBox->setObjectName("selectableComboBox");
            selectableComboBox->setCurrentIndex(mapDataCellText.at(0).toInt());
            ui->mapDataTableWidget->setCellWidget(i, 1, selectableComboBox);
            selectableComboBox->setEnabled(false);
        }
    }
    else if (ecuCalDef->TypeList.at(mapIndex) == "Selectable")
    {
        //qDebug() << "Map:" << ecuCalDef->NameList.at(mapIndex) << "type 'Selectable'";
        const QStringList names = ecuCalDef->SelectionsNameList.value(mapIndex).split(',');
        QComboBox *selectableComboBox = new QComboBox();
        selectableComboBox->setFont(cellFont);
        selectableComboBox->setFixedWidth(mapCellWidthSelectable);
        for (const auto &name : names)
            if (!name.isEmpty()) selectableComboBox->addItem(name);
        selectableComboBox->setObjectName("selectableComboBox");
        selectableComboBox->setCurrentIndex(selectionIndex(ecuCalDef, mapIndex));
        selectableComboBox->setEnabled(ecuCalDef->StorageTypeList.value(mapIndex) == "bloblist");
        ui->mapDataTableWidget->setCellWidget(0, 0, selectableComboBox);
        connect(selectableComboBox, SIGNAL(currentTextChanged(QString)), this, SIGNAL(selectable_combobox_item_changed(QString)));
    }
    else if (xSize > 1 && (ecuCalDef->XScaleTypeList.at(mapIndex) == "Static Y Axis" || ecuCalDef->XScaleTypeList.at(mapIndex) == "Static X Axis"))
    {
        //qDebug() << "Map:" << ecuCalDef->NameList.at(mapIndex) << "type: 'Static'";

        QStringList xScaleCellText;
        if (ecuCalDef->XScaleTypeList.at(mapIndex) == "Static Y Axis" || ecuCalDef->XScaleTypeList.at(mapIndex) == "Static X Axis")
            xScaleCellText = ecuCalDef->XScaleStaticDataList.at(mapIndex).split(",");
        else
            xScaleCellText = ecuCalDef->XScaleData.at(mapIndex).split(",");

        for (int i = 0; i < xSize; i++)
        {
            QTableWidgetItem *cellItem = new QTableWidgetItem;
            QString xScaleCellDataText = xScaleCellText.at(i);
            if (ecuCalDef->XScaleTypeList.at(mapIndex) == "Static Y Axis" || ecuCalDef->XScaleTypeList.at(mapIndex) == "Static X Axis")
                xScaleCellDataText = xScaleCellText.at(i);
            else
                xScaleCellDataText = QString::number(xScaleCellText.at(i).toFloat(), 'f', getMapValueDecimalCount(ecuCalDef->XScaleFormatList.at(mapIndex)));
            //qDebug() << "xScaleCellDataText:" << xScaleCellDataText;
            //qDebug() << "Y: xSize" << i << "/" << xSize;

            cellItem->setTextAlignment(Qt::AlignCenter);
            cellItem->setFont(cellFont);
            if (i < xScaleCellText.count())
                cellItem->setText(xScaleCellDataText);
            //qDebug() << "cellItem->text():" << cellItem->text();
            ui->mapDataTableWidget->setItem(0, i + xSizeOffset, cellItem);
/*
            if (ySize > 1)
                ui->mapDataTableWidget->setItem(0, i + 1, cellItem);
            else
                ui->mapDataTableWidget->setItem(0, i, cellItem);
*/
            QFontMetrics fm(cellFont);
            int width = fm.horizontalAdvance(xScaleCellDataText) + 20;
            if (width > maxWidth)
                maxWidth = width;
            ui->mapDataTableWidget->horizontalHeader()->resizeSection(i, maxWidth);
        }
    }
    else if (ySize > 1 && ecuCalDef->TypeList.at(mapIndex) != "Switch")
    {
        //qDebug() << "Map:" << ecuCalDef->NameList.at(mapIndex) << "type 'Y Axis 2D'";
        QStringList yScaleCellText = ecuCalDef->YScaleData.at(mapIndex).split(",");
        int maxWidth = 0;
        for (int i = 0; i < ySize; i++)
        {
            QTableWidgetItem *cellItem = new QTableWidgetItem;
            QString yScaleCellDataText = yScaleCellText.at(i);
            yScaleCellDataText = QString::number(yScaleCellText.at(i).toFloat(), 'f', getMapValueDecimalCount(ecuCalDef->YScaleFormatList.at(mapIndex)));

            cellItem->setTextAlignment(Qt::AlignCenter);
            cellItem->setFont(cellFont);
            if (i < yScaleCellText.count())
                cellItem->setText(yScaleCellDataText);
            ui->mapDataTableWidget->setItem(i + ySizeOffset, 0, cellItem);

            QFontMetrics fm(cellFont);
            int width = fm.horizontalAdvance(yScaleCellDataText) + 20;
            if (width > maxWidth)
                maxWidth = width;

        }
        ui->mapDataTableWidget->horizontalHeader()->resizeSection(0, maxWidth);
    }

    if (ecuCalDef->TypeList.at(mapIndex) == "1D")
    {
        //qDebug() << "Map:" << ecuCalDef->NameList.at(mapIndex) << "type '1D'";
        QStringList mapDataCellText = ecuCalDef->MapData.at(mapIndex).split(",");
        QTableWidgetItem *cellItem = new QTableWidgetItem;
        cellItem->setTextAlignment(Qt::AlignCenter);
        cellItem->setFont(cellFont);
        bool valueOk=false;
        const double value=mapDataCellText.at(0).toDouble(&valueOk);
        const QColor color=valueOk?mapCellColor(ecuCalDef,value,mapIndex):QColor();
        if(color.isValid()){cellItem->setForeground(Qt::black);cellItem->setBackground(color);}

        cellItem->setText(QString::number(mapDataCellText.at(0).toFloat(), 'f', getMapValueDecimalCount(ecuCalDef->FormatList.at(mapIndex))));
        ui->mapDataTableWidget->setItem(0, 0, cellItem);
    }

    if (ecuCalDef->TypeList.at(mapIndex) == "2D" || ecuCalDef->TypeList.at(mapIndex) == "3D")
    {
        //qDebug() << "Map:" << ecuCalDef->NameList.at(mapIndex) << "type '2D/3D'";
        QStringList mapDataCellText = ecuCalDef->MapData.at(mapIndex).split(",");
        QStringList xScaleCellText = ecuCalDef->XScaleData.at(mapIndex).split(",");

        ecuCalDef->MapCellColorMin[mapIndex] = QString::number(mapDataCellText.at(0).toFloat());
        ecuCalDef->MapCellColorMax[mapIndex] = QString::number(mapDataCellText.at(0).toFloat());

        for (int i = 0; i < (xSize * ySize); i++)
        {
            if (mapDataCellText.at(i).toFloat() < ecuCalDef->MapCellColorMin.at(mapIndex).toFloat())
                ecuCalDef->MapCellColorMin[mapIndex] = QString::number(mapDataCellText.at(i).toFloat());
            if (mapDataCellText.at(i).toFloat() > ecuCalDef->MapCellColorMax.at(mapIndex).toFloat())
                ecuCalDef->MapCellColorMax[mapIndex] = QString::number(mapDataCellText.at(i).toFloat());
            //if (ecuCalDef->MapCellColorMin[mapIndex].toFloat() == 0 || ecuCalDef->MapCellColorMin[mapIndex].toFloat() == 0)
            //    qDebug() << "i:" << i << mapDataCellText.at(i) << ecuCalDef->MapCellColorMin[mapIndex] << ecuCalDef->MapCellColorMax[mapIndex];
        }

        for (int i = 0; i < xSize; i++)
        {
            QTableWidgetItem *cellItem = new QTableWidgetItem;
            QString xScaleCellDataText;

            if (xScaleCellText.at(i) == " ") {
                xScaleCellText.insert(i, QString::number(i));
                xScaleCellDataText = xScaleCellText.at(i);
            }
            else if (ecuCalDef->XScaleTypeList.at(mapIndex) == "Static Y Axis" || ecuCalDef->XScaleTypeList.at(mapIndex) == "Static X Axis")
                xScaleCellDataText = xScaleCellText.at(i);
            else
                xScaleCellDataText = QString::number(xScaleCellText.at(i).toFloat(), 'f', getMapValueDecimalCount(ecuCalDef->XScaleFormatList.at(mapIndex)));

            //qDebug() << "xScaleCellDataText:" << xScaleCellDataText;

            cellItem->setTextAlignment(Qt::AlignCenter);
            cellItem->setFont(cellFont);
            if (i < xScaleCellText.count())
                cellItem->setText(xScaleCellDataText);
            ui->mapDataTableWidget->setItem(0, i + xSizeOffset, cellItem);

            QFontMetrics fm(cellFont);
            int width = fm.horizontalAdvance(xScaleCellDataText) + 20;
            if (width > maxWidth)
                maxWidth = width;
        }
        for (int i = 0; i < xSize; i++)
        {
            //if (xSize > 1)
                ui->mapDataTableWidget->horizontalHeader()->resizeSection(i + xSizeOffset, maxWidth);
            //else
                //ui->mapDataTableWidget->horizontalHeader()->resizeSection(i, maxWidth);
        }

        for (int i = 0; i < mapSize; i++)
        {
            QTableWidgetItem *cellItem = new QTableWidgetItem;
            cellItem->setTextAlignment(Qt::AlignCenter);
            cellItem->setFont(cellFont);
            bool valueOk=false;
            const double value=mapDataCellText.at(i).toDouble(&valueOk);
            const QColor color=valueOk?mapCellColor(ecuCalDef,value,mapIndex):QColor();
            if(color.isValid()){cellItem->setForeground(Qt::black);cellItem->setBackground(color);}

            if (i < mapDataCellText.count())
                cellItem->setText(QString::number(mapDataCellText.at(i).toFloat(), 'f', getMapValueDecimalCount(ecuCalDef->FormatList.at(mapIndex))));
            //qDebug() << mapDataCellText.at(i);
            int yPos = 0;
            int xPos = 0;
            if (ecuCalDef->XSizeList.at(mapIndex).toUInt() > 1 || ecuCalDef->XScaleTypeList.at(mapIndex) == "Static Y Axis" || ecuCalDef->XScaleTypeList.at(mapIndex) == "Static X Axis")
                yPos = i / xSize + ySizeOffset;
            else
                yPos = i / xSize;
            if (ecuCalDef->YSizeList.at(mapIndex).toUInt() > 1)
                xPos = i - (yPos - ySizeOffset) * xSize + xSizeOffset;
            else
                xPos = i - (yPos - ySizeOffset) * xSize;

            /*
            xPos = i - (yPos - 1) * xSize + xSizeOffset;//0;
            if (ySize > 1 && xSize > 1)
                xPos = i - (yPos - 1) * xSize + 1;
            else
                xPos = i - (yPos - 1) * xSize + 1;
                */
            ui->mapDataTableWidget->setItem(yPos, xPos, cellItem);
        }
    }

}

int CalibrationMaps::getMapValueDecimalCount(QString valueFormat)
{
    //qDebug() << "Value format" << valueFormat;
    if (valueFormat.contains("."))
        return valueFormat.split(".").at(1).count(QLatin1Char('0'));
    else
        return 0;
}



void CalibrationMaps::cellClicked(int row, int col)
{
    startCol = col;
    startRow = row;
    //qDebug() << "Cell" << col << ":" << row << "clicked";

    QStringList objectName = ui->mapDataTableWidget->objectName().split(",");
    int cols = ui->mapDataTableWidget->columnCount();
    int rows = ui->mapDataTableWidget->rowCount();

    for (int i = 0; i < cols; i++)
    {
        for (int j = 0; j < rows; j++)
        {
            ui->mapDataTableWidget->item(j, i)->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEditable|Qt::ItemIsEnabled);
        }
    }
    ui->mapDataTableWidget->item(row, col)->setSelected(true);
    if (objectName.at(3) == "3D")
        ui->mapDataTableWidget->item(0, 0)->setFlags(Qt::ItemIsEditable);

    if ((objectName.at(3) == "Static Y Axis" || objectName.at(3) == "Static X Axis") && rows > 1)
    {
        for (int j = 0; j < cols; j++)
        {
            ui->mapDataTableWidget->item(0, j)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
        }
    }
}

void CalibrationMaps::cellPressed(int row, int col)
{
    startCol = col;
    startRow = row;
    //qDebug() << "Cell" << col << ":" << row << "pressed";

    int cols = ui->mapDataTableWidget->columnCount();
    int rows = ui->mapDataTableWidget->rowCount();

    QStringList objectName = ui->mapDataTableWidget->objectName().split(",");
    for (int i = 0; i < cols; i++)
    {
        for (int j = 0; j < rows; j++)
        {
            ui->mapDataTableWidget->item(j, i)->setFlags(Qt::ItemIsSelectable|Qt::ItemIsEditable|Qt::ItemIsEnabled);
        }
    }
    ui->mapDataTableWidget->item(row, col)->setSelected(true);
    if (objectName.at(3) == "3D")
        ui->mapDataTableWidget->item(0, 0)->setFlags(Qt::ItemIsEditable);

    if ((objectName.at(3) == "Static Y Axis" || objectName.at(3) == "Static X Axis") && rows > 1)
    {
        for (int j = 0; j < cols; j++)
        {
            ui->mapDataTableWidget->item(0, j)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
        }
    }
}

void CalibrationMaps::cellChanged(int curRow, int curCol, int prevRow, int prevCol)
{
    Q_UNUSED(curRow)
    Q_UNUSED(curCol)
    Q_UNUSED(prevRow)
    Q_UNUSED(prevCol)
    //qDebug() << "Startcell =" << startCol << ":" << startRow << " and current cell is" << curCol << ":" << curRow;

    int cols = ui->mapDataTableWidget->columnCount();
    int rows = ui->mapDataTableWidget->rowCount();

    //qDebug() << "cellChanged" << ui->mapDataTableWidget->objectName().split(",").at(3);

    /* Check for 3D table */
    QStringList objectName = ui->mapDataTableWidget->objectName().split(",");
    if (startCol == 0 && objectName.at(3) == "3D")
    {
        for (int i = 1; i < cols; i++)
        {
            for (int j = 0; j < rows; j++)
            {
                //ui->mapDataTableWidget->item(0, i)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
                ui->mapDataTableWidget->item(j, i)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
            }
        }
    }
    else if (startRow == 0 && (objectName.at(3) == "3D" || objectName.at(3) == "X Axis" || objectName.at(3) == "Y Axis"))
    {
        for (int i = 0; i < cols; i++)
        {
            for (int j = 1; j < rows; j++)
            {
                //ui->mapDataTableWidget->item(j, 0)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
                ui->mapDataTableWidget->item(j, i)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
            }
        }
    }
    else
    {
        if (objectName.at(3) == "3D" || objectName.at(3) == "X Axis")
        {
            for (int i = 0; i < cols; i++)
            {
                ui->mapDataTableWidget->item(0, i)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
                ui->mapDataTableWidget->item(0, i)->setSelected(false);
            }
        }
        if (objectName.at(3) == "3D")
        {
            for (int j = 0; j < rows; j++)
            {
                ui->mapDataTableWidget->item(j, 0)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
                ui->mapDataTableWidget->item(j, 0)->setSelected(false);
            }
        }
    }
    if (objectName.at(3) == "3D")
        ui->mapDataTableWidget->item(0, 0)->setFlags(Qt::ItemIsEditable);

    if ((objectName.at(3) == "Static Y Axis" || objectName.at(3) == "Static X Axis") && rows > 1)
    {
        for (int j = 0; j < cols; j++)
        {
            ui->mapDataTableWidget->item(0, j)->setFlags(Qt::ItemIsEditable|Qt::ItemIsEnabled);
        }
    }
}


QString CalibrationMaps::formatValue(double value, const QString &format)
{
    static const QRegularExpression printfFormat(QStringLiteral("^%[0-9]*\\.([0-9]{1,2})([fFeEgG])$"));
    static const QRegularExpression decimalMask(QStringLiteral("^[#0]+(?:\\.([#0]+))?$"));
    const auto cleaned = format.trimmed();
    auto match = printfFormat.match(cleaned);
    if (match.hasMatch())
        return QString::number(value, match.captured(2).at(0).toLatin1(), qMin(15, match.captured(1).toInt()));
    match = decimalMask.match(cleaned);
    if (match.hasMatch())
        return QString::number(value, 'f', qMin(15, int(match.captured(1).size())));
    return QString::number(value, 'g', 12);
}

QColor CalibrationMaps::rangeColor(double value, const QString &minimum, const QString &maximum)
{
    return appearance::rangeColor(value, minimum, maximum, appearance::clouds());
}

QColor CalibrationMaps::mapCellColor(const FileActions::EcuCalDefStructure *definition, double value, int mapIndex)
{
    if (appearance::clouds())
        return appearance::rangeColor(value, definition->MinValueList.value(mapIndex), definition->MaxValueList.value(mapIndex), true);
    if (definition->TypeList.value(mapIndex) == "1D") return QColor(Qt::white);
    return appearance::rangeColor(value, definition->MapCellColorMin.value(mapIndex), definition->MapCellColorMax.value(mapIndex), false);
}

void CalibrationMaps::refreshMapPalette(const FileActions::EcuCalDefStructure *definition, int mapIndex)
{
    if (embeddedTable) return;
    const QString type = definition->TypeList.value(mapIndex);
    if (type != "1D" && type != "2D" && type != "3D") return;
    const QStringList values = definition->MapData.value(mapIndex).split(',');
    auto *table = ui->mapDataTableWidget;
    const int rows = type == "1D" ? 1 : definition->YSizeList.value(mapIndex).toInt();
    const int cols = type == "1D" ? 1 : definition->XSizeList.value(mapIndex).toInt();
    if (rows <= 0 || cols <= 0) return;
    const int rowOffset = type == "1D" ? 0 : ySizeOffset;
    const int colOffset = type == "1D" ? 0 : xSizeOffset;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const auto i = qint64(r) * cols + c;
            if (i >= values.size()) return;
            auto *item = table->item(r + rowOffset, c + colOffset);
            if (!item) continue;
            bool ok = false;
            const double value = values.at(i).toDouble(&ok);
            const QColor color = ok ? mapCellColor(definition, value, mapIndex) : QColor();
            item->setBackground(color.isValid() ? QBrush(color) : QBrush());
            item->setForeground(color.isValid() ? QBrush(Qt::black) : QBrush());
        }
    }
}

CalibrationMaps::CalibrationMaps(QWidget *parent)
    : QWidget(parent), ui(new Ui::CalibrationMaps)
{
    ui->setupUi(this);
    // Reuse the original calibration-map form, labels, and axis layout.
    // A lazy QTableView replaces the eager QTableWidget only in the inspector.
    delete ui->mapDataTableWidget;
    ui->mapDataTableWidget = nullptr;
    embeddedTable = new QTableView(this);
    embeddedTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    embeddedTable->setWordWrap(false);
    embeddedTable->setStyleSheet("QTableView::item { padding: 1px 3px }");
    embeddedTable->setItemDelegate(new CalibrationSelectionDelegate(embeddedTable));
    embeddedTable->horizontalHeader()->hide();
    embeddedTable->verticalHeader()->hide();
    embeddedTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    embeddedTable->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    embeddedTable->horizontalHeader()->setResizeContentsPrecision(256);
    embeddedTable->horizontalHeader()->setMinimumSectionSize(1);
    embeddedTable->verticalHeader()->setMinimumSectionSize(1);
    ui->horizontalLayout_2->addWidget(embeddedTable, 1);
    ui->verticalLayout->setStretch(2, 1);
    embeddedYAxis = new VerticalLabel(this);
    embeddedYAxis->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Maximum);
    ui->horizontalLayout_2->insertWidget(0, embeddedYAxis);
    ui->mapNameLabel->setTextFormat(Qt::PlainText);
    ui->mapNameLabel->setWordWrap(true);
    ui->mapNameLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    ui->xScaleUnitsLabel->setTextFormat(Qt::PlainText);
    ui->mapDataUnitsLabel->setTextFormat(Qt::PlainText);
    setInspectorLabels({}, {}, {});
    QFont font = embeddedTable->font();
    font.setPointSize(9);
    setInspectorFont(font);
}

QLabel *CalibrationMaps::inspectorTitle() const { return ui->mapNameLabel; }

void CalibrationMaps::setInspectorLabels(const QString &x, const QString &y, const QString &units)
{
    ui->xScaleUnitsLabel->setText(x);
    ui->xScaleUnitsLabel->setVisible(!x.isEmpty());
    embeddedYAxis->setText(y);
    embeddedYAxis->setVisible(!y.isEmpty());
    ui->mapDataUnitsLabel->setText(units);
    ui->mapDataUnitsLabel->setVisible(!units.isEmpty());
}

void CalibrationMaps::setInspectorFont(const QFont &font)
{
    if (!embeddedTable) return;
    const bool changed = embeddedTable->font() != font;
    embeddedTable->setFont(font);
    embeddedTable->horizontalHeader()->setFont(font);
    embeddedTable->verticalHeader()->setFont(font);
    for (QLabel *label : {ui->mapNameLabel, ui->xScaleUnitsLabel,
                          static_cast<QLabel *>(embeddedYAxis), ui->mapDataUnitsLabel}) {
        label->setFont(font);
    }
    // Also set defaults for models that are opened after changing the option.
    const QFontMetrics metrics(font);
    embeddedTable->verticalHeader()->setDefaultSectionSize(metrics.height() + 5);
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
    embeddedTable->horizontalHeader()->setDefaultSectionSize(metrics.horizontalAdvance(QStringLiteral("000000")) + 8);
#else
    embeddedTable->horizontalHeader()->setDefaultSectionSize(metrics.width(QStringLiteral("000000")) + 8);
#endif
    if (changed) resizeInspectorCells();
    embeddedTable->viewport()->update();
}

void CalibrationMaps::resizeInspectorCells()
{
    if (!embeddedTable || !embeddedTable->model()) return;
    // Exact content sizing for normal maps; sample large maps to bound ROM reads.
    const int rows = embeddedTable->model()->rowCount();
    const int cols = embeddedTable->model()->columnCount();
    if (qint64(rows) * cols <= 16384) {
        embeddedTable->horizontalHeader()->setResizeContentsPrecision(-1);
        embeddedTable->resizeColumnsToContents();
        embeddedTable->resizeRowsToContents();
    } else {
        embeddedTable->horizontalHeader()->setResizeContentsPrecision(256);
        // Default sizes follow the selected font; never scan an entire huge ROM.
        if (cols <= 256) embeddedTable->resizeColumnsToContents();
    }
}

