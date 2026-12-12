#pragma once

#include "../ai_audio_filter.h"
#include "whisper_model_manager.h"
#include "m3_theme.h"
#include "vector_icons.h"

#include <QAbstractItemView>
#include <QAction>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QFileInfo>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOption>
#include <QDesktopServices>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QUrl>
#include <QVariantMap>
#include <obs-frontend-api.h>
#include <obs.hpp>
#include <cstring>

namespace TranslatorControls {

inline constexpr struct {
    const char *name;
    const char *code;
} languages[] = {
    {"English", "en"}, {"Spanish", "es"}, {"French", "fr"}, {"German", "de"},
    {"Italian", "it"}, {"Portuguese", "pt"}, {"Polish", "pl"}, {"Japanese", "ja"},
    {"Chinese", "zh"}, {"Korean", "ko"}, {"Russian", "ru"}, {"Ukrainian", "uk"},
    {"Dutch", "nl"}, {"Turkish", "tr"}, {"Arabic", "ar"},
};

inline void paintChevron(QPainter &painter, const QPointF &center, bool down, bool enabled)
{
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(enabled ? M3Theme::ColorOnSurface : M3Theme::ColorOnSurfaceVariant),
                        1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const qreal direction = down ? 1 : -1;
    QPainterPath arrow;
    arrow.moveTo(center + QPointF(-4, -2 * direction));
    arrow.lineTo(center + QPointF(0, 2 * direction));
    arrow.lineTo(center + QPointF(4, -2 * direction));
    painter.drawPath(arrow);
}

class ComboBox : public QComboBox {
public:
    explicit ComboBox(QWidget *parent) : QComboBox(parent)
    {
        setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMaxVisibleItems(12);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QComboBox::paintEvent(event);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const QRect arrow = style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, this);
        QPainter painter(this);
        paintChevron(painter, arrow.center(), true, isEnabled());
    }
};

class CheckBox : public QCheckBox {
public:
    using QCheckBox::QCheckBox;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QCheckBox::paintEvent(event);
        if (!isChecked())
            return;
        QStyleOptionButton option;
        initStyleOption(&option);
        const QPointF center = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &option, this).center();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor tickColor(isEnabled() ? M3Theme::ColorOnPrimary : M3Theme::ColorOutline);
        painter.setPen(QPen(tickColor, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath tick;
        tick.moveTo(center + QPointF(-4, 0));
        tick.lineTo(center + QPointF(-1, 3));
        tick.lineTo(center + QPointF(4, -3));
        painter.drawPath(tick);
    }
};

class Switch : public QCheckBox {
public:
    explicit Switch(QWidget *parent = nullptr) : QCheckBox(parent)
    {
        setMinimumHeight(32);
    }
    Switch(const QString &text, QWidget *parent = nullptr) : QCheckBox(text, parent)
    {
        setMinimumHeight(32);
    }

    QSize sizeHint() const override
    {
        // Material Design 3 switch: 52x32 track.
        const int trackW = 52;
        const int spacing = text().isEmpty() ? 0 : 8;
        const int textW = text().isEmpty() ? 0 : fontMetrics().horizontalAdvance(text());
        return QSize(4 + trackW + spacing + textW + 4, qMax(32, fontMetrics().height() + 6));
    }

    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool checked = isChecked();
        const bool enabled = isEnabled();

        QColor track;
        QColor thumb;
        QColor outline(Qt::transparent);
        if (!enabled) {
            track = QColor(M3Theme::ColorSurfaceHigh);
            thumb = QColor(M3Theme::ColorOutlineVariant);
            outline = QColor(M3Theme::ColorOutlineVariant);
        } else if (checked) {
            track = QColor(isDown() ? M3Theme::ColorPrimaryPressed
                          : underMouse() ? M3Theme::ColorPrimaryHover
                                         : M3Theme::ColorPrimary);
            thumb = QColor(M3Theme::ColorOnPrimary);
        } else {
            track = QColor(M3Theme::ColorSurfaceHighest);
            if (underMouse() && !isDown())
                track = track.lighter(120);
            thumb = QColor(M3Theme::ColorOutline);
            outline = QColor(M3Theme::ColorOutline);
        }

        // Material Design 3 switch track: 52x32, fully rounded. Shrink to
        // the allocated height if a layout ever gives us less than 32px,
        // instead of painting outside the widget (clipped pill).
        constexpr int trackW = 52;
        const int trackH = height() > 0 ? qMin(32, height()) : 32;
        const int y = (height() - trackH) / 2;
        const QRectF trackRect(2, y, trackW, trackH);

        if (hasFocus() && enabled) {
            painter.setPen(QPen(QColor(M3Theme::ColorPrimary), 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(trackRect.adjusted(-2, -2, 2, 2), 12, 12);
        }

        painter.setPen(checked || !enabled ? Qt::NoPen : QPen(outline, 2));
        painter.setBrush(track);
        painter.drawRoundedRect(trackRect, trackH / 2.0, trackH / 2.0);

        // M3: 24px thumb when on (4px inset), 16px thumb when off (8px inset),
        // scaled down proportionally if the track had to shrink.
        const int thumbD = checked ? trackH - 8 : trackH / 2;
        const int pad = checked ? 4 : qMax(0, (trackH - thumbD) / 2);
        const int thumbX = checked ? int(trackRect.right() - pad - thumbD)
                                   : int(trackRect.left() + pad);
        const int thumbY = int(trackRect.center().y() - thumbD / 2.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(thumb);
        painter.drawEllipse(QRect(thumbX, thumbY, thumbD, thumbD));

        if (!text().isEmpty()) {
            painter.setPen(enabled ? QColor(M3Theme::ColorOnSurface) : QColor(M3Theme::ColorOutline));
            painter.setFont(font());
            const QRect textRect(int(trackRect.right()) + 8, 0, width() - int(trackRect.right()) - 8,
                                height());
            painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text());
        }
    }
};

template<typename Base>
class SpinBox : public Base {
public:
    using Base::Base;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Base::paintEvent(event);
        QStyleOptionSpinBox option;
        this->initStyleOption(&option);
        QPainter painter(this);
        for (auto control : {QStyle::SC_SpinBoxUp, QStyle::SC_SpinBoxDown}) {
            const QRect button = this->style()->subControlRect(QStyle::CC_SpinBox, &option, control, this);
            const bool down = control == QStyle::SC_SpinBoxDown;
            const auto step = down ? QAbstractSpinBox::StepDownEnabled : QAbstractSpinBox::StepUpEnabled;
            paintChevron(painter, button.center(), down, this->isEnabled() && option.stepEnabled.testFlag(step));
        }
    }
};

inline void selectValue(QComboBox &combo, const QString &value)
{
    const QSignalBlocker blocker(&combo);
    const int index = combo.findData(value);
    combo.setCurrentIndex(index >= 0 ? index : 0);
}

inline QString engineDescription(const QString &engine)
{
    if (engine == "vocalis")
        return QStringLiteral("<b>Vocalis (cloud)</b><br>"
                              "Transcribes and translates in the cloud. Sign in to Vocalis first; "
                              "usage is billed to your account balance.");
    if (engine == "local")
        return QStringLiteral("<b>Local (this PC)</b><br>"
                              "Runs Whisper on this computer's CPU or GPU. Works offline and keeps "
                              "the audio on your PC.");
    return QStringLiteral("<b>Custom Server</b><br>"
                          "Streams audio to your own WebSocket transcription server. Set the server "
                          "URL and, if needed, an access token.");
}

inline void updateEngineTooltip(QComboBox &combo)
{
    const auto description = engineDescription(combo.currentData().toString());
    combo.setToolTip(description);
    combo.setAccessibleDescription(description);
}

inline void populateEngines(QComboBox &combo)
{
    combo.addItem("Vocalis", "vocalis");
    combo.setItemData(combo.count() - 1, engineDescription("vocalis"), Qt::ToolTipRole);
    combo.addItem("Local", "local");
    combo.setItemData(combo.count() - 1, engineDescription("local"), Qt::ToolTipRole);
    combo.addItem("Custom Server", "custom");
    combo.setItemData(combo.count() - 1, engineDescription("custom"), Qt::ToolTipRole);

    if (combo.view())
        combo.view()->setMouseTracking(true);
    QObject::connect(&combo, QOverload<int>::of(&QComboBox::currentIndexChanged), &combo,
                     [&combo](int) { updateEngineTooltip(combo); });
    updateEngineTooltip(combo);
}

inline void populateSpokenLanguages(QComboBox &combo)
{
    combo.addItem("Auto", "auto");
    for (const auto &language : languages)
        combo.addItem(language.name, language.code);
}

// English-only Whisper models (ggml-*.en.bin, distil-*) cannot translate;
// multilingual ones only ever translate to English. Used to offer the
// English caption option in Local mode only when the model supports it.
// (The runtime gate in audio_processor is the authoritative check.)
inline bool whisperModelEnglishOnly(const QString &fileOrPath)
{
    const QString name = QFileInfo(fileOrPath).fileName().toLower();
    return name.contains(".en.") || name.contains("distil");
}

inline void populateCaptionLanguages(QComboBox &combo, TranslatorEngine engine, const QString &selected,
                                     bool localCanTranslate = true)
{
    const QSignalBlocker blocker(&combo);
    combo.clear();
    combo.addItem("Original", "original");
    for (const auto &language : languages) {
        const bool isEnglish = QString::fromLatin1(language.code) == "en";
        // Local mode: only English, and only if the model can translate.
        if (engine != TranslatorEngine::Local || (isEnglish && localCanTranslate))
            combo.addItem(language.name, language.code);
    }
    selectValue(combo, selected);
}

inline void populateCaptionSources(QComboBox &combo, const QString &selected)
{
    const QSignalBlocker blocker(&combo);
    combo.clear();
    combo.addItem("Automatic", "");

    obs_enum_sources([](void *data, obs_source_t *source) {
        const char *id = obs_source_get_unversioned_id(source);
        if (id && std::strcmp(id, "fuente_subtitulos_ia") == 0) {
            const QString name = QString::fromUtf8(obs_source_get_name(source));
            static_cast<QComboBox *>(data)->addItem(name, name);
        }
        return true;
    }, &combo);

    if (!selected.isEmpty() && combo.findData(selected) < 0)
        combo.addItem(QString("%1 (unavailable)").arg(selected), selected);
    selectValue(combo, selected);
}

inline void populateModels(QComboBox &combo, const QString &selected)
{
    const QSignalBlocker blocker(&combo);
    combo.clear();
    for (const auto &model : WhisperModelManager::getModels()) {
        const bool ready = !WhisperModelManager::modelPath(model.fileName).isEmpty();
        combo.addItem(ready ? QString("%1 · Ready").arg(model.name)
                            : QString("%1 · %2").arg(model.name, model.sizeStr),
                      model.fileName);
    }
    if (!selected.isEmpty() && combo.findData(selected) < 0)
        combo.addItem(selected, selected);

    selectValue(combo, selected);
}

inline void applySettings(obs_source_t *source, const QVariantMap &values)
{
    if (!source || values.isEmpty())
        return;

    OBSDataAutoRelease changes = obs_data_create();
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const auto key = it.key().toUtf8();
        const auto &value = it.value();
        switch (value.typeId()) {
        case QMetaType::Bool:
            obs_data_set_bool(changes, key.constData(), value.toBool());
            break;
        case QMetaType::Int:
            obs_data_set_int(changes, key.constData(), value.toInt());
            break;
        case QMetaType::Double:
            obs_data_set_double(changes, key.constData(), value.toDouble());
            break;
        default:
            obs_data_set_string(changes, key.constData(), value.toString().toUtf8().constData());
            break;
        }
    }

    if (obs_data_has_user_value(changes, "engine_mode"))
        obs_data_set_bool(changes, "use_remote_transcription", get_translator_engine(changes) != TranslatorEngine::Local);
    obs_source_update(source, changes);
    obs_source_update_properties(source);
    obs_frontend_save();
}

inline void configureTokenField(QLineEdit &field)
{
    field.setEchoMode(QLineEdit::Password);
    const QColor color(M3Theme::ColorOnSurface);
    auto *toggle = field.addAction(VectorIcons::iconEye(color, 16), QLineEdit::TrailingPosition);
    toggle->setToolTip("Show token");
    QObject::connect(toggle, &QAction::triggered, &field, [&field, toggle, color] {
        const bool reveal = field.echoMode() == QLineEdit::Password;
        field.setEchoMode(reveal ? QLineEdit::Normal : QLineEdit::Password);
        toggle->setToolTip(reveal ? "Hide token" : "Show token");
        toggle->setIcon(reveal ? VectorIcons::iconEyeOff(color, 16) : VectorIcons::iconEye(color, 16));
    });
}

inline bool openWebPage(const QString &address)
{
    const QUrl url(address.trimmed());
    const auto host = url.host().toLower();
    const bool local = host == "localhost" || host == "127.0.0.1" || host == "::1";
    return url.isValid() && !host.isEmpty() &&
           (url.scheme() == "https" || (local && url.scheme() == "http")) &&
           QDesktopServices::openUrl(url);
}

} // namespace TranslatorControls
