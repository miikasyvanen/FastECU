#ifndef BOOT_BLOCK_GUARD_H
#define BOOT_BLOCK_GUARD_H

/*
 * Boot block guard for the Denso external-kernel flashers (MC68HC16Y5, SH7054 / SH7055 / SH7058 / SH7059 ECUs and TCUs).
 *
 * The ECU's / TCU's own bootloader lives in the first flash blocks (denso_boot_area_end() in kernelmemorymodels.h). A bad image or a
 * power loss while those blocks are erased or written leaves a unit that can no longer enter its bootloader (bench / BDM recovery).
 * Patched or different ROMs can still change them, so a write is not refused: after the block compare, a write that would change
 * any of them asks the user first. A test write erases nothing and only logs it.
 */

#include <QMessageBox>
#include <QString>
#include <QWidget>

#include <kernelmemorymodels.h>

/* The changed blocks inside the boot area, as "0 (0x00000000-0x00000FFF), 3 (...)"; empty when there are none. */
static inline QString boot_blocks_changed(const struct flashdev_t *fd, const int *modified)
{
    const uint32_t end = denso_boot_area_end(fd);
    QString list;
    for (unsigned i = 0; i < fd->numblocks; i++)
    {
        if (!modified[i] || fd->fblocks[i].start >= end)
            continue;
        if (!list.isEmpty())
            list += ", ";
        list += QString("%1 (0x%2-0x%3)").arg(i)
                    .arg(QString::number(fd->fblocks[i].start, 16).toUpper().rightJustified(8, '0'))
                    .arg(QString::number(fd->fblocks[i].start + fd->fblocks[i].len - 1, 16).toUpper().rightJustified(8, '0'));
    }
    return list;
}

/* Asks whether to write when the boot area changes. true = go on (also when nothing there changes). */
static inline bool confirm_boot_block_write(QWidget *parent, const QString &blocks, bool test_write)
{
    if (blocks.isEmpty() || test_write)
        return true;
    QMessageBox box(QMessageBox::Warning, QObject::tr("Boot blocks will be written"),
                    QObject::tr("The image differs from the ECU in the boot blocks:\n\n%1\n\n"
                                "These blocks hold the ECU's own bootloader. If they are written with a wrong image, or the power "
                                "is lost while they are erased or written, the ECU can no longer be connected to and needs bench "
                                "(BDM) recovery.\n\n"
                                "Write them only when the image is meant to change them (for example a patched or different ROM). "
                                "Write anyway?").arg(blocks),
                    QMessageBox::Yes | QMessageBox::Cancel, parent);
    box.setDefaultButton(QMessageBox::Cancel);
    box.button(QMessageBox::Yes)->setText(QObject::tr("Write anyway"));
    return box.exec() == QMessageBox::Yes;
}

#endif // BOOT_BLOCK_GUARD_H
