#include "searchdialog.h"
#include "ui_searchdialog.h"

#include <QMessageBox>

SearchDialog::SearchDialog(QHexEdit *hexEdit, QWidget *parent) :
    QDialog(parent),
    ui(new Ui::SearchDialog)
{
  ui->setupUi(this);
  _hexEdit = hexEdit;
}

SearchDialog::~SearchDialog()
{
  delete ui;
}

qint64 SearchDialog::findFrom(qint64 from)
{
    if (_findBa.isEmpty() || from < 0 || from > _hexEdit->dataSize()) return -1;
    return ui->cbBackwards->isChecked()
        ? _hexEdit->lastIndexOf(_findBa, from)
        : _hexEdit->indexOf(_findBa, from);
}

qint64 SearchDialog::findNext()
{
    _findBa = getContent(ui->cbFindFormat->currentIndex(), ui->cbFind->currentText());
    qint64 from = _hexEdit->cursorPosition() / 2;
    if (!_findBa.isEmpty() && _hexEdit->selectionLength() == _findBa.size() &&
        _hexEdit->dataAt(_hexEdit->selectionBegin(), _findBa.size()) == _findBa)
        from = _hexEdit->selectionBegin() + (ui->cbBackwards->isChecked() ? 0 : _findBa.size());
    else if (ui->cbBackwards->isChecked() && from < _hexEdit->dataSize())
        ++from; // backward search uses an exclusive end offset
    return findFrom(from);
}

qint64 SearchDialog::replacementStart()
{
    if (!_findBa.isEmpty() && _hexEdit->selectionLength() == _findBa.size() &&
        _hexEdit->dataAt(_hexEdit->selectionBegin(), _findBa.size()) == _findBa)
        return _hexEdit->selectionBegin();
    return findNext();
}

void SearchDialog::on_pbFind_clicked()
{
    findNext();
}

bool SearchDialog::replacementAllowed(const QByteArray &replaceBa)
{
    if (_hexEdit->isReadOnly()) {
        QMessageBox::warning(this, tr("QHexEdit"), tr("The editor is read-only."));
        return false;
    }
    if (_hexEdit->documentMode() && replaceBa.size() != _findBa.size()) {
        QMessageBox::warning(this, tr("QHexEdit"), tr("A workspace ROM requires an equal-length replacement. Use the Raw Binary Editor to change the file size."));
        return false;
    }
    return !_findBa.isEmpty();
}

void SearchDialog::on_pbReplace_clicked()
{
    _findBa = getContent(ui->cbFindFormat->currentIndex(), ui->cbFind->currentText());
    const QByteArray replaceBa = getContent(ui->cbReplaceFormat->currentIndex(), ui->cbReplace->currentText());
    if (!replacementAllowed(replaceBa)) return;
    const qint64 idx = replacementStart();
    if (idx >= 0) replaceOccurrence(idx, replaceBa);
}

void SearchDialog::on_pbReplaceAll_clicked()
{
    _findBa = getContent(ui->cbFindFormat->currentIndex(), ui->cbFind->currentText());
    const QByteArray replaceBa = getContent(ui->cbReplaceFormat->currentIndex(), ui->cbReplace->currentText());
    if (!replacementAllowed(replaceBa)) return;
    if (_findBa == replaceBa) {
        QMessageBox::information(this, tr("QHexEdit"), tr("0 occurrences replaced."));
        return;
    }
    qint64 replaceCounter = 0;
    // Use explicit offsets, not the widget's clamped cursor at EOF/BOF.
    // In raw mode a deletion keeps the next offset at the removed match.
    const bool backwards = ui->cbBackwards->isChecked();
    qint64 idx = replacementStart();
    while (idx >= 0) {
        const int result = replaceOccurrence(idx, replaceBa);
        if (result == QMessageBox::Cancel) break;
        if (result == QMessageBox::Yes) ++replaceCounter;
        const qint64 next = backwards ? idx : idx + (result == QMessageBox::Yes ? replaceBa.size() : _findBa.size());
        idx = findFrom(next);
    }
    QMessageBox::information(this, tr("QHexEdit"), tr("%1 occurrences replaced.").arg(replaceCounter));
}

QByteArray SearchDialog::getContent(int comboIndex, const QString &input)
{
    QByteArray findBa;
    switch (comboIndex)
    {
        case 0:     // hex
            findBa = QByteArray::fromHex(input.toLatin1());
            break;
        case 1:     // text
            findBa = input.toUtf8();
            break;
    }
    return findBa;
}

int SearchDialog::replaceOccurrence(qint64 idx, const QByteArray &replaceBa)
{
    if (!replacementAllowed(replaceBa)) return QMessageBox::Cancel;
    if (_findBa == replaceBa) return QMessageBox::No;
    if (ui->cbPrompt->isChecked()) {
        const int result = QMessageBox::question(this, tr("QHexEdit"),
            tr("Replace occurrence?"), QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (result != QMessageBox::Yes) return result;
    }
    if (!_hexEdit->replaceMatch(idx, _findBa, replaceBa)) {
        QMessageBox::warning(this, tr("QHexEdit"), tr("Replacement rejected or the ROM changed. No further replacements were attempted."));
        return QMessageBox::Cancel;
    }
    return QMessageBox::Yes;
}
