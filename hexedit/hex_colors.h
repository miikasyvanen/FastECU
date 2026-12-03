#ifndef FASTECU_HEX_COLORS_H
#define FASTECU_HEX_COLORS_H
#include <QColor>
#include <QPalette>
#include <QStringList>

namespace hex_colors {
inline QStringList keys()
{
    return {"HighlightingColor", "SelectionColor", "AddressAreaColor", "AddressFontColor",
            "AsciiAreaColor", "AsciiFontColor", "HexFontColor", "BarAreaColor", "BarFontColor"};
}
inline QColor themeDefault(const QString &key, const QPalette &palette)
{
    if (key == "HighlightingColor") return QColor(139, 225, 188);
    if (key == "SelectionColor") return palette.color(QPalette::Highlight);
    if (key.endsWith("AreaColor")) return palette.color(QPalette::AlternateBase);
    return palette.color(QPalette::Text);
}

}
#endif
