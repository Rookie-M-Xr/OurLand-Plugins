#pragma once

#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QString>
#include <QStyle>
#include <QStyleFactory>
#include <QWidget>

namespace {
const char *kWindowQss = R"QSS(
ManageWindow {
    background: #EEF1F6;
    color: #1F2328;
    font-family: 'Microsoft YaHei UI';
}
QWidget#ManageSidebar {
    background: transparent;
}
QPushButton#ManageNav {
    background: transparent;
    color: #3A3F47;
    border: none;
    border-radius: 10px;
    text-align: left;
    padding: 8px 14px;
    font-family: 'Microsoft YaHei UI';
    font-size: 10.5pt;
}
QPushButton#ManageNav:hover {
    background: rgba(255,255,255,0.62);
}
QPushButton#ManageNav:checked {
    background: #FFFFFF;
    color: #1A1D22;
    font-weight: 600;
}
QFrame#ManageCard {
    background: transparent;
    border: none;
}
QLabel#ManageCardTitle {
    color: #1A1D22;
    background: transparent;
    font-family: 'Microsoft YaHei UI';
    font-size: 10.5pt;
    font-weight: 600;
}
QLabel#ManageCardHint {
    color: #6B7380;
    background: transparent;
    font-family: 'Microsoft YaHei UI';
    font-size: 9pt;
}
QLabel#ManageSourceName {
    color: #1A1D22;
    background: transparent;
    border: none;
    padding: 0px;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
}
QLabel#ManageSourceStatus, QLabel#ManageSourceNote, QLabel#ManageSourceSep {
    color: #6B7380;
    background: transparent;
    border: none;
    padding: 0px;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
}
QLabel#ManageSourceWarn {
    color: #C2563E;
    background: transparent;
    border: none;
    padding: 0px;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
}
QLabel#ManageStatusKey {
    color: #6B7380;
    background: transparent;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
}
QLabel#ManageStatusValue {
    color: #1A1D22;
    background: transparent;
    font-family: 'Microsoft YaHei UI';
    font-size: 10.5pt;
    font-weight: 600;
}
QLabel {
    color: #1A1D22;
    background: transparent;
    font-family: 'Microsoft YaHei UI';
}
/* Tooltips (QTipLabel, matched by the QToolTip selector) otherwise follow the
   system tooltip palette and can render as a dark block. Force a light card. */
QToolTip {
    background-color: #FFFFFF;
    color: #1A1D22;
    border: 1px solid #D5DAE3;
    padding: 4px 8px;
    font-family: 'Microsoft YaHei UI';
}
QCheckBox {
    color: #1A1D22;
    background: transparent;
    font-family: 'Microsoft YaHei UI';
    spacing: 8px;
}
QCheckBox::indicator {
    width: 16px;
    height: 16px;
    border: 1px solid #C5CAD3;
    border-radius: 4px;
    background: #FFFFFF;
}
QCheckBox::indicator:hover {
    border: 1px solid #3B82F6;
}
QCheckBox::indicator:checked {
    background: #3B82F6;
    border: 1px solid #2563EB;
    image: url(:/icons/checkbox-check.png);
}
QCheckBox::indicator:checked:hover {
    background: #2563EB;
    border: 1px solid #2563EB;
}
QComboBox {
    color: #1A1D22;
    background: #FFFFFF;
    border: 1px solid #D9DEE7;
    border-radius: 8px;
    padding: 4px 10px;
    padding-right: 26px;
    min-height: 22px;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
}
QComboBox:hover {
    border: 1px solid #C5CAD3;
}
QComboBox:on {
    border: 1px solid #3B82F6;
}
QComboBox::drop-down {
    subcontrol-origin: padding;
    subcontrol-position: top right;
    width: 22px;
    border: none;
    background: transparent;
}
QComboBox::down-arrow {
    image: url(:/icons/combo-down.png);
    width: 10px;
    height: 6px;
}
QComboBox QAbstractItemView {
    color: #1A1D22;
    background: #FFFFFF;
    border: none;
    outline: 0;
    padding: 0px;
    selection-background-color: #E8EEF8;
    selection-color: #1A1D22;
}
QComboBox QAbstractItemView::item {
    min-height: 28px;
    padding: 0px 8px;
    border: none;
    outline: 0;
    color: #1A1D22;
    background: transparent;
}
QComboBox QAbstractItemView::item:hover {
    background: #F2F4F8;
    color: #1A1D22;
    border: none;
}
QComboBox QAbstractItemView::item:selected,
QComboBox QAbstractItemView::item:selected:active,
QComboBox QAbstractItemView::item:selected:!active {
    background: #E8EEF8;
    color: #1A1D22;
    border: none;
}
QListWidget {
    background: transparent;
    border: none;
    color: #1A1D22;
    outline: 0;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
}
QListWidget::item {
    height: 36px;
    padding: 4px 8px;
    border-radius: 8px;
}
QListWidget::item:hover {
    background: #F2F4F8;
}
QListWidget::item:selected {
    background: #E8EEF8;
    color: #1A1D22;
}
QListWidget::item:disabled {
    color: #8A93A0;
}
QPushButton#ManageAction {
    background: #F4F6FA;
    color: #1A1D22;
    border: 1px solid #D9DEE7;
    border-radius: 8px;
    padding: 5px 14px;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
}
QPushButton#ManageAction:hover {
    background: #EBEEF4;
}
QPushButton#ManageAction:pressed {
    background: #E0E4EC;
}
QPushButton#ManageSegment {
    background: #F4F6FA;
    color: #3A3F47;
    border: 1px solid transparent;
    border-radius: 8px;
    padding: 7px 16px;
    font-family: 'Microsoft YaHei UI';
    font-size: 10pt;
}
QPushButton#ManageSegment:hover {
    background: #FFFFFF;
}
QPushButton#ManageSegment:checked {
    background: #FFFFFF;
    color: #1A1D22;
    border: 1px solid #3B82F6;
    font-weight: 600;
}
QWidget#ManageSegmentHost {
    background: #F4F6FA;
    border-radius: 10px;
}
QPushButton#ManageSwatch {
    border: 1px solid #C5CAD3;
    border-radius: 6px;
    padding: 0px;
    min-width: 36px;
    max-width: 36px;
    min-height: 24px;
    max-height: 24px;
}
QPushButton#ManageSwatch:hover {
    border: 1px solid #3B82F6;
}
QPushButton#ManageScheme {
    background: #F4F6FA;
    color: #3A3F47;
    border: 1px solid transparent;
    border-radius: 8px;
    padding: 6px 10px;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
}
QPushButton#ManageScheme:hover {
    background: #FFFFFF;
}
QPushButton#ManageScheme:checked {
    background: #FFFFFF;
    color: #1A1D22;
    border: 1px solid #3B82F6;
    font-weight: 600;
}
QScrollArea {
    background: transparent;
    border: none;
}
QScrollBar:vertical {
    background: transparent;
    width: 8px;
    margin: 4px 0;
}
QScrollBar::handle:vertical {
    background: #C5CAD3;
    border-radius: 4px;
    min-height: 24px;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0;
}
QSlider#ManageSlider {
    min-height: 32px;
    max-height: 32px;
    background: transparent;
}
QSlider#ManageSlider::groove:horizontal {
    height: 6px;
    background: transparent;
    border: none;
}
QSlider#ManageSlider::handle:horizontal {
    width: 24px;
    height: 16px;
    margin: -5px 0;
    background: transparent;
    border: none;
}
QSlider#ManageSlider::sub-page:horizontal {
    background: transparent;
}
QLabel#ManageSliderValue {
    color: #111318;
    background: transparent;
    font-family: 'Microsoft YaHei UI';
    font-size: 11pt;
    font-weight: 600;
    min-width: 56px;
}
QLineEdit#ManagePath {
    background: #FFFFFF;
    color: #1F2328;
    border: 1px solid #D9DEE7;
    border-radius: 8px;
    padding: 6px 10px;
    font-family: 'Microsoft YaHei UI';
    font-size: 9.5pt;
    selection-background-color: #D6E4FF;
}
)QSS";

QPalette manageLightPalette()
{
    QPalette pal;
    const QColor text(QStringLiteral("#1A1D22"));
    const QColor muted(QStringLiteral("#6B7380"));
    const QColor window(QStringLiteral("#EEF1F6"));
    const QColor base(QStringLiteral("#FFFFFF"));
    const QColor button(QStringLiteral("#F4F6FA"));
    const QColor highlight(QStringLiteral("#E8EEF8"));
    const QColor disabled(QStringLiteral("#8A93A0"));
    const auto groups = {QPalette::Active, QPalette::Inactive, QPalette::Disabled};
    for (QPalette::ColorGroup group : groups) {
        const QColor fg = (group == QPalette::Disabled) ? disabled : text;
        pal.setColor(group, QPalette::Window, window);
        pal.setColor(group, QPalette::WindowText, fg);
        pal.setColor(group, QPalette::Base, base);
        pal.setColor(group, QPalette::AlternateBase, button);
        pal.setColor(group, QPalette::Text, fg);
        pal.setColor(group, QPalette::Button, button);
        pal.setColor(group, QPalette::ButtonText, fg);
        pal.setColor(group, QPalette::Highlight, highlight);
        pal.setColor(group, QPalette::HighlightedText, text);
        pal.setColor(group, QPalette::ToolTipBase, base);
        pal.setColor(group, QPalette::ToolTipText, text);
        pal.setColor(group, QPalette::PlaceholderText, muted);
        pal.setColor(group, QPalette::Link, QColor(QStringLiteral("#3B82F6")));
        pal.setColor(group, QPalette::Light, QColor(QStringLiteral("#FFFFFF")));
        pal.setColor(group, QPalette::Midlight, QColor(QStringLiteral("#E4E8EF")));
        pal.setColor(group, QPalette::Mid, QColor(QStringLiteral("#D9DEE7")));
        pal.setColor(group, QPalette::Dark, QColor(QStringLiteral("#C5CAD3")));
        pal.setColor(group, QPalette::Shadow, muted);
    }
    return pal;
}

// Popup surfaces must be white. manageLightPalette() uses a gray Window
// color (#EEF1F6); painting that on the list or its viewport looks like
// a second inner pane.
QPalette manageComboPopupPalette()
{
    QPalette pal = manageLightPalette();
    const QColor bg(QStringLiteral("#FFFFFF"));
    const QColor text(QStringLiteral("#1A1D22"));
    const QColor highlight(QStringLiteral("#E8EEF8"));
    const auto groups = {QPalette::Active, QPalette::Inactive, QPalette::Disabled};
    for (QPalette::ColorGroup group : groups) {
        pal.setColor(group, QPalette::Window, bg);
        pal.setColor(group, QPalette::Base, bg);
        pal.setColor(group, QPalette::AlternateBase, bg);
        pal.setColor(group, QPalette::Button, bg);
        pal.setColor(group, QPalette::WindowText, text);
        pal.setColor(group, QPalette::Text, text);
        pal.setColor(group, QPalette::ButtonText, text);
        pal.setColor(group, QPalette::Highlight, highlight);
        pal.setColor(group, QPalette::HighlightedText, text);
    }
    return pal;
}
} // namespace

inline void applyManageLightTheme(QWidget *window)
{
    if (!window)
        return;
    static QStyle *fusion = []() -> QStyle * {
        QStyle *s = QStyleFactory::create(QStringLiteral("Fusion"));
        if (s)
            s->setParent(qApp);
        return s;
    }();
    const QPalette pal = manageLightPalette();
    window->setStyle(fusion ? fusion : QApplication::style());
    window->setPalette(pal);
    window->setStyleSheet(QString::fromUtf8(kWindowQss));
    const auto applyOne = [&pal](QWidget *w) {
        if (!w)
            return;
        if (fusion)
            w->setStyle(fusion);
        w->setPalette(pal);
    };
    applyOne(window);
    const auto kids = window->findChildren<QWidget *>();
    for (QWidget *w : kids)
        applyOne(w);
}
