#include "calibration_treewidget.h"
#include <QSignalBlocker>
#include <QSet>

CalibrationTreeWidget::CalibrationTreeWidget()
{

}

QTreeWidget *CalibrationTreeWidget::buildCalibrationFilesTree(int ecuCalDefIndex, QTreeWidget *filesTreeWidget, FileActions::EcuCalDefStructure *ecuCalDef)
{
    QString filename(ecuCalDef->FileName);

    /**************************
     * Create files tree
     *************************/
    QTreeWidget *calFilesTree = filesTreeWidget;
    calFilesTree->setAnimated(true);
    calFilesTree->setFocusPolicy(Qt::NoFocus);
    //calFilesTree->setStyleSheet("QListView::item:selected {background : transparent; border: solid 2px red;}");
    QFont filesItemFont;
    filesItemFont.setPixelSize(14);
    calFilesTree->setFont(filesItemFont);

    QTreeWidgetItem *topLevelFilesTreeItem = new QTreeWidgetItem();
    topLevelFilesTreeItem->setText(2, QString::number(ecuCalDefIndex));
    topLevelFilesTreeItem->setCheckState(0, Qt::Unchecked);
    topLevelFilesTreeItem->setFirstColumnSpanned(true);
    calFilesTree->addTopLevelItem(topLevelFilesTreeItem);

    topLevelFilesTreeItem->setText(0, filename);
    if (ecuCalDef->IdList.length())
        topLevelFilesTreeItem->setText(1, ecuCalDef->IdList.at(0));
    calFilesTree->expandItem(topLevelFilesTreeItem);

    for (int i = 0; i < calFilesTree->topLevelItemCount(); i++)
    {
        calFilesTree->topLevelItem(i)->setCheckState(0, Qt::Unchecked);
        calFilesTree->topLevelItem(i)->setSelected(false);
    }
    topLevelFilesTreeItem->setSelected(true);
    topLevelFilesTreeItem->setCheckState(0, Qt::Checked);

    return calFilesTree;
}

QTreeWidget *CalibrationTreeWidget::buildCalibrationDataTree(QTreeWidget *dataTreeWidget, FileActions::EcuCalDefStructure *ecuCalDef)
{
    bool treeCategoryCreated = false;

    /**************************
     * Create data tree
     *************************/
    dataTreeWidget->clear();

    QTreeWidget *calDataTree = dataTreeWidget;

    calDataTree->setAnimated(true);
    calDataTree->setFocusPolicy(Qt::NoFocus);

    QFont dataItemFont;
    dataItemFont.setPixelSize(12);
    calDataTree->setFont(dataItemFont);

    // If OEM ecu file, add ROM info
    if (ecuCalDef->RomInfo.length())
    {
        QTreeWidgetItem * topLevelDataTreeItem = new QTreeWidgetItem();
        topLevelDataTreeItem->setText(0, "ROM Info");
        calDataTree->addTopLevelItem(topLevelDataTreeItem);
        if (ecuCalDef->RomInfoExpanded == "1")
            topLevelDataTreeItem->setExpanded(true);

        for (int i = 0; i < ecuCalDef->RomInfo.length(); i++)
        {
            emit LOG_D("Set " + ecuCalDef->RomInfoStrings.at(i) + ": " + ecuCalDef->RomInfo.at(i), true, true);
            QTreeWidgetItem * item = new QTreeWidgetItem();
            item->setText(0, ecuCalDef->RomInfoStrings.at(i) + ": " + ecuCalDef->RomInfo.at(i));
            calDataTree->topLevelItem(0)->addChild(item);
        }
        if (!ecuCalDef->checksumProfileStatus.isEmpty()) {
            const auto addInfo = [topLevelDataTreeItem](const QString &label, const QString &value, bool dynamic) {
                if (value.isEmpty() && !dynamic)
                    return;
                QTreeWidgetItem *item = new QTreeWidgetItem(topLevelDataTreeItem);
                item->setText(0, label + ": " + value);
            };
            addInfo(QObject::tr("XML flash method"), ecuCalDef->definitionFlashMethod, false);
            addInfo(QObject::tr("XML checksum module"), ecuCalDef->definitionChecksumModule, false);
            addInfo(QObject::tr("Checksum profile protocol (expected)"), ecuCalDef->checksumProfileProtocol, true);
            addInfo(QObject::tr("Checksum algorithm"), ecuCalDef->checksumProfileAlgorithm, true);
            addInfo(QObject::tr("Checksum (current ROM bytes)"), ecuCalDef->checksumProfileStatus, true);
        }
    }

    for (int j = 0; j < ecuCalDef->NameList.count(); j++)
    {
        //emit LOG_D("Check map: " + ecuCalDef->NameList[j] + " in category: " + ecuCalDef->CategoryList[j], true, true);
        if (ecuCalDef->CategoryList[j] != "" && ecuCalDef->CategoryList[j] != " ")
        {
            //emit LOG_D("Map category: " + ecuCalDef->CategoryList[j], true, true);
            if (ecuCalDef->NameList[j] != "" && ecuCalDef->NameList[j] != " ")
            {
                //emit LOG_D("Map: " + ecuCalDef->NameList[j], true, true);
                treeCategoryCreated = false;
                for (int i = 0; i < calDataTree->topLevelItemCount(); i++){
                    if (calDataTree->topLevelItem(i)->text(0) == ecuCalDef->CategoryList[j]){
                        treeCategoryCreated = true;
                    }
                }
                if (!treeCategoryCreated)
                {
                    //emit emit LOG_D("Create category: " + ecuCalDef->CategoryList[j], true, true);
                    QTreeWidgetItem * topLevelDataTreeItem = new QTreeWidgetItem();
                    topLevelDataTreeItem->setText(0, ecuCalDef->CategoryList[j]);
                    calDataTree->addTopLevelItem(topLevelDataTreeItem);
                    //treeChildCreated = false;
                    if (ecuCalDef->CategoryExpandedList.at(j) == "1")
                        topLevelDataTreeItem->setExpanded(true);
                }
                for (int i = 0; i < calDataTree->topLevelItemCount(); i++){
                    if (calDataTree->topLevelItem(i)->text(0) == ecuCalDef->CategoryList[j]){
                        //emit LOG_D("Add map: " + ecuCalDef->NameList[j] + " to category: " + ecuCalDef->CategoryList[j], true, true);
                        QTreeWidgetItem * item = new QTreeWidgetItem();
                        if (ecuCalDef->TypeList[j] == "1D" || ecuCalDef->TypeList[j] == "Selectable" || (ecuCalDef->YSizeList.at(j).toInt() == 1 && ecuCalDef->XSizeList.at(j).toInt() == 1))
                            item->setIcon(0, QIcon(":/icons/1D-64.png"));
                        else if (ecuCalDef->TypeList[j] == "2D")
                            item->setIcon(0, QIcon(":/icons/2D-64.png"));
                        else if (ecuCalDef->TypeList[j] == "3D")
                            item->setIcon(0, QIcon(":/icons/3D-64.png"));
                        if (ecuCalDef->VisibleList.at(j) == "1")
                            item ->setCheckState(0,Qt::Checked);
                        else
                            item ->setCheckState(0,Qt::Unchecked);
                        item->setText(0, ecuCalDef->NameList[j]);
                        item->setText(1, QString::number(j));
                        calDataTree->topLevelItem(i)->addChild(item);
                        item->setToolTip(0, ecuCalDef->NameList[j] + ecuCalDef->DescriptionList[j]);
                    }
                }
            }
        }
    }

    refreshModifiedMaps(calDataTree, ecuCalDef);
    return calDataTree;
}

void CalibrationTreeWidget::refreshModifiedMaps(QTreeWidget *tree, const FileActions::EcuCalDefStructure *cal)
{
    // Definitions are resolved by unique table name. The rich table list is
    // not index-aligned with the legacy map list (unsupported layouts may
    // be skipped there). Only mark maps with verified normalized geometry.
    QSet<QString> modified;
    const auto &journal = cal->documentHistory;
    const auto &current = cal->FullRomData;
    const auto &saved = journal.saved;
    if (journal.initialized && current.size() == saved.size() && current != saved &&
        cal->inspectorIdentityValid(current) && cal->inspectorIdentityValid(saved))
    {
        const auto *now = reinterpret_cast<const unsigned char *>(current.constData());
        const auto *before = reinterpret_cast<const unsigned char *>(saved.constData());
        for (const auto &map : cal->inspectorTables)
            if (rom_inspector::spanModified(map.data.layout, now, before, current.size()) ||
                rom_inspector::spanModified(map.x.layout, now, before, current.size()) ||
                rom_inspector::spanModified(map.y.layout, now, before, current.size()))
                modified.insert(QString::fromStdString(map.name));
    }
    // Keep expansion, selection and check states intact; do not rebuild
    // the tree or rely on displayed numeric precision to detect changes.
    const QSignalBlocker blocker(tree);
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        auto *category = tree->topLevelItem(i);
        bool categoryModified = false;
        for (int j = 0; j < category->childCount(); ++j)
        {
            auto *item = category->child(j);
            bool ok = false;
            const int index = item->text(1).toInt(&ok);
            if (!ok || index < 0 || index >= cal->NameList.size()) continue;
            const bool dirty = modified.contains(cal->NameList.at(index));
            QFont font = item->font(0);
            if (font.bold() != dirty) { font.setBold(dirty); item->setFont(0, font); }
            categoryModified |= dirty;
        }
        QFont font = category->font(0);
        if (font.bold() != categoryModified) { font.setBold(categoryModified); category->setFont(0, font); }
    }
}

void CalibrationTreeWidget::refreshChecksumStatus(QTreeWidget *tree, const FileActions::EcuCalDefStructure *cal)
{
    if (!tree->topLevelItemCount() || cal->checksumProfileStatus.isEmpty()) return;
    auto *info = tree->topLevelItem(0);
    if (info->text(0) != "ROM Info") return;
    const QSignalBlocker blocker(tree);
    const auto update = [info](const QString &label, const QString &value) {
        const QString prefix = label + ": ";
        for (int i = 0; i < info->childCount(); ++i) {
            auto *item = info->child(i);
            if (item->text(0).startsWith(prefix)) {
                item->setText(0, prefix + value);
                return;
            }
        }
    };
    update(QObject::tr("Checksum profile protocol (expected)"), cal->checksumProfileProtocol);
    update(QObject::tr("Checksum algorithm"), cal->checksumProfileAlgorithm);
    update(QObject::tr("Checksum (current ROM bytes)"), cal->checksumProfileStatus);
}

void *CalibrationTreeWidget::calibrationDataTreeWidgetItemExpanded(FileActions::EcuCalDefStructure *ecuCalDef, QString categoryName)
{
    for (int i = 0; i < ecuCalDef->CategoryList.count(); i++)
    {
        if (ecuCalDef->CategoryList.at(i) == categoryName)
            ecuCalDef->CategoryExpandedList.replace(i, "1");
    }
    if (categoryName == "ROM Info")
        ecuCalDef->RomInfoExpanded = "1";

    return NULL;
}

void *CalibrationTreeWidget::calibrationDataTreeWidgetItemCollapsed(FileActions::EcuCalDefStructure *ecuCalDef, QString categoryName)
{
    for (int i = 0; i < ecuCalDef->CategoryList.count(); i++)
    {
        if (ecuCalDef->CategoryList.at(i) == categoryName)
            ecuCalDef->CategoryExpandedList.replace(i, "0");
    }
    if (categoryName == "ROM Info")
        ecuCalDef->RomInfoExpanded = "0";

    return NULL;
}
