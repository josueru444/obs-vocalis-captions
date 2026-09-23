#include "translator_settings_dialog.h"
#include "vector_icons.h"
#include "whisper_model_manager.h"
#include "vocalis_session_manager.h"
#include "vocalis_device_auth.h"
#include "../vocalis_endpoints.h"
#include "m3_theme.h"
#include "../ai_audio_filter.h"
#include <obs.hpp>
#include <obs-frontend-api.h>
#include <util/config-file.h>
#include <QMessageBox>
#include <QFileDialog>
#include <QDesktopServices>
#include <QUrl>

TranslatorSettingsDialog::TranslatorSettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("Translator Settings");
    resize(560, 520);
    setStyleSheet(M3Theme::getDialogStylesheet());

    m_vocalisAuth = new VocalisDeviceAuth(this);
    connect(m_vocalisAuth, &VocalisDeviceAuth::pairingCodeReady, this, &TranslatorSettingsDialog::onPairingCodeReady);
    connect(m_vocalisAuth, &VocalisDeviceAuth::pairingSuccess, this, &TranslatorSettingsDialog::onPairingSuccess);
    connect(m_vocalisAuth, &VocalisDeviceAuth::pairingFailed, this, &TranslatorSettingsDialog::onPairingFailed);
    connect(m_vocalisAuth, &VocalisDeviceAuth::pairingStatusChanged, this, &TranslatorSettingsDialog::onPairingStatusChanged);
    connect(m_vocalisAuth, &VocalisDeviceAuth::profileRefreshed, this, &TranslatorSettingsDialog::onProfileRefreshed);
    connect(m_vocalisAuth, &VocalisDeviceAuth::loggedOut, this, &TranslatorSettingsDialog::onVocalisLoggedOut);

    setupUi();
    loadCurrentSettings();

    if (m_vocalisAuth && VocalisSessionManager::isLoggedIn()) {
        m_vocalisAuth->refreshProfile();
    }
}

TranslatorSettingsDialog::~TranslatorSettingsDialog()
{
    if (m_vocalisAuth) {
        m_vocalisAuth->cancelPairing();
    }
}

void TranslatorSettingsDialog::setupUi()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(12, 12, 12, 12);
    mainLayout->setSpacing(10);

    m_tabWidget = new QTabWidget(this);

    // ── Tab 1: Vocalis Cloud ────────────────────────────────────────────────
    QWidget *tabVocalis = new QWidget();
    QVBoxLayout *vocLayout = new QVBoxLayout(tabVocalis);
    vocLayout->setContentsMargins(12, 12, 12, 12);
    vocLayout->setSpacing(10);

    m_chkVocalisAutoConnect = new QCheckBox("Auto-connect to Vocalis Cloud on OBS launch", tabVocalis);
    vocLayout->addWidget(m_chkVocalisAutoConnect);

    // View A: Logged Out
    m_widgetVocalisLoggedOut = new QWidget(tabVocalis);
    QVBoxLayout *layVocOut = new QVBoxLayout(m_widgetVocalisLoggedOut);
    layVocOut->setContentsMargins(10, 16, 10, 16);
    layVocOut->setSpacing(12);

    QFrame *cardVocPrompt = new QFrame(m_widgetVocalisLoggedOut);
    cardVocPrompt->setStyleSheet("background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 10px;");
    QVBoxLayout *layCard = new QVBoxLayout(cardVocPrompt);
    layCard->setContentsMargins(20, 24, 20, 24);
    layCard->setSpacing(12);
    layCard->setAlignment(Qt::AlignCenter);

    QLabel *lblVocLogoLarge = new QLabel(cardVocPrompt);
    lblVocLogoLarge->setPixmap(VectorIcons::iconVocalis(QColor("#c084fc"), 36).pixmap(36, 36));
    lblVocLogoLarge->setAlignment(Qt::AlignCenter);
    layCard->addWidget(lblVocLogoLarge);

    QLabel *lblVocTitle = new QLabel("Connect with Vocalis Captions", cardVocPrompt);
    lblVocTitle->setStyleSheet("font-size: 11pt; font-weight: 700; color: #f1f5f9;");
    lblVocTitle->setAlignment(Qt::AlignCenter);
    layCard->addWidget(lblVocTitle);

    QLabel *lblVocDesc = new QLabel(
        "Pair OBS Studio with your Vocalis account (Google, Twitch, Kick, or Email) to access "
        "cloud-accelerated speech AI, simultaneous translation, and live Twitch extension overlay broadcasting.",
        cardVocPrompt
    );
    lblVocDesc->setWordWrap(true);
    lblVocDesc->setAlignment(Qt::AlignCenter);
    lblVocDesc->setStyleSheet("font-size: 8pt; color: #94a3b8; line-height: 1.4;");
    layCard->addWidget(lblVocDesc);

    m_btnStartPairing = new QPushButton("Connect Device (Pair Account)", cardVocPrompt);
    m_btnStartPairing->setCursor(Qt::PointingHandCursor);
    m_btnStartPairing->setIcon(VectorIcons::iconVocalis(Qt::white, 16));
    m_btnStartPairing->setStyleSheet(
        "QPushButton { background-color: #7c3aed; color: #ffffff; border: none; border-radius: 6px; padding: 8px 24px; font-weight: 600; font-size: 8.5pt; }"
        "QPushButton:hover { background-color: #6d28d9; }"
    );
    connect(m_btnStartPairing, &QPushButton::clicked, this, &TranslatorSettingsDialog::onStartPairingClicked);

    QHBoxLayout *layBtnRow = new QHBoxLayout();
    layBtnRow->addStretch();
    layBtnRow->addWidget(m_btnStartPairing);
    layBtnRow->addStretch();
    layCard->addLayout(layBtnRow);

    layVocOut->addWidget(cardVocPrompt);
    vocLayout->addWidget(m_widgetVocalisLoggedOut);

    // View B: Pairing Flow
    m_widgetVocalisPairing = new QWidget(tabVocalis);
    QVBoxLayout *layVocPairing = new QVBoxLayout(m_widgetVocalisPairing);
    layVocPairing->setContentsMargins(10, 16, 10, 16);
    layVocPairing->setSpacing(12);

    QFrame *cardPairingBox = new QFrame(m_widgetVocalisPairing);
    cardPairingBox->setStyleSheet("background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 10px;");
    QVBoxLayout *layPairCard = new QVBoxLayout(cardPairingBox);
    layPairCard->setContentsMargins(20, 24, 20, 24);
    layPairCard->setSpacing(12);
    layPairCard->setAlignment(Qt::AlignCenter);

    QLabel *lblPairTitle = new QLabel("Device Authorization Code", cardPairingBox);
    lblPairTitle->setStyleSheet("font-size: 10.5pt; font-weight: 700; color: #f1f5f9;");
    lblPairTitle->setAlignment(Qt::AlignCenter);
    layPairCard->addWidget(lblPairTitle);

    m_lblPairingHelp = new QLabel("Enter this code in your browser to authorize OBS Studio:", cardPairingBox);
    m_lblPairingHelp->setStyleSheet("font-size: 8pt; color: #cbd5e1;");
    m_lblPairingHelp->setAlignment(Qt::AlignCenter);
    layPairCard->addWidget(m_lblPairingHelp);

    m_lblPairingCode = new QLabel("VOC-....", cardPairingBox);
    m_lblPairingCode->setAlignment(Qt::AlignCenter);
    m_lblPairingCode->setStyleSheet("font-size: 16pt; font-weight: 800; font-family: monospace; color: #c084fc; background-color: rgba(124, 58, 237, 0.12); border: 1px dashed rgba(192, 132, 252, 0.4); border-radius: 8px; padding: 10px 24px; letter-spacing: 3px;");
    layPairCard->addWidget(m_lblPairingCode);

    QHBoxLayout *layPairActions = new QHBoxLayout();
    layPairActions->setSpacing(8);

    m_btnOpenPairingUrl = new QPushButton("Open in Browser ↗", cardPairingBox);
    m_btnOpenPairingUrl->setStyleSheet(
        "QPushButton { background-color: #3b82f6; color: #ffffff; font-weight: 600; font-size: 8pt; border: none; border-radius: 4px; padding: 6px 16px; }"
        "QPushButton:hover { background-color: #60a5fa; }"
    );
    connect(m_btnOpenPairingUrl, &QPushButton::clicked, this, &TranslatorSettingsDialog::onOpenPairingUrlClicked);
    layPairActions->addWidget(m_btnOpenPairingUrl);

    m_btnCancelPairing = new QPushButton("Cancel", cardPairingBox);
    m_btnCancelPairing->setStyleSheet(
        "QPushButton { background-color: rgba(255, 255, 255, 0.06); border: 1px solid rgba(255, 255, 255, 0.12); border-radius: 4px; color: #cbd5e1; font-size: 8pt; padding: 6px 14px; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.12); }"
    );
    connect(m_btnCancelPairing, &QPushButton::clicked, this, &TranslatorSettingsDialog::onCancelPairingClicked);
    layPairActions->addWidget(m_btnCancelPairing);

    layPairCard->addLayout(layPairActions);
    layVocPairing->addWidget(cardPairingBox);
    m_widgetVocalisPairing->setVisible(false);
    vocLayout->addWidget(m_widgetVocalisPairing);

    // View C: Logged In
    m_widgetVocalisLoggedIn = new QWidget(tabVocalis);
    QVBoxLayout *layVocIn = new QVBoxLayout(m_widgetVocalisLoggedIn);
    layVocIn->setContentsMargins(0, 0, 0, 0);
    layVocIn->setSpacing(10);

    QGroupBox *grpAccountInfo = new QGroupBox("Vocalis Account", tabVocalis);
    QVBoxLayout *layAcc = new QVBoxLayout(grpAccountInfo);
    layAcc->setContentsMargins(12, 12, 12, 12);
    layAcc->setSpacing(10);

    QHBoxLayout *layUserRow = new QHBoxLayout();
    layUserRow->setSpacing(10);

    m_lblVocalisAvatar = new QLabel(grpAccountInfo);
    m_lblVocalisAvatar->setFixedSize(36, 36);
    m_lblVocalisAvatar->setAlignment(Qt::AlignCenter);
    m_lblVocalisAvatar->setPixmap(VocalisSessionManager::getCircularAvatar(36));
    layUserRow->addWidget(m_lblVocalisAvatar);

    QVBoxLayout *layNames = new QVBoxLayout();
    layNames->setSpacing(2);
    m_lblVocalisUser = new QLabel("Connected User", grpAccountInfo);
    m_lblVocalisUser->setStyleSheet("font-size: 9.5pt; font-weight: 700; color: #f1f5f9;");
    layNames->addWidget(m_lblVocalisUser);

    m_lblVocalisBalance = new QLabel("Balance: $0.00 USD", grpAccountInfo);
    m_lblVocalisBalance->setStyleSheet("font-size: 8pt; font-weight: 600; color: #4ade80;");
    layNames->addWidget(m_lblVocalisBalance);
    layUserRow->addLayout(layNames, 1);

    m_btnOpenDashboard = new QPushButton("Dashboard ↗", grpAccountInfo);
    m_btnOpenDashboard->setStyleSheet(
        "QPushButton { background-color: rgba(255, 255, 255, 0.05); border: 1px solid rgba(255, 255, 255, 0.12); border-radius: 4px; color: #cbd5e1; font-size: 8pt; padding: 4px 10px; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.12); color: #f1f5f9; }"
    );
    connect(m_btnOpenDashboard, &QPushButton::clicked, this, &TranslatorSettingsDialog::onOpenDashboardClicked);
    layUserRow->addWidget(m_btnOpenDashboard);

    m_btnVocalisLogout = new QPushButton("Sign Out", grpAccountInfo);
    m_btnVocalisLogout->setStyleSheet(
        "QPushButton { background-color: transparent; border: 1px solid rgba(239, 68, 68, 0.25); border-radius: 4px; color: #fca5a5; font-size: 8pt; padding: 4px 10px; }"
        "QPushButton:hover { background-color: rgba(239, 68, 68, 0.15); }"
    );
    connect(m_btnVocalisLogout, &QPushButton::clicked, this, &TranslatorSettingsDialog::onVocalisLogoutClicked);
    layUserRow->addWidget(m_btnVocalisLogout);

    layAcc->addLayout(layUserRow);
    layVocIn->addWidget(grpAccountInfo);

    // Connected Accounts Card
    QGroupBox *grpConn = new QGroupBox("Connected Accounts", tabVocalis);
    QHBoxLayout *layConnRow = new QHBoxLayout(grpConn);
    layConnRow->setContentsMargins(12, 12, 12, 12);
    layConnRow->setSpacing(10);

    QLabel *lblTwitchIco = new QLabel(grpConn);
    lblTwitchIco->setPixmap(VectorIcons::iconTwitch(QColor("#c084fc"), 22).pixmap(22, 22));
    layConnRow->addWidget(lblTwitchIco);

    m_lblTwitchLinkedStatus = new QLabel("Twitch: Not linked", grpConn);
    m_lblTwitchLinkedStatus->setStyleSheet("font-size: 8pt; color: #cbd5e1;");
    layConnRow->addWidget(m_lblTwitchLinkedStatus, 1);

    m_btnLinkTwitchSettings = new QPushButton("Link Twitch in Dashboard ↗", grpConn);
    m_btnLinkTwitchSettings->setStyleSheet(
        "QPushButton { background-color: #7c3aed; color: #ffffff; border: none; border-radius: 4px; font-weight: 600; font-size: 7.5pt; padding: 4px 10px; }"
        "QPushButton:hover { background-color: #6d28d9; }"
    );
    connect(m_btnLinkTwitchSettings, &QPushButton::clicked, this, &TranslatorSettingsDialog::onOpenAccountsClicked);
    layConnRow->addWidget(m_btnLinkTwitchSettings);

    layVocIn->addWidget(grpConn);
    vocLayout->addWidget(m_widgetVocalisLoggedIn);

    vocLayout->addStretch();
    m_tabWidget->addTab(tabVocalis, "Vocalis Cloud");

    // ── Tab 2: Local Whisper Engine ─────────────────────────────────────────
    QWidget *tabWhisper = new QWidget();
    QVBoxLayout *whisperLayout = new QVBoxLayout(tabWhisper);
    whisperLayout->setContentsMargins(10, 10, 10, 10);
    whisperLayout->setSpacing(8);

    QGroupBox *grpModel = new QGroupBox("Speech Model", this);
    QVBoxLayout *modelLayout = new QVBoxLayout(grpModel);
    modelLayout->setContentsMargins(10, 12, 10, 10);
    modelLayout->setSpacing(6);

    m_cmbModel = new QComboBox(this);
    const auto &models = WhisperModelManager::instance().getModels();
    for (const auto &m : models) {
        QIcon icon = m.isDownloaded ? VectorIcons::iconCheck(QColor(M3Theme::ColorSuccess), 16)
                                    : VectorIcons::iconDownload(QColor(M3Theme::ColorPrimary), 16);
        QString statusText = m.isDownloaded ? QString("%1 (%2)  —  Ready").arg(m.name, m.sizeStr)
                                            : QString("%1 (%2)  —  Download").arg(m.name, m.sizeStr);
        m_cmbModel->addItem(icon, statusText, m.fileName);
    }
    modelLayout->addWidget(m_cmbModel);

    m_chkUseCustomModel = new QCheckBox("Use custom model (.bin / .gguf)", this);
    connect(m_chkUseCustomModel, &QCheckBox::toggled, this, &TranslatorSettingsDialog::onCustomModelToggled);
    modelLayout->addWidget(m_chkUseCustomModel);

    m_widgetCustomModel = new QWidget(this);
    QHBoxLayout *customModelLayout = new QHBoxLayout(m_widgetCustomModel);
    customModelLayout->setContentsMargins(0, 0, 0, 0);
    customModelLayout->setSpacing(4);

    m_txtCustomModelPath = new QLineEdit(m_widgetCustomModel);
    m_txtCustomModelPath->setPlaceholderText("GGML model file path...");
    customModelLayout->addWidget(m_txtCustomModelPath);

    m_btnBrowseModel = new QPushButton(m_widgetCustomModel);
    m_btnBrowseModel->setIcon(VectorIcons::iconFolder(QColor(M3Theme::ColorOnSurface), 16));
    m_btnBrowseModel->setToolTip("Browse model file");
    m_btnBrowseModel->setStyleSheet(M3Theme::styleIconButton(28));
    connect(m_btnBrowseModel, &QPushButton::clicked, this, &TranslatorSettingsDialog::onBrowseCustomModel);
    customModelLayout->addWidget(m_btnBrowseModel);

    modelLayout->addWidget(m_widgetCustomModel);
    whisperLayout->addWidget(grpModel);

    QGroupBox *grpHardware = new QGroupBox("Hardware & Performance", this);
    QFormLayout *formHardware = new QFormLayout(grpHardware);
    formHardware->setContentsMargins(10, 12, 10, 10);
    formHardware->setSpacing(6);

    m_chkUseGpu = new QCheckBox("GPU Acceleration (Vulkan / DirectML)", this);
    formHardware->addRow("GPU:", m_chkUseGpu);

    m_spnThreads = new QSpinBox(this);
    m_spnThreads->setRange(1, 16);
    m_spnThreads->setValue(4);
    formHardware->addRow("CPU Threads:", m_spnThreads);

    whisperLayout->addWidget(grpHardware);
    whisperLayout->addStretch();
    m_tabWidget->addTab(tabWhisper, "Local Whisper");

    // ── Tab 3: Custom Server (Self-Hosted) ──────────────────────────────────
    QWidget *tabRemote = new QWidget();
    QVBoxLayout *remoteLayout = new QVBoxLayout(tabRemote);
    remoteLayout->setContentsMargins(10, 10, 10, 10);
    remoteLayout->setSpacing(8);

    m_chkUseRemote = new QCheckBox("Use Custom Transcription Server (WebSocket)", this);
    remoteLayout->addWidget(m_chkUseRemote);

    m_chkAutoConnect = new QCheckBox("Auto-connect on OBS launch", this);
    remoteLayout->addWidget(m_chkAutoConnect);

    QGroupBox *grpRemoteConfig = new QGroupBox("Connection Settings", this);
    QFormLayout *formRemote = new QFormLayout(grpRemoteConfig);
    formRemote->setContentsMargins(10, 12, 10, 10);
    formRemote->setSpacing(6);

    m_txtWsUrl = new QLineEdit(this);
    m_txtWsUrl->setPlaceholderText("ws://127.0.0.1:8000/ws/audio");
    formRemote->addRow("Server URL:", m_txtWsUrl);

    m_txtWsToken = new QLineEdit(this);
    m_txtWsToken->setEchoMode(QLineEdit::Password);
    m_txtWsToken->setPlaceholderText("Optional for self-hosted servers");
    QAction *actionToggleToken = m_txtWsToken->addAction(VectorIcons::iconEye(QColor(M3Theme::ColorOutline), 16), QLineEdit::TrailingPosition);
    actionToggleToken->setToolTip("Show / Hide token");
    connect(actionToggleToken, &QAction::triggered, this, [this, actionToggleToken]() {
        if (m_txtWsToken->echoMode() == QLineEdit::Password) {
            m_txtWsToken->setEchoMode(QLineEdit::Normal);
            actionToggleToken->setIcon(VectorIcons::iconEyeOff(QColor(M3Theme::ColorOnSurface), 16));
        } else {
            m_txtWsToken->setEchoMode(QLineEdit::Password);
            actionToggleToken->setIcon(VectorIcons::iconEye(QColor(M3Theme::ColorOutline), 16));
        }
    });
    formRemote->addRow("Access Token / Key:", m_txtWsToken);

    m_cmbPartialMode = new QComboBox(this);
    m_cmbPartialMode->addItem("Real-Time (500 ms - Continuous flow)", "realtime");
    m_cmbPartialMode->addItem("Balanced (1300 ms - Recommended)", "balanced");
    m_cmbPartialMode->addItem("High Precision (1800 ms - Complete sentences)", "precision");
    m_cmbPartialMode->addItem("Custom (Specify ms - Min 500 ms)", "custom");
    connect(m_cmbPartialMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorSettingsDialog::onPartialModeChanged);
    formRemote->addRow("Text Sampling / Latency:", m_cmbPartialMode);

    m_widgetCustomInterval = new QWidget(this);
    QHBoxLayout *customIntervalLayout = new QHBoxLayout(m_widgetCustomInterval);
    customIntervalLayout->setContentsMargins(0, 0, 0, 0);
    customIntervalLayout->setSpacing(6);
    m_spnCustomInterval = new QSpinBox(m_widgetCustomInterval);
    m_spnCustomInterval->setRange(500, 5000);
    m_spnCustomInterval->setSingleStep(50);
    m_spnCustomInterval->setValue(1000);
    m_spnCustomInterval->setSuffix(" ms");
    customIntervalLayout->addWidget(m_spnCustomInterval);

    QLabel *lblMinInfo = new QLabel("(500 ms - 5000 ms)", m_widgetCustomInterval);
    lblMinInfo->setStyleSheet(QString("color: %1; font-size: 8pt; font-style: italic;").arg(M3Theme::ColorOutline));
    customIntervalLayout->addWidget(lblMinInfo);
    customIntervalLayout->addStretch();

    m_widgetCustomInterval->setVisible(false);
    formRemote->addRow("Custom Interval:", m_widgetCustomInterval);

    remoteLayout->addWidget(grpRemoteConfig);
    remoteLayout->addStretch();
    m_tabWidget->addTab(tabRemote, "Custom Server");

    // ── Tab 4: Languages ────────────────────────────────────────────────────
    QWidget *tabLanguages = new QWidget();
    QFormLayout *formLang = new QFormLayout(tabLanguages);
    formLang->setContentsMargins(10, 12, 10, 10);
    formLang->setSpacing(8);

    m_cmbLangIn = new QComboBox(this);
    m_cmbLangIn->addItem("Auto-Detect", "auto");
    m_cmbLangIn->addItem("Spanish", "es");
    m_cmbLangIn->addItem("English", "en");
    m_cmbLangIn->addItem("French", "fr");
    m_cmbLangIn->addItem("German", "de");
    m_cmbLangIn->addItem("Italian", "it");
    m_cmbLangIn->addItem("Portuguese", "pt");
    m_cmbLangIn->addItem("Polish", "pl");
    m_cmbLangIn->addItem("Japanese", "ja");
    m_cmbLangIn->addItem("Chinese", "zh");
    m_cmbLangIn->addItem("Korean", "ko");
    m_cmbLangIn->addItem("Russian", "ru");
    m_cmbLangIn->addItem("Ukrainian", "uk");
    m_cmbLangIn->addItem("Dutch", "nl");
    m_cmbLangIn->addItem("Turkish", "tr");
    m_cmbLangIn->addItem("Arabic", "ar");
    formLang->addRow("Spoken Input Language:", m_cmbLangIn);

    m_cmbLangOut = new QComboBox(this);
    m_cmbLangOut->addItem("Original (Same as spoken)", "original");
    m_cmbLangOut->addItem("English", "en");
    m_cmbLangOut->addItem("Spanish", "es");
    m_cmbLangOut->addItem("French", "fr");
    m_cmbLangOut->addItem("German", "de");
    m_cmbLangOut->addItem("Italian", "it");
    m_cmbLangOut->addItem("Portuguese", "pt");
    m_cmbLangOut->addItem("Polish", "pl");
    m_cmbLangOut->addItem("Japanese", "ja");
    m_cmbLangOut->addItem("Chinese", "zh");
    m_cmbLangOut->addItem("Korean", "ko");
    m_cmbLangOut->addItem("Russian", "ru");
    m_cmbLangOut->addItem("Ukrainian", "uk");
    m_cmbLangOut->addItem("Dutch", "nl");
    m_cmbLangOut->addItem("Turkish", "tr");
    m_cmbLangOut->addItem("Arabic", "ar");
    formLang->addRow("Output Subtitle Language (OBS Canvas):", m_cmbLangOut);

    connect(m_cmbLangIn, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorSettingsDialog::updateTwitchQuotaAndLimits);
    connect(m_cmbLangOut, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorSettingsDialog::updateTwitchQuotaAndLimits);

    QLabel *lblLangNote = new QLabel("Note: Local Whisper transcribes speech locally or translates to English. Vocalis Cloud supports simultaneous multilingual translations.", this);
    lblLangNote->setWordWrap(true);
    lblLangNote->setStyleSheet(QString("color: %1; font-size: 8.5pt; margin-top: 10px;").arg(M3Theme::ColorOnSurfaceVariant));
    formLang->addRow(lblLangNote);

    m_tabWidget->addTab(tabLanguages, "Languages");

    // ── Tab 5: Twitch Extension ─────────────────────────────────────────────
    QWidget *tabTwitch = new QWidget();
    QVBoxLayout *twitchLayout = new QVBoxLayout(tabTwitch);
    twitchLayout->setContentsMargins(12, 12, 12, 12);
    twitchLayout->setSpacing(10);

    m_lblTwitchRequirementNotice = new QLabel(
        "Note: Twitch Extension live overlay requires Vocalis Cloud and a linked Twitch channel.\n"
        "Subtitles are streamed securely to your viewers' extension overlay.",
        tabTwitch
    );
    m_lblTwitchRequirementNotice->setWordWrap(true);
    m_lblTwitchRequirementNotice->setStyleSheet(
        "background-color: rgba(124, 58, 237, 0.08); border: 1px solid rgba(124, 58, 237, 0.25); border-radius: 6px; padding: 8px; font-size: 7.5pt; color: #c084fc;"
    );
    twitchLayout->addWidget(m_lblTwitchRequirementNotice);

    m_chkEnableTwitch = new QCheckBox("Enable broadcast to Twitch Extension", tabTwitch);
    twitchLayout->addWidget(m_chkEnableTwitch);

    m_chkAllowOffline = new QCheckBox("Broadcast with stream offline (Testing mode)", tabTwitch);
    m_chkAllowOffline->setToolTip("Allows sending subtitles to the Twitch extension even if the stream is offline.\nDisabled by default to avoid unintentional broadcasts.");
    twitchLayout->addWidget(m_chkAllowOffline);

    m_lblTwitchChannelName = new QLabel("Twitch Channel: Not linked", tabTwitch);
    m_lblTwitchChannelName->setStyleSheet("font-size: 8pt; font-weight: 600; color: #cbd5e1;");
    twitchLayout->addWidget(m_lblTwitchChannelName);

    QGroupBox *grpTwitchLangs = new QGroupBox("Twitch Extension Target Languages (Max 4 total)", tabTwitch);
    QVBoxLayout *langsBox = new QVBoxLayout(grpTwitchLangs);
    langsBox->setContentsMargins(10, 12, 10, 10);
    langsBox->setSpacing(6);

    m_lblObsTranslationNotice = new QLabel(grpTwitchLangs);
    m_lblObsTranslationNotice->setWordWrap(true);
    m_lblObsTranslationNotice->setStyleSheet(QString("color: %1; font-size: 8.5pt;").arg(M3Theme::ColorOnSurfaceVariant));
    langsBox->addWidget(m_lblObsTranslationNotice);

    m_lblTwitchQuotaBadge = new QLabel("Translation Slots: 0 in OBS + 0 in Twitch (Total: 0 / 4)", grpTwitchLangs);
    m_lblTwitchQuotaBadge->setStyleSheet(QString("font-weight: bold; color: %1; font-size: 9pt;").arg(M3Theme::ColorTertiary));
    langsBox->addWidget(m_lblTwitchQuotaBadge);

    QGridLayout *gridLangs = new QGridLayout();
    gridLangs->setSpacing(6);

    struct LangDef {
        const char *code;
        const char *name;
    };
    LangDef availableLangs[] = {
        {"en", "English (en)"},
        {"fr", "French (fr)"},
        {"pt", "Portuguese (pt)"},
        {"ja", "Japanese (ja)"},
        {"de", "German (de)"},
        {"it", "Italian (it)"},
        {"zh", "Chinese (zh)"},
        {"ko", "Korean (ko)"},
        {"ru", "Russian (ru)"},
        {"ar", "Arabic (ar)"},
        {"hi", "Hindi (hi)"},
        {"pl", "Polish (pl)"}
    };

    int row = 0, col = 0;
    for (const auto &l : availableLangs) {
        QCheckBox *chk = new QCheckBox(l.name, grpTwitchLangs);
        chk->setProperty("lang_code", l.code);
        connect(chk, &QCheckBox::toggled, this, &TranslatorSettingsDialog::onTwitchLangToggled);
        m_listTwitchLangChecks.append(chk);
        gridLangs->addWidget(chk, row, col);
        col++;
        if (col >= 3) {
            col = 0;
            row++;
        }
    }
    langsBox->addLayout(gridLangs);
    twitchLayout->addWidget(grpTwitchLangs);
    twitchLayout->addStretch();
    m_tabWidget->addTab(tabTwitch, "Twitch Extension");

    // ── Tab 6: VAD & On-Screen Display ──────────────────────────────────────
    QWidget *tabVad = new QWidget();
    QVBoxLayout *vadLayout = new QVBoxLayout(tabVad);
    vadLayout->setContentsMargins(10, 10, 10, 10);
    vadLayout->setSpacing(8);

    QGroupBox *grpDisplay = new QGroupBox("On-Screen Subtitle Display", this);
    QVBoxLayout *displayLayout = new QVBoxLayout(grpDisplay);
    displayLayout->setContentsMargins(10, 12, 10, 10);
    displayLayout->setSpacing(6);

    m_chkAutoClear = new QCheckBox("Automatically hide subtitles after a period of silence", this);
    connect(m_chkAutoClear, &QCheckBox::toggled, this, &TranslatorSettingsDialog::onAutoClearToggled);
    displayLayout->addWidget(m_chkAutoClear);

    m_widgetAutoClearTime = new QWidget(this);
    QHBoxLayout *autoClearTimeLayout = new QHBoxLayout(m_widgetAutoClearTime);
    autoClearTimeLayout->setContentsMargins(18, 0, 0, 0);
    autoClearTimeLayout->setSpacing(6);

    QLabel *lblAutoClearSecs = new QLabel("Hide delay after silence:", m_widgetAutoClearTime);
    autoClearTimeLayout->addWidget(lblAutoClearSecs);

    m_spnAutoClearSeconds = new QSpinBox(m_widgetAutoClearTime);
    m_spnAutoClearSeconds->setRange(1, 60);
    m_spnAutoClearSeconds->setValue(5);
    m_spnAutoClearSeconds->setSuffix(" s");
    autoClearTimeLayout->addWidget(m_spnAutoClearSeconds);
    autoClearTimeLayout->addStretch();
    displayLayout->addWidget(m_widgetAutoClearTime);

    m_lblAutoClearHelp = new QLabel("Note: If unchecked, subtitles remain visible on screen until new speech is detected or 'Clear' is clicked.", this);
    m_lblAutoClearHelp->setWordWrap(true);
    m_lblAutoClearHelp->setStyleSheet(QString("color: %1; font-size: 8.5pt; margin-top: 4px;").arg(M3Theme::ColorOutline));
    displayLayout->addWidget(m_lblAutoClearHelp);

    vadLayout->addWidget(grpDisplay);

    QGroupBox *grpVad = new QGroupBox("Voice Activity Detection (VAD)", this);
    QFormLayout *formVad = new QFormLayout(grpVad);
    formVad->setContentsMargins(10, 12, 10, 10);
    formVad->setSpacing(6);

    m_spnVadThreshold = new QDoubleSpinBox(this);
    m_spnVadThreshold->setRange(0.001, 1.0);
    m_spnVadThreshold->setSingleStep(0.005);
    m_spnVadThreshold->setDecimals(3);
    m_spnVadThreshold->setValue(0.020);
    formVad->addRow("Silence Threshold (RMS):", m_spnVadThreshold);

    m_spnMinSpeechMs = new QSpinBox(this);
    m_spnMinSpeechMs->setRange(50, 2000);
    m_spnMinSpeechMs->setSingleStep(50);
    m_spnMinSpeechMs->setValue(250);
    m_spnMinSpeechMs->setSuffix(" ms");
    formVad->addRow("Minimum Speech Duration:", m_spnMinSpeechMs);

    m_spnHangoverMs = new QSpinBox(this);
    m_spnHangoverMs->setRange(100, 3000);
    m_spnHangoverMs->setSingleStep(50);
    m_spnHangoverMs->setValue(400);
    m_spnHangoverMs->setSuffix(" ms");
    formVad->addRow("Speech Hangover Delay:", m_spnHangoverMs);

    vadLayout->addWidget(grpVad);
    vadLayout->addStretch();

    m_tabWidget->addTab(tabVad, "VAD & Display");

    mainLayout->addWidget(m_tabWidget);

    // ── Bottom Action Buttons ───────────────────────────────────────────────
    QHBoxLayout *btnLayout = new QHBoxLayout();
    btnLayout->setContentsMargins(0, 4, 0, 0);
    btnLayout->setSpacing(8);
    btnLayout->addStretch();

    m_btnCancel = new QPushButton("Cancel", this);
    m_btnCancel->setStyleSheet(M3Theme::styleOutlinedButton(10));
    connect(m_btnCancel, &QPushButton::clicked, this, &QDialog::reject);
    btnLayout->addWidget(m_btnCancel);

    m_btnSave = new QPushButton("Save & Apply", this);
    m_btnSave->setDefault(true);
    m_btnSave->setStyleSheet(M3Theme::styleFilledButton());
    connect(m_btnSave, &QPushButton::clicked, this, &TranslatorSettingsDialog::onSaveClicked);
    btnLayout->addWidget(m_btnSave);

    mainLayout->addLayout(btnLayout);
}

void TranslatorSettingsDialog::onCustomModelToggled(bool checked)
{
    m_widgetCustomModel->setVisible(checked);
    m_cmbModel->setEnabled(!checked);
}

void TranslatorSettingsDialog::onBrowseCustomModel()
{
    QString filePath = QFileDialog::getOpenFileName(
        this,
        "Select Whisper Model",
        m_txtCustomModelPath->text(),
        "GGML Models (*.bin *.gguf);;All Files (*.*)");

    if (!filePath.isEmpty()) {
        m_txtCustomModelPath->setText(filePath);
    }
}

void TranslatorSettingsDialog::onAutoClearToggled(bool checked)
{
    if (m_widgetAutoClearTime) {
        m_widgetAutoClearTime->setVisible(checked);
    }
}

void TranslatorSettingsDialog::onTwitchLangToggled(bool checked)
{
    Q_UNUSED(checked);
    updateTwitchQuotaAndLimits();
}

void TranslatorSettingsDialog::updateTwitchQuotaAndLimits()
{
    QString langIn = m_cmbLangIn ? m_cmbLangIn->currentData().toString() : "auto";
    QString langOut = m_cmbLangOut ? m_cmbLangOut->currentData().toString() : "original";
    bool obsTranslates = (langOut != "original" && langOut != langIn);

    // Update notice regarding OBS source language
    if (m_lblObsTranslationNotice) {
        if (obsTranslates) {
            m_lblObsTranslationNotice->setText(
                QString("<b>OBS Source:</b> Translating to <b>%1</b> (uses <b>1</b> of 4 available translation slots).")
                    .arg(m_cmbLangOut->currentText()));
        } else {
            m_lblObsTranslationNotice->setText(
                "<b>OBS Source:</b> Original Mode (no extra on-screen translation, <b>0</b> slots used).");
        }
    }

    int maxTotalSlots = 4;
    int obsQuota = obsTranslates ? 1 : 0;

    int twitchCheckedCount = 0;
    bool twitchHasObsLang = false;
    for (QCheckBox *chk : m_listTwitchLangChecks) {
        if (chk->isChecked()) {
            twitchCheckedCount++;
            if (obsTranslates && chk->property("lang_code").toString() == langOut) {
                twitchHasObsLang = true;
            }
        }
    }

    // Total unique translations = (twitch checked) + (obsTranslates && !twitchHasObsLang ? 1 : 0)
    int totalUnique = twitchCheckedCount + (obsTranslates && !twitchHasObsLang ? 1 : 0);

    // If totalUnique exceeds 4 (e.g. user selected 4 in Twitch and then switched OBS to translate),
    // uncheck the last checked box that is not the obs language
    if (totalUnique > maxTotalSlots) {
        for (int i = m_listTwitchLangChecks.size() - 1; i >= 0; --i) {
            QCheckBox *chk = m_listTwitchLangChecks[i];
            if (chk->isChecked() && (!obsTranslates || chk->property("lang_code").toString() != langOut)) {
                chk->blockSignals(true);
                chk->setChecked(false);
                chk->blockSignals(false);
                twitchCheckedCount--;
                totalUnique--;
                if (totalUnique <= maxTotalSlots) break;
            }
        }
    }

    // Update badge label
    if (m_lblTwitchQuotaBadge) {
        m_lblTwitchQuotaBadge->setText(
            QString("Translation Slots: %1 in OBS + %2 in Twitch (Total: %3 / %4)")
                .arg(obsQuota)
                .arg(twitchCheckedCount)
                .arg(totalUnique)
                .arg(maxTotalSlots));

        if (totalUnique >= maxTotalSlots) {
            m_lblTwitchQuotaBadge->setStyleSheet("font-weight: 600; color: #fbbf24; font-size: 11px; margin-top: 2px;");
        } else {
            m_lblTwitchQuotaBadge->setStyleSheet("font-weight: 600; color: #a8c7fa; font-size: 11px; margin-top: 2px;");
        }
    }

    // Enable/disable checkboxes based on whether the 4 total limit is reached
    bool reachedLimit = (totalUnique >= maxTotalSlots);
    for (QCheckBox *chk : m_listTwitchLangChecks) {
        if (!chk->isChecked()) {
            chk->setEnabled(!reachedLimit);
        } else {
            chk->setEnabled(true);
        }
    }
}

void TranslatorSettingsDialog::onPartialModeChanged(int index)
{
    bool isCustom = (m_cmbPartialMode->itemData(index).toString() == "custom");
    m_widgetCustomInterval->setVisible(isCustom);
}

void TranslatorSettingsDialog::loadCurrentSettings()
{
    obs_source_t *source = get_active_filter_source();
    if (!source) return;

    obs_data_t *settings = obs_source_get_settings(source);
    if (!settings) return;

    bool use_remote = obs_data_get_bool(settings, "use_remote_transcription");
    bool auto_connect = obs_data_get_bool(settings, "auto_connect");

    if (m_chkUseRemote) m_chkUseRemote->setChecked(use_remote);
    if (m_chkAutoConnect) m_chkAutoConnect->setChecked(auto_connect);
    if (m_chkVocalisAutoConnect) m_chkVocalisAutoConnect->setChecked(auto_connect);

    m_txtWsUrl->setText(obs_data_get_string(settings, "ws_url"));
    m_txtWsToken->setText(obs_data_get_string(settings, "ws_token"));

    const char *mode = obs_data_get_string(settings, "partial_mode");
    int mode_idx = m_cmbPartialMode->findData(mode ? mode : "balanced");
    if (mode_idx >= 0) m_cmbPartialMode->setCurrentIndex(mode_idx);

    int custom_ms = (int)obs_data_get_int(settings, "custom_partial_interval_ms");
    if (custom_ms < 500) custom_ms = 500;
    if (custom_ms > 5000) custom_ms = 5000;
    m_spnCustomInterval->setValue(custom_ms);

    bool isCustom = (m_cmbPartialMode->currentData().toString() == "custom");
    m_widgetCustomInterval->setVisible(isCustom);

    const char *model = obs_data_get_string(settings, "model_settings");
    int model_idx = m_cmbModel->findData(model ? model : "ggml-tiny.bin");
    if (model_idx >= 0) m_cmbModel->setCurrentIndex(model_idx);

    bool use_custom = obs_data_get_bool(settings, "use_custom_model");
    m_chkUseCustomModel->setChecked(use_custom);
    m_widgetCustomModel->setVisible(use_custom);
    m_cmbModel->setEnabled(!use_custom);
    m_txtCustomModelPath->setText(obs_data_get_string(settings, "custom_model_path"));

    m_chkUseGpu->setChecked(obs_data_get_bool(settings, "processing_mode"));
    int threads = (int)obs_data_get_int(settings, "whisper_threads");
    if (threads < 1) threads = 4;
    m_spnThreads->setValue(threads);

    const char *lang_in = obs_data_get_string(settings, "lang_in");
    int in_idx = m_cmbLangIn->findData(lang_in ? lang_in : "auto");
    if (in_idx >= 0) m_cmbLangIn->setCurrentIndex(in_idx);

    const char *lang_out = obs_data_get_string(settings, "lang_out");
    int out_idx = m_cmbLangOut->findData(lang_out ? lang_out : "original");
    if (out_idx >= 0) m_cmbLangOut->setCurrentIndex(out_idx);

    // Load Twitch settings
    m_chkEnableTwitch->setChecked(obs_data_get_bool(settings, "twitch_enabled"));
    m_chkAllowOffline->setChecked(obs_data_get_bool(settings, "allow_offline_subtitles"));

    VocalisSession session;
    VocalisSessionManager::load(session);

    QString twitchTargetLangs = QString::fromUtf8(obs_data_get_string(settings, "twitch_target_langs"));
    if (twitchTargetLangs.isEmpty() && !session.twitchTargetLangs.isEmpty()) {
        twitchTargetLangs = session.twitchTargetLangs;
    }
    QStringList targetList = twitchTargetLangs.split(',', Qt::SkipEmptyParts);
    for (QCheckBox *chk : m_listTwitchLangChecks) {
        QString code = chk->property("lang_code").toString();
        chk->setChecked(targetList.contains(code, Qt::CaseInsensitive));
    }

    updateTwitchQuotaAndLimits();

    m_spnVadThreshold->setValue(obs_data_get_double(settings, "vad_rms"));
    m_spnMinSpeechMs->setValue((int)obs_data_get_int(settings, "vad_min_speech"));
    m_spnHangoverMs->setValue((int)obs_data_get_int(settings, "vad_hangover"));

    int autoClearSecs = (int)obs_data_get_int(settings, "auto_clear_seconds");
    if (autoClearSecs <= 0) {
        m_chkAutoClear->setChecked(false);
        m_widgetAutoClearTime->setVisible(false);
        m_spnAutoClearSeconds->setValue(5);
    } else {
        m_chkAutoClear->setChecked(true);
        m_widgetAutoClearTime->setVisible(true);
        m_spnAutoClearSeconds->setValue(autoClearSecs);
    }

    obs_data_release(settings);
    updateVocalisAuthState();
}

void TranslatorSettingsDialog::onSaveClicked()
{
    saveSettings();
    accept();
}

void TranslatorSettingsDialog::saveSettings()
{
    obs_source_t *source = get_active_filter_source();
    if (!source) return;

    obs_data_t *settings = obs_source_get_settings(source);
    if (!settings) return;

    obs_data_set_bool(settings, "use_remote_transcription", m_chkUseRemote->isChecked());
    bool autoConnect = m_chkAutoConnect->isChecked() || (m_chkVocalisAutoConnect && m_chkVocalisAutoConnect->isChecked());
    obs_data_set_bool(settings, "auto_connect", autoConnect);
    obs_data_set_string(settings, "ws_url", m_txtWsUrl->text().trimmed().toUtf8().constData());
    obs_data_set_string(settings, "ws_token", m_txtWsToken->text().trimmed().toUtf8().constData());
    obs_data_set_string(settings, "partial_mode", m_cmbPartialMode->currentData().toString().toUtf8().constData());
    int custom_val = m_spnCustomInterval->value();
    if (custom_val < 500) custom_val = 500;
    if (custom_val > 5000) custom_val = 5000;
    obs_data_set_int(settings, "custom_partial_interval_ms", custom_val);

    obs_data_set_string(settings, "model_settings", m_cmbModel->currentData().toString().toUtf8().constData());
    obs_data_set_bool(settings, "use_custom_model", m_chkUseCustomModel->isChecked());
    obs_data_set_string(settings, "custom_model_path", m_txtCustomModelPath->text().trimmed().toUtf8().constData());

    obs_data_set_bool(settings, "processing_mode", m_chkUseGpu->isChecked());
    obs_data_set_int(settings, "whisper_threads", m_spnThreads->value());

    obs_data_set_string(settings, "lang_in", m_cmbLangIn->currentData().toString().toUtf8().constData());
    obs_data_set_string(settings, "lang_out", m_cmbLangOut->currentData().toString().toUtf8().constData());

    // Save Twitch settings
    obs_data_set_bool(settings, "twitch_enabled", m_chkEnableTwitch->isChecked());
    obs_data_set_bool(settings, "allow_offline_subtitles", m_chkAllowOffline->isChecked());

    QStringList selectedLangs;
    for (QCheckBox *chk : m_listTwitchLangChecks) {
        if (chk->isChecked()) {
            selectedLangs.append(chk->property("lang_code").toString());
        }
    }
    obs_data_set_string(settings, "twitch_target_langs", selectedLangs.join(',').toUtf8().constData());

    obs_data_set_double(settings, "vad_rms", m_spnVadThreshold->value());
    obs_data_set_int(settings, "vad_min_speech", m_spnMinSpeechMs->value());
    obs_data_set_int(settings, "vad_hangover", m_spnHangoverMs->value());

    int autoClearVal = m_chkAutoClear->isChecked() ? m_spnAutoClearSeconds->value() : 0;
    obs_data_set_int(settings, "auto_clear_seconds", autoClearVal);

    obs_source_update(source, settings);
    obs_data_release(settings);

    // Save into VocalisSession
    VocalisSession session;
    if (VocalisSessionManager::load(session)) {
        session.twitchBroadcastEnabled = m_chkEnableTwitch->isChecked();
        session.allowOffline = m_chkAllowOffline->isChecked();
        session.twitchTargetLangs = selectedLangs.join(',');
        session.customWsUrl = m_txtWsUrl->text().trimmed();
        session.customWsToken = m_txtWsToken->text().trimmed();
        VocalisSessionManager::save(session);
    }

    sync_global_twitch_enabled_to_all_filters(m_chkEnableTwitch->isChecked());
    sync_global_allow_offline_to_all_filters(m_chkAllowOffline->isChecked());
}

void TranslatorSettingsDialog::updateVocalisAuthState()
{
    VocalisSession session;
    bool loggedIn = VocalisSessionManager::load(session) && !session.streamerKey.isEmpty();

    if (m_vocalisAuth && m_vocalisAuth->isPairing()) {
        m_widgetVocalisLoggedOut->setVisible(false);
        m_widgetVocalisPairing->setVisible(true);
        m_widgetVocalisLoggedIn->setVisible(false);
    } else if (loggedIn) {
        m_widgetVocalisLoggedOut->setVisible(false);
        m_widgetVocalisPairing->setVisible(false);
        m_widgetVocalisLoggedIn->setVisible(true);

        QString name = !session.displayName.isEmpty() ? session.displayName : (!session.email.isEmpty() ? session.email : "Vocalis User");
        m_lblVocalisUser->setText(name);

        if (session.creditBalance <= 0.0) {
            m_lblVocalisBalance->setText("Balance: $0.00 USD (Refill on web)");
            m_lblVocalisBalance->setStyleSheet("font-size: 8pt; font-weight: 600; color: #94a3b8;");
        } else {
            m_lblVocalisBalance->setText(QString("Balance: $%1 USD").arg(QString::number(session.creditBalance, 'f', 2)));
            m_lblVocalisBalance->setStyleSheet("font-size: 8pt; font-weight: 600; color: #4ade80;");
        }
        m_lblVocalisAvatar->setPixmap(VocalisSessionManager::getCircularAvatar(36));

        if (session.twitchConnected && !session.twitchChannelId.isEmpty()) {
            QString ch = !session.twitchUsername.isEmpty() ? QString("@%1").arg(session.twitchUsername) : session.twitchChannelId;
            m_lblTwitchLinkedStatus->setText(QString("Twitch: %1 (Connected)").arg(ch));
            m_lblTwitchLinkedStatus->setStyleSheet("font-size: 8pt; color: #4ade80; font-weight: 600;");
            m_btnLinkTwitchSettings->setText("Manage in Dashboard ↗");
            if (m_lblTwitchChannelName) {
                m_lblTwitchChannelName->setText(QString("Twitch Channel: %1 (Authorized)").arg(ch));
                m_lblTwitchChannelName->setStyleSheet("font-size: 8pt; font-weight: 600; color: #4ade80;");
            }
        } else {
            m_lblTwitchLinkedStatus->setText("Twitch: Not linked");
            m_lblTwitchLinkedStatus->setStyleSheet("font-size: 8pt; color: #94a3b8;");
            m_btnLinkTwitchSettings->setText("Link Twitch in Dashboard ↗");
            if (m_lblTwitchChannelName) {
                m_lblTwitchChannelName->setText("Twitch Channel: Not linked (Link in Vocalis Dashboard)");
                m_lblTwitchChannelName->setStyleSheet("font-size: 8pt; font-weight: 600; color: #fbbf24;");
            }
        }
    } else {
        m_widgetVocalisLoggedOut->setVisible(true);
        m_widgetVocalisPairing->setVisible(false);
        m_widgetVocalisLoggedIn->setVisible(false);

        if (m_lblTwitchChannelName) {
            m_lblTwitchChannelName->setText("Twitch Channel: Vocalis sign-in required");
            m_lblTwitchChannelName->setStyleSheet("font-size: 8pt; font-weight: 600; color: #94a3b8;");
        }
    }
}

void TranslatorSettingsDialog::onStartPairingClicked()
{
    if (m_vocalisAuth) {
        m_lblPairingCode->setText("Generating code...");
        m_lblPairingHelp->setText("Connecting to Vocalis server...");
        m_widgetVocalisLoggedOut->setVisible(false);
        m_widgetVocalisPairing->setVisible(true);
        m_widgetVocalisLoggedIn->setVisible(false);
        m_vocalisAuth->startPairing();
    }
}

void TranslatorSettingsDialog::onCancelPairingClicked()
{
    if (m_vocalisAuth) {
        m_vocalisAuth->cancelPairing();
    }
    updateVocalisAuthState();
}

void TranslatorSettingsDialog::onOpenPairingUrlClicked()
{
    if (!m_activePairingUri.isEmpty()) {
        QDesktopServices::openUrl(QUrl(m_activePairingUri));
    } else {
        QDesktopServices::openUrl(QUrl(VocalisEndpoints::getPairingWebUrl()));
    }
}

void TranslatorSettingsDialog::onOpenDashboardClicked()
{
    QDesktopServices::openUrl(QUrl(VocalisEndpoints::getDashboardWebUrl()));
}

void TranslatorSettingsDialog::onOpenAccountsClicked()
{
    QDesktopServices::openUrl(QUrl(VocalisEndpoints::getDashboardWebUrl("accounts")));
}

void TranslatorSettingsDialog::onVocalisLogoutClicked()
{
    auto reply = QMessageBox::question(
        this,
        "Sign Out from Vocalis",
        "Are you sure you want to sign out from your Vocalis account?",
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No
    );

    if (reply == QMessageBox::Yes) {
        if (m_vocalisAuth) {
            m_vocalisAuth->logout();
        } else {
            VocalisSessionManager::clear();
            onVocalisLoggedOut();
        }
    }
}

void TranslatorSettingsDialog::onPairingCodeReady(const QString &userCode, const QString &verificationUri, int expiresInSeconds)
{
    Q_UNUSED(expiresInSeconds);
    m_activePairingUri = verificationUri;
    m_lblPairingCode->setText(userCode);
    m_lblPairingHelp->setText("Confirm this code in your browser:");
    m_widgetVocalisLoggedOut->setVisible(false);
    m_widgetVocalisPairing->setVisible(true);
    m_widgetVocalisLoggedIn->setVisible(false);
}

void TranslatorSettingsDialog::onPairingSuccess(const VocalisSession &session)
{
    Q_UNUSED(session);
    updateVocalisAuthState();
    loadCurrentSettings();
    QMessageBox::information(
        this,
        "Vocalis Connected",
        "Successfully connected to your Vocalis account! Your cloud translation and extension features are now active."
    );
}

void TranslatorSettingsDialog::onPairingFailed(const QString &error)
{
    updateVocalisAuthState();
    if (error != "Pairing canceled" && error != "Canceled") {
        QMessageBox::warning(this, "Pairing Error", QString("Vocalis connection failed:\n%1").arg(error));
    }
}

void TranslatorSettingsDialog::onPairingStatusChanged(const QString &statusText)
{
    m_lblPairingHelp->setText(statusText);
}

void TranslatorSettingsDialog::onProfileRefreshed(double newBalance, const VocalisSession &session)
{
    Q_UNUSED(newBalance);
    Q_UNUSED(session);
    updateVocalisAuthState();
}

void TranslatorSettingsDialog::onVocalisLoggedOut()
{
    updateVocalisAuthState();
}


