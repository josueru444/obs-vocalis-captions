#include "translator_dock.h"
#include "translator_settings_dialog.h"
#include "whisper_model_manager.h"
#include "vector_icons.h"
#include "vocalis_session_manager.h"
#include "vocalis_device_auth.h"
#include "twitch_session_manager.h"
#include "twitch_oauth_manager.h"
#include "dock_state_manager.h"
#include "m3_theme.h"
#include "../ai_audio_filter.h"
#include "../vocalis_endpoints.h"

#include <obs-frontend-api.h>
#include <obs.hpp>
#include <QMainWindow>
#include <QScrollArea>
#include <QFont>
#include <QFormLayout>
#include <QFileDialog>
#include <QProgressBar>
#include <QMessageBox>
#include <QDesktopServices>

static TranslatorDock *s_translator_dock = nullptr;

TranslatorDock::TranslatorDock(QWidget *parent)
    : QWidget(parent)
{
    m_vocalisAuth = new VocalisDeviceAuth(this);
    connect(m_vocalisAuth, &VocalisDeviceAuth::pairingCodeReady, this, &TranslatorDock::onPairingCodeReady);
    connect(m_vocalisAuth, &VocalisDeviceAuth::pairingSuccess, this, &TranslatorDock::onPairingSuccess);
    connect(m_vocalisAuth, &VocalisDeviceAuth::pairingFailed, this, &TranslatorDock::onPairingFailed);
    connect(m_vocalisAuth, &VocalisDeviceAuth::pairingStatusChanged, this, &TranslatorDock::onPairingStatusChanged);
    connect(m_vocalisAuth, &VocalisDeviceAuth::profileRefreshed, this, &TranslatorDock::onProfileRefreshed);
    connect(m_vocalisAuth, &VocalisDeviceAuth::loggedOut, this, &TranslatorDock::onVocalisLoggedOut);

    setupUi();
    updateModelComboList();
    updateVocalisAccountUi();
    refreshAll();

    if (m_vocalisAuth && VocalisSessionManager::isLoggedIn()) {
        m_vocalisAuth->refreshProfile();
    }

    connect(&WhisperModelManager::instance(), &WhisperModelManager::modelListChanged, this, &TranslatorDock::updateModelComboList);
    connect(&WhisperModelManager::instance(), &WhisperModelManager::downloadProgress, this, &TranslatorDock::onModelDownloadProgress);
    connect(&WhisperModelManager::instance(), &WhisperModelManager::downloadFinished, this, &TranslatorDock::onModelDownloadFinished);

    m_updateTimer = new QTimer(this);
    connect(m_updateTimer, &QTimer::timeout, this, &TranslatorDock::refreshStatus);
    m_updateTimer->start(250);
}

TranslatorDock::~TranslatorDock()
{
    if (m_vocalisAuth) {
        m_vocalisAuth->cancelPairing();
    }
    if (m_updateTimer) {
        m_updateTimer->stop();
    }
}

void TranslatorDock::refreshAll()
{
    refreshFilterList();
    refreshSourceList();
    loadSettingsFromFilter();
    refreshStatus();
}

void TranslatorDock::setupUi()
{
    QVBoxLayout *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);

    QScrollArea *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    QWidget *container = new QWidget(scrollArea);
    container->setObjectName("dockContainer");
    QVBoxLayout *layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);

    container->setStyleSheet(M3Theme::getDockStylesheet());

    // Warning Banner
    m_lblWarning = new QLabel("Add the 'Translator' filter to your microphone source in OBS.", container);
    m_lblWarning->setWordWrap(true);
    m_lblWarning->setStyleSheet(QString("color: %1; background-color: rgba(147, 0, 10, 0.25); border: 1px solid rgba(255, 180, 171, 0.35); border-radius: 6px; padding: 6px 8px; font-size: 7.5pt; font-weight: 500;")
                                .arg(M3Theme::ColorError));
    m_lblWarning->setVisible(false);
    layout->addWidget(m_lblWarning);

    // ── 1. Top Card: Master Status & Quick Actions ──────────────────────────
    m_cardTop = new QFrame(container);
    m_cardTop->setObjectName("cardTopStatus");
    m_cardTop->setStyleSheet("QFrame#cardTopStatus { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
    QHBoxLayout *topLayout = new QHBoxLayout(m_cardTop);
    topLayout->setContentsMargins(10, 8, 10, 8);
    topLayout->setSpacing(8);

    m_lblVadIcon = new QLabel(m_cardTop);
    m_lblVadIcon->setFixedSize(16, 16);
    m_lblVadIcon->setPixmap(VectorIcons::iconMic(QColor("#64748b"), 16).pixmap(16, 16));
    topLayout->addWidget(m_lblVadIcon);

    m_lblVadText = new QLabel("Inactive", m_cardTop);
    m_lblVadText->setStyleSheet("font-size: 8pt; font-weight: 600; color: #64748b;");
    topLayout->addWidget(m_lblVadText);

    topLayout->addStretch();

    // Quick Clear Button (Panic Button)
    m_btnClear = new QPushButton("Clear", m_cardTop);
    m_btnClear->setIcon(VectorIcons::iconClear(QColor("#cbd5e1"), 12));
    m_btnClear->setToolTip("Immediately clear on-screen subtitles");
    m_btnClear->setStyleSheet(
        "QPushButton { background-color: rgba(255, 255, 255, 0.05); border: 1px solid rgba(255, 255, 255, 0.12); border-radius: 4px; padding: 2px 8px; font-weight: 500; font-size: 7.5pt; color: #e2e2e9; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.10); border-color: rgba(255, 255, 255, 0.22); }"
    );
    m_btnClear->setFixedHeight(24);
    connect(m_btnClear, &QPushButton::clicked, this, &TranslatorDock::onClearSubtitles);
    topLayout->addWidget(m_btnClear);

    // Pause / Resume Button
    m_btnPause = new QPushButton("Pause", m_cardTop);
    m_btnPause->setIcon(VectorIcons::iconPause(QColor("#cbd5e1"), 12));
    m_btnPause->setToolTip("Pause or resume subtitle processing");
    m_btnPause->setStyleSheet(
        "QPushButton { background-color: rgba(255, 255, 255, 0.05); border: 1px solid rgba(255, 255, 255, 0.12); border-radius: 4px; padding: 2px 8px; font-weight: 500; font-size: 7.5pt; color: #e2e2e9; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.10); border-color: rgba(255, 255, 255, 0.22); }"
    );
    m_btnPause->setFixedHeight(24);
    connect(m_btnPause, &QPushButton::clicked, this, &TranslatorDock::onTogglePause);
    topLayout->addWidget(m_btnPause);

    layout->addWidget(m_cardTop);

    // ── Vocalis Cloud Account Card ──────────────────────────────────────────
    m_cardVocalisAccount = new QFrame(container);
    m_cardVocalisAccount->setObjectName("cardVocalisAccount");
    m_cardVocalisAccount->setStyleSheet("QFrame#cardVocalisAccount { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
    QVBoxLayout *vocLayout = new QVBoxLayout(m_cardVocalisAccount);
    vocLayout->setContentsMargins(10, 10, 10, 10);
    vocLayout->setSpacing(6);

    QHBoxLayout *vocHeader = new QHBoxLayout();
    vocHeader->setContentsMargins(0, 0, 0, 2);
    vocHeader->setSpacing(6);

    QLabel *lblVocLogo = new QLabel(m_cardVocalisAccount);
    lblVocLogo->setFixedSize(16, 16);
    lblVocLogo->setPixmap(VectorIcons::iconVocalis(QColor("#c084fc"), 16).pixmap(16, 16));
    lblVocLogo->setStyleSheet("background: transparent; border: none;");
    vocHeader->addWidget(lblVocLogo);

    QLabel *lblVocCardTitle = new QLabel("VOCALIS CLOUD", m_cardVocalisAccount);
    lblVocCardTitle->setStyleSheet("font-size: 8pt; font-weight: 700; color: #f1f5f9; letter-spacing: 0.5px; background: transparent; border: none;");
    vocHeader->addWidget(lblVocCardTitle);
    vocHeader->addStretch();
    vocLayout->addLayout(vocHeader);

    // View A: Logged Out
    m_widgetVocalisLoggedOut = new QWidget(m_cardVocalisAccount);
    m_widgetVocalisLoggedOut->setStyleSheet("background: transparent; border: none;");
    QVBoxLayout *layVocOut = new QVBoxLayout(m_widgetVocalisLoggedOut);
    layVocOut->setContentsMargins(0, 2, 0, 2);
    layVocOut->setSpacing(6);

    QLabel *lblVocDesc = new QLabel("Sign in to your Vocalis account for real-time cloud AI and Twitch extension broadcasting.", m_widgetVocalisLoggedOut);
    lblVocDesc->setWordWrap(true);
    lblVocDesc->setStyleSheet("font-size: 7.5pt; color: #94a3b8; background: transparent; border: none;");
    layVocOut->addWidget(lblVocDesc);

    m_btnStartPairing = new QPushButton("Connect with Vocalis", m_widgetVocalisLoggedOut);
    m_btnStartPairing->setIcon(VectorIcons::iconVocalis(Qt::white, 14));
    m_btnStartPairing->setStyleSheet(
        "QPushButton { background-color: #7c3aed; color: #ffffff; font-weight: 600; font-size: 7.5pt; border: none; border-radius: 4px; padding: 4px 12px; }"
        "QPushButton:hover { background-color: #6d28d9; }"
    );
    m_btnStartPairing->setFixedHeight(26);
    connect(m_btnStartPairing, &QPushButton::clicked, this, &TranslatorDock::onStartPairingClicked);
    layVocOut->addWidget(m_btnStartPairing);
    vocLayout->addWidget(m_widgetVocalisLoggedOut);

    // View B: Pairing in Progress
    m_widgetVocalisPairing = new QWidget(m_cardVocalisAccount);
    m_widgetVocalisPairing->setStyleSheet("background: transparent; border: none;");
    QVBoxLayout *layVocPairing = new QVBoxLayout(m_widgetVocalisPairing);
    layVocPairing->setContentsMargins(0, 2, 0, 2);
    layVocPairing->setSpacing(6);

    m_lblPairingHelp = new QLabel("Authorize OBS Studio in your browser:", m_widgetVocalisPairing);
    m_lblPairingHelp->setStyleSheet("font-size: 7.5pt; color: #cbd5e1; background: transparent; border: none;");
    layVocPairing->addWidget(m_lblPairingHelp);

    m_lblPairingCode = new QLabel("VOC-....", m_widgetVocalisPairing);
    m_lblPairingCode->setAlignment(Qt::AlignCenter);
    m_lblPairingCode->setStyleSheet("font-size: 13pt; font-weight: 800; font-family: monospace; color: #c084fc; background-color: rgba(124, 58, 237, 0.12); border: 1px dashed rgba(192, 132, 252, 0.4); border-radius: 6px; padding: 4px; letter-spacing: 2px;");
    layVocPairing->addWidget(m_lblPairingCode);

    QHBoxLayout *layPairBtns = new QHBoxLayout();
    layPairBtns->setSpacing(6);

    m_btnOpenPairingUrl = new QPushButton("Open in Browser ↗", m_widgetVocalisPairing);
    m_btnOpenPairingUrl->setStyleSheet(
        "QPushButton { background-color: #3b82f6; color: #ffffff; font-weight: 600; font-size: 7.5pt; border: none; border-radius: 4px; padding: 3px 8px; }"
        "QPushButton:hover { background-color: #60a5fa; }"
    );
    m_btnOpenPairingUrl->setFixedHeight(24);
    connect(m_btnOpenPairingUrl, &QPushButton::clicked, this, &TranslatorDock::onOpenPairingUrlClicked);
    layPairBtns->addWidget(m_btnOpenPairingUrl, 1);

    m_btnCancelPairing = new QPushButton("Cancel", m_widgetVocalisPairing);
    m_btnCancelPairing->setStyleSheet(
        "QPushButton { background-color: rgba(255, 255, 255, 0.06); border: 1px solid rgba(255, 255, 255, 0.12); border-radius: 4px; color: #cbd5e1; font-size: 7.5pt; padding: 3px 8px; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.12); }"
    );
    m_btnCancelPairing->setFixedHeight(24);
    connect(m_btnCancelPairing, &QPushButton::clicked, this, &TranslatorDock::onCancelPairingClicked);
    layPairBtns->addWidget(m_btnCancelPairing);

    layVocPairing->addLayout(layPairBtns);
    m_widgetVocalisPairing->setVisible(false);
    vocLayout->addWidget(m_widgetVocalisPairing);

    // View C: Logged In
    m_widgetVocalisLoggedIn = new QWidget(m_cardVocalisAccount);
    m_widgetVocalisLoggedIn->setStyleSheet("background: transparent; border: none;");
    QVBoxLayout *layVocIn = new QVBoxLayout(m_widgetVocalisLoggedIn);
    layVocIn->setContentsMargins(0, 2, 0, 2);
    layVocIn->setSpacing(6);

    QWidget *cardUserPill = new QWidget(m_widgetVocalisLoggedIn);
    cardUserPill->setStyleSheet("QWidget { background-color: rgba(0, 0, 0, 0.28); border: 1px solid rgba(255, 255, 255, 0.05); border-radius: 6px; }");
    QHBoxLayout *layUserPill = new QHBoxLayout(cardUserPill);
    layUserPill->setContentsMargins(6, 4, 6, 4);
    layUserPill->setSpacing(6);

    m_lblVocalisAvatar = new QLabel(cardUserPill);
    m_lblVocalisAvatar->setFixedSize(24, 24);
    m_lblVocalisAvatar->setAlignment(Qt::AlignCenter);
    m_lblVocalisAvatar->setPixmap(VocalisSessionManager::getCircularAvatar(24));
    m_lblVocalisAvatar->setStyleSheet("background: transparent; border: none;");
    layUserPill->addWidget(m_lblVocalisAvatar);

    QVBoxLayout *layUserDetails = new QVBoxLayout();
    layUserDetails->setContentsMargins(0, 0, 0, 0);
    layUserDetails->setSpacing(1);

    m_lblVocalisUser = new QLabel("Vocalis Streamer", cardUserPill);
    m_lblVocalisUser->setStyleSheet("font-size: 8pt; font-weight: 700; color: #f1f5f9; background: transparent; border: none;");
    layUserDetails->addWidget(m_lblVocalisUser);

    m_lblVocalisBalance = new QLabel("Balance: $0.00 USD", cardUserPill);
    m_lblVocalisBalance->setStyleSheet("font-size: 7pt; font-weight: 600; color: #4ade80; background: transparent; border: none;");
    layUserDetails->addWidget(m_lblVocalisBalance);
    layUserPill->addLayout(layUserDetails, 1);

    layVocIn->addWidget(cardUserPill);

    QHBoxLayout *layActBtns = new QHBoxLayout();
    layActBtns->setSpacing(6);

    m_btnOpenDashboard = new QPushButton("Dashboard ↗", m_widgetVocalisLoggedIn);
    m_btnOpenDashboard->setStyleSheet(
        "QPushButton { background-color: rgba(255, 255, 255, 0.05); border: 1px solid rgba(255, 255, 255, 0.12); border-radius: 4px; color: #cbd5e1; font-size: 7.5pt; padding: 3px 8px; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.12); color: #f1f5f9; }"
    );
    m_btnOpenDashboard->setFixedHeight(22);
    connect(m_btnOpenDashboard, &QPushButton::clicked, this, &TranslatorDock::onOpenDashboardClicked);
    layActBtns->addWidget(m_btnOpenDashboard, 1);

    m_btnVocalisLogout = new QPushButton("Sign Out", m_widgetVocalisLoggedIn);
    m_btnVocalisLogout->setStyleSheet(
        "QPushButton { background-color: transparent; border: 1px solid rgba(239, 68, 68, 0.25); border-radius: 4px; color: #fca5a5; font-size: 7pt; padding: 3px 8px; }"
        "QPushButton:hover { background-color: rgba(239, 68, 68, 0.15); }"
    );
    m_btnVocalisLogout->setFixedHeight(22);
    connect(m_btnVocalisLogout, &QPushButton::clicked, this, &TranslatorDock::onVocalisLogoutClicked);
    layActBtns->addWidget(m_btnVocalisLogout);

    layVocIn->addLayout(layActBtns);
    m_widgetVocalisLoggedIn->setVisible(false);
    vocLayout->addWidget(m_widgetVocalisLoggedIn);

    layout->addWidget(m_cardVocalisAccount);

    // ── 2. Card: AUDIO INPUT ────────────────────────────────────────────────
    m_grpFilterSelector = new QFrame(container);
    m_grpFilterSelector->setObjectName("cardAudioInput");
    m_grpFilterSelector->setStyleSheet("QFrame#cardAudioInput { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
    QVBoxLayout *inputLayout = new QVBoxLayout(m_grpFilterSelector);
    inputLayout->setContentsMargins(10, 10, 10, 10);
    inputLayout->setSpacing(6);

    QHBoxLayout *micHeader = new QHBoxLayout();
    micHeader->setContentsMargins(0, 0, 0, 2);
    micHeader->setSpacing(6);

    QLabel *lblMicIcon = new QLabel(m_grpFilterSelector);
    lblMicIcon->setFixedSize(16, 16);
    lblMicIcon->setPixmap(VectorIcons::iconMic(QColor("#60a5fa"), 16).pixmap(16, 16));
    lblMicIcon->setStyleSheet("background: transparent; border: none;");
    micHeader->addWidget(lblMicIcon);

    QLabel *lblMicCardTitle = new QLabel("AUDIO INPUT", m_grpFilterSelector);
    lblMicCardTitle->setStyleSheet("font-size: 8pt; font-weight: 700; color: #f1f5f9; letter-spacing: 0.5px; background: transparent; border: none;");
    micHeader->addWidget(lblMicCardTitle);
    micHeader->addStretch();

    m_btnRefreshFilters = new QPushButton(m_grpFilterSelector);
    m_btnRefreshFilters->setIcon(VectorIcons::iconRefresh(QColor("#cbd5e1"), 12));
    m_btnRefreshFilters->setToolTip("Refresh microphone filter list");
    m_btnRefreshFilters->setObjectName("btnIconRefresh");
    m_btnRefreshFilters->setFixedSize(20, 20);
    m_btnRefreshFilters->setStyleSheet(
        "QPushButton { background: transparent; border: none; border-radius: 3px; }"
        "QPushButton:hover { background: rgba(255, 255, 255, 0.10); }"
    );
    connect(m_btnRefreshFilters, &QPushButton::clicked, this, &TranslatorDock::refreshFilterList);
    micHeader->addWidget(m_btnRefreshFilters);
    inputLayout->addLayout(micHeader);

    QLabel *lblMicField = new QLabel("Microphone", m_grpFilterSelector);
    lblMicField->setStyleSheet("font-size: 7.5pt; font-weight: 500; color: #cbd5e1; background: transparent; border: none;");
    inputLayout->addWidget(lblMicField);

    m_cmbActiveFilter = new QComboBox(m_grpFilterSelector);
    m_cmbActiveFilter->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_cmbActiveFilter->setFixedHeight(26);
    connect(m_cmbActiveFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorDock::onActiveFilterChanged);
    inputLayout->addWidget(m_cmbActiveFilter);

    layout->addWidget(m_grpFilterSelector);

    // ── 3. Card: SPEECH & TRANSLATION ───────────────────────────────────────
    m_grpEngine = new QFrame(container);
    m_grpEngine->setObjectName("cardSpeechEngine");
    m_grpEngine->setStyleSheet("QFrame#cardSpeechEngine { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
    QVBoxLayout *engineLayout = new QVBoxLayout(m_grpEngine);
    engineLayout->setContentsMargins(10, 10, 10, 10);
    engineLayout->setSpacing(6);

    QHBoxLayout *engineHeader = new QHBoxLayout();
    engineHeader->setContentsMargins(0, 0, 0, 2);
    engineHeader->setSpacing(6);

    QLabel *lblEngineIcon = new QLabel(m_grpEngine);
    lblEngineIcon->setFixedSize(16, 16);
    lblEngineIcon->setPixmap(VectorIcons::iconTranslate(QColor("#a78bfa"), 16).pixmap(16, 16));
    lblEngineIcon->setStyleSheet("background: transparent; border: none;");
    engineHeader->addWidget(lblEngineIcon);

    QLabel *lblEngineCardTitle = new QLabel("SPEECH & TRANSLATION", m_grpEngine);
    lblEngineCardTitle->setStyleSheet("font-size: 8pt; font-weight: 700; color: #f1f5f9; letter-spacing: 0.5px; background: transparent; border: none;");
    engineHeader->addWidget(lblEngineCardTitle);
    engineHeader->addStretch();
    engineLayout->addLayout(engineHeader);

    // Languages Controls (High Priority, Stream Controls)
    QLabel *lblSpoken = new QLabel("Spoken Language", m_grpEngine);
    lblSpoken->setStyleSheet("font-size: 7.5pt; font-weight: 500; color: #cbd5e1; background: transparent; border: none;");
    engineLayout->addWidget(lblSpoken);

    m_cmbLangIn = new QComboBox(m_grpEngine);
    m_cmbLangIn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_cmbLangIn->setFixedHeight(26);
    m_cmbLangIn->addItem("Auto Detect", "auto");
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
    connect(m_cmbLangIn, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorDock::onLanguageChanged);
    engineLayout->addWidget(m_cmbLangIn);

    QLabel *lblTrans = new QLabel("Translation Target", m_grpEngine);
    lblTrans->setStyleSheet("font-size: 7.5pt; font-weight: 500; color: #cbd5e1; background: transparent; border: none; margin-top: 2px;");
    engineLayout->addWidget(lblTrans);

    m_cmbLangOut = new QComboBox(m_grpEngine);
    m_cmbLangOut->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_cmbLangOut->setFixedHeight(26);
    m_cmbLangOut->addItem("Original (No translation)", "original");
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
    connect(m_cmbLangOut, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorDock::onLanguageChanged);
    engineLayout->addWidget(m_cmbLangOut);

    // Engine Mode Selector
    QLabel *lblEngineMode = new QLabel("Speech Engine", m_grpEngine);
    lblEngineMode->setStyleSheet("font-size: 7.5pt; font-weight: 500; color: #cbd5e1; background: transparent; border: none; margin-top: 4px;");
    engineLayout->addWidget(lblEngineMode);

    m_cmbEngineMode = new QComboBox(m_grpEngine);
    m_cmbEngineMode->setFixedHeight(26);
    m_cmbEngineMode->addItem("★ Vocalis Cloud (Recommended)", "vocalis");
    m_cmbEngineMode->addItem("⚡ Local Whisper (On-Device AI)", "local");
    m_cmbEngineMode->addItem("⚙ Custom Server (Self-Hosted)", "custom");
    connect(m_cmbEngineMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorDock::onEngineModeChanged);
    engineLayout->addWidget(m_cmbEngineMode);

    // Subpanel: Vocalis Cloud
    m_panelVocalisCloud = new QFrame(m_grpEngine);
    m_panelVocalisCloud->setStyleSheet(
        "QFrame { background-color: rgba(0, 0, 0, 0.28); border: 1px solid rgba(255, 255, 255, 0.05); border-radius: 6px; }"
    );
    QVBoxLayout *vocCloudSubLayout = new QVBoxLayout(m_panelVocalisCloud);
    vocCloudSubLayout->setContentsMargins(8, 8, 8, 8);
    vocCloudSubLayout->setSpacing(6);

    QHBoxLayout *vocConnRow = new QHBoxLayout();
    vocConnRow->setContentsMargins(0, 0, 0, 0);
    vocConnRow->setSpacing(6);

    m_lblVocalisConnText = new QLabel("Disconnected", m_panelVocalisCloud);
    m_lblVocalisConnText->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #94a3b8; background: transparent; border: none;");
    vocConnRow->addWidget(m_lblVocalisConnText);
    vocConnRow->addStretch();

    m_btnVocalisConnect = new QPushButton("Connect", m_panelVocalisCloud);
    m_btnVocalisConnect->setFixedHeight(24);
    m_btnVocalisConnect->setStyleSheet(
        "QPushButton {"
        "  background-color: #7c3aed;"
        "  color: #ffffff;"
        "  font-weight: 600;"
        "  font-size: 7.5pt;"
        "  border: none;"
        "  border-radius: 4px;"
        "  padding: 2px 12px;"
        "}"
        "QPushButton:hover { background-color: #6d28d9; }"
    );
    connect(m_btnVocalisConnect, &QPushButton::clicked, this, &TranslatorDock::onConnectToggle);
    vocConnRow->addWidget(m_btnVocalisConnect);
    vocCloudSubLayout->addLayout(vocConnRow);

    m_chkVocalisAutoConnect = new QCheckBox("Auto-connect on OBS launch", m_panelVocalisCloud);
    m_chkVocalisAutoConnect->setStyleSheet("font-size: 7.5pt; color: #cbd5e1; background: transparent; border: none;");
    connect(m_chkVocalisAutoConnect, &QCheckBox::toggled, this, &TranslatorDock::onAutoConnectToggled);
    vocCloudSubLayout->addWidget(m_chkVocalisAutoConnect);

    engineLayout->addWidget(m_panelVocalisCloud);

    // Subpanel: Custom Server (Self-Hosted)
    m_panelRemote = new QFrame(m_grpEngine);
    m_panelRemote->setStyleSheet(
        "QFrame { background-color: rgba(0, 0, 0, 0.28); border: 1px solid rgba(255, 255, 255, 0.05); border-radius: 6px; }"
    );
    QVBoxLayout *remoteSubLayout = new QVBoxLayout(m_panelRemote);
    remoteSubLayout->setContentsMargins(8, 8, 8, 8);
    remoteSubLayout->setSpacing(6);

    QHBoxLayout *connStatusRow = new QHBoxLayout();
    connStatusRow->setContentsMargins(0, 0, 0, 0);
    connStatusRow->setSpacing(6);

    m_lblConnectionText = new QLabel("Disconnected", m_panelRemote);
    m_lblConnectionText->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #94a3b8; background: transparent; border: none;");
    connStatusRow->addWidget(m_lblConnectionText);
    connStatusRow->addStretch();

    m_btnConnect = new QPushButton("Connect", m_panelRemote);
    m_btnConnect->setFixedHeight(24);
    m_btnConnect->setStyleSheet(
        "QPushButton {"
        "  background-color: #3b82f6;"
        "  color: #ffffff;"
        "  font-weight: 600;"
        "  font-size: 7.5pt;"
        "  border: none;"
        "  border-radius: 4px;"
        "  padding: 2px 12px;"
        "}"
        "QPushButton:hover { background-color: #60a5fa; }"
    );
    connect(m_btnConnect, &QPushButton::clicked, this, &TranslatorDock::onConnectToggle);
    connStatusRow->addWidget(m_btnConnect);
    remoteSubLayout->addLayout(connStatusRow);

    m_txtWsUrl = new QLineEdit(m_panelRemote);
    m_txtWsUrl->setFixedHeight(26);
    m_txtWsUrl->setPlaceholderText("ws://127.0.0.1:8000/ws/audio");
    connect(m_txtWsUrl, &QLineEdit::editingFinished, this, &TranslatorDock::onWsUrlEditingFinished);
    remoteSubLayout->addWidget(m_txtWsUrl);

    m_txtWsToken = new QLineEdit(m_panelRemote);
    m_txtWsToken->setFixedHeight(26);
    m_txtWsToken->setEchoMode(QLineEdit::Password);
    m_txtWsToken->setPlaceholderText("Streamer Token / Key...");
    connect(m_txtWsToken, &QLineEdit::editingFinished, this, &TranslatorDock::onWsTokenEditingFinished);

    QAction *actionToggleToken = m_txtWsToken->addAction(VectorIcons::iconEye(QColor("#94a3b8"), 14), QLineEdit::TrailingPosition);
    actionToggleToken->setToolTip("Show / Hide token");
    connect(actionToggleToken, &QAction::triggered, this, [this, actionToggleToken]() {
        if (m_txtWsToken->echoMode() == QLineEdit::Password) {
            m_txtWsToken->setEchoMode(QLineEdit::Normal);
            actionToggleToken->setIcon(VectorIcons::iconEyeOff(QColor("#cbd5e1"), 14));
        } else {
            m_txtWsToken->setEchoMode(QLineEdit::Password);
            actionToggleToken->setIcon(VectorIcons::iconEye(QColor("#94a3b8"), 14));
        }
    });
    remoteSubLayout->addWidget(m_txtWsToken);

    m_chkAutoConnect = new QCheckBox("Auto-connect on OBS launch", m_panelRemote);
    m_chkAutoConnect->setStyleSheet("font-size: 7.5pt; color: #cbd5e1; background: transparent; border: none;");
    connect(m_chkAutoConnect, &QCheckBox::toggled, this, &TranslatorDock::onAutoConnectToggled);
    remoteSubLayout->addWidget(m_chkAutoConnect);

    engineLayout->addWidget(m_panelRemote);

    // Subpanel: Local Whisper
    m_panelLocal = new QFrame(m_grpEngine);
    m_panelLocal->setStyleSheet(
        "QFrame { background-color: rgba(0, 0, 0, 0.28); border: 1px solid rgba(255, 255, 255, 0.05); border-radius: 6px; }"
    );
    QVBoxLayout *localSubLayout = new QVBoxLayout(m_panelLocal);
    localSubLayout->setContentsMargins(8, 8, 8, 8);
    localSubLayout->setSpacing(6);

    QLabel *lblModel = new QLabel("Whisper Model", m_panelLocal);
    lblModel->setStyleSheet("font-size: 7.5pt; font-weight: 500; color: #cbd5e1; background: transparent; border: none;");
    localSubLayout->addWidget(lblModel);

    m_cmbModel = new QComboBox(m_panelLocal);
    m_cmbModel->setFixedHeight(26);
    m_cmbModel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_cmbModel, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorDock::onModelChanged);
    localSubLayout->addWidget(m_cmbModel);

    m_btnDownloadModel = new QPushButton("Download Model", m_panelLocal);
    m_btnDownloadModel->setIcon(VectorIcons::iconDownload(QColor("#ffffff"), 12));
    m_btnDownloadModel->setToolTip("Download model");
    m_btnDownloadModel->setStyleSheet(
        "QPushButton { background-color: #3b82f6; color: #ffffff; font-weight: 600; font-size: 7.5pt; border: none; border-radius: 4px; padding: 3px 10px; }"
        "QPushButton:hover { background-color: #60a5fa; }"
        "QPushButton:disabled { background-color: rgba(255, 255, 255, 0.05); color: #8e9099; }"
    );
    m_btnDownloadModel->setFixedHeight(24);
    connect(m_btnDownloadModel, &QPushButton::clicked, this, &TranslatorDock::onDownloadModelClicked);
    localSubLayout->addWidget(m_btnDownloadModel);

    m_btnDeleteModel = new QPushButton("Delete Model", m_panelLocal);
    m_btnDeleteModel->setIcon(VectorIcons::iconTrash(QColor("#fca5a5"), 12));
    m_btnDeleteModel->setToolTip("Delete model from disk to free up space");
    m_btnDeleteModel->setStyleSheet(
        "QPushButton { background-color: rgba(239, 68, 68, 0.12); border: 1px solid rgba(239, 68, 68, 0.3); border-radius: 4px; color: #fca5a5; font-weight: 500; font-size: 7.5pt; padding: 3px 10px; }"
        "QPushButton:hover { background-color: rgba(239, 68, 68, 0.22); }"
    );
    m_btnDeleteModel->setFixedHeight(24);
    m_btnDeleteModel->setVisible(false);
    connect(m_btnDeleteModel, &QPushButton::clicked, this, &TranslatorDock::onDeleteModelClicked);
    localSubLayout->addWidget(m_btnDeleteModel);

    // Download progress bar & cancel widget
    m_widgetDownloadProgress = new QWidget(m_panelLocal);
    m_widgetDownloadProgress->setStyleSheet("background: transparent; border: none;");
    QVBoxLayout *progressLayout = new QVBoxLayout(m_widgetDownloadProgress);
    progressLayout->setContentsMargins(0, 2, 0, 2);
    progressLayout->setSpacing(3);

    QHBoxLayout *progHeader = new QHBoxLayout();
    m_lblDownloadStatus = new QLabel("Downloading...", m_widgetDownloadProgress);
    m_lblDownloadStatus->setStyleSheet("color: #60a5fa; font-size: 7pt; font-weight: 500;");
    progHeader->addWidget(m_lblDownloadStatus);
    progHeader->addStretch();

    m_btnCancelDownload = new QPushButton("Cancel", m_widgetDownloadProgress);
    m_btnCancelDownload->setStyleSheet(
        "QPushButton { background-color: transparent; border: 1px solid rgba(255, 255, 255, 0.15); border-radius: 3px; color: #e2e2e9; font-size: 7pt; padding: 1px 6px; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.08); }"
    );
    m_btnCancelDownload->setFixedHeight(18);
    connect(m_btnCancelDownload, &QPushButton::clicked, this, &TranslatorDock::onCancelDownloadClicked);
    progHeader->addWidget(m_btnCancelDownload);
    progressLayout->addLayout(progHeader);

    m_progressBar = new QProgressBar(m_widgetDownloadProgress);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedHeight(6);
    m_progressBar->setStyleSheet(
        "QProgressBar { background-color: rgba(255, 255, 255, 0.06); border: none; border-radius: 3px; }"
        "QProgressBar::chunk { background-color: #3b82f6; border-radius: 3px; }"
    );
    progressLayout->addWidget(m_progressBar);

    m_widgetDownloadProgress->setVisible(false);
    localSubLayout->addWidget(m_widgetDownloadProgress);

    m_chkUseCustomModel = new QCheckBox("Custom model (.bin / .gguf)", m_panelLocal);
    m_chkUseCustomModel->setStyleSheet("font-size: 7.5pt; color: #cbd5e1; background: transparent; border: none;");
    connect(m_chkUseCustomModel, &QCheckBox::toggled, this, &TranslatorDock::onUseCustomModelToggled);
    localSubLayout->addWidget(m_chkUseCustomModel);

    m_widgetCustomModel = new QWidget(m_panelLocal);
    m_widgetCustomModel->setStyleSheet("background: transparent; border: none;");
    QHBoxLayout *customModelLayout = new QHBoxLayout(m_widgetCustomModel);
    customModelLayout->setContentsMargins(0, 0, 0, 0);
    customModelLayout->setSpacing(4);

    m_txtCustomModelPath = new QLineEdit(m_widgetCustomModel);
    m_txtCustomModelPath->setFixedHeight(26);
    m_txtCustomModelPath->setPlaceholderText("Model file path...");
    connect(m_txtCustomModelPath, &QLineEdit::editingFinished, this, &TranslatorDock::onCustomModelPathEditingFinished);
    customModelLayout->addWidget(m_txtCustomModelPath);

    m_btnBrowseModel = new QPushButton(m_widgetCustomModel);
    m_btnBrowseModel->setIcon(VectorIcons::iconFolder(QColor("#cbd5e1"), 12));
    m_btnBrowseModel->setToolTip("Browse file");
    m_btnBrowseModel->setStyleSheet(
        "QPushButton { background-color: rgba(255, 255, 255, 0.04); border: 1px solid rgba(255, 255, 255, 0.10); border-radius: 4px; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.08); }"
    );
    m_btnBrowseModel->setFixedSize(26, 26);
    connect(m_btnBrowseModel, &QPushButton::clicked, this, &TranslatorDock::onBrowseCustomModel);
    customModelLayout->addWidget(m_btnBrowseModel);

    localSubLayout->addWidget(m_widgetCustomModel);

    m_chkGpu = new QCheckBox("GPU Acceleration (Vulkan)", m_panelLocal);
    m_chkGpu->setStyleSheet("font-size: 7.5pt; color: #cbd5e1; background: transparent; border: none;");
    connect(m_chkGpu, &QCheckBox::toggled, this, &TranslatorDock::onGpuToggled);
    localSubLayout->addWidget(m_chkGpu);

    engineLayout->addWidget(m_panelLocal);

    layout->addWidget(m_grpEngine);

    // ── 4. Card: OBS ON-SCREEN CAPTIONS ─────────────────────────────────────
    m_grpTarget = new QFrame(container);
    m_grpTarget->setObjectName("cardCaptions");
    m_grpTarget->setStyleSheet("QFrame#cardCaptions { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
    QVBoxLayout *targetLayout = new QVBoxLayout(m_grpTarget);
    targetLayout->setContentsMargins(10, 10, 10, 10);
    targetLayout->setSpacing(6);

    QHBoxLayout *targetHeader = new QHBoxLayout();
    targetHeader->setContentsMargins(0, 0, 0, 2);
    targetHeader->setSpacing(6);

    QLabel *lblTargetIcon = new QLabel(m_grpTarget);
    lblTargetIcon->setFixedSize(16, 16);
    lblTargetIcon->setPixmap(VectorIcons::iconCaptions(QColor("#38bdf8"), 16).pixmap(16, 16));
    lblTargetIcon->setStyleSheet("background: transparent; border: none;");
    targetHeader->addWidget(lblTargetIcon);

    QLabel *lblTargetCardTitle = new QLabel("OBS ON-SCREEN CAPTIONS", m_grpTarget);
    lblTargetCardTitle->setStyleSheet("font-size: 8pt; font-weight: 700; color: #f1f5f9; letter-spacing: 0.5px; background: transparent; border: none;");
    targetHeader->addWidget(lblTargetCardTitle);
    targetHeader->addStretch();

    m_btnRefreshSources = new QPushButton(m_grpTarget);
    m_btnRefreshSources->setIcon(VectorIcons::iconRefresh(QColor("#cbd5e1"), 12));
    m_btnRefreshSources->setToolTip("Refresh vocalis-captions sources list");
    m_btnRefreshSources->setObjectName("btnIconRefresh");
    m_btnRefreshSources->setFixedSize(20, 20);
    m_btnRefreshSources->setStyleSheet(
        "QPushButton { background: transparent; border: none; border-radius: 3px; }"
        "QPushButton:hover { background: rgba(255, 255, 255, 0.10); }"
    );
    connect(m_btnRefreshSources, &QPushButton::clicked, this, &TranslatorDock::refreshSourceList);
    targetHeader->addWidget(m_btnRefreshSources);
    targetLayout->addLayout(targetHeader);

    QLabel *lblTargetField = new QLabel("Subtitle Source (vocalis-captions)", m_grpTarget);
    lblTargetField->setStyleSheet("font-size: 7.5pt; font-weight: 500; color: #cbd5e1; background: transparent; border: none;");
    targetLayout->addWidget(lblTargetField);

    m_cmbTargetSource = new QComboBox(m_grpTarget);
    m_cmbTargetSource->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_cmbTargetSource->setFixedHeight(26);
    connect(m_cmbTargetSource, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TranslatorDock::onTargetSourceChanged);
    targetLayout->addWidget(m_cmbTargetSource);

    m_lblTargetWarning = new QLabel("Select a vocalis-captions source to display subtitles on stream canvas.", m_grpTarget);
    m_lblTargetWarning->setStyleSheet("color: #fbbf24; font-size: 7pt; font-weight: 500; padding: 2px 0; background: transparent; border: none;");
    m_lblTargetWarning->setWordWrap(true);
    m_lblTargetWarning->setVisible(false);
    targetLayout->addWidget(m_lblTargetWarning);

    // Auto-clear inline row
    QHBoxLayout *autoClearRow = new QHBoxLayout();
    autoClearRow->setContentsMargins(0, 4, 0, 0);
    autoClearRow->setSpacing(6);

    m_chkAutoClear = new QCheckBox("Auto-clear after silence", m_grpTarget);
    m_chkAutoClear->setStyleSheet("font-size: 7.5pt; color: #cbd5e1; background: transparent; border: none;");
    connect(m_chkAutoClear, &QCheckBox::toggled, this, &TranslatorDock::onAutoClearToggled);
    autoClearRow->addWidget(m_chkAutoClear);
    autoClearRow->addStretch();

    m_widgetAutoClearTime = new QWidget(m_grpTarget);
    m_widgetAutoClearTime->setStyleSheet("background: transparent; border: none;");
    QHBoxLayout *autoClearTimeLayout = new QHBoxLayout(m_widgetAutoClearTime);
    autoClearTimeLayout->setContentsMargins(0, 0, 0, 0);
    autoClearTimeLayout->setSpacing(0);

    m_spnAutoClearSeconds = new QSpinBox(m_widgetAutoClearTime);
    m_spnAutoClearSeconds->setRange(1, 60);
    m_spnAutoClearSeconds->setValue(5);
    m_spnAutoClearSeconds->setSuffix(" s");
    m_spnAutoClearSeconds->setFixedWidth(54);
    m_spnAutoClearSeconds->setFixedHeight(22);
    m_spnAutoClearSeconds->setToolTip("Seconds subtitles stay visible after speech ends");
    connect(m_spnAutoClearSeconds, QOverload<int>::of(&QSpinBox::valueChanged), this, &TranslatorDock::onAutoClearSecondsChanged);
    autoClearTimeLayout->addWidget(m_spnAutoClearSeconds);
    autoClearRow->addWidget(m_widgetAutoClearTime);
    targetLayout->addLayout(autoClearRow);

    m_lblAutoClearHelp = new QLabel("Subtitles remain always visible until new speech is detected.", m_grpTarget);
    m_lblAutoClearHelp->setStyleSheet("color: #64748b; font-size: 7pt; font-style: italic; background: transparent; border: none;");
    m_lblAutoClearHelp->setVisible(false);
    targetLayout->addWidget(m_lblAutoClearHelp);

    layout->addWidget(m_grpTarget);

    // ── 5. Card: TWITCH EXTENSION OVERLAY ───────────────────────────────────
    m_grpTwitch = new QFrame(container);
    m_grpTwitch->setObjectName("cardTwitch");
    m_grpTwitch->setStyleSheet("QFrame#cardTwitch { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
    QVBoxLayout *twitchLayout = new QVBoxLayout(m_grpTwitch);
    twitchLayout->setContentsMargins(10, 10, 10, 10);
    twitchLayout->setSpacing(6);

    QHBoxLayout *twitchHeader = new QHBoxLayout();
    twitchHeader->setContentsMargins(0, 0, 0, 2);
    twitchHeader->setSpacing(6);

    QLabel *lblTwitchIcon = new QLabel(m_grpTwitch);
    lblTwitchIcon->setFixedSize(16, 16);
    lblTwitchIcon->setPixmap(VectorIcons::iconTwitch(QColor("#c084fc"), 16).pixmap(16, 16));
    lblTwitchIcon->setStyleSheet("background: transparent; border: none;");
    twitchHeader->addWidget(lblTwitchIcon);

    QLabel *lblTwitchCardTitle = new QLabel("TWITCH EXTENSION OVERLAY", m_grpTwitch);
    lblTwitchCardTitle->setStyleSheet("font-size: 8pt; font-weight: 700; color: #f1f5f9; letter-spacing: 0.5px; background: transparent; border: none;");
    twitchHeader->addWidget(lblTwitchCardTitle);
    twitchHeader->addStretch();

    m_lblTwitchStatus = new QLabel("OFF", m_grpTwitch);
    m_lblTwitchStatus->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #94a3b8; background-color: rgba(255, 255, 255, 0.05); border-radius: 3px; padding: 1px 6px;");
    twitchHeader->addWidget(m_lblTwitchStatus);
    twitchLayout->addLayout(twitchHeader);

    // Notice shown when in Local or Custom Server mode
    m_widgetTwitchLocalNotice = new QWidget(m_grpTwitch);
    m_widgetTwitchLocalNotice->setStyleSheet(
        "QWidget { background-color: rgba(245, 158, 11, 0.08); border: 1px solid rgba(245, 158, 11, 0.25); border-radius: 6px; padding: 4px; }"
    );
    QVBoxLayout *noticeLayout = new QVBoxLayout(m_widgetTwitchLocalNotice);
    noticeLayout->setContentsMargins(6, 6, 6, 6);
    noticeLayout->setSpacing(4);

    QLabel *lblNoticeTitle = new QLabel("Requires Vocalis Cloud", m_widgetTwitchLocalNotice);
    lblNoticeTitle->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #fbbf24; background: transparent; border: none;");
    noticeLayout->addWidget(lblNoticeTitle);

    QLabel *lblNoticeDesc = new QLabel(
        "Twitch Extension broadcasting is exclusive to Vocalis Cloud.\n"
        "To show subtitles on stream with Local Whisper or Custom Server, select a source in OBS ON-SCREEN CAPTIONS above.",
        m_widgetTwitchLocalNotice
    );
    lblNoticeDesc->setWordWrap(true);
    lblNoticeDesc->setStyleSheet("font-size: 7pt; color: #cbd5e1; line-height: 1.3; background: transparent; border: none;");
    noticeLayout->addWidget(lblNoticeDesc);
    m_widgetTwitchLocalNotice->setVisible(false);
    twitchLayout->addWidget(m_widgetTwitchLocalNotice);

    // Notice shown when in Vocalis Cloud mode but Twitch is not linked
    m_widgetTwitchNotLinked = new QWidget(m_grpTwitch);
    m_widgetTwitchNotLinked->setStyleSheet(
        "QWidget { background-color: rgba(124, 58, 237, 0.08); border: 1px solid rgba(124, 58, 237, 0.25); border-radius: 6px; padding: 6px; }"
    );
    QVBoxLayout *notLinkedLayout = new QVBoxLayout(m_widgetTwitchNotLinked);
    notLinkedLayout->setContentsMargins(6, 6, 6, 6);
    notLinkedLayout->setSpacing(6);

    QLabel *lblNotLinkedTitle = new QLabel("Twitch Account Not Linked", m_widgetTwitchNotLinked);
    lblNotLinkedTitle->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #c084fc; background: transparent; border: none;");
    notLinkedLayout->addWidget(lblNotLinkedTitle);

    QLabel *lblNotLinkedDesc = new QLabel(
        "Link your Twitch account in the Vocalis Dashboard to broadcast real-time subtitles directly to your Twitch extension overlay.",
        m_widgetTwitchNotLinked
    );
    lblNotLinkedDesc->setWordWrap(true);
    lblNotLinkedDesc->setStyleSheet("font-size: 7pt; color: #cbd5e1; line-height: 1.3; background: transparent; border: none;");
    notLinkedLayout->addWidget(lblNotLinkedDesc);

    QHBoxLayout *buttonsRow = new QHBoxLayout();
    buttonsRow->setContentsMargins(0, 0, 0, 0);
    buttonsRow->setSpacing(6);

    m_btnLinkTwitch = new QPushButton("Link Twitch in Dashboard ↗", m_widgetTwitchNotLinked);
    m_btnLinkTwitch->setFixedHeight(24);
    m_btnLinkTwitch->setStyleSheet(
        "QPushButton { background-color: #7c3aed; color: #ffffff; font-weight: 600; font-size: 7.5pt; border: none; border-radius: 4px; padding: 2px 10px; }"
        "QPushButton:hover { background-color: #6d28d9; }"
    );
    connect(m_btnLinkTwitch, &QPushButton::clicked, this, &TranslatorDock::onOpenAccountsClicked);
    buttonsRow->addWidget(m_btnLinkTwitch, 1);

    m_btnRefreshTwitch = new QPushButton("Check Status ↻", m_widgetTwitchNotLinked);
    m_btnRefreshTwitch->setFixedHeight(24);
    m_btnRefreshTwitch->setStyleSheet(
        "QPushButton { background-color: rgba(255, 255, 255, 0.08); color: #cbd5e1; font-weight: 600; font-size: 7.5pt; border: 1px solid rgba(255, 255, 255, 0.15); border-radius: 4px; padding: 2px 8px; }"
        "QPushButton:hover { background-color: rgba(255, 255, 255, 0.15); color: #ffffff; }"
    );
    connect(m_btnRefreshTwitch, &QPushButton::clicked, this, &TranslatorDock::onRefreshProfileClicked);
    buttonsRow->addWidget(m_btnRefreshTwitch);

    notLinkedLayout->addLayout(buttonsRow);

    m_widgetTwitchNotLinked->setVisible(false);
    twitchLayout->addWidget(m_widgetTwitchNotLinked);

    // Active controls shown when in Vocalis Cloud mode and Twitch is connected
    m_widgetTwitchContent = new QWidget(m_grpTwitch);
    m_widgetTwitchContent->setStyleSheet("background: transparent; border: none;");
    QVBoxLayout *twitchContentLayout = new QVBoxLayout(m_widgetTwitchContent);
    twitchContentLayout->setContentsMargins(0, 0, 0, 0);
    twitchContentLayout->setSpacing(6);

    m_chkTwitchBroadcast = new QCheckBox("Broadcast to viewers", m_widgetTwitchContent);
    m_chkTwitchBroadcast->setStyleSheet("font-size: 7.5pt; font-weight: 500; color: #cbd5e1;");
    connect(m_chkTwitchBroadcast, &QCheckBox::toggled, this, &TranslatorDock::onTwitchBroadcastToggled);
    twitchContentLayout->addWidget(m_chkTwitchBroadcast);

    m_chkAllowOffline = new QCheckBox("Allow offline broadcast (Testing)", m_widgetTwitchContent);
    m_chkAllowOffline->setToolTip("Allows sending subtitles to the Twitch extension even if the stream is offline.");
    m_chkAllowOffline->setStyleSheet("font-size: 7.5pt; color: #94a3b8;");
    connect(m_chkAllowOffline, &QCheckBox::toggled, this, &TranslatorDock::onAllowOfflineToggled);
    twitchContentLayout->addWidget(m_chkAllowOffline);

    // User channel & balance container
    QWidget *widgetChannelCard = new QWidget(m_widgetTwitchContent);
    widgetChannelCard->setStyleSheet(
        "QWidget { background-color: rgba(0, 0, 0, 0.28); border: 1px solid rgba(255, 255, 255, 0.05); border-radius: 6px; }"
    );
    QHBoxLayout *channelRow = new QHBoxLayout(widgetChannelCard);
    channelRow->setContentsMargins(6, 4, 6, 4);
    channelRow->setSpacing(6);

    m_lblTwitchAvatar = new QLabel(widgetChannelCard);
    m_lblTwitchAvatar->setFixedSize(20, 20);
    m_lblTwitchAvatar->setAlignment(Qt::AlignCenter);
    m_lblTwitchAvatar->setPixmap(VocalisSessionManager::getCircularAvatar(20));
    m_lblTwitchAvatar->setStyleSheet("background: transparent; border: none;");
    channelRow->addWidget(m_lblTwitchAvatar);

    m_lblTwitchChannel = new QLabel("Channel: Not linked", widgetChannelCard);
    m_lblTwitchChannel->setStyleSheet("font-size: 7.5pt; color: #cbd5e1; background: transparent; border: none;");
    channelRow->addWidget(m_lblTwitchChannel, 1);

    m_lblTwitchBalance = new QLabel("$0.00 USD", widgetChannelCard);
    m_lblTwitchBalance->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #94a3b8; background: transparent; border: none;");
    channelRow->addWidget(m_lblTwitchBalance);

    twitchContentLayout->addWidget(widgetChannelCard);

    twitchLayout->addWidget(m_widgetTwitchContent);
    layout->addWidget(m_grpTwitch);

    layout->addStretch();

    // ── 6. Bottom: Advanced Settings Button ─────────────────────────────────
    m_btnSettings = new QPushButton("Advanced Settings...", container);
    m_btnSettings->setIcon(VectorIcons::iconGear(QColor("#94a3b8"), 14));
    m_btnSettings->setStyleSheet(
        "QPushButton {"
        "  background-color: rgba(255, 255, 255, 0.03);"
        "  border: 1px solid rgba(255, 255, 255, 0.08);"
        "  border-radius: 6px;"
        "  color: #94a3b8;"
        "  font-weight: 500;"
        "  font-size: 7.5pt;"
        "  padding: 4px 10px;"
        "}"
        "QPushButton:hover {"
        "  background-color: rgba(255, 255, 255, 0.06);"
        "  border-color: rgba(255, 255, 255, 0.16);"
        "  color: #e2e2e9;"
        "}"
    );
    m_btnSettings->setFixedHeight(28);
    connect(m_btnSettings, &QPushButton::clicked, this, &TranslatorDock::onOpenSettings);
    layout->addWidget(m_btnSettings);

    scrollArea->setWidget(container);
    rootLayout->addWidget(scrollArea);
}

void TranslatorDock::refreshFilterList()
{
    m_isUpdatingUi = true;
    auto filters = get_active_filter_list();

    void *previousSelection = m_selectedFilterPtr;
    QString lastSavedFilter = DockStateManager::getSelectedFilterName();
    m_cmbActiveFilter->clear();

    int selectedIndex = -1;
    int savedMatchIndex = -1;

    for (int i = 0; i < (int)filters.size(); ++i) {
        QString displayName = QString::fromUtf8(filters[i].display_name.c_str());
        m_cmbActiveFilter->addItem(displayName,
                                   QVariant::fromValue(reinterpret_cast<quintptr>(filters[i].filter_ptr)));
        if (filters[i].filter_ptr == previousSelection) {
            selectedIndex = i;
        }
        if (!lastSavedFilter.isEmpty() && displayName == lastSavedFilter) {
            savedMatchIndex = i;
        }
    }

    if (filters.empty()) {
        m_selectedFilterPtr = nullptr;
        m_grpFilterSelector->setVisible(false);
        if (m_grpEngine) m_grpEngine->setVisible(false);
        if (m_grpTarget) m_grpTarget->setVisible(false);
        if (m_grpTwitch) m_grpTwitch->setVisible(false);
    } else {
        m_grpFilterSelector->setVisible(true);
        if (m_grpEngine) m_grpEngine->setVisible(true);
        if (m_grpTarget) m_grpTarget->setVisible(true);
        if (m_grpTwitch) m_grpTwitch->setVisible(true);
        if (selectedIndex >= 0) {
            m_cmbActiveFilter->setCurrentIndex(selectedIndex);
            m_selectedFilterPtr = previousSelection;
        } else if (savedMatchIndex >= 0) {
            m_cmbActiveFilter->setCurrentIndex(savedMatchIndex);
            m_selectedFilterPtr = filters[savedMatchIndex].filter_ptr;
        } else {
            m_cmbActiveFilter->setCurrentIndex(0);
            m_selectedFilterPtr = filters[0].filter_ptr;
        }
    }

    m_isUpdatingUi = false;
}

void TranslatorDock::onActiveFilterChanged(int index)
{
    if (m_isUpdatingUi) return;
    if (index >= 0) {
        quintptr ptrVal = m_cmbActiveFilter->itemData(index).value<quintptr>();
        m_selectedFilterPtr = reinterpret_cast<void*>(ptrVal);
        QString filterName = m_cmbActiveFilter->itemText(index);
        DockStateManager::setSelectedFilterName(filterName);

        loadSettingsFromFilter();
        refreshStatus();
    }
}

void TranslatorDock::refreshSourceList()
{
    m_isUpdatingUi = true;

    // Determine target to select from filter settings first
    QString targetToSelect;
    obs_source_t *filterSource = get_active_filter_source(m_selectedFilterPtr);
    if (filterSource) {
        obs_data_t *settings = obs_source_get_settings(filterSource);
        if (settings) {
            const char *saved_target = obs_data_get_string(settings, "target_source_name");
            if (saved_target && saved_target[0] != '\0') {
                targetToSelect = QString::fromUtf8(saved_target);
            }
            obs_data_release(settings);
        }
    }

    if (targetToSelect.isEmpty()) {
        targetToSelect = m_cmbTargetSource->currentData().toString();
    }

    m_cmbTargetSource->clear();
    m_cmbTargetSource->addItem("(Disabled / None selected)", "");

    obs_enum_sources(
        [](void *param, obs_source_t *source) {
            QComboBox *combo = static_cast<QComboBox *>(param);
            const char *id = obs_source_get_unversioned_id(source);
            if (id && strcmp(id, "fuente_subtitulos_ia") == 0) {
                const char *name = obs_source_get_name(source);
                if (name) {
                    combo->addItem(QString::fromUtf8(name), QString::fromUtf8(name));
                }
            }
            return true;
        },
        m_cmbTargetSource);

    // Restore selection or load from filter
    int idx = -1;
    if (!targetToSelect.isEmpty()) {
        idx = m_cmbTargetSource->findData(targetToSelect);
    }

    if (idx >= 0) {
        m_cmbTargetSource->setCurrentIndex(idx);
    } else {
        m_cmbTargetSource->setCurrentIndex(0);
    }

    updateTargetSourceStyle();
    m_isUpdatingUi = false;
}

void TranslatorDock::updateTargetSourceStyle()
{
    bool hasTarget = !m_cmbTargetSource->currentData().toString().isEmpty();
    if (!hasTarget) {
        m_cmbTargetSource->setStyleSheet(
            "QComboBox {"
            "  border: 1.5px solid #f59e0b;"
            "  background-color: rgba(245, 158, 11, 0.08);"
            "  color: #fbbf24;"
            "  border-radius: 6px;"
            "  padding: 4px 8px;"
            "}"
        );
        if (m_lblTargetWarning) {
            m_lblTargetWarning->setVisible(true);
        }
    } else {
        m_cmbTargetSource->setStyleSheet("");
        if (m_lblTargetWarning) m_lblTargetWarning->setVisible(false);
    }
}

void TranslatorDock::loadSettingsFromFilter()
{
    obs_source_t *source = get_active_filter_source(m_selectedFilterPtr);
    if (!source) return;

    obs_data_t *settings = obs_source_get_settings(source);
    if (!settings) return;

    m_isUpdatingUi = true;

    // Mode (Vocalis Cloud = 0, Local Whisper = 1, Custom Server = 2)
    const char *engine_mode_str = obs_data_get_string(settings, "engine_mode");
    QString engine_mode = engine_mode_str ? QString::fromUtf8(engine_mode_str) : "";
    bool use_remote = obs_data_get_bool(settings, "use_remote_transcription");
    int mode_idx = 0;
    if (engine_mode == "local" || (!use_remote && engine_mode.isEmpty())) {
        mode_idx = 1;
    } else if (engine_mode == "custom") {
        mode_idx = 2;
    } else {
        mode_idx = 0; // default Vocalis Cloud
    }
    m_cmbEngineMode->setCurrentIndex(mode_idx);
    m_panelVocalisCloud->setVisible(mode_idx == 0);
    m_panelLocal->setVisible(mode_idx == 1);
    m_panelRemote->setVisible(mode_idx == 2);

    // Target Source: ensure sources list is populated and select saved target
    const char *target = obs_data_get_string(settings, "target_source_name");
    QString targetName = target ? QString::fromUtf8(target) : "";
    int target_idx = targetName.isEmpty() ? 0 : m_cmbTargetSource->findData(targetName);
    if (target_idx < 0) {
        m_isUpdatingUi = false;
        refreshSourceList();
        m_isUpdatingUi = true;
    } else {
        m_cmbTargetSource->setCurrentIndex(target_idx);
        updateTargetSourceStyle();
    }

    // Languages
    const char *lang_in = obs_data_get_string(settings, "lang_in");
    int in_idx = m_cmbLangIn->findData(lang_in ? lang_in : "auto");
    if (in_idx >= 0) m_cmbLangIn->setCurrentIndex(in_idx);

    const char *lang_out = obs_data_get_string(settings, "lang_out");
    int out_idx = m_cmbLangOut->findData(lang_out ? lang_out : "original");
    if (out_idx >= 0) m_cmbLangOut->setCurrentIndex(out_idx);

    // Auto-connect
    bool auto_connect = obs_data_get_bool(settings, "auto_connect");
    if (m_chkVocalisAutoConnect) {
        m_chkVocalisAutoConnect->setChecked(auto_connect);
    }
    if (m_chkAutoConnect) {
        m_chkAutoConnect->setChecked(auto_connect);
    }

    // Custom Server fields
    if (!m_txtWsUrl->hasFocus()) {
        m_txtWsUrl->setText(obs_data_get_string(settings, "ws_url"));
    }
    if (m_txtWsToken && !m_txtWsToken->hasFocus()) {
        m_txtWsToken->setText(obs_data_get_string(settings, "ws_token"));
    }

    // Local Whisper fields
    const char *model = obs_data_get_string(settings, "model_settings");
    int model_idx = m_cmbModel->findData(model ? model : "ggml-tiny.bin");
    if (model_idx >= 0) m_cmbModel->setCurrentIndex(model_idx);

    bool use_custom = obs_data_get_bool(settings, "use_custom_model");
    m_chkUseCustomModel->setChecked(use_custom);
    m_widgetCustomModel->setVisible(use_custom);
    m_cmbModel->setEnabled(!use_custom);

    if (!m_txtCustomModelPath->hasFocus()) {
        m_txtCustomModelPath->setText(obs_data_get_string(settings, "custom_model_path"));
    }

    m_chkGpu->setChecked(obs_data_get_bool(settings, "processing_mode"));

    // Auto-clear
    int autoClearSecs = (int)obs_data_get_int(settings, "auto_clear_seconds");
    if (m_chkAutoClear && m_spnAutoClearSeconds) {
        if (autoClearSecs <= 0) {
            m_chkAutoClear->setChecked(false);
            if (m_widgetAutoClearTime) m_widgetAutoClearTime->setVisible(false);
            m_spnAutoClearSeconds->setValue(5);
            if (m_lblAutoClearHelp) {
                m_lblAutoClearHelp->setText("Subtitles remain always visible on screen (never hidden automatically).");
            }
        } else {
            m_chkAutoClear->setChecked(true);
            if (m_widgetAutoClearTime) m_widgetAutoClearTime->setVisible(true);
            m_spnAutoClearSeconds->setValue(autoClearSecs);
            if (m_lblAutoClearHelp) {
                m_lblAutoClearHelp->setText(QString("Subtitles will hide after %1 seconds of silence.").arg(autoClearSecs));
            }
        }
    }

    // Vocalis Session & Twitch Extension settings
    VocalisSession session;
    bool hasVocalis = VocalisSessionManager::load(session);

    if (hasVocalis && !session.streamerKey.isEmpty()) {
        const char *curTok = obs_data_get_string(settings, "ws_token");
        if (!curTok || strlen(curTok) == 0) {
            if (m_txtWsToken && !m_txtWsToken->hasFocus()) {
                m_txtWsToken->clear();
                m_txtWsToken->setPlaceholderText("Linked with Vocalis Cloud");
            }
        }
    } else {
        if (m_txtWsToken && !m_txtWsToken->hasFocus()) {
            m_txtWsToken->setPlaceholderText("Streamer Token / Key...");
        }
    }

    bool twitch_enabled = obs_data_get_bool(settings, "twitch_enabled");
    if (m_chkTwitchBroadcast) {
        m_chkTwitchBroadcast->setChecked(twitch_enabled);
    }
    bool allow_offline = obs_data_get_bool(settings, "allow_offline_subtitles");
    if (m_chkAllowOffline) {
        m_chkAllowOffline->setChecked(allow_offline);
        m_chkAllowOffline->setEnabled(twitch_enabled);
    }

    if (m_grpTwitch) {
        if (mode_idx != 0) {
            // Local or Custom Server mode: Extension overlay not available
            m_widgetTwitchContent->setVisible(false);
            m_widgetTwitchNotLinked->setVisible(false);
            m_widgetTwitchLocalNotice->setVisible(true);
        } else if (!hasVocalis || !session.twitchConnected || session.twitchChannelId.isEmpty()) {
            // Vocalis mode, but Twitch not linked to account
            m_widgetTwitchContent->setVisible(false);
            m_widgetTwitchNotLinked->setVisible(true);
            m_widgetTwitchLocalNotice->setVisible(false);
        } else {
            // Vocalis mode and Twitch is connected
            m_widgetTwitchContent->setVisible(true);
            m_widgetTwitchNotLinked->setVisible(false);
            m_widgetTwitchLocalNotice->setVisible(false);

            QString displayStr;
            if (!session.twitchUsername.isEmpty()) {
                displayStr = QString("Channel: @%1").arg(session.twitchUsername);
            } else {
                displayStr = QString("ID: %1").arg(session.twitchChannelId);
            }
            m_lblTwitchChannel->setText(displayStr);

            if (m_lblTwitchAvatar) {
                m_lblTwitchAvatar->setPixmap(VocalisSessionManager::getCircularAvatar(20));
            }

            if (m_lblTwitchBalance) {
                m_lblTwitchBalance->setVisible(true);
                if (session.creditBalance <= 0.0) {
                    m_lblTwitchBalance->setText("Balance: $0.00 USD (Refill on web)");
                    m_lblTwitchBalance->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #94a3b8; padding: 2px 2px;");
                } else {
                    m_lblTwitchBalance->setText(QString("Balance: $%1 USD").arg(QString::number(session.creditBalance, 'f', 2)));
                    m_lblTwitchBalance->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #4ade80; padding: 2px 2px;");
                }
            }

            const char *langs = obs_data_get_string(settings, "twitch_target_langs");
            QString langsStr = (langs && strlen(langs) > 0) ? QString::fromUtf8(langs).toUpper() : (!session.twitchTargetLangs.isEmpty() ? session.twitchTargetLangs.toUpper() : "EN, FR, PT, JA");
            m_lblTwitchChannel->setToolTip("Simultaneous broadcast languages: " + langsStr);
        }
    }

    m_isUpdatingUi = false;
    obs_data_release(settings);
}

void TranslatorDock::saveSettingString(const char *key, const QString &val)
{
    if (m_isUpdatingUi) return;
    obs_source_t *source = get_active_filter_source(m_selectedFilterPtr);
    if (!source) return;

    obs_data_t *settings = obs_source_get_settings(source);
    if (!settings) return;

    obs_data_set_string(settings, key, val.toUtf8().constData());
    obs_source_update(source, settings);
    obs_data_release(settings);
}

void TranslatorDock::saveSettingBool(const char *key, bool val)
{
    if (m_isUpdatingUi) return;
    obs_source_t *source = get_active_filter_source(m_selectedFilterPtr);
    if (!source) return;

    obs_data_t *settings = obs_source_get_settings(source);
    if (!settings) return;

    obs_data_set_bool(settings, key, val);
    obs_source_update(source, settings);
    obs_data_release(settings);
}

void TranslatorDock::saveSettingInt(const char *key, int val)
{
    if (m_isUpdatingUi) return;
    obs_source_t *source = get_active_filter_source(m_selectedFilterPtr);
    if (!source) return;

    obs_data_t *settings = obs_source_get_settings(source);
    if (!settings) return;

    obs_data_set_int(settings, key, val);
    obs_source_update(source, settings);
    obs_data_release(settings);
}

void TranslatorDock::onTargetSourceChanged(int index)
{
    if (index >= 0) {
        saveSettingString("target_source_name", m_cmbTargetSource->itemData(index).toString());
    }
    updateTargetSourceStyle();
}

void TranslatorDock::onAutoClearToggled(bool checked)
{
    if (m_widgetAutoClearTime) {
        m_widgetAutoClearTime->setVisible(checked);
    }
    if (!checked) {
        if (m_lblAutoClearHelp) {
            m_lblAutoClearHelp->setText("Subtitles remain always visible on screen (never hidden automatically).");
        }
        saveSettingInt("auto_clear_seconds", 0);
    } else {
        int val = m_spnAutoClearSeconds ? m_spnAutoClearSeconds->value() : 5;
        if (val <= 0) {
            val = 5;
            if (m_spnAutoClearSeconds) m_spnAutoClearSeconds->setValue(5);
        }
        if (m_lblAutoClearHelp) {
            m_lblAutoClearHelp->setText(QString("Subtitles will hide after %1 seconds of silence.").arg(val));
        }
        saveSettingInt("auto_clear_seconds", val);
    }
}

void TranslatorDock::onAutoClearSecondsChanged(int val)
{
    if (m_chkAutoClear && m_chkAutoClear->isChecked()) {
        if (m_lblAutoClearHelp) {
            m_lblAutoClearHelp->setText(QString("Subtitles will hide after %1 seconds of silence.").arg(val));
        }
        saveSettingInt("auto_clear_seconds", val);
    }
}

void TranslatorDock::onEngineModeChanged(int index)
{
    if (m_isUpdatingUi) return;

    QString modeStr = "vocalis";
    bool is_remote = true;
    if (index == 1) {
        modeStr = "local";
        is_remote = false;
    } else if (index == 2) {
        modeStr = "custom";
        is_remote = true;
    }

    saveSettingString("engine_mode", modeStr);
    saveSettingBool("use_remote_transcription", is_remote);

    m_panelVocalisCloud->setVisible(index == 0);
    m_panelLocal->setVisible(index == 1);
    m_panelRemote->setVisible(index == 2);

    VocalisSession session;
    bool hasVocalis = VocalisSessionManager::load(session);

    if (m_grpTwitch) {
        if (index != 0) {
            m_widgetTwitchContent->setVisible(false);
            m_widgetTwitchNotLinked->setVisible(false);
            m_widgetTwitchLocalNotice->setVisible(true);
        } else if (!hasVocalis || !session.twitchConnected || session.twitchChannelId.isEmpty()) {
            m_widgetTwitchContent->setVisible(false);
            m_widgetTwitchNotLinked->setVisible(true);
            m_widgetTwitchLocalNotice->setVisible(false);
        } else {
            m_widgetTwitchContent->setVisible(true);
            m_widgetTwitchNotLinked->setVisible(false);
            m_widgetTwitchLocalNotice->setVisible(false);
        }
    }

    if (hasVocalis) {
        session.operatingMode = modeStr;
        VocalisSessionManager::save(session);
    }

    refreshStatus();
}

void TranslatorDock::onLanguageChanged()
{
    saveSettingString("lang_in", m_cmbLangIn->currentData().toString());
    saveSettingString("lang_out", m_cmbLangOut->currentData().toString());
}

void TranslatorDock::updateModelComboList()
{
    QString currentSelected = m_cmbModel->currentData().toString();
    if (currentSelected.isEmpty()) currentSelected = "ggml-tiny.bin";

    bool oldBlock = m_cmbModel->blockSignals(true);
    m_cmbModel->clear();

    const auto &models = WhisperModelManager::instance().getModels();
    for (const auto &m : models) {
        QIcon icon = m.isDownloaded ? VectorIcons::iconCheck(QColor(M3Theme::ColorSuccess), 14)
                                    : VectorIcons::iconDownload(QColor(M3Theme::ColorPrimary), 14);
        QString statusText = m.isDownloaded ? QString("%1 (%2) [Ready]").arg(m.name, m.sizeStr)
                                            : QString("%1 (%2)").arg(m.name, m.sizeStr);
        m_cmbModel->addItem(icon, statusText, m.fileName);
    }

    int idx = m_cmbModel->findData(currentSelected);
    if (idx >= 0) m_cmbModel->setCurrentIndex(idx);
    else if (m_cmbModel->count() > 0) m_cmbModel->setCurrentIndex(0);

    m_cmbModel->blockSignals(oldBlock);
    updateModelActionButtons();
}

void TranslatorDock::updateModelActionButtons()
{
    QString selectedFile = m_cmbModel->currentData().toString();
    bool isDownloaded = WhisperModelManager::instance().isModelDownloaded(selectedFile);
    WhisperModelInfo info = WhisperModelManager::instance().getModelInfo(selectedFile);

    if (info.isDownloading) {
        m_btnDownloadModel->setVisible(true);
        m_btnDownloadModel->setEnabled(false);
        m_btnDownloadModel->setText("Downloading...");
        m_btnDeleteModel->setVisible(false);
    } else {
        if (isDownloaded) {
            m_btnDownloadModel->setVisible(false);
            m_btnDeleteModel->setVisible(true);
            m_btnDeleteModel->setEnabled(true);
            m_btnDeleteModel->setText("Delete Model");
            m_btnDeleteModel->setToolTip("Delete this model from disk to free up space");
        } else {
            m_btnDownloadModel->setVisible(true);
            m_btnDownloadModel->setEnabled(true);
            m_btnDownloadModel->setText("Download Model");
            m_btnDownloadModel->setToolTip("Download model to your device");
            m_btnDeleteModel->setVisible(false);
        }
    }
}

void TranslatorDock::onModelChanged(int index)
{
    if (index >= 0 && !m_isUpdatingUi) {
        QString model = m_cmbModel->itemData(index).toString();
        saveSettingString("model_settings", model);
        updateModelActionButtons();
    }
}

void TranslatorDock::onDownloadModelClicked()
{
    QString selectedFile = m_cmbModel->currentData().toString();
    if (selectedFile.isEmpty()) return;

    m_widgetDownloadProgress->setVisible(true);
    m_progressBar->setValue(0);
    m_lblDownloadStatus->setText(QString("Starting download: %1...").arg(selectedFile));
    WhisperModelManager::instance().startDownload(selectedFile);
    updateModelActionButtons();
}

void TranslatorDock::onDeleteModelClicked()
{
    QString selectedFile = m_cmbModel->currentData().toString();
    if (selectedFile.isEmpty()) return;

    WhisperModelInfo info = WhisperModelManager::instance().getModelInfo(selectedFile);
    QString sizeInfo = info.sizeStr.isEmpty() ? "" : QString(" (%1)").arg(info.sizeStr);

    auto reply = QMessageBox::question(
        this,
        "Confirm Model Deletion",
        QString("Do you want to delete model '%1'%2 from disk to free up space?\n\nYou can download it again at any time.").arg(selectedFile, sizeInfo),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No
    );

    if (reply == QMessageBox::Yes) {
        bool deleted = WhisperModelManager::instance().deleteModel(selectedFile);
        WhisperModelManager::instance().refreshModelStatuses();
        updateModelComboList();

        if (!deleted && WhisperModelManager::instance().isModelDownloaded(selectedFile)) {
            QMessageBox::warning(
                this,
                "Could Not Delete",
                QString("Could not delete '%1'. It might be a write-protected base model or currently in use.").arg(selectedFile)
            );
        }
    }
}

void TranslatorDock::onCancelDownloadClicked()
{
    QString selectedFile = m_cmbModel->currentData().toString();
    WhisperModelManager::instance().cancelDownload(selectedFile);
    m_widgetDownloadProgress->setVisible(false);
    updateModelActionButtons();
}

void TranslatorDock::onModelDownloadProgress(const QString &fileName, qint64 received, qint64 total, int percent)
{
    QString currentSelected = m_cmbModel->currentData().toString();
    if (fileName == currentSelected || m_widgetDownloadProgress->isVisible()) {
        m_widgetDownloadProgress->setVisible(true);
        m_progressBar->setValue(percent);

        double recMb = received / (1024.0 * 1024.0);
        double totMb = total / (1024.0 * 1024.0);
        m_lblDownloadStatus->setText(QString("Downloading %1: %2 MB / %3 MB (%4%)")
                                     .arg(fileName)
                                     .arg(recMb, 0, 'f', 1)
                                     .arg(totMb, 0, 'f', 1)
                                     .arg(percent));
    }
}

void TranslatorDock::onModelDownloadFinished(const QString &fileName, bool success, const QString &errorMsg)
{
    m_widgetDownloadProgress->setVisible(false);
    updateModelComboList();

    if (success) {
        saveSettingString("model_settings", fileName);
    } else if (!errorMsg.isEmpty() && errorMsg != "Download canceled" && errorMsg != "Descarga cancelada") {
        QMessageBox::warning(this, "Download Error", QString("Could not download %1:\n%2").arg(fileName, errorMsg));
    }
}

void TranslatorDock::onUseCustomModelToggled(bool checked)
{
    m_widgetCustomModel->setVisible(checked);
    m_cmbModel->setEnabled(!checked);
    saveSettingBool("use_custom_model", checked);
}

void TranslatorDock::onCustomModelPathEditingFinished()
{
    saveSettingString("custom_model_path", m_txtCustomModelPath->text().trimmed());
}

void TranslatorDock::onBrowseCustomModel()
{
    QString filePath = QFileDialog::getOpenFileName(
        this,
        "Select Whisper Model",
        m_txtCustomModelPath->text(),
        "GGML Models (*.bin *.gguf);;All Files (*.*)");

    if (!filePath.isEmpty()) {
        m_txtCustomModelPath->setText(filePath);
        saveSettingString("custom_model_path", filePath);
    }
}

void TranslatorDock::onGpuToggled(bool checked)
{
    saveSettingBool("processing_mode", checked);
}

void TranslatorDock::onWsUrlEditingFinished()
{
    saveSettingString("ws_url", m_txtWsUrl->text().trimmed());
}

void TranslatorDock::onWsTokenEditingFinished()
{
    if (m_txtWsToken) {
        saveSettingString("ws_token", m_txtWsToken->text().trimmed());
    }
}

void TranslatorDock::refreshStatus()
{
    FilterStatusInfo info = get_active_filter_status(m_selectedFilterPtr);

    bool filterSourceChanged = (!m_lastHadActiveFilter && info.has_active_filter) ||
                               (m_lastActiveSource != info.source_context);
    m_lastHadActiveFilter = info.has_active_filter;
    m_lastActiveSource = info.source_context;

    if (!info.has_active_filter) {
        m_lblWarning->setVisible(true);
        m_grpFilterSelector->setVisible(false);
        if (m_grpEngine) m_grpEngine->setVisible(false);
        if (m_grpTarget) m_grpTarget->setVisible(false);
        if (m_grpTwitch) m_grpTwitch->setVisible(false);
        m_cardTop->setStyleSheet("QFrame#cardTopStatus { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
        m_lblVadIcon->setPixmap(VectorIcons::iconMic(QColor("#64748b"), 16).pixmap(16, 16));
        m_lblVadText->setText("Inactive");
        m_lblVadText->setStyleSheet("font-size: 8pt; font-weight: 500; color: #64748b;");
        m_lblVadText->setToolTip("No active Translator filter found on any microphone source.");
        m_btnPause->setEnabled(false);
        m_btnClear->setEnabled(false);
        return;
    }

    if (filterSourceChanged) {
        refreshAll();
    } else if (m_cmbTargetSource->count() <= 1) {
        refreshSourceList();
    }

    m_lblWarning->setVisible(false);
    m_grpFilterSelector->setVisible(true);
    if (m_grpEngine) m_grpEngine->setVisible(true);
    if (m_grpTarget) m_grpTarget->setVisible(true);
    if (m_grpTwitch) m_grpTwitch->setVisible(true);
    m_btnPause->setEnabled(true);
    m_btnClear->setEnabled(true);

    // VAD Status, Mute & Pause State
    if (info.is_muted) {
        m_cardTop->setStyleSheet("QFrame#cardTopStatus { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
        m_lblVadIcon->setPixmap(VectorIcons::iconMicMuted(QColor("#fbbf24"), 16).pixmap(16, 16));
        m_lblVadText->setText("Muted");
        m_lblVadText->setStyleSheet("font-size: 8pt; font-weight: 500; color: #fbbf24;");
        m_lblVadText->setToolTip("Microphone is currently muted in OBS audio mixer.");
    } else if (info.is_paused) {
        m_cardTop->setStyleSheet("QFrame#cardTopStatus { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
        m_lblVadIcon->setPixmap(VectorIcons::iconPause(QColor("#f87171"), 16).pixmap(16, 16));
        m_lblVadText->setText("Paused");
        m_lblVadText->setStyleSheet("font-size: 8pt; font-weight: 600; color: #f87171;");
        m_lblVadText->setToolTip("Translation and audio processing paused by user.");
        m_btnPause->setText("Resume");
        m_btnPause->setIcon(VectorIcons::iconPlay(QColor("#e2e2e9"), 12));
    } else {
        m_btnPause->setText("Pause");
        m_btnPause->setIcon(VectorIcons::iconPause(QColor("#e2e2e9"), 12));

        if (info.in_speech) {
            m_cardTop->setStyleSheet("QFrame#cardTopStatus { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
            m_lblVadIcon->setPixmap(VectorIcons::iconMicWaves(QColor("#4ade80"), 16).pixmap(16, 16));
            m_lblVadText->setText("Speaking");
            m_lblVadText->setStyleSheet("font-size: 8pt; font-weight: 600; color: #4ade80;");
            int probPct = qBound(0, (int)(info.vad_prob * 100.0f), 100);
            QString vadEngine = info.vad_model_loaded ? "Silero VAD v5" : "RMS fallback";
            m_lblVadText->setToolTip(QString("Voice actively detected (%1: %2%)\nTranscribing speech in real-time.").arg(vadEngine).arg(probPct));
        } else {
            m_cardTop->setStyleSheet("QFrame#cardTopStatus { background-color: #181b24; border: 1px solid rgba(255, 255, 255, 0.08); border-radius: 8px; }");
            m_lblVadIcon->setPixmap(VectorIcons::iconMic(QColor("#94a3b8"), 16).pixmap(16, 16));
            m_lblVadText->setText("Listening");
            m_lblVadText->setStyleSheet("font-size: 8pt; font-weight: 500; color: #94a3b8;");
            QString vadEngine = info.vad_model_loaded ? "Silero VAD v5" : "RMS fallback";
            m_lblVadText->setToolTip(QString("Microphone active and ready (%1)\nWaiting for speech.").arg(vadEngine));
        }
    }

    // Remote Connection Status (Vocalis Cloud and Custom Server)
    if (info.is_remote) {
        bool isConnected = info.is_connected ||
                           info.connection_status.find("Connected") != std::string::npos ||
                           info.connection_status.find("Conectado") != std::string::npos;
        bool isConnecting = info.connection_status.find("Connecting") != std::string::npos ||
                            info.connection_status.find("Conectando") != std::string::npos ||
                            info.connection_status.find("Attempt") != std::string::npos ||
                            info.connection_status.find("Retry") != std::string::npos;

        QString connDesc = "Connected";
        if (isConnected && info.expires_at_ms > 0) {
            auto local_now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            auto server_now_ms = local_now_ms + info.server_offset_ms;
            qint64 diff_sec = (info.expires_at_ms - server_now_ms) / 1000;
            if (diff_sec > 0) {
                qint64 hrs = diff_sec / 3600;
                qint64 mins = (diff_sec % 3600) / 60;
                qint64 secs = diff_sec % 60;
                if (hrs > 0) {
                    connDesc = QString("Connected (%1h %2m)").arg(hrs).arg(mins, 2, 10, QChar('0'));
                } else {
                    connDesc = QString("Connected (%1m %2s)").arg(mins).arg(secs, 2, 10, QChar('0'));
                }
            } else if (info.remaining_seconds <= 0) {
                connDesc = "Balance depleted";
            }
        }

        // 1. Vocalis Cloud Subpanel
        if (m_lblVocalisConnText && m_btnVocalisConnect) {
            bool isMaintenance = (info.connection_status.find("Maintenance") != std::string::npos ||
                                  info.connection_status.find("mantenimiento") != std::string::npos ||
                                  info.connection_status.find("Emergency") != std::string::npos);

            if (isMaintenance) {
                m_lblVocalisConnText->setText("Emergency Maintenance");
                m_lblVocalisConnText->setStyleSheet("font-size: 7.5pt; font-weight: 700; color: #f87171; background: transparent; border: none;");
                m_lblVocalisConnText->setToolTip("The Vocalis platform is currently undergoing emergency maintenance.\nLive translation is temporarily disabled. Please try again later.");
                m_btnVocalisConnect->setText("Unavailable");
                m_btnVocalisConnect->setEnabled(false);
                m_btnVocalisConnect->setStyleSheet(
                    "QPushButton {"
                    "  background-color: rgba(239, 68, 68, 0.12);"
                    "  border: 1px solid rgba(239, 68, 68, 0.30);"
                    "  border-radius: 4px;"
                    "  color: #f87171;"
                    "  font-weight: 600;"
                    "  font-size: 7.5pt;"
                    "  padding: 2px 10px;"
                    "}"
                );
            } else if (isConnected) {
                m_btnVocalisConnect->setEnabled(true);
                m_lblVocalisConnText->setText(connDesc);
                m_lblVocalisConnText->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #4ade80; background: transparent; border: none;");
                m_btnVocalisConnect->setText("Disconnect");
                m_btnVocalisConnect->setStyleSheet(
                    "QPushButton {"
                    "  background-color: rgba(239, 68, 68, 0.15);"
                    "  border: 1px solid rgba(239, 68, 68, 0.35);"
                    "  border-radius: 4px;"
                    "  color: #fca5a5;"
                    "  font-weight: 600;"
                    "  font-size: 7.5pt;"
                    "  padding: 2px 10px;"
                    "}"
                    "QPushButton:hover { background-color: rgba(239, 68, 68, 0.25); }"
                );
            } else if (isConnecting) {
                m_btnVocalisConnect->setEnabled(true);
                m_lblVocalisConnText->setText("Connecting...");
                m_lblVocalisConnText->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #fbbf24; background: transparent; border: none;");
                m_btnVocalisConnect->setText("Cancel");
                m_btnVocalisConnect->setStyleSheet(
                    "QPushButton {"
                    "  background-color: transparent;"
                    "  border: 1px solid rgba(255, 255, 255, 0.20);"
                    "  border-radius: 4px;"
                    "  color: #e2e2e9;"
                    "  font-weight: 600;"
                    "  font-size: 7.5pt;"
                    "  padding: 2px 10px;"
                    "}"
                    "QPushButton:hover { background-color: rgba(255, 255, 255, 0.08); }"
                );
            } else {
                m_btnVocalisConnect->setEnabled(true);
                QString failOrDisc = (info.connection_status.find("fail") != std::string::npos ||
                                      info.connection_status.find("Fail") != std::string::npos) ? "Failed" : "Disconnected";
                m_lblVocalisConnText->setText(failOrDisc);
                m_lblVocalisConnText->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #94a3b8; background: transparent; border: none;");
                m_btnVocalisConnect->setText("Connect");
                m_btnVocalisConnect->setStyleSheet(
                    "QPushButton {"
                    "  background-color: #7c3aed;"
                    "  color: #ffffff;"
                    "  font-weight: 600;"
                    "  font-size: 7.5pt;"
                    "  border: none;"
                    "  border-radius: 4px;"
                    "  padding: 2px 12px;"
                    "}"
                    "QPushButton:hover { background-color: #6d28d9; }"
                );
            }
        }

        // 2. Custom Server Subpanel
        if (m_lblConnectionText && m_btnConnect) {
            bool isMaintenance = (info.connection_status.find("Maintenance") != std::string::npos ||
                                  info.connection_status.find("mantenimiento") != std::string::npos ||
                                  info.connection_status.find("Emergency") != std::string::npos);

            if (isMaintenance) {
                m_lblConnectionText->setText("Emergency Maintenance");
                m_lblConnectionText->setStyleSheet("font-size: 7.5pt; font-weight: 700; color: #f87171;");
                m_lblConnectionText->setToolTip("The server is currently undergoing emergency maintenance.\nLive translation is temporarily disabled. Please try again later.");
                m_btnConnect->setText("Unavailable");
                m_btnConnect->setEnabled(false);
                m_btnConnect->setStyleSheet(
                    "QPushButton {"
                    "  background-color: rgba(239, 68, 68, 0.12);"
                    "  border: 1px solid rgba(239, 68, 68, 0.30);"
                    "  border-radius: 4px;"
                    "  color: #f87171;"
                    "  font-weight: 600;"
                    "  font-size: 7.5pt;"
                    "  padding: 2px 10px;"
                    "}"
                );
            } else if (isConnected) {
                m_btnConnect->setEnabled(true);
                m_lblConnectionText->setText(connDesc);
                m_lblConnectionText->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #4ade80;");
                m_btnConnect->setText("Disconnect");
                m_btnConnect->setStyleSheet(
                    "QPushButton {"
                    "  background-color: rgba(239, 68, 68, 0.15);"
                    "  border: 1px solid rgba(239, 68, 68, 0.35);"
                    "  border-radius: 4px;"
                    "  color: #fca5a5;"
                    "  font-weight: 600;"
                    "  font-size: 7.5pt;"
                    "  padding: 2px 10px;"
                    "}"
                    "QPushButton:hover { background-color: rgba(239, 68, 68, 0.25); }"
                );
            } else if (isConnecting) {
                m_btnConnect->setEnabled(true);
                m_lblConnectionText->setText("Connecting...");
                m_lblConnectionText->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #fbbf24;");
                m_btnConnect->setText("Cancel");
                m_btnConnect->setStyleSheet(
                    "QPushButton {"
                    "  background-color: transparent;"
                    "  border: 1px solid rgba(255, 255, 255, 0.20);"
                    "  border-radius: 4px;"
                    "  color: #e2e2e9;"
                    "  font-weight: 600;"
                    "  font-size: 7.5pt;"
                    "  padding: 2px 10px;"
                    "}"
                    "QPushButton:hover { background-color: rgba(255, 255, 255, 0.08); }"
                );
            } else {
                m_btnConnect->setEnabled(true);
                QString failOrDisc = (info.connection_status.find("fail") != std::string::npos ||
                                      info.connection_status.find("Fail") != std::string::npos) ? "Failed" : "Disconnected";
                m_lblConnectionText->setText(failOrDisc);
                m_lblConnectionText->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #8e9099;");
                m_btnConnect->setText("Connect");
                m_btnConnect->setStyleSheet(
                    "QPushButton {"
                    "  background-color: #3b82f6;"
                    "  color: #ffffff;"
                    "  font-weight: 600;"
                    "  font-size: 7.5pt;"
                    "  border: none;"
                    "  border-radius: 4px;"
                    "  padding: 2px 12px;"
                    "}"
                    "QPushButton:hover { background-color: #2563eb; }"
                );
            }
        }
    }

    // Twitch Extension Status indicator
    if (m_grpTwitch) {
        int currentEngine = m_cmbEngineMode ? m_cmbEngineMode->currentIndex() : 0;
        VocalisSession session;
        bool hasSession = VocalisSessionManager::load(session);
        bool isVocalis = (currentEngine == 0);
        bool isTwitchLinked = hasSession && session.twitchConnected && !session.twitchChannelId.isEmpty();

        if (!isVocalis) {
            if (m_widgetTwitchContent) m_widgetTwitchContent->setVisible(false);
            if (m_widgetTwitchNotLinked) m_widgetTwitchNotLinked->setVisible(false);
            if (m_widgetTwitchLocalNotice) m_widgetTwitchLocalNotice->setVisible(true);
            m_lblTwitchStatus->setText("OFF");
            m_lblTwitchStatus->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #8e9099; background-color: rgba(255, 255, 255, 0.05); border-radius: 3px; padding: 1px 6px;");
        } else if (!isTwitchLinked) {
            if (m_widgetTwitchContent) m_widgetTwitchContent->setVisible(false);
            if (m_widgetTwitchNotLinked) m_widgetTwitchNotLinked->setVisible(true);
            if (m_widgetTwitchLocalNotice) m_widgetTwitchLocalNotice->setVisible(false);
            m_lblTwitchStatus->setText("UNLINKED");
            m_lblTwitchStatus->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #8e9099; background-color: rgba(255, 255, 255, 0.05); border-radius: 3px; padding: 1px 6px;");
        } else {
            if (m_widgetTwitchContent) m_widgetTwitchContent->setVisible(true);
            if (m_widgetTwitchNotLinked) m_widgetTwitchNotLinked->setVisible(false);
            if (m_widgetTwitchLocalNotice) m_widgetTwitchLocalNotice->setVisible(false);

            bool isConnected = info.is_connected ||
                               info.connection_status.find("Connected") != std::string::npos ||
                               info.connection_status.find("Conectado") != std::string::npos;

            if (!info.twitch_enabled) {
                m_lblTwitchStatus->setText("OFF");
                m_lblTwitchStatus->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #8e9099; background-color: rgba(255, 255, 255, 0.05); border-radius: 3px; padding: 1px 6px;");
            } else if (info.is_paused) {
                m_lblTwitchStatus->setText("PAUSED");
                m_lblTwitchStatus->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #fbbf24; background-color: rgba(251, 191, 36, 0.1); border-radius: 3px; padding: 1px 6px;");
            } else if (isConnected) {
                m_lblTwitchStatus->setText("LIVE");
                m_lblTwitchStatus->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #4ade80; background-color: rgba(74, 222, 128, 0.1); border-radius: 3px; padding: 1px 6px;");
            } else {
                m_lblTwitchStatus->setText("READY");
                m_lblTwitchStatus->setStyleSheet("font-size: 7.5pt; font-weight: 600; color: #fbbf24; background-color: rgba(251, 191, 36, 0.1); border-radius: 3px; padding: 1px 6px;");
            }
        }
    }
}

void TranslatorDock::onTogglePause()
{
    toggle_active_filter_pause(m_selectedFilterPtr);
    refreshStatus();
}

void TranslatorDock::onClearSubtitles()
{
    clear_active_filter_subtitles(m_selectedFilterPtr);
}

void TranslatorDock::onConnectToggle()
{
    int modeIdx = m_cmbEngineMode ? m_cmbEngineMode->currentIndex() : 0;
    if (modeIdx == 2) {
        saveSettingString("ws_url", m_txtWsUrl->text().trimmed());
        if (m_txtWsToken) {
            saveSettingString("ws_token", m_txtWsToken->text().trimmed());
        }
    } else if (modeIdx == 0) {
        saveSettingString("ws_url", "");
    }
    FilterStatusInfo info = get_active_filter_status(m_selectedFilterPtr);
    bool isMaintenance = (info.connection_status.find("Maintenance") != std::string::npos ||
                          info.connection_status.find("mantenimiento") != std::string::npos ||
                          info.connection_status.find("Emergency") != std::string::npos);

    if (isMaintenance) {
        auto ret = QMessageBox::question(
            this,
            "Emergency Maintenance",
            "The platform was reported to be in maintenance mode.\n\n"
            "Do you want to attempt connecting anyway?",
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No
        );
        if (ret != QMessageBox::Yes) {
            return;
        }
    }

    bool isConnecting = (info.connection_status.find("Connecting") != std::string::npos ||
                         info.connection_status.find("Conectando") != std::string::npos ||
                         info.connection_status.find("Attempt") != std::string::npos ||
                         info.connection_status.find("Retry") != std::string::npos);

    if (info.is_connected || isConnecting) {
        trigger_active_filter_disconnect(m_selectedFilterPtr);
    } else {
        trigger_active_filter_connect(m_selectedFilterPtr);
    }
    refreshStatus();
}

void TranslatorDock::onAutoConnectToggled(bool checked)
{
    saveSettingBool("auto_connect", checked);
    set_active_filter_auto_connect(m_selectedFilterPtr, checked);
    if (m_chkVocalisAutoConnect && m_chkVocalisAutoConnect->isChecked() != checked) {
        m_chkVocalisAutoConnect->setChecked(checked);
    }
    if (m_chkAutoConnect && m_chkAutoConnect->isChecked() != checked) {
        m_chkAutoConnect->setChecked(checked);
    }
}

void TranslatorDock::onTwitchBroadcastToggled(bool checked)
{
    saveSettingBool("twitch_enabled", checked);
    sync_global_twitch_enabled_to_all_filters(checked);

    if (m_chkAllowOffline) {
        m_chkAllowOffline->setEnabled(checked);
    }

    VocalisSession session;
    if (VocalisSessionManager::load(session)) {
        session.twitchBroadcastEnabled = checked;
        VocalisSessionManager::save(session);
    }

    refreshStatus();
}

void TranslatorDock::onAllowOfflineToggled(bool checked)
{
    saveSettingBool("allow_offline_subtitles", checked);
    sync_global_allow_offline_to_all_filters(checked);

    VocalisSession session;
    if (VocalisSessionManager::load(session)) {
        session.allowOffline = checked;
        VocalisSessionManager::save(session);
    }

    refreshStatus();
}

void TranslatorDock::updateVocalisAccountUi()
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
            m_lblVocalisBalance->setStyleSheet("font-size: 7pt; font-weight: 600; color: #94a3b8; background: transparent; border: none;");
        } else {
            m_lblVocalisBalance->setText(QString("Balance: $%1 USD").arg(QString::number(session.creditBalance, 'f', 2)));
            m_lblVocalisBalance->setStyleSheet("font-size: 7pt; font-weight: 600; color: #4ade80; background: transparent; border: none;");
        }
        m_lblVocalisAvatar->setPixmap(VocalisSessionManager::getCircularAvatar(24));
    } else {
        m_widgetVocalisLoggedOut->setVisible(true);
        m_widgetVocalisPairing->setVisible(false);
        m_widgetVocalisLoggedIn->setVisible(false);
    }
}

void TranslatorDock::onStartPairingClicked()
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

void TranslatorDock::onCancelPairingClicked()
{
    if (m_vocalisAuth) {
        m_vocalisAuth->cancelPairing();
    }
    updateVocalisAccountUi();
}

void TranslatorDock::onOpenPairingUrlClicked()
{
    if (!m_activePairingUri.isEmpty()) {
        QDesktopServices::openUrl(QUrl(m_activePairingUri));
    } else {
        QDesktopServices::openUrl(QUrl(VocalisEndpoints::getPairingWebUrl()));
    }
}

void TranslatorDock::onOpenDashboardClicked()
{
    QDesktopServices::openUrl(QUrl(VocalisEndpoints::getDashboardWebUrl()));
}

void TranslatorDock::onOpenAccountsClicked()
{
    QDesktopServices::openUrl(QUrl(VocalisEndpoints::getDashboardWebUrl("accounts")));
}

void TranslatorDock::onRefreshProfileClicked()
{
    if (m_vocalisAuth) {
        m_vocalisAuth->refreshProfile();
    }
}

void TranslatorDock::onVocalisLogoutClicked()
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

void TranslatorDock::onPairingCodeReady(const QString &userCode, const QString &verificationUri, int expiresInSeconds)
{
    Q_UNUSED(expiresInSeconds);
    m_activePairingUri = verificationUri;
    m_lblPairingCode->setText(userCode);
    m_lblPairingHelp->setText("Confirm this code in your browser:");
    m_widgetVocalisLoggedOut->setVisible(false);
    m_widgetVocalisPairing->setVisible(true);
    m_widgetVocalisLoggedIn->setVisible(false);
}

void TranslatorDock::onPairingSuccess(const VocalisSession &session)
{
    Q_UNUSED(session);
    updateVocalisAccountUi();
    loadSettingsFromFilter();
    refreshStatus();
    QMessageBox::information(
        this,
        "Vocalis Connected",
        "Successfully connected to your Vocalis account! Your cloud translation and extension features are now active."
    );
}

void TranslatorDock::onPairingFailed(const QString &error)
{
    updateVocalisAccountUi();
    if (error != "Pairing canceled" && error != "Canceled") {
        QMessageBox::warning(this, "Pairing Error", QString("Vocalis connection failed:\n%1").arg(error));
    }
}

void TranslatorDock::onPairingStatusChanged(const QString &statusText)
{
    m_lblPairingHelp->setText(statusText);
}

void TranslatorDock::onProfileRefreshed(double newBalance, const VocalisSession &session)
{
    Q_UNUSED(newBalance);
    Q_UNUSED(session);
    updateVocalisAccountUi();
    loadSettingsFromFilter();
    refreshStatus();
}

void TranslatorDock::onVocalisLoggedOut()
{
    updateVocalisAccountUi();
    loadSettingsFromFilter();
    refreshStatus();
}

void TranslatorDock::onOpenSettings()
{
    TranslatorSettingsDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted) {
        loadSettingsFromFilter();
    }
    updateVocalisAccountUi();
    refreshStatus();
}

static void frontend_event_handler(enum obs_frontend_event event, void *private_data)
{
    (void)private_data;
    if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING ||
        event == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED ||
        event == OBS_FRONTEND_EVENT_PROFILE_CHANGED ||
        event == OBS_FRONTEND_EVENT_STREAMING_STARTED ||
        event == OBS_FRONTEND_EVENT_STREAMING_STOPPED) {
        if (s_translator_dock) {
            s_translator_dock->refreshAll();
        }
    }
}

static void open_settings_tools_cb(void *private_data)
{
    (void)private_data;
    QMainWindow *main_window = (QMainWindow *)obs_frontend_get_main_window();
    TranslatorSettingsDialog dialog(main_window);
    dialog.exec();
}

extern "C" void init_translator_dock(void)
{
    QMainWindow *main_window = (QMainWindow *)obs_frontend_get_main_window();
    if (!s_translator_dock) {
        s_translator_dock = new TranslatorDock(main_window);
        obs_frontend_add_dock_by_id("ai_translator_dock", "Translator", s_translator_dock);
    }
    obs_frontend_add_event_callback(frontend_event_handler, nullptr);
    obs_frontend_add_tools_menu_item("Translator Settings...", open_settings_tools_cb, nullptr);
}

extern "C" void free_translator_dock(void)
{
    obs_frontend_remove_event_callback(frontend_event_handler, nullptr);
    s_translator_dock = nullptr;
}
