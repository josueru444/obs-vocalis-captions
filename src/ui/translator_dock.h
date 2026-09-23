#pragma once

#ifdef __cplusplus

#include <QWidget>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QGroupBox>
#include <QTimer>
#include <QFrame>
#include <QSpinBox>

class TranslatorDock : public QWidget {
    Q_OBJECT

public:
    explicit TranslatorDock(QWidget *parent = nullptr);
    ~TranslatorDock() override;

    void refreshAll();

private slots:
    void refreshStatus();
    void refreshFilterList();
    void refreshSourceList();
    void onActiveFilterChanged(int index);
    void onTogglePause();
    void onClearSubtitles();
    void onConnectToggle();
    void onAutoConnectToggled(bool checked);
    void onTwitchBroadcastToggled(bool checked);
    void onOpenSettings();
    void onBrowseCustomModel();

    // Direct filter settings modification from Dock
    void onTargetSourceChanged(int index);
    void onEngineModeChanged(int index);
    void onLanguageChanged();
    void onModelChanged(int index);
    void onDownloadModelClicked();
    void onDeleteModelClicked();
    void onCancelDownloadClicked();
    void onModelDownloadProgress(const QString &fileName, qint64 received, qint64 total, int percent);
    void onModelDownloadFinished(const QString &fileName, bool success, const QString &errorMsg);
    void updateModelComboList();
    void onUseCustomModelToggled(bool checked);
    void onCustomModelPathEditingFinished();
    void onGpuToggled(bool checked);
    void onWsUrlEditingFinished();
    void onWsTokenEditingFinished();
    void onAutoClearToggled(bool checked);
    void onAutoClearSecondsChanged(int val);
    void onAllowOfflineToggled(bool checked);

    // Vocalis Cloud Device Pairing & Account slots
    void onStartPairingClicked();
    void onCancelPairingClicked();
    void onOpenPairingUrlClicked();
    void onOpenDashboardClicked();
    void onOpenAccountsClicked();
    void onRefreshProfileClicked();
    void onVocalisLogoutClicked();
    void onPairingCodeReady(const QString &userCode, const QString &verificationUri, int expiresInSeconds);
    void onPairingSuccess(const struct VocalisSession &session);
    void onPairingFailed(const QString &errorMessage);
    void onPairingStatusChanged(const QString &statusMessage);
    void onProfileRefreshed(double newBalance, const struct VocalisSession &session);
    void onVocalisLoggedOut();

private:
    void setupUi();
    void loadSettingsFromFilter();
    void updateTargetSourceStyle();
    void updateModelActionButtons();
    void updateVocalisAccountUi();
    void saveSettingString(const char *key, const QString &val);
    void saveSettingBool(const char *key, bool val);
    void saveSettingInt(const char *key, int val);

    bool m_isUpdatingUi{false};
    void *m_selectedFilterPtr{nullptr};
    void *m_lastActiveSource{nullptr};
    bool m_lastHadActiveFilter{false};

    // Device Auth Manager
    class VocalisDeviceAuth *m_vocalisAuth{nullptr};
    QString m_activePairingUri;

    // Warning banner
    QLabel *m_lblWarning{nullptr};

    // 0. Vocalis Cloud Account Card
    QFrame *m_cardVocalisAccount{nullptr};
    QWidget *m_widgetVocalisLoggedOut{nullptr};
    QPushButton *m_btnStartPairing{nullptr};
    QWidget *m_widgetVocalisPairing{nullptr};
    QLabel *m_lblPairingCode{nullptr};
    QLabel *m_lblPairingHelp{nullptr};
    QPushButton *m_btnOpenPairingUrl{nullptr};
    QPushButton *m_btnCancelPairing{nullptr};
    QWidget *m_widgetVocalisLoggedIn{nullptr};
    QLabel *m_lblVocalisAvatar{nullptr};
    QLabel *m_lblVocalisUser{nullptr};
    QLabel *m_lblVocalisBalance{nullptr};
    QPushButton *m_btnOpenDashboard{nullptr};
    QPushButton *m_btnVocalisLogout{nullptr};

    // 1. Active Filter / Mic Selector
    QFrame *m_grpFilterSelector{nullptr};
    QComboBox *m_cmbActiveFilter{nullptr};
    QPushButton *m_btnRefreshFilters{nullptr};

    // 2. Header & Quick Actions
    QFrame *m_cardTop{nullptr};
    QLabel *m_lblVadIcon{nullptr};
    QLabel *m_lblVadText{nullptr};
    QPushButton *m_btnClear{nullptr};
    QPushButton *m_btnPause{nullptr};

    // 3. Target Subtitle Source & Display Options
    QFrame *m_grpTarget{nullptr};
    QComboBox *m_cmbTargetSource{nullptr};
    QPushButton *m_btnRefreshSources{nullptr};
    QLabel *m_lblTargetWarning{nullptr};
    QCheckBox *m_chkAutoClear{nullptr};
    QWidget *m_widgetAutoClearTime{nullptr};
    QSpinBox *m_spnAutoClearSeconds{nullptr};
    QLabel *m_lblAutoClearHelp{nullptr};

    // 4. Speech & Translation (Engine & Languages)
    QFrame *m_grpEngine{nullptr};
    QComboBox *m_cmbEngineMode{nullptr};
    QComboBox *m_cmbLangIn{nullptr};
    QComboBox *m_cmbLangOut{nullptr};

    // Vocalis Cloud subpanel
    QFrame *m_panelVocalisCloud{nullptr};
    QLabel *m_lblVocalisConnText{nullptr};
    QPushButton *m_btnVocalisConnect{nullptr};
    QCheckBox *m_chkVocalisAutoConnect{nullptr};

    // Custom Server subpanel
    QFrame *m_panelRemote{nullptr};
    QLabel *m_lblConnectionDot{nullptr};
    QLabel *m_lblConnectionText{nullptr};
    QLineEdit *m_txtWsUrl{nullptr};
    QLineEdit *m_txtWsToken{nullptr};
    QCheckBox *m_chkAutoConnect{nullptr};
    QPushButton *m_btnConnect{nullptr};

    // Local Whisper settings container
    QFrame *m_panelLocal{nullptr};
    QComboBox *m_cmbModel{nullptr};
    QPushButton *m_btnDownloadModel{nullptr};
    QPushButton *m_btnDeleteModel{nullptr};

    QWidget *m_widgetDownloadProgress{nullptr};
    QLabel *m_lblDownloadStatus{nullptr};
    class QProgressBar *m_progressBar{nullptr};
    QPushButton *m_btnCancelDownload{nullptr};

    QCheckBox *m_chkUseCustomModel{nullptr};
    QWidget *m_widgetCustomModel{nullptr};
    QLineEdit *m_txtCustomModelPath{nullptr};
    QPushButton *m_btnBrowseModel{nullptr};
    QCheckBox *m_chkGpu{nullptr};
    QLabel *m_lblGpuNote{nullptr};

    // 5. Twitch Extension Status & Broadcast Control
    QFrame *m_grpTwitch{nullptr};
    QWidget *m_widgetTwitchContent{nullptr};
    QWidget *m_widgetTwitchLocalNotice{nullptr};
    QWidget *m_widgetTwitchNotLinked{nullptr};
    QCheckBox *m_chkTwitchBroadcast{nullptr};
    QCheckBox *m_chkAllowOffline{nullptr};
    QLabel *m_lblTwitchDot{nullptr};
    QLabel *m_lblTwitchStatus{nullptr};
    QLabel *m_lblTwitchAvatar{nullptr};
    QLabel *m_lblTwitchChannel{nullptr};
    QLabel *m_lblTwitchBalance{nullptr};
    QPushButton *m_btnLinkTwitch{nullptr};
    QPushButton *m_btnRefreshTwitch{nullptr};

    // 6. Bottom
    QPushButton *m_btnSettings{nullptr};

    QTimer *m_updateTimer{nullptr};
};

extern "C" {
#endif

void init_translator_dock(void);
void free_translator_dock(void);

#ifdef __cplusplus
}
#endif
