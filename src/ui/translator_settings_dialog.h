#pragma once

#include <QDialog>
#include <QVariantMap>
#include <obs.hpp>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class VocalisDeviceAuth;

class TranslatorSettingsDialog : public QDialog {
public:
    TranslatorSettingsDialog(obs_source_t *source, VocalisDeviceAuth &auth, QWidget *parent = nullptr);

private:
    void setupUi();
    void loadSettings();
    void saveSettings();
    QVariantMap values() const;
    void updateAccount();
    void updateModels();
    void updateFields();
    void updateTwitchState();
    void updateTwitchLanguages(bool trim);

    OBSWeakSource m_source;
    std::string m_sourceId;
    QVariantMap m_initialValues;
    VocalisDeviceAuth &m_auth;
    QString m_otherEngine{"local"};
    QString m_outputLanguage{"original"};
    bool m_loading{false};

    QTabWidget *m_tabs{};
    QWidget *m_accountPage{};
    QWidget *m_serverPage{};
    QWidget *m_twitchPage{};
    QComboBox *m_engine{};
    QComboBox *m_captionSource{};
    QComboBox *m_spoken{};
    QComboBox *m_output{};
    QCheckBox *m_autoClear{};
    QSpinBox *m_clearSeconds{};

    QComboBox *m_model{};
    QComboBox *m_compute{};
    QCheckBox *m_customModel{};
    QLineEdit *m_modelPath{};
    QPushButton *m_browse{};
    QSpinBox *m_threads{};
    QPushButton *m_cancelDownload{};
    QLabel *m_downloadText{};

    QLineEdit *m_serverUrl{};
    QLineEdit *m_serverToken{};
    QCheckBox *m_autoConnect{};
    QCheckBox *m_vocalisAutoConnect{};
    QCheckBox *m_useServer{};

    QCheckBox *m_broadcast{};
    QLabel *m_twitchState{};
    QLabel *m_twitchHint{};
    QPushButton *m_twitchSignIn{};
    QPushButton *m_twitchLink{};
    QLabel *m_twitchQuota{};
    QWidget *m_twitchLanguages{};
    QList<QCheckBox *> m_languages;

    QComboBox *m_sampling{};
    QSpinBox *m_sampleInterval{};
    QDoubleSpinBox *m_voiceSensitivity{};
    QDoubleSpinBox *m_silenceThreshold{};
    QSpinBox *m_minSpeech{};
    QSpinBox *m_hangover{};

    QLabel *m_accountTwitch{};
    QPushButton *m_linkTwitch{};
    QPushButton *m_save{};
    QLabel *m_error{};
};
