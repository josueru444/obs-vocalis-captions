#pragma once

#include <QString>

namespace M3Theme {

// ── Material Design 3 dark palette ──────────────────────────────────────────
inline const QString ColorSurface = "#121318";
inline const QString ColorSurfaceLowest = "#0D0E13";
inline const QString ColorSurfaceLow = "#1A1B20";
inline const QString ColorSurfaceContainer = "#1E1F25";
inline const QString ColorSurfaceHigh = "#292A30";
inline const QString ColorSurfaceHighest = "#33353B";

inline const QString ColorOnSurface = "#E2E2E9";
inline const QString ColorOnSurfaceVariant = "#C4C6D0";
inline const QString ColorOutline = "#8E9099";
inline const QString ColorOutlineVariant = "#44474F";

inline const QString ColorPrimary = "#A8C7FA";
inline const QString ColorOnPrimary = "#042F65";
inline const QString ColorPrimaryContainer = "#1B4485";
inline const QString ColorOnPrimaryContainer = "#D3E3FD";
inline const QString ColorPrimaryHover = "#BDD3FB";
inline const QString ColorPrimaryPressed = "#8FB8F8";

inline const QString ColorSecondary = "#BCC7DB";
inline const QString ColorOnSecondary = "#253141";
inline const QString ColorSecondaryContainer = "#334B6B";
inline const QString ColorOnSecondaryContainer = "#CEE5FF";
inline const QString ColorSecondaryContainerHover = "#3E5778";
inline const QString ColorSecondaryContainerPressed = "#2A3F5A";

inline const QString ColorTertiary = "#D0BCFF";
inline const QString ColorOnTertiary = "#381E72";
inline const QString ColorTertiaryContainer = "#4F378B";
inline const QString ColorOnTertiaryContainer = "#EADDFF";

inline const QString ColorError = "#FFB4AB";
inline const QString ColorOnError = "#690005";
inline const QString ColorErrorContainer = "#93000A";
inline const QString ColorOnErrorContainer = "#FFDAD6";

inline const QString ColorSuccess = "#4ADE80";
inline const QString ColorSuccessContainer = "rgba(74, 222, 128, 0.15)";
inline const QString ColorSuccessBorder = "rgba(74, 222, 128, 0.30)";

inline const QString ColorWarning = "#FBBF24";
inline const QString ColorWarningContainer = "rgba(251, 191, 36, 0.15)";
inline const QString ColorWarningBorder = "rgba(251, 191, 36, 0.35)";

// Twitch brand accents (purple section)
inline const QString ColorTwitch = "#9146FF";
inline const QString ColorTwitchLight = "#BF94FF";
inline const QString ColorTwitchHover = "#A970FF";
inline const QString ColorTwitchPressed = "#7C3AED";
inline const QString ColorTwitchSurface = "#1A162B";
inline const QString ColorTwitchSurfaceHigh = "#241A38";
inline const QString ColorTwitchOutline = "#4A2F72";
inline const QString ColorTwitchOnSurface = "#F1E9FF";
inline const QString ColorTwitchOnSurfaceVariant = "#CDB9F2";

inline QString applyPalette(QString css)
{
    css.replace("@{surface}", ColorSurface);
    css.replace("@{surfaceLowest}", ColorSurfaceLowest);
    css.replace("@{surfaceLow}", ColorSurfaceLow);
    css.replace("@{surfaceContainer}", ColorSurfaceContainer);
    css.replace("@{surfaceHigh}", ColorSurfaceHigh);
    css.replace("@{surfaceHighest}", ColorSurfaceHighest);
    css.replace("@{onSurfaceVariant}", ColorOnSurfaceVariant);
    css.replace("@{onSurface}", ColorOnSurface);
    css.replace("@{outlineVariant}", ColorOutlineVariant);
    css.replace("@{outline}", ColorOutline);
    css.replace("@{onPrimaryContainer}", ColorOnPrimaryContainer);
    css.replace("@{primaryContainer}", ColorPrimaryContainer);
    css.replace("@{primaryHover}", ColorPrimaryHover);
    css.replace("@{primaryPressed}", ColorPrimaryPressed);
    css.replace("@{onPrimary}", ColorOnPrimary);
    css.replace("@{primary}", ColorPrimary);
    css.replace("@{onSecondaryContainer}", ColorOnSecondaryContainer);
    css.replace("@{secondaryContainerHover}", ColorSecondaryContainerHover);
    css.replace("@{secondaryContainerPressed}", ColorSecondaryContainerPressed);
    css.replace("@{secondaryContainer}", ColorSecondaryContainer);
    css.replace("@{onTertiaryContainer}", ColorOnTertiaryContainer);
    css.replace("@{tertiaryContainer}", ColorTertiaryContainer);
    css.replace("@{tertiary}", ColorTertiary);
    css.replace("@{onErrorContainer}", ColorOnErrorContainer);
    css.replace("@{errorContainer}", ColorErrorContainer);
    css.replace("@{onError}", ColorOnError);
    css.replace("@{error}", ColorError);
    css.replace("@{warningBorder}", ColorWarningBorder);
    css.replace("@{warningContainer}", ColorWarningContainer);
    css.replace("@{warning}", ColorWarning);
    css.replace("@{twitchOnSurfaceVariant}", ColorTwitchOnSurfaceVariant);
    css.replace("@{twitchOnSurface}", ColorTwitchOnSurface);
    css.replace("@{twitchSurfaceHigh}", ColorTwitchSurfaceHigh);
    css.replace("@{twitchSurface}", ColorTwitchSurface);
    css.replace("@{twitchOutline}", ColorTwitchOutline);
    css.replace("@{twitchHover}", ColorTwitchHover);
    css.replace("@{twitchPressed}", ColorTwitchPressed);
    css.replace("@{twitchLight}", ColorTwitchLight);
    css.replace("@{twitch}", ColorTwitch);
    return css;
}

// ── Shared widget stylesheet (dock + settings dialog) ───────────────────────
inline QString controlsStylesheet()
{
    // Keep each UTF-16 literal below MSVC's string literal size limit.
    QString stylesheet = QStringLiteral(R"(
        QWidget#vocalisDockRoot, QWidget#vocalisDock, QDialog#vocalisSettings {
            background-color: @{surface};
            color: @{onSurface};
        }
        QWidget#vocalisDock, QDialog#vocalisSettings {
            font-size: 9pt;
        }
        QLabel {
            color: @{onSurface};
        }
        QLabel#secondary {
            color: @{onSurfaceVariant};
        }
        QLabel#error {
            color: @{error};
        }
        QLabel#warningBanner {
            color: @{warning};
            background-color: @{warningContainer};
            border: 1px solid @{warningBorder};
            border-radius: 10px;
            padding: 7px 10px;
        }
        QLabel#emptyState {
            color: @{onSurfaceVariant};
            background-color: @{surfaceLow};
            border: 1px dashed @{outline};
            border-radius: 12px;
            padding: 14px 12px;
        }
        QWidget#statusBar {
            background-color: @{surfaceHigh};
            border: 1px solid @{outlineVariant};
            border-radius: 12px;
        }
        QWidget#statusBar QLabel {
            font-weight: 600;
        }
        QWidget#dockFooter {
            background-color: @{surfaceLow};
            border: 1px solid @{outlineVariant};
            border-radius: 12px;
        }
        QLabel#accountName {
            color: @{onSurface};
            font-weight: 600;
        }
        QGroupBox {
            background-color: @{surfaceLow};
            border: 1px solid @{outlineVariant};
            border-radius: 12px;
            margin-top: 14px;
            padding: 14px 10px 10px 10px;
            font-weight: 600;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            subcontrol-position: top left;
            left: 12px;
            top: 1px;
            padding: 0 4px;
            color: @{onSurface};
            font-weight: 600;
        }
        QGroupBox QLabel, QGroupBox QCheckBox, QGroupBox QComboBox {
            font-weight: 400;
        }
        QGroupBox#twitchSection {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
                                        stop:0 @{twitchSurfaceHigh}, stop:1 @{twitchSurface});
            border: 1px solid @{twitchOutline};
            border-left: 3px solid @{twitch};
        }
        QGroupBox#twitchSection::title {
            color: @{twitchLight};
        }
        QWidget#twitchPage {
            background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
                                        stop:0 @{twitchSurfaceHigh}, stop:1 @{twitchSurface});
            border-radius: 12px;
        }
        QLabel#twitchStatus {
            color: @{twitchOnSurface};
            background-color: @{twitchSurfaceHigh};
            border: 1px solid @{twitchOutline};
            border-radius: 9px;
            padding: 3px 8px;
            font-weight: 600;
        }
        QLabel#twitchHint {
            color: @{twitchOnSurfaceVariant};
        }
        QLabel#pairingCode {
            font-family: monospace;
            font-size: 16pt;
            font-weight: 700;
            color: @{onPrimaryContainer};
            background-color: @{primaryContainer};
            border: 1px solid @{primary};
            border-radius: 12px;
            padding: 10px;
        }
        QLabel#pairingCodeCompact {
            font-family: monospace;
            font-size: 11pt;
            font-weight: 700;
            color: @{onPrimaryContainer};
            background-color: @{primaryContainer};
            border-radius: 8px;
            padding: 3px 8px;
        }
        QScrollArea#dockScroll {
            background: transparent;
            border: none;
        }
        QScrollArea#dockScroll QWidget#qt_scrollarea_viewport {
            background-color: @{surface};
        }
        QScrollBar:vertical {
            background: transparent;
            width: 10px;
            margin: 2px 0;
        }
        QScrollBar::handle:vertical {
            background: @{outlineVariant};
            border-radius: 4px;
            min-height: 30px;
        }
        QScrollBar::handle:vertical:hover {
            background: @{outline};
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0;
        }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
            background: transparent;
        }
        QScrollBar:horizontal {
            background: transparent;
            height: 10px;
            margin: 0 2px;
        }
        QScrollBar::handle:horizontal {
            background: @{outlineVariant};
            border-radius: 4px;
            min-width: 30px;
        }
        QScrollBar::handle:horizontal:hover {
            background: @{outline};
        }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
            width: 0;
        }
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
            background: transparent;
        })");

    stylesheet += QStringLiteral(R"(
        QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox {
            color: @{onSurface};
            background-color: @{surfaceHighest};
            border: 1px solid @{outlineVariant};
            border-radius: 8px;
            padding: 5px 10px;
            min-height: 24px;
            selection-background-color: @{primaryContainer};
            selection-color: @{onPrimaryContainer};
        }
        QComboBox:hover, QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover {
            background-color: @{surfaceHigh};
            border-color: @{outline};
        }
        QComboBox:focus, QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus {
            border: 2px solid @{primary};
        }
        QComboBox {
            padding-right: 30px;
        }
        QComboBox::drop-down {
            subcontrol-origin: padding;
            subcontrol-position: top right;
            width: 28px;
            border-left: 1px solid @{outlineVariant};
            border-top-right-radius: 8px;
            border-bottom-right-radius: 8px;
            background: transparent;
        }
        QComboBox::down-arrow, QSpinBox::up-arrow, QSpinBox::down-arrow,
        QDoubleSpinBox::up-arrow, QDoubleSpinBox::down-arrow {
            image: none;
        }
        QSpinBox::up-button, QDoubleSpinBox::up-button,
        QSpinBox::down-button, QDoubleSpinBox::down-button {
            width: 28px;
            border-left: 1px solid @{outlineVariant};
            background: transparent;
        }
        QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover,
        QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover {
            background-color: @{surfaceHigh};
        }
        QComboBox QAbstractItemView {
            background-color: @{surfaceHigh};
            color: @{onSurface};
            border: 1px solid @{outline};
            border-radius: 10px;
            selection-background-color: @{primaryContainer};
            selection-color: @{onPrimaryContainer};
            padding: 4px;
            outline: none;
        }
        QComboBox QAbstractItemView::item {
            min-height: 28px;
            padding-left: 6px;
        }
        QComboBox QAbstractItemView::item:hover:!selected {
            background-color: @{surfaceHighest};
        }
        QComboBox QAbstractItemView::item:selected {
            background-color: @{primaryContainer};
            color: @{onPrimaryContainer};
        }
        QPushButton, QToolButton {
            color: @{onSecondaryContainer};
            background-color: @{secondaryContainer};
            border: 1px solid transparent;
            border-radius: 18px;
            padding: 6px 14px;
            min-height: 24px;
            font-weight: 600;
        }
        QPushButton:hover, QToolButton:hover {
            background-color: @{secondaryContainerHover};
        }
        QPushButton:pressed, QToolButton:pressed {
            background-color: @{secondaryContainerPressed};
        }
        QPushButton#primary {
            color: @{onPrimary};
            background-color: @{primary};
            padding: 7px 20px;
            min-height: 26px;
        }
        QPushButton#primary:hover {
            background-color: @{primaryHover};
        }
        QPushButton#primary:pressed {
            background-color: @{primaryPressed};
        }
        QPushButton#twitchPrimary {
            color: #FFFFFF;
            background-color: @{twitch};
            padding: 7px 18px;
        }
        QPushButton#twitchPrimary:hover {
            background-color: @{twitchHover};
        }
        QPushButton#twitchPrimary:pressed {
            background-color: @{twitchPressed};
        }
        QPushButton#danger {
            color: @{error};
            background-color: transparent;
            border: 1px solid @{outlineVariant};
        }
        QPushButton#danger:hover {
            color: @{onErrorContainer};
            background-color: @{errorContainer};
            border-color: transparent;
        }
        QPushButton#danger:pressed {
            background-color: #7A0000;
        }
        QPushButton#compact, QToolButton#compact {
            padding: 4px 10px;
            min-height: 20px;
            border-radius: 14px;
        }
        QToolButton {
            background-color: transparent;
            border: none;
            border-radius: 16px;
            padding: 4px;
        }
        QToolButton:hover {
            background-color: @{surfaceHighest};
        }
        QToolButton:pressed {
            background-color: @{surfaceHigh};
        }
        QToolButton#advancedSettings {
            color: @{onSecondaryContainer};
            background-color: @{secondaryContainer};
            border: 1px solid transparent;
            border-radius: 16px;
            padding: 0;
            min-width: 30px;
            max-width: 30px;
            min-height: 30px;
            max-height: 30px;
            font-weight: 600;
        }
        QToolButton#advancedSettings:hover {
            background-color: @{secondaryContainerHover};
        }
        QToolButton#advancedSettings:pressed {
            background-color: @{secondaryContainerPressed};
        })");

    stylesheet += QStringLiteral(R"(
        QToolButton#accountAction, QToolButton#accountActionDanger {
            background-color: transparent;
            border: 1px solid transparent;
            border-radius: 16px;
            padding: 0;
            min-width: 30px;
            max-width: 30px;
            min-height: 30px;
            max-height: 30px;
        }
        QToolButton#accountAction:hover {
            background-color: @{surfaceHighest};
        }
        QToolButton#accountAction:pressed {
            background-color: @{surfaceHigh};
        }
        QToolButton#accountActionDanger:hover {
            background-color: @{errorContainer};
        }
        QToolButton#accountActionDanger:pressed {
            background-color: #7A0000;
        }
        /* Icon-only buttons are true circles: fixed square size (32px, or
           28px for #twitchRefresh) with border-radius = half the size, and
           a transparent background at rest (no square fill behind the icon). */
        QToolButton#iconButton, QToolButton#twitchRefresh {
            background-color: transparent;
            border: none;
            padding: 0;
            border-radius: 16px;
        }
        QToolButton#twitchRefresh {
            border-radius: 14px;
        }
        QToolButton#iconButton:hover, QToolButton#twitchRefresh:hover {
            background-color: @{surfaceHighest};
        }
        QToolButton#iconButton:pressed, QToolButton#twitchRefresh:pressed {
            background-color: @{surfaceHigh};
        }
        QLabel#langCount {
            color: @{twitchOnSurface};
            background-color: @{twitchSurfaceHigh};
            border-radius: 8px;
            padding: 2px 7px;
            font-weight: 600;
        }
        QPushButton#selectedLangChip {
            background-color: @{secondaryContainer};
            color: @{onSecondaryContainer};
            border: none;
            border-radius: 14px;
            padding: 4px 8px;
            font-weight: 600;
        }
        QPushButton#selectedLangChip:hover {
            background-color: @{secondaryContainerHover};
        }
        QPushButton#voiceLangChip:disabled {
            background-color: transparent;
            color: @{onSurfaceVariant};
            border: 1px dashed @{outlineVariant};
            border-radius: 14px;
            padding: 4px 8px;
            font-weight: 600;
        }
        QPushButton#addLangButton {
            background-color: transparent;
            color: @{onSurfaceVariant};
            border: 1px dashed @{outlineVariant};
            border-radius: 14px;
            padding: 5px 12px;
            font-weight: 600;
        }
        QPushButton#addLangButton:hover {
            border-color: @{primary};
            color: @{primary};
        }
        QPushButton#langCatalogButton {
            background-color: @{surfaceHighest};
            color: @{onSurface};
            border: 1px solid transparent;
            border-radius: 10px;
            padding: 4px 6px;
            font-weight: 400;
        }
        QPushButton#langCatalogButton:hover {
            background-color: @{surfaceHigh};
            border-color: @{primary};
        }
        QPushButton#langCatalogButton:checked {
            background-color: @{primaryContainer};
            color: @{onPrimaryContainer};
            border: 1px solid @{primary};
            font-weight: 600;
        }
        QPushButton#langCatalogButton:disabled {
            background-color: @{surfaceLow};
            color: @{outline};
        }
        /* Dock sections: tighter than the settings dialog so the dock
           stays compact without scrolling. */
        QWidget#vocalisDock QGroupBox {
            margin-top: 10px;
            padding: 6px 8px 4px 8px;
        }
        /* M3 switches need the full 32px track height; the generic checkbox
           rule below (24px) would clip the pill. */
        QCheckBox#twitchBroadcast {
            min-height: 32px;
        }
        QComboBox:focus, QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus,
        QPushButton:focus, QToolButton:focus, QCheckBox:focus {
            border: 2px solid @{primary};
        }
        QPushButton#primary:focus, QPushButton#twitchPrimary:focus {
            border: 2px solid @{onSurface};
        }
        QCheckBox {
            color: @{onSurface};
            spacing: 8px;
            min-height: 24px;
        }
        QCheckBox::indicator {
            width: 18px;
            height: 18px;
            border: 2px solid @{outline};
            border-radius: 4px;
            background-color: transparent;
        }
        QCheckBox::indicator:hover {
            border-color: @{primary};
        }
        QCheckBox::indicator:checked {
            background-color: @{primary};
            border-color: @{primary};
        }
        QCheckBox::indicator:checked:disabled {
            background-color: @{outlineVariant};
            border-color: @{outlineVariant};
        }
        QPushButton:disabled, QToolButton:disabled, QComboBox:disabled, QLineEdit:disabled,
        QSpinBox:disabled, QDoubleSpinBox:disabled {
            background-color: @{surfaceHigh};
            color: @{outline};
            border-color: @{outlineVariant};
        }
        QPushButton#primary:disabled, QPushButton#twitchPrimary:disabled,
        QToolButton#advancedSettings:disabled {
            background-color: @{surfaceHigh};
            color: @{outline};
            border-color: @{outlineVariant};
        }
        QCheckBox:disabled, QLabel:disabled {
            color: @{outline};
        }
        QCheckBox::indicator:disabled {
            border-color: @{outlineVariant};
            background-color: transparent;
        }
        QProgressBar {
            background-color: @{surfaceHighest};
            border: none;
            border-radius: 4px;
            min-height: 7px;
            max-height: 7px;
        }
        QProgressBar::chunk {
            background-color: @{primary};
            border-radius: 4px;
        }
        QTabWidget::pane {
            background-color: @{surfaceLow};
            border: 1px solid @{outlineVariant};
            border-radius: 12px;
            top: -1px;
        }
        QTabBar {
            background: transparent;
        }
        QTabBar::tab {
            background: transparent;
            color: @{onSurfaceVariant};
            padding: 8px 11px;
            margin-right: 2px;
            border: none;
            border-bottom: 3px solid transparent;
            border-top-left-radius: 8px;
            border-top-right-radius: 8px;
            font-weight: 600;
        }
        QTabBar::tab:hover {
            color: @{onSurface};
            background-color: @{surfaceHigh};
        }
        QTabBar::tab:selected {
            color: @{primary};
            background-color: @{surfaceLow};
            border-bottom: 3px solid @{primary};
        }
        QTabBar::tab:disabled {
            color: @{outline};
        }
        QToolTip {
            background-color: @{surfaceHighest};
            color: @{onSurface};
            border: 1px solid @{outline};
            border-radius: 8px;
            padding: 6px 8px;
        }
    )");
    return applyPalette(stylesheet);
}

inline QString getDialogStylesheet()
{
    return controlsStylesheet();
}

inline QString styleFilledButton()
{
    return applyPalette(QStringLiteral(
        "QPushButton {"
        "  color: @{onPrimary};"
        "  background-color: @{primary};"
        "  border: none;"
        "  border-radius: 18px;"
        "  padding: 7px 20px;"
        "  font-weight: 600;"
        "}"
        "QPushButton:hover { background-color: @{primaryHover}; }"
        "QPushButton:pressed { background-color: @{primaryPressed}; }"
    ));
}

} // namespace M3Theme
