
#include <QColorDialog>
#include <QFontDialog>
#include <QApplication>
#include <QEvent>
#include <QPushButton>
#include <QCheckBox>
#include <QSpinBox>
#include <QSignalBlocker>
#include <QMessageBox>
#include "hex_colors.h"

#include "optionsdialog.h"
#include "ui_optionsdialog.h"

QFont HexEditorPreferences::defaultFont()
{
#ifdef Q_OS_WIN
    return QFont("Consolas", 10);
#else
    return QFont("Monospace", 10);
#endif
}

QFont HexEditorPreferences::defaultTableFont()
{
    QFont font;
    font.setPointSize(9);
    return font;
}

HexEditorPreferences HexEditorPreferences::load()
{
    QSettings settings;
    HexEditorPreferences p;
    p.addressArea = settings.value("AddressArea", true).toBool();
    p.asciiArea = settings.value("AsciiArea", true).toBool();
    p.barArea = settings.value("BarArea", true).toBool();
    p.highlighting = settings.value("Highlighting", true).toBool();
    p.overwriteMode = settings.value("OverwriteMode", true).toBool();
    p.readOnly = settings.value("ReadOnly", false).toBool();
    p.hexCaps = settings.value("HexCaps", true).toBool();
    p.addressWidth = qBound(1, settings.value("AddressAreaWidth", 4).toInt(), 8);
    const int columns = settings.value("BytesPerLine", 16).toInt();
    p.bytesPerLine = columns > 0 ? qBound(1, columns, 32) : 16;
    const int tableSize = settings.value("TableFontSize", 9).toInt();
    p.tableFont.setPointSize(tableSize > 0 ? qBound(6, tableSize, 24) : 9);
    const QFont tableFont = settings.value("TableFont", p.tableFont).value<QFont>();
    if (tableFont.pointSize() > 0 || tableFont.pixelSize() > 0) p.tableFont = tableFont;
    const QFont font = settings.value("WidgetFont", defaultFont()).value<QFont>();
    if (font.pointSize() > 0 || font.pixelSize() > 0) p.font = font;
    for (const QString &key : hex_colors::keys()) {
        const QColor custom = settings.value(key).value<QColor>();
        if (custom.isValid()) p.colors.insert(key, custom);
    }
    return p;
}

bool HexEditorPreferences::save() const
{
    QSettings settings;
    settings.setValue("AddressArea", addressArea);
    settings.setValue("AsciiArea", asciiArea);
    settings.setValue("BarArea", barArea);
    settings.setValue("Highlighting", highlighting);
    settings.setValue("OverwriteMode", overwriteMode);
    settings.setValue("ReadOnly", readOnly);
    settings.setValue("AddressAreaWidth", addressWidth);
    settings.setValue("BytesPerLine", bytesPerLine);
    settings.setValue("TableFont", tableFont);
    settings.remove("TableFontSize");
    settings.setValue("WidgetFont", font);
    for (const QString &key : hex_colors::keys()) {
        if (colors.contains(key)) settings.setValue(key, colors.value(key));
        else settings.remove(key);
    }
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QColor HexEditorPreferences::color(const QString &key, const QPalette &palette) const
{
    return colors.value(key, hex_colors::themeDefault(key, palette));
}

OptionsDialog::OptionsDialog(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::OptionsDialog)
{
    ui->setupUi(this);
    setWindowModality(Qt::ApplicationModal);
    swatches = {{"HighlightingColor", ui->lbHighlightingColor}, {"SelectionColor", ui->lbSelectionColor},
                {"AddressAreaColor", ui->lbAddressAreaColor}, {"AddressFontColor", ui->lbAddressFontColor},
                {"AsciiAreaColor", ui->lbAsciiAreaColor}, {"AsciiFontColor", ui->lbAsciiFontColor},
                {"HexFontColor", ui->lbHexFontColor}};
    ui->pbHighlightingColor->setToolTip(tr("Unsaved bytes relative to the last saved image. In Compare, a colored underline marks bytes that also differ from the other ROM."));
    ui->cbHighlighting->setToolTip(tr("Show unsaved byte changes independently of ROM comparison differences."));
    auto *reset = ui->buttonBox->addButton(tr("Reset to theme defaults"), QDialogButtonBox::ResetRole);
    reset->setObjectName("resetThemeColors");
    reset->setToolTip(tr("Reset HEX colors only. Font and layout settings are kept. OK saves; Cancel restores."));
    connect(reset, &QPushButton::clicked, this, &OptionsDialog::resetThemeColors);
    for (auto *box : {ui->cbAddressArea, ui->cbAsciiArea, ui->cbBarArea, ui->cbHighlighting,
                      ui->cbOverwriteMode, ui->cbReadOnly})
        connect(box, &QCheckBox::toggled, this, &OptionsDialog::previewChanged);
    for (auto *spin : {ui->sbAddressAreaWidth, ui->sbBytesPerLine})
        connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this, &OptionsDialog::previewChanged);
    readSettings();
}

OptionsDialog::~OptionsDialog()
{
    delete ui;
}

void OptionsDialog::show()
{
    if (isVisible()) { raise(); activateWindow(); return; }
    readSettings();
    QDialog::show();
}

void OptionsDialog::accept()
{
    if (!preferences().save()) {
        QMessageBox::warning(this, tr("HEX Editor"), tr("Could not save HEX Editor preferences."));
        return;
    }
    QDialog::accept();
}

void OptionsDialog::readSettings()
{
    // Loading the dialog must not emit intermediate previews.
    const QSignalBlocker blocker(this);
    stored = HexEditorPreferences::load();
    overrides = stored.colors;
    for (auto it = swatches.cbegin(); it != swatches.cend(); ++it)
        setColor(it.value(), stored.color(it.key(), QApplication::palette()));

    ui->cbAddressArea->setChecked(stored.addressArea);
    ui->cbAsciiArea->setChecked(stored.asciiArea);
    ui->cbBarArea->setChecked(stored.barArea);
    ui->cbHighlighting->setChecked(stored.highlighting);
    ui->cbOverwriteMode->setChecked(stored.overwriteMode);
    ui->cbReadOnly->setChecked(stored.readOnly);
    ui->leWidgetFont->setFont(stored.font);
    ui->sbAddressAreaWidth->setValue(stored.addressWidth);
    ui->sbBytesPerLine->setValue(stored.bytesPerLine);
    ui->leTableFont->setFont(stored.tableFont);
}

HexEditorPreferences OptionsDialog::preferences() const
{
    HexEditorPreferences p = stored;
    p.addressArea = ui->cbAddressArea->isChecked();
    p.asciiArea = ui->cbAsciiArea->isChecked();
    p.barArea = ui->cbBarArea->isChecked();
    p.highlighting = ui->cbHighlighting->isChecked();
    p.overwriteMode = ui->cbOverwriteMode->isChecked();
    p.readOnly = ui->cbReadOnly->isChecked();
    p.addressWidth = ui->sbAddressAreaWidth->value();
    p.bytesPerLine = ui->sbBytesPerLine->value();
    p.tableFont = ui->leTableFont->font();
    p.font = ui->leWidgetFont->font();
    p.colors = overrides;
    return p;
}

void OptionsDialog::setColor(QWidget *widget, QColor color)
{
    QPalette palette = widget->palette();
    palette.setColor(QPalette::Window, color.isValid() ? color : this->palette().color(QPalette::Text));
    widget->setPalette(palette);
    widget->setAutoFillBackground(true);
}

void OptionsDialog::setCustomColor(QWidget *widget, QColor color)
{
    if (!color.isValid()) return;
    const QString key = swatches.key(widget);
    if (!key.isEmpty()) overrides.insert(key, color);
    setColor(widget, color);
    emit previewChanged();
}

void OptionsDialog::refreshThemeSwatches()
{
    for (auto it = swatches.cbegin(); it != swatches.cend(); ++it)
        if (!overrides.contains(it.key())) setColor(it.value(), hex_colors::themeDefault(it.key(), QApplication::palette()));
}

void OptionsDialog::resetThemeColors()
{
    overrides.clear();
    refreshThemeSwatches();
    emit previewChanged();
}

void OptionsDialog::changeEvent(QEvent *event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange)
        refreshThemeSwatches();
}

void OptionsDialog::on_pbHighlightingColor_clicked()
{
    QColor color = QColorDialog::getColor(ui->lbHighlightingColor->palette().color(QPalette::Window), this);
    if (color.isValid())
        setCustomColor(ui->lbHighlightingColor, color);
}

void OptionsDialog::on_pbAddressAreaColor_clicked()
{
    QColor color = QColorDialog::getColor(ui->lbAddressAreaColor->palette().color(QPalette::Window), this);
    if (color.isValid())
        setCustomColor(ui->lbAddressAreaColor, color);
}

void OptionsDialog::on_pbAddressFontColor_clicked()
{
    QColor color = QColorDialog::getColor(ui->lbAddressFontColor->palette().color(QPalette::Window), this);
    if (color.isValid())
        setCustomColor(ui->lbAddressFontColor, color);
}

void OptionsDialog::on_pbAsciiAreaColor_clicked()
{
    QColor color = QColorDialog::getColor(ui->lbAsciiAreaColor->palette().color(QPalette::Window), this);
    if (color.isValid())
        setCustomColor(ui->lbAsciiAreaColor, color);
}

void OptionsDialog::on_pbAsciiFontColor_clicked()
{
    QColor color = QColorDialog::getColor(ui->lbAsciiFontColor->palette().color(QPalette::Window), this);
    if (color.isValid())
        setCustomColor(ui->lbAsciiFontColor, color);
}

void OptionsDialog::on_pbHexFontColor_clicked()
{
    QColor color = QColorDialog::getColor(ui->lbHexFontColor->palette().color(QPalette::Window), this);
    if (color.isValid())
        setCustomColor(ui->lbHexFontColor, color);
}

void OptionsDialog::on_pbSelectionColor_clicked()
{
    QColor color = QColorDialog::getColor(ui->lbSelectionColor->palette().color(QPalette::Window), this);
    if (color.isValid())
        setCustomColor(ui->lbSelectionColor, color);
}

void OptionsDialog::on_pbWidgetFont_clicked()
{
    bool ok;
    QFont font = QFontDialog::getFont(&ok, ui->leWidgetFont->font(), this);
    if (ok) {
        ui->leWidgetFont->setFont(font);
        emit previewChanged();
    }
}

void OptionsDialog::on_pbTableFont_clicked()
{
    bool ok;
    const QFont font = QFontDialog::getFont(&ok, ui->leTableFont->font(), this);
    if (ok) {
        ui->leTableFont->setFont(font);
        emit previewChanged();
    }
}
