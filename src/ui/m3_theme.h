#pragma once

#include <QString>

namespace M3Theme {

    // ── M3 Dark Color Palette Tokens ─────────────────────────────────────────
    inline const QString ColorSurface             = "#121318";
    inline const QString ColorSurfaceLowest       = "#0d0e13";
    inline const QString ColorSurfaceLow          = "#1a1b20";
    inline const QString ColorSurfaceContainer    = "#1e1f25";
    inline const QString ColorSurfaceHigh         = "#292a30";
    inline const QString ColorSurfaceHighest      = "#33353b";

    inline const QString ColorOnSurface           = "#e2e2e9";
    inline const QString ColorOnSurfaceVariant    = "#c4c6d0";
    inline const QString ColorOutline             = "#8e9099";
    inline const QString ColorOutlineVariant      = "#44474f";

    inline const QString ColorPrimary             = "#a8c7fa";
    inline const QString ColorOnPrimary           = "#042f65";
    inline const QString ColorPrimaryContainer    = "#1b4485";
    inline const QString ColorOnPrimaryContainer  = "#d3e3fd";

    inline const QString ColorSecondary           = "#bcc7db";
    inline const QString ColorSecondaryContainer  = "#334b6b";
    inline const QString ColorOnSecondaryContainer= "#cee5ff";

    inline const QString ColorTertiary            = "#d0bcff";
    inline const QString ColorTertiaryContainer   = "#4f378b";
    inline const QString ColorOnTertiaryContainer = "#eaddff";

    inline const QString ColorError               = "#ffb4ab";
    inline const QString ColorErrorContainer      = "#93000a";
    inline const QString ColorOnErrorContainer    = "#ffdad6";

    inline const QString ColorSuccess             = "#4ade80";
    inline const QString ColorSuccessContainer    = "rgba(74, 222, 128, 0.15)";
    inline const QString ColorSuccessBorder       = "rgba(74, 222, 128, 0.3)";

    inline const QString ColorWarning             = "#fbbf24";
    inline const QString ColorWarningContainer    = "rgba(251, 191, 36, 0.15)";
    inline const QString ColorWarningBorder       = "rgba(251, 191, 36, 0.35)";

    // ── Card & Container Styles ──────────────────────────────────────────────
    inline QString styleCard()
    {
        return QString(
            "QFrame#m3Card {"
            "  background-color: %1;"
            "  border: 1px solid %2;"
            "  border-radius: 14px;"
            "}"
        ).arg(ColorSurfaceContainer, ColorOutlineVariant);
    }

    inline QString styleElevatedCard()
    {
        return QString(
            "QFrame#m3ElevatedCard {"
            "  background-color: %1;"
            "  border: 1px solid %2;"
            "  border-radius: 14px;"
            "}"
        ).arg(ColorSurfaceHigh, ColorOutlineVariant);
    }

    inline QString styleTwitchCard()
    {
        return QString(
            "QFrame#m3TwitchCard {"
            "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #1a162b, stop:1 #13101e);"
            "  border: 1px solid #4a2f72;"
            "  border-radius: 14px;"
            "}"
        );
    }

    inline QString styleCardTitle()
    {
        return QString(
            "font-size: 8.5pt;"
            "font-weight: 600;"
            "color: %1;"
            "letter-spacing: 0.2px;"
        ).arg(ColorOnSurface);
    }

    inline QString styleFieldLabel()
    {
        return QString(
            "font-size: 7.5pt;"
            "font-weight: 500;"
            "color: %1;"
        ).arg(ColorOnSurfaceVariant);
    }

    inline QString styleWarningBanner()
    {
        return QString(
            "background-color: rgba(251, 191, 36, 0.12);"
            "border-left: 3px solid %1;"
            "border-radius: 6px;"
            "padding: 6px 10px;"
            "color: #fde68a;"
            "font-size: 7.5pt;"
            "font-weight: 500;"
        ).arg(ColorWarning);
    }

    // ── Dock Stylesheet ───────────────────────────────────────────────────────
    inline QString getDockStylesheet()
    {
        return QString(
            "QWidget#dockContainer {"
            "  background-color: #101218;"
            "  color: #e2e2e9;"
            "}"
            "QFrame.dockCard {"
            "  background-color: #1a1d26;"
            "  border: 1px solid rgba(255, 255, 255, 0.08);"
            "  border-radius: 8px;"
            "}"
            "QFrame.dockSubPanel {"
            "  background-color: rgba(0, 0, 0, 0.25);"
            "  border: 1px solid rgba(255, 255, 255, 0.05);"
            "  border-radius: 6px;"
            "}"
            "QLabel.dockCardTitle {"
            "  font-size: 8pt;"
            "  font-weight: 700;"
            "  color: #f1f5f9;"
            "  letter-spacing: 0.5px;"
            "}"
            "QLabel.dockFieldLabel {"
            "  font-size: 7.5pt;"
            "  font-weight: 500;"
            "  color: #cbd5e1;"
            "}"
            "QComboBox {"
            "  background-color: #242834;"
            "  color: #ffffff;"
            "  border: 1px solid rgba(255, 255, 255, 0.12);"
            "  border-radius: 5px;"
            "  padding: 4px 8px;"
            "  font-size: 8pt;"
            "  min-height: 22px;"
            "}"
            "QComboBox:hover {"
            "  border-color: rgba(255, 255, 255, 0.22);"
            "  background-color: #2c3140;"
            "}"
            "QComboBox:focus {"
            "  border: 1px solid #3b82f6;"
            "  background-color: #2c3140;"
            "}"
            "QComboBox::drop-down {"
            "  subcontrol-origin: padding;"
            "  subcontrol-position: top right;"
            "  width: 18px;"
            "  border-left: none;"
            "}"
            "QComboBox QAbstractItemView {"
            "  background-color: #242834;"
            "  color: #ffffff;"
            "  border: 1px solid rgba(255, 255, 255, 0.15);"
            "  border-radius: 5px;"
            "  selection-background-color: #3b82f6;"
            "  selection-color: #ffffff;"
            "  padding: 2px;"
            "  outline: none;"
            "}"
            "QLineEdit {"
            "  background-color: #242834;"
            "  color: #ffffff;"
            "  border: 1px solid rgba(255, 255, 255, 0.12);"
            "  border-radius: 5px;"
            "  padding: 4px 8px;"
            "  font-size: 8pt;"
            "  min-height: 22px;"
            "}"
            "QLineEdit:hover {"
            "  border-color: rgba(255, 255, 255, 0.22);"
            "}"
            "QLineEdit:focus {"
            "  border: 1px solid #3b82f6;"
            "  background-color: #2c3140;"
            "}"
            "QSpinBox {"
            "  background-color: #242834;"
            "  color: #ffffff;"
            "  border: 1px solid rgba(255, 255, 255, 0.12);"
            "  border-radius: 5px;"
            "  padding: 2px 6px;"
            "  font-size: 8pt;"
            "}"
            "QSpinBox:hover {"
            "  border-color: rgba(255, 255, 255, 0.22);"
            "}"
            "QSpinBox:focus {"
            "  border: 1px solid #3b82f6;"
            "}"
            "QCheckBox {"
            "  color: #cbd5e1;"
            "  font-size: 7.5pt;"
            "  font-weight: 500;"
            "  spacing: 6px;"
            "}"
            "QCheckBox::indicator {"
            "  width: 14px;"
            "  height: 14px;"
            "  border-radius: 3px;"
            "  border: 1px solid rgba(255, 255, 255, 0.20);"
            "  background-color: #242834;"
            "}"
            "QCheckBox::indicator:hover {"
            "  border-color: #60a5fa;"
            "  background-color: rgba(96, 165, 250, 0.08);"
            "}"
            "QCheckBox::indicator:checked {"
            "  background-color: #3b82f6;"
            "  border-color: #3b82f6;"
            "}"
            "QScrollBar:vertical {"
            "  border: none;"
            "  background: transparent;"
            "  width: 4px;"
            "  margin: 0;"
            "}"
            "QScrollBar::handle:vertical {"
            "  background: rgba(255, 255, 255, 0.15);"
            "  min-height: 20px;"
            "  border-radius: 2px;"
            "}"
            "QScrollBar::handle:vertical:hover {"
            "  background: rgba(255, 255, 255, 0.25);"
            "}"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
            "  height: 0px;"
            "}"
            "QPushButton#btnIconRefresh {"
            "  background-color: transparent;"
            "  border: none;"
            "  border-radius: 3px;"
            "}"
            "QPushButton#btnIconRefresh:hover {"
            "  background-color: rgba(255, 255, 255, 0.08);"
            "}"
        );
    }

    // ── Dialog Stylesheet ─────────────────────────────────────────────────────
    inline QString getDialogStylesheet()
    {
        return QString(
            "QDialog {"
            "  background-color: %1;"
            "  color: %2;"
            "}"
            "QTabWidget::pane {"
            "  border: 1px solid %4;"
            "  border-radius: 12px;"
            "  background-color: %3;"
            "  top: -1px;"
            "  padding: 12px;"
            "}"
            "QTabBar::tab {"
            "  background: transparent;"
            "  color: %5;"
            "  font-size: 8pt;"
            "  font-weight: 600;"
            "  padding: 8px 16px;"
            "  border-top-left-radius: 8px;"
            "  border-top-right-radius: 8px;"
            "  margin-right: 4px;"
            "}"
            "QTabBar::tab:hover {"
            "  color: %2;"
            "  background: rgba(226, 226, 233, 0.06);"
            "}"
            "QTabBar::tab:selected {"
            "  color: %6;"
            "  border-bottom: 2.5px solid %6;"
            "  background: %3;"
            "}"
            "QGroupBox {"
            "  background-color: %7;"
            "  border: 1px solid %4;"
            "  border-radius: 10px;"
            "  margin-top: 16px;"
            "  padding: 12px 10px 10px 10px;"
            "  font-weight: 700;"
            "}"
            "QGroupBox::title {"
            "  subcontrol-origin: margin;"
            "  subcontrol-position: top left;"
            "  left: 10px;"
            "  top: 1px;"
            "  padding: 0 4px;"
            "  color: %5;"
            "  font-size: 7.5pt;"
            "  font-weight: 700;"
            "  letter-spacing: 0.8px;"
            "  background-color: transparent;"
            "}"
            "QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox {"
            "  background-color: %8;"
            "  color: %2;"
            "  border: 1px solid %4;"
            "  border-radius: 8px;"
            "  padding: 5px 10px;"
            "  font-size: 8pt;"
            "  min-height: 22px;"
            "}"
            "QComboBox:hover, QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover {"
            "  border-color: %9;"
            "}"
            "QComboBox:focus, QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus {"
            "  border: 1.5px solid %6;"
            "}"
            "QComboBox QAbstractItemView {"
            "  background-color: %7;"
            "  color: %2;"
            "  border: 1px solid %4;"
            "  border-radius: 8px;"
            "  selection-background-color: %10;"
            "  selection-color: %11;"
            "  padding: 4px;"
            "}"
            "QCheckBox {"
            "  color: %5;"
            "  font-size: 8pt;"
            "  font-weight: 500;"
            "  spacing: 8px;"
            "}"
            "QCheckBox::indicator {"
            "  width: 16px;"
            "  height: 16px;"
            "  border-radius: 4px;"
            "  border: 1.5px solid %9;"
            "  background-color: %8;"
            "}"
            "QCheckBox::indicator:hover {"
            "  border-color: %6;"
            "}"
            "QCheckBox::indicator:checked {"
            "  background-color: %6;"
            "  border-color: %6;"
            "}"
        ).arg(
            ColorSurface,           // %1
            ColorOnSurface,         // %2
            ColorSurfaceContainer,  // %3
            ColorOutlineVariant,    // %4
            ColorOnSurfaceVariant,  // %5
            ColorPrimary,           // %6
            ColorSurfaceHigh,       // %7
            ColorSurfaceLowest,     // %8
            ColorOutline,           // %9
            ColorSecondaryContainer,// %10
            ColorOnSecondaryContainer // %11
        );
    }

    // ── M3 Button Styles (True Full-Pill) ────────────────────────────────────
    inline QString styleFilledButton(const QString &bgColor = ColorPrimary, const QString &fgColor = ColorOnPrimary)
    {
        return QString(
            "QPushButton {"
            "  background-color: %1;"
            "  color: %2;"
            "  border: none;"
            "  border-radius: 17px;"
            "  padding: 6px 18px;"
            "  font-weight: 600;"
            "  font-size: 8pt;"
            "  min-height: 20px;"
            "}"
            "QPushButton:hover {"
            "  background-color: rgba(168, 199, 250, 0.9);"
            "}"
            "QPushButton:pressed {"
            "  background-color: #8ab4f8;"
            "}"
            "QPushButton:disabled {"
            "  background-color: rgba(226, 226, 233, 0.12);"
            "  color: rgba(226, 226, 233, 0.38);"
            "  border: none;"
            "}"
        ).arg(bgColor, fgColor);
    }

    inline QString styleTonalButton(const QString &bgColor = ColorSecondaryContainer, const QString &fgColor = ColorOnSecondaryContainer)
    {
        return QString(
            "QPushButton {"
            "  background-color: %1;"
            "  color: %2;"
            "  border: none;"
            "  border-radius: 17px;"
            "  padding: 6px 16px;"
            "  font-weight: 600;"
            "  font-size: 8pt;"
            "  min-height: 20px;"
            "}"
            "QPushButton:hover {"
            "  background-color: %3;"
            "  color: #ffffff;"
            "}"
            "QPushButton:pressed {"
            "  background-color: %4;"
            "}"
            "QPushButton:disabled {"
            "  background-color: rgba(226, 226, 233, 0.08);"
            "  color: rgba(226, 226, 233, 0.3);"
            "}"
        ).arg(bgColor, fgColor, ColorSurfaceHighest, ColorOutlineVariant);
    }

    inline QString styleOutlinedButton(int radius = 17)
    {
        return QString(
            "QPushButton {"
            "  background-color: transparent;"
            "  color: %1;"
            "  border: 1px solid %2;"
            "  border-radius: %3px;"
            "  padding: 6px 16px;"
            "  font-weight: 600;"
            "  font-size: 8pt;"
            "  min-height: 20px;"
            "}"
            "QPushButton:hover {"
            "  background-color: rgba(226, 226, 233, 0.08);"
            "  border-color: %4;"
            "  color: #ffffff;"
            "}"
            "QPushButton:pressed {"
            "  background-color: rgba(226, 226, 233, 0.14);"
            "}"
            "QPushButton:disabled {"
            "  border-color: rgba(68, 71, 79, 0.5);"
            "  color: rgba(226, 226, 233, 0.3);"
            "}"
        ).arg(ColorOnSurface, ColorOutlineVariant).arg(radius).arg(ColorOutline);
    }

    inline QString styleDangerButton(int radius = 17)
    {
        return QString(
            "QPushButton {"
            "  background-color: %1;"
            "  color: %2;"
            "  border: none;"
            "  border-radius: %3px;"
            "  padding: 6px 16px;"
            "  font-weight: 600;"
            "  font-size: 8pt;"
            "  min-height: 20px;"
            "}"
            "QPushButton:hover {"
            "  background-color: #b3261e;"
            "  color: #ffffff;"
            "}"
            "QPushButton:pressed {"
            "  background-color: #8c1d18;"
            "}"
            "QPushButton:disabled {"
            "  background-color: rgba(147, 0, 10, 0.3);"
            "  color: rgba(255, 218, 214, 0.4);"
            "}"
        ).arg(ColorErrorContainer, ColorOnErrorContainer).arg(radius);
    }

    inline QString styleIconButton(int size = 32)
    {
        int radius = size / 2;
        return QString(
            "QPushButton {"
            "  background-color: %1;"
            "  border: 1px solid %2;"
            "  border-radius: %3px;"
            "  min-width: %4px;"
            "  max-width: %4px;"
            "  min-height: %4px;"
            "  max-height: %4px;"
            "}"
            "QPushButton:hover {"
            "  background-color: %5;"
            "  border-color: %6;"
            "}"
            "QPushButton:pressed {"
            "  background-color: %7;"
            "}"
        ).arg(ColorSurfaceLow, ColorOutlineVariant).arg(radius).arg(size).arg(ColorSurfaceHigh, ColorOutline, ColorSurfaceHighest);
    }

    // ── Status Pill Badge Style (M3 Assist/Filter Chip) ──────────────────────
    inline QString styleBadge(const QString &fgColor, const QString &bgContainer, const QString &borderColor)
    {
        return QString(
            "font-size: 7.5pt;"
            "font-weight: 600;"
            "color: %1;"
            "background-color: %2;"
            "border: 1px solid %3;"
            "border-radius: 12px;"
            "padding: 3px 10px;"
        ).arg(fgColor, bgContainer, borderColor);
    }

    inline QString styleBadgeIdle()
    {
        return styleBadge(ColorOnSurfaceVariant, "rgba(196, 198, 208, 0.12)", "rgba(196, 198, 208, 0.25)");
    }

    inline QString styleBadgeSpeaking()
    {
        return styleBadge(ColorSuccess, ColorSuccessContainer, ColorSuccessBorder);
    }

    inline QString styleBadgeMuted()
    {
        return styleBadge(ColorWarning, ColorWarningContainer, ColorWarningBorder);
    }

    inline QString styleBadgePaused()
    {
        return styleBadge(ColorError, "rgba(255, 180, 171, 0.18)", "rgba(255, 180, 171, 0.35)");
    }

    inline QString styleBadgeConnected()
    {
        return styleBadge(ColorSuccess, ColorSuccessContainer, ColorSuccessBorder);
    }

    inline QString styleBadgeConnecting()
    {
        return styleBadge(ColorWarning, ColorWarningContainer, ColorWarningBorder);
    }

    inline QString styleBadgeDisconnected()
    {
        return styleBadge(ColorError, "rgba(147, 0, 10, 0.28)", "rgba(255, 180, 171, 0.35)");
    }

    // Backward compatibility helper
    inline QString styleTwitchGroup()
    {
        return styleTwitchCard();
    }
}
