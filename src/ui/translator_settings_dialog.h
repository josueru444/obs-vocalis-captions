#pragma once

#include <QDialog>
#include <QTabWidget>
#include <QLineEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include "vocalis_device_auth.h"

class TranslatorSettingsDialog : public QDialog {
    Q_OBJECT

public:
    explicit TranslatorSettingsDialog(QWidget *parent = nullptr);
    ~TranslatorSettingsDialog() override;

private slots:
    void onSaveClicked();
    void onCustomModelToggled(bool checked);
    void onBrowseCustomModel();
    void onPartialModeChanged(int index);
    void onAutoClearToggled(bool checked);
    void onTwitchLangToggled(bool checked);
    void updateTwitchQuotaAndLimits();

    // Vocalis Device Auth slots
    void onStartPairingClicked();
    void onCancelPairingClicked();
    void onOpenPairingUrlClicked();
    void onOpenDashboardClicked();
    void onOpenAccountsClicked();
    void onVocalisLogoutClicked();
    void onPairingCodeReady(const QString &userCode, const QString &verificationUri, int expiresInSeconds = 0);
    void onPairingSuccess(const struct VocalisSession &session);
    void onPairingFailed(const QString &error);
    void onPairingStatusChanged(const QString &statusText);
    void onProfileRefreshed(double newBalance, const struct VocalisSession &session);
    void onVocalisLoggedOut();

private:
    void setupUi();
    void loadCurrentSettings();
    void saveSettings();
    void updateVocalisAuthState();

    QTabWidget *m_tabWidget{nullptr};
    class VocalisDeviceAuth *m_vocalisAuth{nullptr};
    QString m_activePairingUri;

    // Tab 1: Vocalis Cloud (Account & Ecosystem)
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
    QLabel *m_lblTwitchLinkedStatus{nullptr};
    QPushButton *m_btnLinkTwitchSettings{nullptr};
    QCheckBox *m_chkVocalisAutoConnect{nullptr};

    // Tab 2: Local Whisper
    QComboBox *m_cmbModel{nullptr};
    QCheckBox *m_chkUseCustomModel{nullptr};
    QWidget *m_widgetCustomModel{nullptr};
    QLineEdit *m_txtCustomModelPath{nullptr};
    QPushButton *m_btnBrowseModel{nullptr};
    QCheckBox *m_chkUseGpu{nullptr};
    QSpinBox *m_spnThreads{nullptr};

    // Tab 3: Custom Server & Sampling
    QCheckBox *m_chkUseRemote{nullptr};
    QCheckBox *m_chkAutoConnect{nullptr};
    QLineEdit *m_txtWsUrl{nullptr};
    QLineEdit *m_txtWsToken{nullptr};
    QComboBox *m_cmbPartialMode{nullptr};
    QWidget *m_widgetCustomInterval{nullptr};
    QSpinBox *m_spnCustomInterval{nullptr};

    // Tab 4: Languages
    QComboBox *m_cmbLangIn{nullptr};
    QComboBox *m_cmbLangOut{nullptr};

    // Tab 5: Twitch Extension
    QCheckBox *m_chkEnableTwitch{nullptr};
    QCheckBox *m_chkAllowOffline{nullptr};
    QLabel *m_lblTwitchChannelName{nullptr};
    QLabel *m_lblTwitchCounter{nullptr};
    QLabel *m_lblTwitchQuotaBadge{nullptr};
    QLabel *m_lblObsTranslationNotice{nullptr};
    QLabel *m_lblTwitchRequirementNotice{nullptr};
    QList<QCheckBox*> m_listTwitchLangChecks;

    // Tab 6: VAD & Subtitle Display
    QDoubleSpinBox *m_spnVadThreshold{nullptr};
    QSpinBox *m_spnMinSpeechMs{nullptr};
    QSpinBox *m_spnHangoverMs{nullptr};
    QCheckBox *m_chkAutoClear{nullptr};
    QWidget *m_widgetAutoClearTime{nullptr};
    QSpinBox *m_spnAutoClearSeconds{nullptr};
    QLabel *m_lblAutoClearHelp{nullptr};

    // Dialog buttons
    QPushButton *m_btnSave{nullptr};
    QPushButton *m_btnCancel{nullptr};
};
