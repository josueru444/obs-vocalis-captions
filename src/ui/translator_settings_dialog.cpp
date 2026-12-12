#include "translator_settings_dialog.h"
#include "m3_theme.h"
#include "translator_controls.h"
#include "vocalis_device_auth.h"
#include "vocalis_account_panel.h"
#include "../vocalis_endpoints.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSizePolicy>
#include <QSpinBox>
#include <QTabWidget>

using namespace TranslatorControls;

TranslatorSettingsDialog::TranslatorSettingsDialog(obs_source_t *source, VocalisDeviceAuth &auth,
                                                   QWidget *parent)
    : QDialog(parent), m_source(OBSGetWeakRef(source)),
      m_sourceId(source ? obs_source_get_uuid(source) : ""), m_auth(auth)
{
    setObjectName("vocalisSettings");
    setWindowTitle("Vocalis Captions Settings");
    setStyleSheet(M3Theme::getDialogStylesheet());
    resize(660, 620);
    setupUi();
    loadSettings();
    updateAccount();
    updateModels();

    if (source && m_engine->currentData().toString() == "custom")
        m_tabs->setCurrentWidget(m_serverPage);
}

static QSpinBox *integerField(QWidget *parent, int minimum, int maximum, int step = 1)
{
    auto *field = new SpinBox<QSpinBox>(parent);
    field->setRange(minimum, maximum);
    field->setSingleStep(step);
    return field;
}

void TranslatorSettingsDialog::setupUi()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs, 1);

    auto addPage = [this](const QString &title) {
        auto *page = new QWidget(m_tabs);
        m_tabs->addTab(page, title);
        auto *form = new QFormLayout(page);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setContentsMargins(16, 16, 16, 16);
        form->setVerticalSpacing(10);
        return form;
    };

    m_engine = new ComboBox(this);
    m_engine->setObjectName("engine");
    auto *engineRow = new QFormLayout();
    engineRow->setContentsMargins(4, 0, 4, 0);
    engineRow->addRow("Engine", m_engine);
    populateEngines(*m_engine);
    layout->insertLayout(0, engineRow);

    auto *account = addPage("Account");
    m_accountPage = account->parentWidget();
    account->addRow(new VocalisAccountPanel(m_auth, this));
    m_vocalisAutoConnect = new CheckBox("Auto-connect on startup", this);
    m_vocalisAutoConnect->setObjectName("vocalisAutoConnect");
    account->addRow(m_vocalisAutoConnect);

    m_accountTwitch = new QLabel(this);
    m_accountTwitch->setTextFormat(Qt::PlainText);
    m_accountTwitch->setWordWrap(true);
    m_linkTwitch = new QPushButton("Link Twitch", this);
    auto *linkedAccount = new QHBoxLayout();
    linkedAccount->addWidget(m_accountTwitch, 1);
    linkedAccount->addWidget(m_linkTwitch);
    account->addRow(linkedAccount);
    connect(m_linkTwitch, &QPushButton::clicked, this, [this] {
        if (!openWebPage(VocalisEndpoints::getDashboardWebUrl("accounts")))
            m_accountTwitch->setText("Could not open Twitch accounts");
    });
    connect(&m_auth, &VocalisDeviceAuth::pairingStatusChanged, this,
            &TranslatorSettingsDialog::updateTwitchState);
    connect(&m_auth, &VocalisDeviceAuth::pairingCodeReady, this,
            &TranslatorSettingsDialog::updateTwitchState);
    connect(&m_auth, &VocalisDeviceAuth::pairingFailed, this,
            &TranslatorSettingsDialog::updateTwitchState);
    connect(&m_auth, &VocalisDeviceAuth::pairingSuccess, this, &TranslatorSettingsDialog::updateAccount);
    connect(&m_auth, &VocalisDeviceAuth::profileRefreshed, this, &TranslatorSettingsDialog::updateAccount);
    connect(&m_auth, &VocalisDeviceAuth::loggedOut, this, &TranslatorSettingsDialog::updateAccount);

    auto *local = addPage("Local");
    m_model = new ComboBox(this);
    m_model->setObjectName("whisperModel");
    local->addRow("Model", m_model);
    m_customModel = new CheckBox("Use custom model", this);
    local->addRow(m_customModel);
    m_modelPath = new QLineEdit(this);
    m_modelPath->setAccessibleName("Custom model file");
    m_browse = new QPushButton("Browse", this);
    auto *pathRow = new QHBoxLayout();
    pathRow->addWidget(m_modelPath, 1);
    pathRow->addWidget(m_browse);
    local->addRow(pathRow);

    m_compute = new ComboBox(this);
    m_compute->setObjectName("compute");
    m_compute->addItem("Auto", "auto");
    m_compute->addItem("CPU", "cpu");
    local->addRow("Compute", m_compute);
    m_threads = integerField(this, 1, 16);
    local->addRow("CPU threads", m_threads);
    m_downloadText = new QLabel(this);
    m_cancelDownload = new QPushButton("Cancel download", this);
    auto *downloadRow = new QHBoxLayout();
    downloadRow->addWidget(m_downloadText, 1);
    downloadRow->addWidget(m_cancelDownload);
    local->addRow(downloadRow);

    auto *server = addPage("Custom Server");
    m_serverPage = server->parentWidget();
    m_useServer = new CheckBox("Use Custom Server", this);
    m_useServer->setObjectName("useCustomServer");
    server->addRow(m_useServer);
    m_autoConnect = new CheckBox("Auto-connect on startup", this);
    m_autoConnect->setObjectName("autoConnect");
    server->addRow(m_autoConnect);
    m_serverUrl = new QLineEdit(this);
    m_serverUrl->setObjectName("serverUrl");
    m_serverUrl->setPlaceholderText("wss://");
    m_serverToken = new QLineEdit(this);
    m_serverToken->setObjectName("serverToken");
    configureTokenField(*m_serverToken);
    server->addRow("Server URL", m_serverUrl);
    server->addRow("Access token", m_serverToken);

    m_sampling = new ComboBox(this);
    m_sampling->setObjectName("captionSampling");
    m_sampling->addItem("Real-time · 500 ms", "realtime");
    m_sampling->addItem("Balanced · 1300 ms", "balanced");
    m_sampling->addItem("High accuracy · 1800 ms", "precision");
    m_sampling->addItem("Custom", "custom");
    server->addRow("Caption updates", m_sampling);
    m_sampleInterval = integerField(this, 500, 5000, 50);
    m_sampleInterval->setSuffix(" ms");
    server->addRow("Update interval", m_sampleInterval);

    auto *languagePage = addPage("Languages");
    m_captionSource = new ComboBox(this);
    languagePage->addRow("Caption source", m_captionSource);
    m_spoken = new ComboBox(this);
    m_spoken->setObjectName("spokenLanguage");
    populateSpokenLanguages(*m_spoken);
    languagePage->addRow("Spoken language", m_spoken);
    m_output = new ComboBox(this);
    m_output->setObjectName("captionLanguage");
    languagePage->addRow("Caption language", m_output);

    auto *twitch = addPage("Twitch");
    m_twitchPage = twitch->parentWidget();
    m_twitchPage->setObjectName("twitchPage");
    m_tabs->setTabIcon(m_tabs->indexOf(m_twitchPage), VectorIcons::iconTwitch(QColor(M3Theme::ColorTwitchLight), 16));

    m_twitchState = new QLabel(this);
    m_twitchState->setObjectName("twitchStatus");
    m_twitchState->setTextFormat(Qt::PlainText);
    m_twitchState->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    twitch->addRow("Status", m_twitchState);

    m_twitchHint = new QLabel(this);
    m_twitchHint->setObjectName("twitchHint");
    m_twitchHint->setWordWrap(true);
    twitch->addRow(m_twitchHint);

    m_twitchSignIn = new QPushButton("Sign in to Vocalis", this);
    m_twitchSignIn->setObjectName("primary");
    m_twitchSignIn->setMinimumHeight(36);
    m_twitchSignIn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_twitchSignIn->setIcon(VectorIcons::iconVocalis(QColor(M3Theme::ColorOnPrimary), 18));
    twitch->addRow(m_twitchSignIn);

    m_twitchLink = new QPushButton("Link Twitch", this);
    m_twitchLink->setObjectName("twitchPrimary");
    m_twitchLink->setMinimumHeight(34);
    m_twitchLink->setIcon(VectorIcons::iconTwitch(QColor(Qt::white), 16));
    twitch->addRow(m_twitchLink);

    m_broadcast = new CheckBox("Broadcast", this);
    m_broadcast->setObjectName("twitchBroadcast");
    twitch->addRow(m_broadcast);

    m_twitchLanguages = new QWidget(this);
    auto *languageGrid = new QGridLayout(m_twitchLanguages);
    languageGrid->setContentsMargins(0, 0, 0, 0);
    int index = 0;
    for (const auto &language : languages) {
        auto *check = new CheckBox(language.name, m_twitchLanguages);
        check->setProperty("language", QString::fromLatin1(language.code));
        languageGrid->addWidget(check, index / 3, index % 3);
        ++index;
        m_languages.append(check);
        connect(check, &QCheckBox::toggled, this, [this] {
            if (!m_loading)
                updateTwitchLanguages(false);
        });
    }
    twitch->addRow("Twitch languages", m_twitchLanguages);
    m_twitchQuota = new QLabel(this);
    m_twitchQuota->setObjectName("secondary");
    m_twitchQuota->setWordWrap(true);
    twitch->addRow(m_twitchQuota);

    auto *speech = addPage("Display and VAD");
    m_autoClear = new CheckBox("Auto-clear after silence", this);
    m_autoClear->setObjectName("autoClear");
    m_clearSeconds = integerField(this, 1, 30);
    m_clearSeconds->setSuffix(" s");
    m_clearSeconds->setAccessibleName("Auto-clear delay");
    auto *clearControls = new QHBoxLayout();
    clearControls->addWidget(m_autoClear);
    clearControls->addWidget(m_clearSeconds);
    clearControls->addStretch();
    speech->addRow(clearControls);

    m_voiceSensitivity = new SpinBox<QDoubleSpinBox>(this);
    m_voiceSensitivity->setRange(0.10, 0.90);
    m_voiceSensitivity->setSingleStep(0.05);
    speech->addRow("Voice sensitivity", m_voiceSensitivity);
    m_silenceThreshold = new SpinBox<QDoubleSpinBox>(this);
    m_silenceThreshold->setRange(0.001, 0.020);
    m_silenceThreshold->setDecimals(3);
    m_silenceThreshold->setSingleStep(0.001);
    speech->addRow("Silence threshold", m_silenceThreshold);
    m_minSpeech = integerField(this, 50, 2000, 50);
    m_minSpeech->setSuffix(" ms");
    speech->addRow("Minimum speech", m_minSpeech);
    m_hangover = integerField(this, 100, 3000, 50);
    m_hangover->setSuffix(" ms");
    speech->addRow("Speech end delay", m_hangover);

    m_error = new QLabel(this);
    m_error->setObjectName("error");
    m_error->hide();
    layout->addWidget(m_error);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    m_save = buttons->button(QDialogButtonBox::Save);
    m_save->setText("Save");
    m_save->setObjectName("primary");
    buttons->button(QDialogButtonBox::Cancel)->setText("Cancel");
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &TranslatorSettingsDialog::saveSettings);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_engine, &QComboBox::activated, this, [this] {
        updateFields();
        if (m_engine->currentData().toString() == "vocalis")
            updateTwitchLanguages(true);
    });
    connect(m_useServer, &QCheckBox::toggled, this, [this](bool useServer) {
        if (!m_loading) {
            selectValue(*m_engine, useServer ? QString("custom") : m_otherEngine);
            updateFields();
        }
    });
    connect(m_autoConnect, &QCheckBox::toggled, m_vocalisAutoConnect, &QCheckBox::setChecked);
    connect(m_vocalisAutoConnect, &QCheckBox::toggled, m_autoConnect, &QCheckBox::setChecked);
    connect(m_spoken, &QComboBox::activated, this, [this] { updateTwitchLanguages(true); });
    connect(m_output, &QComboBox::activated, this, [this] {
        m_outputLanguage = m_output->currentData().toString();
        updateTwitchLanguages(true);
    });
    connect(m_customModel, &QCheckBox::toggled, this, [this] {
        if (!m_loading)
            updateFields();
    });
    connect(m_model, &QComboBox::activated, this, [this] {
        if (!m_loading)
            updateFields(); // refresh whether English caption is offered
    });
    connect(m_autoClear, &QCheckBox::toggled, m_clearSeconds, &QWidget::setVisible);
    connect(m_browse, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, "Select model", m_modelPath->text(),
                                                      "Whisper models (*.bin *.gguf)");
        if (!path.isEmpty()) {
            m_modelPath->setText(path);
            if (!m_loading)
                updateFields();
        }
    });
    connect(m_broadcast, &QCheckBox::toggled, this, [this] {
        if (!m_loading)
            updateFields();
    });
    connect(m_twitchSignIn, &QPushButton::clicked, this, [this] {
        m_auth.startPairing();
        m_tabs->setCurrentWidget(m_accountPage);
        updateTwitchState();
    });
    connect(m_twitchLink, &QPushButton::clicked, this, [this] {
        if (!openWebPage(VocalisEndpoints::getDashboardWebUrl("accounts")))
            m_twitchState->setText("Could not open Twitch accounts");
    });
    connect(m_sampling, &QComboBox::activated, this, [this] { updateFields(); });

    auto &manager = WhisperModelManager::instance();
    connect(&manager, &WhisperModelManager::modelsChanged, this, &TranslatorSettingsDialog::updateModels);
    connect(&manager, &WhisperModelManager::downloadChanged, this, [this, &manager] {
        const auto &download = manager.download();
        m_downloadText->setText(download.statusText());
        m_downloadText->setVisible(!download.fileName.isEmpty());
        m_cancelDownload->setVisible(!download.fileName.isEmpty());
        m_cancelDownload->setEnabled(!manager.cancelRequested());
    });
    connect(m_cancelDownload, &QPushButton::clicked, this, [this, &manager] {
        manager.cancelDownload();
        m_cancelDownload->setEnabled(false);
    });
}

void TranslatorSettingsDialog::loadSettings()
{
    OBSSource source = OBSGetStrongRef(m_source);
    const bool hasSource = bool(source);
    m_save->setEnabled(hasSource);
    m_engine->setEnabled(hasSource);
    for (int i = 0; i < m_tabs->count(); ++i)
        m_tabs->setTabEnabled(i, hasSource || m_tabs->widget(i) == m_accountPage);
    if (!source)
        return;

    m_loading = true;
    OBSDataAutoRelease settings = obs_source_get_settings(source);
    auto string = [&settings](const char *key) { return QString::fromUtf8(obs_data_get_string(settings, key)); };

    selectValue(*m_engine, translator_engine_key(get_translator_engine(settings)));
    populateCaptionSources(*m_captionSource, string("target_source_name"));
    selectValue(*m_spoken, string("lang_in"));
    m_outputLanguage = string("lang_out");
    m_autoConnect->setChecked(obs_data_get_bool(settings, "auto_connect"));
    const auto seconds = obs_data_get_int(settings, "auto_clear_seconds");
    m_autoClear->setChecked(seconds > 0);
    m_clearSeconds->setValue(seconds > 0 ? int(seconds) : 5);

    populateModels(*m_model, string("model_settings"));
    m_customModel->setChecked(obs_data_get_bool(settings, "use_custom_model"));
    m_modelPath->setText(string("custom_model_path"));
    selectValue(*m_compute, string("local_compute"));
    m_threads->setValue(int(obs_data_get_int(settings, "whisper_threads")));

    m_serverUrl->setText(string("ws_url"));
    m_serverToken->setText(string("ws_token"));
    m_broadcast->setChecked(obs_data_get_bool(settings, "twitch_enabled"));

    auto languages = string("twitch_target_langs");
    if (get_translator_engine(settings) == TranslatorEngine::Vocalis) {
        const auto limited = limit_twitch_languages(languages.toStdString(), string("lang_in").toStdString(),
                                                   m_outputLanguage.toStdString());
        languages = QString::fromStdString(limited);
    }
    const auto selected = languages.split(',', Qt::SkipEmptyParts);
    for (auto *check : m_languages)
        check->setChecked(selected.contains(check->property("language").toString(), Qt::CaseInsensitive));

    selectValue(*m_sampling, string("partial_mode"));
    m_sampleInterval->setValue(int(obs_data_get_int(settings, "custom_partial_interval_ms")));
    m_voiceSensitivity->setValue(obs_data_get_double(settings, "vad_threshold"));
    m_silenceThreshold->setValue(obs_data_get_double(settings, "vad_rms"));
    m_minSpeech->setValue(int(obs_data_get_int(settings, "vad_min_speech")));
    m_hangover->setValue(int(obs_data_get_int(settings, "vad_hangover")));
    m_loading = false;

    updateFields();
    m_initialValues = values();
}

void TranslatorSettingsDialog::updateAccount()
{
    VocalisSession session;
    const bool signedIn = VocalisSessionManager::load(session) && !session.streamerKey.isEmpty();
    const bool linked = signedIn && session.twitchConnected && !session.twitchChannelId.isEmpty();
    const auto channel = session.twitchUsername.isEmpty() ? session.twitchChannelId : '@' + session.twitchUsername;
    const QString status = linked ? QString("Twitch: %1").arg(channel) : QString("Twitch not linked");
    m_accountTwitch->setText(status);
    m_accountTwitch->setVisible(signedIn);
    m_linkTwitch->setVisible(signedIn);
    m_linkTwitch->setText(linked ? "Manage Twitch" : "Link Twitch");
    updateFields();
}

void TranslatorSettingsDialog::updateModels()
{
    populateModels(*m_model, m_model->currentData().toString());
    const auto &download = WhisperModelManager::instance().download();
    m_downloadText->setText(download.statusText());
    m_downloadText->setVisible(!download.fileName.isEmpty());
    m_cancelDownload->setVisible(!download.fileName.isEmpty());
    m_cancelDownload->setEnabled(!WhisperModelManager::instance().cancelRequested());
}

void TranslatorSettingsDialog::updateFields()
{
    const auto engine = m_engine->currentData().toString();
    const bool local = engine == "local";
    const bool vocalis = engine == "vocalis";
    const bool custom = engine == "custom";
    if (!custom)
        m_otherEngine = engine;
    updateEngineTooltip(*m_engine);
    const QSignalBlocker serverBlocker(m_useServer);
    m_useServer->setChecked(custom);

    const QString localModelName =
        m_customModel->isChecked() ? m_modelPath->text() : m_model->currentData().toString();
    populateCaptionLanguages(*m_output, local ? TranslatorEngine::Local : TranslatorEngine::Vocalis,
                             m_outputLanguage, !whisperModelEnglishOnly(localModelName));
    m_autoConnect->setEnabled(custom);
    m_vocalisAutoConnect->setEnabled(vocalis && !m_sourceId.empty());
    m_clearSeconds->setVisible(m_autoClear->isChecked());
    m_model->setEnabled(!m_customModel->isChecked());
    m_modelPath->setVisible(m_customModel->isChecked());
    m_browse->setVisible(m_customModel->isChecked());
    m_sampleInterval->setEnabled(m_sampling->currentData().toString() == "custom");
    updateTwitchState();
}

void TranslatorSettingsDialog::updateTwitchState()
{
    // Twitch publishing needs a Vocalis account session with Twitch linked,
    // with any engine (see TwitchSubtitlePublisher for Local/Custom).
    VocalisSession session;
    const bool signedIn = VocalisSessionManager::load(session) && !session.streamerKey.isEmpty();
    const bool linked = signedIn && session.twitchConnected && !session.twitchChannelId.isEmpty();
    const bool pairing = m_auth.isPairing();
    const bool showSignIn = !signedIn;

    m_twitchSignIn->setVisible(showSignIn);
    m_twitchSignIn->setEnabled(showSignIn && !pairing);
    m_twitchSignIn->setText(pairing ? "Waiting for sign-in…" : "Sign in to Vocalis");
    m_twitchLink->setVisible(signedIn && !linked);
    m_broadcast->setVisible(linked);
    m_twitchLanguages->setVisible(linked);
    m_twitchQuota->setVisible(linked);
    m_broadcast->setEnabled(linked);
    m_twitchLanguages->setEnabled(linked);

    if (!signedIn) {
        m_twitchState->setText(pairing ? "Waiting for sign-in…" : "Not signed in");
        m_twitchHint->setText(pairing
            ? "Complete the sign-in in the Account tab."
            : "To send captions to the Vocalis Captions Twitch extension, sign in to Vocalis.");
        m_twitchHint->show();
    } else if (!linked) {
        m_twitchState->setText("Unlinked");
        m_twitchHint->setText("Link your Twitch account to send captions to the extension.");
        m_twitchHint->show();
    } else {
        const auto channel = session.twitchUsername.isEmpty() ? session.twitchChannelId
                                                             : '@' + session.twitchUsername;
        m_twitchState->setText(QString("Linked: %1").arg(channel));
        m_twitchHint->hide();
    }
    updateTwitchLanguages(false);
}

void TranslatorSettingsDialog::updateTwitchLanguages(bool trim)
{
    const auto output = m_output->currentData().toString();
    const QString spoken = m_spoken->currentData().toString().trimmed().toLower();
    const bool translated = output != "original" && output != m_spoken->currentData().toString();
    const int limit = translated ? 3 : 4;
    int extra = 0;
    for (auto *check : m_languages) {
        // The spoken (input) language is not a Twitch destination: hide it
        // and never count it toward the 4 slots.
        const bool isSpoken = check->property("language").toString() == spoken;
        check->setVisible(!isSpoken);
        if (isSpoken) {
            if (trim && check->isChecked()) {
                const QSignalBlocker blocker(check);
                check->setChecked(false);
            }
            continue;
        }
        const bool additional = !translated || check->property("language").toString() != output;
        if (check->isChecked() && additional) {
            if (trim && extra >= limit) {
                const QSignalBlocker blocker(check);
                check->setChecked(false);
            } else {
                ++extra;
            }
        }
    }
    m_twitchQuota->setText(QString("Language slots: %1 / 4").arg(extra + (translated ? 1 : 0)));
    m_twitchQuota->setToolTip(translated ? QString("OBS captions use the %1 slot").arg(m_output->currentText())
                                       : QString("No translation slot used for OBS captions"));
    const bool localMode = m_engine->currentData().toString() == "local";
    const QString localModelName =
        m_customModel->isChecked() ? m_modelPath->text() : m_model->currentData().toString();
    const bool localEnAvailable = localMode && !whisperModelEnglishOnly(localModelName) && output == "en";
    for (auto *check : m_languages) {
        const QString code = check->property("language").toString();
        const bool duplicate = translated && code == output;
        const bool isSpoken = code == spoken;
        // Local mode can only produce English (when translating); other
        // destinations stay visible but locked (still uncheckable).
        const bool enabled = localMode ? (check->isChecked() || (localEnAvailable && code == "en"))
                                       : (check->isChecked() || duplicate || extra < limit);
        check->setEnabled(!isSpoken && enabled);
    }
}

QVariantMap TranslatorSettingsDialog::values() const
{
    QStringList langs;
    const QString spoken = m_spoken->currentData().toString().trimmed().toLower();
    for (auto *language : m_languages)
        if (language->isChecked() && language->property("language").toString() != spoken)
            langs.append(language->property("language").toString());
    return {
        {"engine_mode", m_engine->currentData()},
        {"target_source_name", m_captionSource->currentData()},
        {"lang_in", m_spoken->currentData()},
        {"lang_out", m_outputLanguage},
        {"auto_connect", m_autoConnect->isChecked()},
        {"auto_clear_seconds", m_autoClear->isChecked() ? m_clearSeconds->value() : 0},
        {"model_settings", m_model->currentData()},
        {"use_custom_model", m_customModel->isChecked()},
        {"custom_model_path", m_modelPath->text().trimmed()},
        {"local_compute", m_compute->currentData()},
        {"whisper_threads", m_threads->value()},
        {"ws_url", m_serverUrl->text().trimmed()},
        {"ws_token", m_serverToken->text().trimmed()},
        {"twitch_enabled", m_broadcast->isChecked()},
        {"twitch_target_langs", langs.join(',')},
        {"partial_mode", m_sampling->currentData()},
        {"custom_partial_interval_ms", m_sampleInterval->value()},
        {"vad_threshold", m_voiceSensitivity->value()},
        {"vad_rms", m_silenceThreshold->value()},
        {"vad_min_speech", m_minSpeech->value()},
        {"vad_hangover", m_hangover->value()},
    };
}

void TranslatorSettingsDialog::saveSettings()
{
    OBSSource source = OBSGetStrongRef(m_source);
    OBSSourceAutoRelease attached = get_translator_filter(m_sourceId);
    if (!source || source.Get() != attached.Get()) {
        m_error->setText("Audio source unavailable");
        m_error->show();
        return;
    }

    const auto current = values();
    QVariantMap changes;
    for (auto it = current.cbegin(); it != current.cend(); ++it)
        if (it.value() != m_initialValues.value(it.key()))
            changes.insert(it.key(), it.value());

    const auto url = current.value("ws_url").toString();
    if (changes.contains("ws_url") && !url.isEmpty() && !valid_translator_server(url.toStdString())) {
        m_error->setText("Enter a valid WebSocket URL");
        m_error->show();
        m_tabs->setCurrentWidget(m_serverPage);
        m_serverUrl->setFocus();
        return;
    }
    applySettings(source, changes);
    accept();
}
