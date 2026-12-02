#ifndef OPTIONSDIALOG_H
#define OPTIONSDIALOG_H

#include <QtCore>
#include <QDialog>
#include <QHash>
#include <QColor>
#include <QFont>
#include <QPalette>

namespace Ui {
    class OptionsDialog;
}

// One set of defaults for persisted settings and the live Options preview.
struct HexEditorPreferences
{
    bool addressArea = true, asciiArea = true, barArea = true;
    bool highlighting = true, overwriteMode = true, readOnly = false;
    bool hexCaps = true;
    int addressWidth = 4, bytesPerLine = 16;
    QFont font = defaultFont();
    QFont tableFont = defaultTableFont();
    QHash<QString, QColor> colors;

    static QFont defaultFont();
    static QFont defaultTableFont();
    static HexEditorPreferences load();
    bool save() const;
    QColor color(const QString &key, const QPalette &palette) const;
};

class OptionsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit OptionsDialog(QWidget *parent = 0);
    ~OptionsDialog();
    Ui::OptionsDialog *ui;
    void show();
    HexEditorPreferences preferences() const;

signals:
    void previewChanged();

protected:
    void changeEvent(QEvent *event) override;

public slots:
    void accept() override;

private slots:
    void on_pbHighlightingColor_clicked();
    void on_pbAddressAreaColor_clicked();
    void on_pbAddressFontColor_clicked();
    void on_pbAsciiAreaColor_clicked();
    void on_pbAsciiFontColor_clicked();
    void on_pbHexFontColor_clicked();
    void on_pbSelectionColor_clicked();
    void on_pbWidgetFont_clicked();
    void on_pbTableFont_clicked();

private:
    void readSettings();
    void setColor(QWidget *widget, QColor color);
    void setCustomColor(QWidget *widget, QColor color);
    void resetThemeColors();
    void refreshThemeSwatches();
    QHash<QString, QWidget *> swatches;
    HexEditorPreferences stored;
    QHash<QString, QColor> overrides;
};

#endif // OPTIONSDIALOG_H
