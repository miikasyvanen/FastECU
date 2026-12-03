#ifndef FASTECU_APPEARANCE_H
#define FASTECU_APPEARANCE_H

#include <QApplication>
#include <QStyle>
#include <QStyleFactory>
#include <QPalette>
#include <QColor>
#include <QVariant>
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QStyleHints>
#endif
#include <cmath>

namespace appearance {
inline QString themeName(const QString &value)
{
    return value == "light" || value == "dark" ? value : QStringLiteral("system");
}
inline QString tablePaletteName(const QString &value)
{
    return value == "clouds" ? value : QStringLiteral("default");
}
inline bool clouds()
{
    return qApp && qApp->property("fastecuTablePalette").toString() == "clouds";
}
inline void setTablePalette(const QString &value)
{
    qApp->setProperty("fastecuTablePalette", tablePaletteName(value));
}
inline QPalette forcedPalette(bool dark)
{
    const QColor window(dark ? "#242424" : "#f0f0f0");
    const QColor base(dark ? "#181818" : "#ffffff");
    const QColor button(dark ? "#353535" : "#e8e8e8");
    const QColor text(dark ? "#eeeeee" : "#202020");
    const QColor highlight(dark ? "#3478bb" : "#2469ad");
    QPalette p(button, window);
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor(dark ? "#2b2b2b" : "#e8edf2"));
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::ToolTipBase, base);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Highlight, highlight);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Link, QColor(dark ? "#80bfff" : "#165b9d"));
    p.setColor(QPalette::LinkVisited, QColor(dark ? "#c6a5eb" : "#7141a0"));
#if QT_VERSION >= QT_VERSION_CHECK(5, 12, 0)
    p.setColor(QPalette::PlaceholderText, QColor(dark ? "#a0a0a0" : "#666666"));
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::Accent, highlight);
#endif
    const QColor disabled(dark ? "#909090" : "#777777");
    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, disabled);
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor(dark ? "#444444" : "#cccccc"));
    p.setColor(QPalette::Disabled, QPalette::HighlightedText, text);
    return p;
}
inline void applyTheme(const QString &value)
{
    const QString mode = themeName(value);
    const QString previous = qApp->property("fastecuTheme").toString();
    if (previous == mode) return;
    if (previous.isEmpty())
        qApp->setProperty("fastecuSystemStyle", QApplication::style()->objectName());
    qApp->setProperty("fastecuTheme", mode);
    if (mode == "system") {
        if (previous.isEmpty()) return; // leave the initial native style and palette untouched
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        qApp->styleHints()->unsetColorScheme();
#endif
        // Clear explicit palette roles, allowing future system changes to propagate.
        QApplication::setPalette(QPalette());
        const QString nativeStyle = qApp->property("fastecuSystemStyle").toString();
        if (QApplication::style()->objectName() != nativeStyle)
            QApplication::setStyle(nativeStyle);
        QApplication::setPalette(QPalette());
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    qApp->styleHints()->setColorScheme(mode == "dark" ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
#endif
    // Fusion honors explicit palette roles even if the native theme engine cannot.
    if (QApplication::style()->objectName().compare(QStringLiteral("Fusion"), Qt::CaseInsensitive) != 0)
        QApplication::setStyle(QStringLiteral("Fusion"));
    QApplication::setPalette(forcedPalette(mode == "dark"));
}

inline QColor rangeColor(double value, double lo, double hi, bool useClouds)
{
    if (!std::isfinite(value) || !std::isfinite(lo) || !std::isfinite(hi) || hi < lo || (useClouds && hi == lo))
        return {};
    // Default retains the legacy red-to-blue HSV ramp. A flat map is red.
    const double t = hi == lo ? 0.0 : qBound(0.0, (value - lo) / (hi - lo), 1.0);
    if (!std::isfinite(t)) return {};
    if (useClouds)
        return QColor(qRound(86 + 169*t), qRound(185 + 70*t), 255);
    return QColor::fromHsvF(t * (210.0 / 360.0), 0.85, 0.85);
}
inline QColor rangeColor(double value, const QString &minimum, const QString &maximum, bool useClouds)
{
    bool minOk = false, maxOk = false;
    const double lo = minimum.toDouble(&minOk), hi = maximum.toDouble(&maxOk);
    return minOk && maxOk ? rangeColor(value, lo, hi, useClouds) : QColor();
}
}
#endif
