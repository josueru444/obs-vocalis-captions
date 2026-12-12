#include "translator_dock.h"
#include "dock_state_manager.h"
#include "m3_theme.h"
#include "translator_controls.h"
#include "translator_settings_dialog.h"
#include "vector_icons.h"
#include "vocalis_device_auth.h"
#include "vocalis_account_panel.h"
#include "../vocalis_endpoints.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <memory>

using namespace TranslatorControls;

namespace {

constexpr const char *dockId = "ai_translator_dock";
QPointer<TranslatorDock> dock;
QPointer<QAction> toolsAction;
bool exiting = false;

QDockWidget *dockHost()
{
    if (!dock)
        return nullptr;
    for (auto *widget = dock->parentWidget(); widget; widget = widget->parentWidget()) {
        if (auto *host = qobject_cast<QDockWidget *>(widget))
            return host;
    }
    return nullptr;
}

QToolButton *iconButton(QWidget *parent, const QIcon &icon, const QString &name)
{
    auto *button = new QToolButton(parent);
    button->setObjectName("iconButton");
    button->setIcon(icon);
    button->setIconSize(QSize(18, 18));
    button->setAccessibleName(name);
    button->setToolTip(name);
    button->setFixedSize(32, 32);
    button->setFocusPolicy(Qt::StrongFocus);
    return button;
}

QComboBox *compactCombo(QWidget *parent, const QString &name)
{
    auto *combo = new ComboBox(parent);
    combo->setAccessibleName(name);
    return combo;
}

QHBoxLayout *withButton(QWidget *widget, QWidget *button)
{
    auto *row = new QHBoxLayout();
    row->setSpacing(6);
    row->addWidget(widget, 1);
    row->addWidget(button);
    return row;
}

QFormLayout *addSection(const QString &title, QWidget *parent, QVBoxLayout *layout)
{
    auto *group = new QGroupBox(title, parent);
    auto *form = new QFormLayout(group);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setContentsMargins(8, 5, 8, 4);
    form->setVerticalSpacing(4);
    layout->addWidget(group);
    return form;
}

bool sameFilterList(const std::vector<ActiveFilterItem> &first, const std::vector<ActiveFilterItem> &second)
{
    return std::equal(first.begin(), first.end(), second.begin(), second.end(),
                      [](const ActiveFilterItem &a, const ActiveFilterItem &b) {
        return a.uuid == b.uuid && a.display_name == b.display_name;
    });
}

} // namespace

TranslatorDock::TranslatorDock(QWidget *parent)
    : QWidget(parent), m_auth(new VocalisDeviceAuth(this))
{
    setupUi();
    const auto syncAccount = [this] {
        refreshAccount();
        refresh_translator_connections();
        refreshStatus();
    };
    connect(m_auth, &VocalisDeviceAuth::profileRefreshed, this, syncAccount);
    connect(m_auth, &VocalisDeviceAuth::pairingSuccess, this, syncAccount);
    connect(m_auth, &VocalisDeviceAuth::loggedOut, this, syncAccount);
    connect(m_auth, &VocalisDeviceAuth::pairingStatusChanged, this, &TranslatorDock::refreshStatus);
    connect(m_auth, &VocalisDeviceAuth::pairingFailed, this, &TranslatorDock::refreshStatus);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive && m_signedIn)
            m_auth->refreshProfile();
    });

    auto &manager = WhisperModelManager::instance();
    connect(&manager, &WhisperModelManager::modelsChanged, this, [this](const QString &name) {
        refresh_translator_model(name.toStdString());
        updateModels();
        refreshStatus();
    });
    connect(&manager, &WhisperModelManager::downloadChanged, this, &TranslatorDock::updateModelActions);

    refreshAccount();
    refreshAll();
    if (m_signedIn)
        m_auth->refreshProfile();

    m_refreshTimer = new QTimer(this);
    connect(m_refreshTimer, &QTimer::timeout, this, &TranslatorDock::refreshStatus);
    m_refreshTimer->start(350);
}

TranslatorDock::~TranslatorDock()
{
    observeFilter(nullptr);
}

void TranslatorDock::observeFilter(obs_source_t *source)
{
    OBSSource previous = OBSGetStrongRef(m_observedFilter);
    if (previous.Get() == source)
        return;
    if (previous)
        signal_handler_disconnect(obs_source_get_signal_handler(previous), "update", onSourceUpdated, this);
    m_observedFilter = source ? OBSGetWeakRef(source) : OBSWeakSource();
    if (source)
        signal_handler_connect(obs_source_get_signal_handler(source), "update", onSourceUpdated, this);
}

void TranslatorDock::onSourceUpdated(void *data, calldata_t *params)
{
    auto *source = static_cast<obs_source_t *>(calldata_ptr(params, "source"));
    if (!source)
        return;
    auto *widget = static_cast<TranslatorDock *>(data);
    const std::string uuid = obs_source_get_uuid(source);
    QMetaObject::invokeMethod(widget, [widget, uuid] {
        if (uuid == widget->m_filterId) {
            widget->loadFilter();
            widget->refreshStatus();
        }
    }, Qt::QueuedConnection);
}

void TranslatorDock::setupUi()
{
    setObjectName("vocalisDockRoot");
    setStyleSheet(M3Theme::controlsStylesheet());

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName("dockScroll");
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    root->addWidget(m_scroll);

    auto *body = new QWidget(m_scroll);
    body->setObjectName("vocalisDock");
    m_scroll->setWidget(body);

    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);
    const QColor foreground(M3Theme::ColorOnSurface);
    const QColor buttonForeground(M3Theme::ColorOnSecondaryContainer);
    const auto refreshIcon = VectorIcons::iconRefresh(buttonForeground, 18);

    auto *header = new QWidget(body);
    header->setObjectName("statusBar");
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 5, 8, 5);
    headerLayout->setSpacing(6);
    m_statusIcon = new QLabel(header);
    m_statusIcon->setFixedSize(18, 18);
    m_status = new QLabel("Idle", header);
    m_status->setWordWrap(true);
    headerLayout->addWidget(m_statusIcon);
    headerLayout->addWidget(m_status, 1);
    m_pause = new QPushButton(VectorIcons::iconPause(buttonForeground, 14), "Pause", header);
    m_pause->setObjectName("compact");
    m_clear = new QPushButton(VectorIcons::iconClear(buttonForeground, 14), "Clear", header);
    m_clear->setObjectName("compact");
    m_clear->setToolTip("Clear captions");
    headerLayout->addWidget(m_pause);
    headerLayout->addWidget(m_clear);
    layout->addWidget(header);

    m_empty = new QLabel("Add a Translator filter to an audio source", body);
    m_empty->setObjectName("emptyState");
    m_empty->setWordWrap(true);
    layout->addWidget(m_empty);

    m_controls = new QWidget(body);
    layout->addWidget(m_controls);
    auto *controls = new QVBoxLayout(m_controls);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->setSpacing(6);

    auto *audio = addSection("Audio", m_controls, controls);
    m_audioSource = compactCombo(m_controls, "Audio source");
    m_audioSource->setObjectName("audioSource");
    auto *refreshAudio = iconButton(m_controls, refreshIcon, "Refresh audio sources");
    audio->addRow("Audio source", withButton(m_audioSource, refreshAudio));

    auto *speech = addSection("Speech and translation", m_controls, controls);
    m_engines = compactCombo(m_controls, "Engine");
    m_engines->setObjectName("engine");
    populateEngines(*m_engines);
    speech->addRow("Engine", m_engines);
    m_spokenLanguage = compactCombo(m_controls, "Spoken language");
    m_spokenLanguage->setObjectName("spokenLanguage");
    populateSpokenLanguages(*m_spokenLanguage);
    speech->addRow("Spoken language", m_spokenLanguage);
    m_captionLanguage = compactCombo(m_controls, "Caption language");
    m_captionLanguage->setObjectName("captionLanguage");
    speech->addRow("Caption language", m_captionLanguage);

    auto *local = addSection("Local Whisper", m_controls, controls);
    m_local = local->parentWidget();
    m_model = compactCombo(m_local, "Model");
    m_model->setObjectName("whisperModel");
    m_deleteModel = iconButton(m_local, VectorIcons::iconTrash(QColor(M3Theme::ColorError), 18), "Delete model");
    local->addRow("Model", withButton(m_model, m_deleteModel));

    m_downloadError = new QLabel("Download failed", m_local);
    m_downloadError->setObjectName("error");
    m_progress = new QLabel(m_local);
    m_progress->setObjectName("downloadProgress");
    m_progress->setWordWrap(true);
    m_progressBar = new QProgressBar(m_local);
    m_progressBar->setTextVisible(false);
    auto *downloadRow = new QHBoxLayout();
    downloadRow->addWidget(m_progress, 1);
    m_cancelDownload = new QPushButton("Cancel", m_local);
    m_cancelDownload->setAccessibleName("Cancel model download");
    downloadRow->addWidget(m_cancelDownload);
    local->addRow(downloadRow);
    local->addRow(m_progressBar);
    local->addRow(m_downloadError);
    m_download = new QPushButton("Download", m_local);
    m_download->setObjectName("primary");
    local->addRow(m_download);

    m_customModel = new CheckBox("Use custom model", m_local);
    local->addRow(m_customModel);
    m_customModelFields = new QWidget(m_local);
    auto *customFields = new QHBoxLayout(m_customModelFields);
    customFields->setContentsMargins(0, 0, 0, 0);
    m_modelPath = new QLineEdit(m_customModelFields);
    m_modelPath->setAccessibleName("Custom model file");
    m_modelPath->setPlaceholderText("Model file");
    auto *browseModel = iconButton(m_customModelFields, VectorIcons::iconFolder(foreground, 18), "Browse model file");
    customFields->addWidget(m_modelPath, 1);
    customFields->addWidget(browseModel);
    local->addRow(m_customModelFields);

    m_compute = compactCombo(m_local, "Compute");
    m_compute->setObjectName("compute");
    m_compute->addItem("Auto", "auto");
    m_compute->addItem("CPU", "cpu");
    local->addRow("Compute", m_compute);

    auto *remote = addSection("Connection", m_controls, controls);
    m_remote = remote->parentWidget();
    m_remoteStatus = new QLabel("Disconnected", m_remote);
    m_remoteStatus->setObjectName("secondary");
    m_remoteStatus->setWordWrap(true);
    m_connect = new QPushButton("Connect", m_remote);
    remote->addRow(withButton(m_remoteStatus, m_connect));

    m_serverFields = new QWidget(m_remote);
    auto *server = new QFormLayout(m_serverFields);
    server->setContentsMargins(0, 0, 0, 0);
    server->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_serverUrl = new QLineEdit(m_serverFields);
    m_serverUrl->setObjectName("serverUrl");
    m_serverUrl->setPlaceholderText("wss://");
    m_serverToken = new QLineEdit(m_serverFields);
    m_serverToken->setObjectName("serverToken");
    configureTokenField(*m_serverToken);
    server->addRow("Server URL", m_serverUrl);
    server->addRow("Access token", m_serverToken);
    m_serverError = new QLabel("Enter a valid WebSocket URL", m_serverFields);
    m_serverError->setObjectName("error");
    m_serverError->setWordWrap(true);
    m_serverError->hide();
    server->addRow(m_serverError);
    remote->addRow(m_serverFields);

    m_autoConnect = new CheckBox("Auto-connect on startup", m_remote);
    m_autoConnect->setObjectName("autoConnect");
    remote->addRow(m_autoConnect);

    auto *captions = addSection("Captions", m_controls, controls);
    m_captionSource = compactCombo(m_controls, "Caption source");
    m_captionSource->setObjectName("captionSource");
    auto *refreshCaptions = iconButton(m_controls, refreshIcon, "Refresh caption sources");
    captions->addRow("Caption source", withButton(m_captionSource, refreshCaptions));
    m_captionWarning = new QLabel("Add a Vocalis Captions source", m_controls);
    m_captionWarning->setObjectName("warningBanner");
    m_captionWarning->setWordWrap(true);
    captions->addRow(m_captionWarning);

    auto *clearControls = new QHBoxLayout();
    m_autoClear = new CheckBox("Auto-clear after silence", m_controls);
    m_autoClear->setObjectName("autoClear");
    m_autoClearSeconds = new SpinBox<QSpinBox>(m_controls);
    m_autoClearSeconds->setRange(1, 30);
    m_autoClearSeconds->setSuffix(" s");
    m_autoClearSeconds->setAccessibleName("Auto-clear delay");
    clearControls->addWidget(m_autoClear);
    clearControls->addWidget(m_autoClearSeconds);
    clearControls->addStretch();
    captions->addRow(clearControls);

    auto *twitch = addSection("Twitch Extension", m_controls, controls);
    auto *twitchPanel = twitch->parentWidget();
    twitchPanel->setObjectName("twitchSection");

    auto *twitchTop = new QWidget(twitchPanel);
    auto *twitchTopLayout = new QHBoxLayout(twitchTop);
    twitchTopLayout->setContentsMargins(0, 0, 0, 0);
    twitchTopLayout->setSpacing(6);
    m_twitchStatus = new QLabel(twitchTop);
    m_twitchStatus->setObjectName("twitchStatus");
    m_twitchStatus->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    twitchTopLayout->addWidget(m_twitchStatus);

    m_twitchAvatar = new QLabel(twitchTop);
    m_twitchAvatar->setFixedSize(20, 20);
    twitchTopLayout->addWidget(m_twitchAvatar);
    m_twitchChannel = new QLabel(twitchTop);
    m_twitchChannel->setTextFormat(Qt::PlainText);
    m_twitchChannel->setWordWrap(false);
    m_twitchChannel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_twitchChannel->setMinimumWidth(0);
    twitchTopLayout->addWidget(m_twitchChannel, 1);

    m_twitchSignIn = new QPushButton("Sign in", twitchTop);
    m_twitchSignIn->setObjectName("primary");
    m_twitchSignIn->setToolTip("Sign in to Vocalis");
    m_twitchSignIn->setFixedHeight(28);
    m_twitchSignIn->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_twitchSignIn->setIcon(VectorIcons::iconVocalis(QColor(M3Theme::ColorOnPrimary), 16));
    twitchTopLayout->addWidget(m_twitchSignIn);

    m_linkTwitch = new QPushButton("Link Twitch", twitchTop);
    m_linkTwitch->setObjectName("twitchPrimary");
    m_linkTwitch->setFixedHeight(28);
    m_linkTwitch->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_linkTwitch->setIcon(VectorIcons::iconTwitch(QColor(Qt::white), 14));
    twitchTopLayout->addWidget(m_linkTwitch);
    m_refreshTwitch = iconButton(twitchTop, refreshIcon, "Refresh Twitch status");
    m_refreshTwitch->setObjectName("twitchRefresh");
    m_refreshTwitch->setFixedSize(28, 28);
    m_refreshTwitch->setIconSize(QSize(16, 16));
    twitchTopLayout->addWidget(m_refreshTwitch);
    twitch->addRow(twitchTop);

    // Broadcast switch row, then the language chips grid; the hint, when
    // shown, wraps on its own line below.
    auto *twitchBottom = new QWidget(twitchPanel);
    auto *twitchBottomLayout = new QVBoxLayout(twitchBottom);
    twitchBottomLayout->setContentsMargins(0, 0, 0, 0);
    twitchBottomLayout->setSpacing(4);
    auto *switchRow = new QHBoxLayout();
    switchRow->setContentsMargins(0, 0, 0, 0);
    switchRow->setSpacing(12);
    m_broadcast = new Switch("Broadcast", twitchBottom);
    m_broadcast->setObjectName("twitchBroadcast");
    m_broadcast->setToolTip("Send captions to the Twitch extension");
    switchRow->addWidget(m_broadcast);
    switchRow->addStretch(1);
    twitchBottomLayout->addLayout(switchRow);

    // Twitch destinations, dashboard-style simplified (no presets): header
    // with "n / 4" count, selected languages as removable chips, and a
    // collapsible catalog behind "+ Add language".
    auto *langHeader = new QWidget(twitchBottom);
    auto *langHeaderLayout = new QHBoxLayout(langHeader);
    langHeaderLayout->setContentsMargins(0, 0, 0, 0);
    langHeaderLayout->setSpacing(6);
    m_twitchLangLabel = new QLabel("Languages", langHeader);
    m_twitchLangLabel->setObjectName("secondary");
    m_twitchLangLabel->setToolTip("Up to 4 languages for the Twitch extension");
    m_twitchLangCount = new QLabel("0 / 4", langHeader);
    m_twitchLangCount->setObjectName("langCount");
    langHeaderLayout->addWidget(m_twitchLangLabel);
    langHeaderLayout->addWidget(m_twitchLangCount);
    langHeaderLayout->addStretch(1);
    twitchBottomLayout->addWidget(langHeader);

    m_twitchSelectedGrid = new QWidget(twitchBottom);
    m_twitchSelectedLayout = new QGridLayout(m_twitchSelectedGrid);
    m_twitchSelectedLayout->setContentsMargins(0, 0, 0, 0);
    m_twitchSelectedLayout->setSpacing(4);
    twitchBottomLayout->addWidget(m_twitchSelectedGrid);

    m_twitchAddLangButton = new QPushButton("+ Add language", twitchBottom);
    m_twitchAddLangButton->setObjectName("addLangButton");
    m_twitchAddLangButton->setAccessibleName("Add language");
    connect(m_twitchAddLangButton, &QPushButton::clicked, this, [this] { toggleTwitchCatalog(); });
    twitchBottomLayout->addWidget(m_twitchAddLangButton, 0, Qt::AlignLeft);

    m_twitchCatalog = new QWidget(twitchBottom);
    m_twitchCatalogLayout = new QGridLayout(m_twitchCatalog);
    m_twitchCatalogLayout->setContentsMargins(0, 0, 0, 0);
    m_twitchCatalogLayout->setSpacing(4);
    int langIndex = 0;
    for (const auto &language : languages) {
        const QString code = QString::fromLatin1(language.code);
        auto *button = new QPushButton(QString::fromLatin1(language.name), m_twitchCatalog);
        button->setObjectName("langCatalogButton");
        button->setCheckable(true);
        button->setFixedHeight(28);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setAccessibleName(QString::fromLatin1(language.name));
        button->setProperty("code", code);
        m_twitchCatalogLayout->addWidget(button, langIndex / 3, langIndex % 3);
        ++langIndex;
        m_twitchCatalogButtons.append(button);
        connect(button, &QPushButton::toggled, this, [this, code](bool checked) {
            QStringList next = m_twitchSelected;
            if (checked) {
                if (!next.contains(code))
                    next.append(code);
            } else {
                next.removeAll(code); // may leave zero destinations: Original only
            }
            applyTwitchSelection(next);
        });
    }
    m_twitchCatalog->hide();
    twitchBottomLayout->addWidget(m_twitchCatalog);

    m_twitchHint = new QLabel(twitchBottom);
    m_twitchHint->setObjectName("twitchHint");
    m_twitchHint->setWordWrap(true);
    twitchBottomLayout->addWidget(m_twitchHint);
    twitch->addRow(twitchBottom);

    layout->addStretch();

    auto *footer = new QWidget(this);
    footer->setObjectName("dockFooter");
    auto *footerLayout = new QVBoxLayout(footer);
    footerLayout->setContentsMargins(8, 6, 8, 6);
    footerLayout->setSpacing(6);

    m_accountPanel = new VocalisAccountPanel(*m_auth, footer, false, true);
    footerLayout->addWidget(m_accountPanel);

    auto *footerRow = new QWidget(footer);
    auto *footerRowLayout = new QHBoxLayout(footerRow);
    footerRowLayout->setContentsMargins(0, 0, 0, 0);
    footerRowLayout->setSpacing(6);
    footerRowLayout->addWidget(new VocalisAccountActions(*m_auth, footerRow), 1);

    auto *settings = new QToolButton(footerRow);
    settings->setObjectName("advancedSettings");
    settings->setAccessibleName("Advanced settings");
    settings->setToolTip("Advanced settings");
    settings->setIcon(VectorIcons::iconGear(buttonForeground, 18));
    settings->setIconSize(QSize(18, 18));
    settings->setFixedSize(32, 32);
    settings->setFocusPolicy(Qt::StrongFocus);
    footerRowLayout->addWidget(settings);
    footerLayout->addWidget(footerRow);
    root->addWidget(footer);

    connect(settings, &QToolButton::clicked, this, &TranslatorDock::openSettings);
    connect(m_pause, &QPushButton::clicked, this, [this] {
        toggle_active_filter_pause(m_filterId);
        refreshStatus();
    });
    connect(m_clear, &QPushButton::clicked, this, [this] { clear_active_filter_subtitles(m_filterId); });
    connect(refreshAudio, &QToolButton::clicked, this, &TranslatorDock::refreshAll);
    connect(refreshCaptions, &QToolButton::clicked, this, &TranslatorDock::refreshCaptionSources);
    connect(m_audioSource, &QComboBox::activated, this, [this] { selectFilter(m_audioSource->currentData().toString()); });
    connect(m_captionSource, &QComboBox::activated, this, [this] {
        save({{"target_source_name", m_captionSource->currentData()}});
    });
    connect(m_engines, &QComboBox::activated, this, [this] { save({{"engine_mode", m_engines->currentData()}}); });
    connect(m_spokenLanguage, &QComboBox::activated, this, [this] { save({{"lang_in", m_spokenLanguage->currentData()}}); });
    connect(m_captionLanguage, &QComboBox::activated, this, [this] {
        save({{"lang_out", m_captionLanguage->currentData()}});
    });
    connect(m_model, &QComboBox::activated, this, [this] { save({{"model_settings", m_model->currentData()}}); });
    connect(m_customModel, &QCheckBox::toggled, this, [this](bool checked) { save({{"use_custom_model", checked}}); });
    connect(m_modelPath, &QLineEdit::editingFinished, this, [this] {
        if (m_modelPath->isModified()) {
            m_modelPath->setModified(false);
            save({{"custom_model_path", m_modelPath->text().trimmed()}});
        }
    });
    connect(browseModel, &QToolButton::clicked, this, &TranslatorDock::browseModel);
    connect(m_compute, &QComboBox::activated, this, [this] { save({{"local_compute", m_compute->currentData()}}); });
    connect(m_download, &QPushButton::clicked, this, [this] {
        WhisperModelManager::instance().startDownload(m_model->currentData().toString());
        updateModelActions();
    });
    connect(m_cancelDownload, &QPushButton::clicked, this, [this] {
        WhisperModelManager::instance().cancelDownload();
        updateModelActions();
    });
    connect(m_deleteModel, &QToolButton::clicked, this, [this] {
        const auto model = m_model->currentData().toString();
        if (QMessageBox::question(this, "Delete model", QString("Delete %1?").arg(model),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes &&
            !WhisperModelManager::instance().deleteModel(model))
            QMessageBox::warning(this, "Delete model", "Could not delete model");
        updateModels();
    });
    connect(m_serverUrl, &QLineEdit::editingFinished, this, [this] {
        if (m_serverUrl->isModified())
            saveServer();
    });
    connect(m_serverToken, &QLineEdit::editingFinished, this, [this] {
        if (m_serverToken->isModified())
            saveServer();
    });
    connect(m_autoConnect, &QCheckBox::toggled, this, [this](bool checked) { save({{"auto_connect", checked}}); });
    connect(m_connect, &QPushButton::clicked, this, [this] {
        const auto status = get_active_filter_status(m_filterId);
        if (status.is_connected || status.is_connecting) {
            trigger_active_filter_disconnect(m_filterId);
        } else {
            if (m_engine == TranslatorEngine::Custom && !saveServer()) {
                m_serverUrl->setFocus();
                return;
            }
            if (get_active_filter_status(m_filterId).can_connect)
                trigger_active_filter_connect(m_filterId);
        }
        refreshStatus();
    });
    connect(m_twitchSignIn, &QPushButton::clicked, this, [this] {
        m_auth->startPairing();
        refreshStatus();
    });
    connect(m_linkTwitch, &QPushButton::clicked, this, [this] {
        if (!openWebPage(VocalisEndpoints::getDashboardWebUrl("accounts")))
            QMessageBox::warning(this, "Link Twitch", "Could not open Twitch accounts");
    });
    connect(m_refreshTwitch, &QToolButton::clicked, m_auth, &VocalisDeviceAuth::refreshProfile);
    connect(m_broadcast, &QCheckBox::toggled, this, [this](bool checked) { save({{"twitch_enabled", checked}}); });
    connect(m_autoClear, &QCheckBox::toggled, this, [this](bool checked) {
        save({{"auto_clear_seconds", checked ? m_autoClearSeconds->value() : 0}});
    });
    connect(m_autoClearSeconds, &QSpinBox::valueChanged, this, [this](int seconds) {
        if (m_autoClear->isChecked())
            save({{"auto_clear_seconds", seconds}});
    });
}

void TranslatorDock::refreshAudioSources()
{
    const QSignalBlocker blocker(m_audioSource);
    const QString previous = QString::fromStdString(m_filterId);
    m_filters = get_active_filter_list();
    m_audioSource->clear();
    for (const auto &filter : m_filters)
        m_audioSource->addItem(QString::fromStdString(filter.display_name), QString::fromStdString(filter.uuid));

    int index = m_audioSource->findData(previous);
    if (index < 0) {
        const auto saved = DockStateManager::load();
        const auto uuid = saved.value("last_selected_filter_uuid").toString();
        index = m_audioSource->findData(uuid);
        if (index < 0 && uuid.isEmpty())
            index = m_audioSource->findText(saved.value("last_selected_filter").toString());
    }
    m_audioSource->setCurrentIndex(index >= 0 ? index : (m_filters.empty() ? -1 : 0));
    m_filterId = m_audioSource->currentData().toString().toStdString();
}

void TranslatorDock::refreshCaptionSources()
{
    OBSSourceAutoRelease filter = get_translator_filter(m_filterId);
    if (filter) {
        OBSDataAutoRelease data = obs_source_get_settings(filter);
        populateCaptionSources(*m_captionSource, QString::fromUtf8(obs_data_get_string(data, "target_source_name")));
        m_captionWarning->setVisible(m_captionSource->count() == 1);
    }
}

void TranslatorDock::refreshAll()
{
    m_refreshing = true;
    refreshAudioSources();
    loadFilter();
    refreshStatus();
    m_refreshing = false;
}

void TranslatorDock::selectFilter(const QString &uuid)
{
    refreshAudioSources();
    const int index = m_audioSource->findData(uuid);
    if (index >= 0) {
        m_filterId = uuid.toStdString();
        selectValue(*m_audioSource, uuid);
        DockStateManager::saveFilter(uuid, m_audioSource->currentText());
    }
    loadFilter();
    refreshStatus();
}

void TranslatorDock::loadFilter()
{
    OBSSourceAutoRelease source = get_translator_filter(m_filterId);
    observeFilter(source);
    if (!source)
        return;

    const QSignalBlocker clearBlocker(m_autoClear);
    const QSignalBlocker timeBlocker(m_autoClearSeconds);
    const QSignalBlocker broadcastBlocker(m_broadcast);
    const QSignalBlocker autoConnectBlocker(m_autoConnect);
    const QSignalBlocker customModelBlocker(m_customModel);
    OBSDataAutoRelease data = obs_source_get_settings(source);
    auto value = [&data](const char *key) { return QString::fromUtf8(obs_data_get_string(data, key)); };

    const bool sourceChanged = m_loadedFilterId != m_filterId;
    if (sourceChanged) {
        m_serverError->hide();
        if (m_serverToken->echoMode() == QLineEdit::Normal)
            m_serverToken->actions().constFirst()->trigger();
    }
    m_loadedFilterId = m_filterId;

    m_engine = get_translator_engine(data);
    selectValue(*m_engines, translator_engine_key(m_engine));
    updateEngineTooltip(*m_engines);
    populateCaptionSources(*m_captionSource, value("target_source_name"));
    m_captionWarning->setVisible(m_captionSource->count() == 1);
    selectValue(*m_spokenLanguage, value("lang_in"));
    m_localCanTranslate = true;
    if (m_engine == TranslatorEngine::Local) {
        const QString modelName = obs_data_get_bool(data, "use_custom_model")
                                      ? QFileInfo(value("custom_model_path")).fileName()
                                      : value("model_settings");
        m_localCanTranslate = !whisperModelEnglishOnly(modelName);
    }
    populateCaptionLanguages(*m_captionLanguage, m_engine, value("lang_out"), m_localCanTranslate);
    selectValue(*m_compute, value("local_compute"));

    // A refresh from another control must not replace an in-progress text edit.
    const auto syncText = [sourceChanged](QLineEdit *field, const QString &text) {
        if (sourceChanged || !field->isModified())
            field->setText(text);
    };
    syncText(m_modelPath, value("custom_model_path"));
    syncText(m_serverUrl, value("ws_url"));
    syncText(m_serverToken, value("ws_token"));

    m_customModel->setChecked(obs_data_get_bool(data, "use_custom_model"));
    m_autoConnect->setChecked(obs_data_get_bool(data, "auto_connect"));
    const auto clearSeconds = obs_data_get_int(data, "auto_clear_seconds");
    m_autoClear->setChecked(clearSeconds > 0);
    m_autoClearSeconds->setValue(clearSeconds > 0 ? int(clearSeconds) : 5);
    m_autoClearSeconds->setVisible(clearSeconds > 0);
    m_broadcast->setChecked(obs_data_get_bool(data, "twitch_enabled"));

    m_langIn = value("lang_in");
    m_langOut = value("lang_out");
    const auto twitchLanguages = limit_twitch_languages(obs_data_get_string(data, "twitch_target_langs"),
                                                       obs_data_get_string(data, "lang_in"),
                                                       obs_data_get_string(data, "lang_out"));
    const auto codes = QString::fromStdString(twitchLanguages).split(',', Qt::SkipEmptyParts);
    syncTwitchLanguages(codes);
    updateModels();
}

void TranslatorDock::updateModels()
{
    if (m_engine != TranslatorEngine::Local)
        return;

    OBSSourceAutoRelease source = get_translator_filter(m_filterId);
    if (!source)
        return;
    OBSDataAutoRelease data = obs_source_get_settings(source);
    const auto selected = QString::fromUtf8(obs_data_get_string(data, "model_settings"));
    populateModels(*m_model, selected);
    m_model->setEnabled(!m_customModel->isChecked());
    m_customModelFields->setVisible(m_customModel->isChecked());
    updateModelActions();
}

void TranslatorDock::updateModelActions()
{
    const auto &manager = WhisperModelManager::instance();
    const auto &download = manager.download();
    const QString name = m_model->currentData().toString();
    const bool useCatalog = !m_customModel->isChecked() && !name.isEmpty();
    const bool ready = useCatalog && !WhisperModelManager::modelPath(name).isEmpty();
    const bool active = !download.fileName.isEmpty();
    m_progress->setVisible(active);
    m_progressBar->setVisible(active);
    m_cancelDownload->setVisible(active);
    m_cancelDownload->setEnabled(!manager.cancelRequested());
    if (active) {
        m_progress->setText(download.statusText());
        m_progressBar->setRange(0, download.total > 0 ? 100 : 0);
        if (download.total > 0)
            m_progressBar->setValue(int(std::clamp(download.received * 100 / download.total, qint64(0), qint64(100))));
    }
    m_downloadError->setVisible(!active && !ready && useCatalog && manager.failedModel() == name);
    m_download->setVisible(!active && !ready && useCatalog &&
                           std::any_of(WhisperModelManager::getModels().begin(), WhisperModelManager::getModels().end(),
                                       [&name](const auto &model) { return model.fileName == name; }));
    m_deleteModel->setVisible(!active && ready && WhisperModelManager::canDeleteModel(name));
}

void TranslatorDock::browseModel()
{
    const std::string filterId = m_filterId;
    const auto path = QFileDialog::getOpenFileName(this, "Select model", m_modelPath->text(), "Whisper models (*.bin *.gguf)");
    if (path.isEmpty())
        return;

    OBSSourceAutoRelease source = get_translator_filter(filterId);
    applySettings(source, {{"use_custom_model", true}, {"custom_model_path", path}});
    if (filterId == m_filterId) {
        m_modelPath->setText(path);
        loadFilter();
        refreshStatus();
    }
}

bool TranslatorDock::saveServer()
{
    const auto url = m_serverUrl->text().trimmed();
    const bool invalid = !url.isEmpty() && !valid_translator_server(url.toStdString());
    m_serverError->setVisible(invalid);
    if (invalid)
        return false;

    const auto token = m_serverToken->text().trimmed();
    OBSSourceAutoRelease source = get_translator_filter(m_filterId);
    if (!source)
        return false;
    OBSDataAutoRelease settings = obs_source_get_settings(source);
    if (url != QString::fromUtf8(obs_data_get_string(settings, "ws_url")) ||
        token != QString::fromUtf8(obs_data_get_string(settings, "ws_token"))) {
        m_serverUrl->setModified(false);
        m_serverToken->setModified(false);
        save({{"ws_url", url}, {"ws_token", token}});
    }
    return !url.isEmpty();
}

void TranslatorDock::refreshAccount()
{
    VocalisSession session;
    m_signedIn = VocalisSessionManager::load(session) && !session.streamerKey.isEmpty();
    m_twitchLinked = m_signedIn && session.twitchConnected && !session.twitchChannelId.isEmpty();
    if (m_twitchLinked) {
        const auto name = session.twitchUsername.isEmpty() ? session.twitchChannelId : '@' + session.twitchUsername;
        m_twitchAvatar->setPixmap(VocalisSessionManager::getCircularAvatar(20));
        m_twitchChannel->setText(name);
        m_twitchChannel->setToolTip(name);
    }
}

void TranslatorDock::syncTwitchLanguages(const QStringList &selected)
{
    // The spoken (input) language is never a Twitch destination and never
    // counts toward the 4 slots.
    const QString spoken = m_langIn.trimmed().toLower();
    // Local mode can only produce the spoken language, or English when the
    // caption is translated to English with a multilingual model. Other
    // stored destinations stay saved (for cloud engines) but are not shown
    // as selected here.
    const bool localEnAvailable = m_engine == TranslatorEngine::Local && m_localCanTranslate &&
                                  m_langOut.trimmed().toLower() == "en";
    QStringList codes;
    for (const QString &code : selected) {
        const QString trimmed = code.trimmed().toLower();
        if (trimmed.isEmpty() || trimmed == spoken || codes.contains(trimmed))
            continue;
        if (m_engine == TranslatorEngine::Local && !(localEnAvailable && trimmed == "en"))
            continue;
        codes.append(trimmed);
    }
    m_twitchSelected = codes;

    // Total translated languages is capped at 4, and a translated caption
    // language (Caption language != Original/spoken) uses one of those
    // slots even when it is not explicitly selected as a destination.
    // The spoken language never counts (filtered above).
    const QString caption = m_langOut.trimmed().toLower();
    const bool captionTranslated = !caption.isEmpty() && caption != "original" && caption != spoken;
    const int total = codes.size() + (captionTranslated && !codes.contains(caption) ? 1 : 0);
    m_twitchLangCount->setText(QString("%1 / 4").arg(total));
    m_twitchLangCount->setToolTip(captionTranslated
                                     ? "Caption language counts toward the 4"
                                     : "Up to 4 languages for the Twitch extension");

    // Rebuild the selected-language chips (click a chip to remove it).
    while (QLayoutItem *item = m_twitchSelectedLayout->takeAt(0)) {
        if (QWidget *widget = item->widget())
            delete widget;
        delete item;
    }
    int index = 0;
    // Informational voice chip: the spoken language is always sent to
    // Twitch as "Original" (the extension offers it unconditionally), but
    // it is not selectable here and does not count toward the 4.
    for (const auto &language : languages) {
        if (spoken == QString::fromLatin1(language.code)) {
            auto *voiceChip = new QPushButton(
                QString("%1 · %2").arg(QString::fromLatin1(language.name), spoken.toUpper()),
                m_twitchSelectedGrid);
            voiceChip->setObjectName("voiceLangChip");
            voiceChip->setFixedHeight(28);
            voiceChip->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            voiceChip->setEnabled(false);
            voiceChip->setToolTip("Spoken language — always sent to Twitch as Original; doesn't count toward the 4");
            voiceChip->setAccessibleName("Spoken language " + QString::fromLatin1(language.name));
            m_twitchSelectedLayout->addWidget(voiceChip, index / 2, index % 2);
            ++index;
            break;
        }
    }
    for (const QString &code : codes) {
        QString name = code.toUpper();
        for (const auto &language : languages) {
            if (code == QString::fromLatin1(language.code)) {
                name = QString::fromLatin1(language.name);
                break;
            }
        }
        auto *chip = new QPushButton(QString("%1 · %2 ×").arg(name, code.toUpper()), m_twitchSelectedGrid);
        chip->setObjectName("selectedLangChip");
        chip->setFixedHeight(28);
        chip->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        chip->setToolTip("Remove " + name);
        chip->setAccessibleName("Remove " + name);
        m_twitchSelectedLayout->addWidget(chip, index / 2, index % 2);
        ++index;
        connect(chip, &QPushButton::clicked, this, [this, code] {
            // Removing the last destination is allowed: only the original
            // (voice) language remains, which is always sent anyway.
            QStringList next = m_twitchSelected;
            next.removeAll(code);
            applyTwitchSelection(next);
        });
    }

    // Catalog buttons: the spoken language is not shown at all; the rest
    // reflow into the grid without a gap. Unselected buttons disable once
    // the total (including a translated caption language) reaches 4 — the
    // caption language itself stays selectable, it does not add a slot.
    const bool atLimit = total >= 4;
    int visibleIndex = 0;
    for (QPushButton *button : m_twitchCatalogButtons) {
        const QString code = button->property("code").toString();
        const bool isSpoken = code == spoken;
        const bool checked = !isSpoken && codes.contains(code);
        const QSignalBlocker blocker(button);
        button->setChecked(checked);
        const bool localEnabled = code == "en" && localEnAvailable;
        button->setEnabled(!isSpoken &&
                           (m_engine == TranslatorEngine::Local
                                ? localEnabled
                                : (!atLimit || checked || (captionTranslated && code == caption))));
        button->setVisible(!isSpoken);
        m_twitchCatalogLayout->removeWidget(button);
        if (!isSpoken) {
            m_twitchCatalogLayout->addWidget(button, visibleIndex / 3, visibleIndex % 3);
            ++visibleIndex;
        }
    }
}

void TranslatorDock::applyTwitchSelection(QStringList selected)
{
    selected.removeAll(m_langIn.trimmed().toLower()); // spoken language is never a destination
    const std::string limited =
        limit_twitch_languages(selected.join(',').toStdString(), m_langIn.toStdString(), m_langOut.toStdString());
    save({{"twitch_target_langs", QString::fromStdString(limited)}}); // reloads + resyncs chips/catalog
}

void TranslatorDock::toggleTwitchCatalog()
{
    m_twitchCatalogOpen = !m_twitchCatalogOpen;
    m_twitchCatalog->setVisible(m_twitchCatalogOpen && m_twitchLinked);
    m_twitchAddLangButton->setText(m_twitchCatalogOpen ? "Close" : "+ Add language");
}

void TranslatorDock::refreshStatus()
{
    if (m_accountPanel)
        m_accountPanel->setVisible(m_signedIn || m_auth->isPairing() || m_accountPanel->hasMessage());

    if (!m_refreshing && !sameFilterList(m_filters, get_active_filter_list())) {
        refreshAll();
        return;
    }

    const auto status = get_active_filter_status(m_filterId);
    m_controls->setVisible(status.has_active_filter);
    m_empty->setVisible(!status.has_active_filter);
    m_pause->setEnabled(status.has_active_filter);
    m_clear->setEnabled(status.has_active_filter);
    if (!status.has_active_filter) {
        m_loadedFilterId.clear();
        m_status->setText("Idle");
        m_status->setToolTip(QString());
        m_statusIcon->setPixmap(VectorIcons::iconMic(QColor(M3Theme::ColorOnSurfaceVariant), 18).pixmap(18, 18));
        return;
    }

    const bool local = m_engine == TranslatorEngine::Local;
    const bool vocalis = m_engine == TranslatorEngine::Vocalis;
    m_local->setVisible(local);
    m_remote->setVisible(!local);
    m_serverFields->setVisible(m_engine == TranslatorEngine::Custom);

    const QString pauseAction = status.is_paused ? "Resume" : "Pause";
    if (m_pause->text() != pauseAction) {
        m_pause->setText(pauseAction);
        m_pause->setIcon(status.is_paused
            ? VectorIcons::iconPlay(QColor(M3Theme::ColorOnSecondaryContainer), 14)
            : VectorIcons::iconPause(QColor(M3Theme::ColorOnSecondaryContainer), 14));
    }

    QString audioState = "Listening";
    QIcon statusIcon = VectorIcons::iconMic(QColor(M3Theme::ColorOnSurfaceVariant), 18);
    const auto vadEngine = status.vad_model_loaded ? "Silero VAD" : "RMS detection";
    QString audioHint = QString::fromLatin1(vadEngine);
    if (status.is_paused) {
        audioState = "Paused";
        statusIcon = VectorIcons::iconPause(QColor(M3Theme::ColorError), 18);
    } else if (status.is_muted) {
        audioState = "Muted";
        statusIcon = VectorIcons::iconMicMuted(QColor(M3Theme::ColorWarning), 18);
    } else if (local && !status.model_ready) {
        audioState = "Model needed";
    } else if (status.in_speech) {
        audioState = "Speaking";
        statusIcon = VectorIcons::iconMicWaves(QColor(M3Theme::ColorSuccess), 18);
        audioHint = QString("%1 · %2%").arg(vadEngine).arg(qBound(0, int(status.speech_probability * 100), 100));
    }
    if (m_status->text() != audioState) {
        m_status->setText(audioState);
        m_statusIcon->setPixmap(statusIcon.pixmap(18, 18));
    }
    m_status->setToolTip(audioHint);

    if (!local) {
        QString connection = QString::fromStdString(status.connection_status);
        if (vocalis && !m_signedIn) {
            connection = "Sign in to connect";
        } else if (!status.can_connect && m_engine == TranslatorEngine::Custom) {
            connection = "Set server URL";
        } else if (status.is_connecting) {
            connection = "Connecting…";
        }
        m_remoteStatus->setText(connection);
        m_connect->setEnabled(status.is_connected || status.is_connecting || status.can_connect || !vocalis);
        m_connect->setText(status.is_connected ? "Disconnect" : status.is_connecting ? "Cancel" : "Connect");
        m_autoConnect->setEnabled(!vocalis || m_signedIn);
    }

    // Twitch publishing only needs a Vocalis account session with Twitch
    // linked. It is available with every engine: Vocalis publishes through
    // the /ws/audio gateway, Local/Custom publish the finished captions.
    const bool linked = m_signedIn && m_twitchLinked;
    const bool broadcast = m_broadcast->isChecked();
    const bool pairing = m_auth->isPairing();
    const bool showSignIn = !m_signedIn;
    const bool showHint = !m_signedIn || !linked;

    m_broadcast->setVisible(linked);
    m_twitchAvatar->setVisible(linked);
    m_twitchChannel->setVisible(linked);
    m_twitchLangLabel->setVisible(linked);
    m_twitchLangCount->setVisible(linked);
    m_twitchSelectedGrid->setVisible(linked);
    m_twitchAddLangButton->setVisible(linked);
    m_twitchCatalog->setVisible(linked && m_twitchCatalogOpen);
    m_twitchSignIn->setVisible(showSignIn);
    m_twitchSignIn->setEnabled(showSignIn && !pairing);
    m_twitchSignIn->setText(pairing ? "Waiting…" : "Sign in");
    m_twitchHint->setVisible(showHint);
    m_twitchHint->setToolTip(m_twitchHint->text());
    m_linkTwitch->setVisible(m_signedIn && !linked);
    m_refreshTwitch->setVisible(m_signedIn);

    if (!m_signedIn) {
        m_twitchStatus->setText(pairing ? "Waiting…" : "Not signed in");
        m_twitchHint->setText(pairing
            ? "Complete sign-in below."
            : "Sign in to send captions to Twitch.");
        m_twitchHint->setToolTip(pairing
            ? "Complete sign-in in the Vocalis account section below."
            : "To send captions to the Vocalis Captions Twitch extension, sign in to Vocalis.");
    } else if (!linked) {
        m_twitchStatus->setText("Unlinked");
        m_twitchHint->setText("Link Twitch to send captions.");
        m_twitchHint->setToolTip("Link your Twitch account to send captions to the extension.");
    } else if (!broadcast) {
        m_twitchStatus->setText("Off");
        m_twitchHint->setText(QString());
    } else if (status.is_paused) {
        m_twitchStatus->setText("Paused");
        m_twitchHint->setText(QString());
    } else if (!vocalis && status.twitch_state == "error") {
        m_twitchStatus->setText("Error");
        const QString reason = QString::fromStdString(status.twitch_reason);
        m_twitchHint->setText(reason == "auth"
                                  ? "Captions were not sent: sign in again."
                                  : "Captions could not be sent to Twitch.");
        m_twitchHint->setToolTip("Check your Vocalis sign-in and Twitch link, then speak again.");
    } else if (vocalis) {
        m_twitchStatus->setText(status.twitch_active && status.is_connected ? "Broadcasting" : "Ready");
        m_twitchHint->setText(QString());
    } else {
        // Local/Custom: captions are published as they are transcribed; no
        // WebSocket connection or Vocalis engine is involved.
        m_twitchStatus->setText(status.twitch_state == "publishing" ? "Publishing" : "Ready");
        m_twitchHint->setText(QString());
    }
    m_twitchStatus->setToolTip(m_twitchHint->text().isEmpty() ? m_twitchChannel->toolTip()
                                                              : m_twitchHint->toolTip());
}

void TranslatorDock::save(const QVariantMap &values)
{
    OBSSourceAutoRelease source = get_translator_filter(m_filterId);
    applySettings(source, values);
    loadFilter();
    refreshStatus();
}

void TranslatorDock::openSettings()
{
    if (m_settingsOpen)
        return;
    m_settingsOpen = true;
    std::unique_ptr<TranslatorSettingsDialog> dialog;
    {
        OBSSourceAutoRelease source = get_translator_filter(m_filterId);
        dialog = std::make_unique<TranslatorSettingsDialog>(
            source, *m_auth, static_cast<QWidget *>(obs_frontend_get_main_window()));
    }
    dialog->exec();
    m_settingsOpen = false;
    refreshAll();
}

void TranslatorDock::stop()
{
    m_refreshTimer->stop();
    observeFilter(nullptr);
    m_auth->cancelPairing();
    WhisperModelManager::instance().shutdown();
}

static void frontendEvent(obs_frontend_event event, void *)
{
    if (!dock)
        return;

    switch (event) {
    case OBS_FRONTEND_EVENT_FINISHED_LOADING:
    case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
        dock->refreshAll();
        break;
    case OBS_FRONTEND_EVENT_STREAMING_STARTED:
    case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
        refresh_translator_connections();
        dock->refreshAll();
        break;
    case OBS_FRONTEND_EVENT_EXIT:
        exiting = true;
        dock->stop();
        break;
    default:
        break;
    }
}

bool translator_dock_registered()
{
    return !dock.isNull();
}

bool translator_dock_visible()
{
    auto *host = dockHost();
    return host && host->isVisible();
}

void open_translator_dock(const char *filterUuid)
{
    if (!dock || exiting)
        return;
    const QString uuid = QString::fromUtf8(filterUuid);
    QMetaObject::invokeMethod(dock.data(), [uuid] {
        if (!dock || exiting)
            return;
        auto *host = dockHost();
        if (host) {
            host->show();
            host->raise();
            if (host->isFloating())
                host->activateWindow();
        }
        dock->selectFilter(uuid);
    }, Qt::QueuedConnection);
}

extern "C" void init_translator_dock(void)
{
    if (dock)
        return;
    auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
    if (!mainWindow)
        return;

    auto *widget = new TranslatorDock(mainWindow);
    if (!obs_frontend_add_dock_by_id(dockId, "Vocalis Captions", widget)) {
        delete widget;
        return;
    }
    dock = widget;
    obs_frontend_add_event_callback(frontendEvent, nullptr);
    toolsAction = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("Vocalis Captions Settings"));
    if (toolsAction)
        QObject::connect(toolsAction, &QAction::triggered, widget, &TranslatorDock::openSettings);
}

extern "C" void free_translator_dock(void)
{
    WhisperModelManager::instance().shutdown();
    if (exiting)
        return;
    if (dock) {
        obs_frontend_remove_event_callback(frontendEvent, nullptr);
        obs_frontend_remove_dock(dockId);
    }
    delete toolsAction.data();
}
