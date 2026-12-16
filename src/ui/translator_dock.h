#pragma once

#ifdef __cplusplus

#include "../ai_audio_filter.h"
#include <QList>
#include <QWidget>
#include <obs.hpp>
#include <vector>

class QCheckBox;
class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QTimer;
class QToolButton;
class VocalisDeviceAuth;
class VocalisAccountPanel;

class TranslatorDock : public QWidget {
public:
    explicit TranslatorDock(QWidget *parent = nullptr);
    ~TranslatorDock() override;

    void refreshAll();
    void selectFilter(const QString &uuid);
    void openSettings();
    void stop();

private:
    static void onSourceUpdated(void *data, calldata_t *params);

    void setupUi();
    void observeFilter(obs_source_t *source);
    void refreshAudioSources();
    void refreshCaptionSources();
    void loadFilter();
    void refreshStatus();
    void refreshAccount();
    void syncTwitchLanguages(const QStringList &selected);
    void applyTwitchSelection(QStringList selected);
    void toggleTwitchCatalog();
    void updateModels();
    void updateModelActions();
    void browseModel();
    bool saveServer();
    void save(const QVariantMap &values);

    VocalisDeviceAuth *m_auth{};
    OBSWeakSource m_observedFilter;
    std::string m_filterId;
    std::string m_loadedFilterId;
    std::vector<ActiveFilterItem> m_filters;
    TranslatorEngine m_engine{TranslatorEngine::Local};
    bool m_signedIn{false};
    bool m_twitchLinked{false};
    bool m_settingsOpen{false};
    bool m_refreshing{false};

    QScrollArea *m_scroll{};
    QWidget *m_controls{};
    VocalisAccountPanel *m_accountPanel{};
    QLabel *m_statusIcon{};
    QLabel *m_status{};
    QLabel *m_empty{};
    QPushButton *m_pause{};
    QPushButton *m_clear{};
    QComboBox *m_audioSource{};
    QComboBox *m_captionSource{};
    QLabel *m_captionWarning{};
    QComboBox *m_engines{};
    QComboBox *m_spokenLanguage{};
    QComboBox *m_captionLanguage{};
    QCheckBox *m_autoClear{};
    QSpinBox *m_autoClearSeconds{};

    QWidget *m_local{};
    QComboBox *m_model{};
    QToolButton *m_deleteModel{};
    QPushButton *m_download{};
    QPushButton *m_cancelDownload{};
    QLabel *m_progress{};
    QProgressBar *m_progressBar{};
    QLabel *m_downloadError{};
    QCheckBox *m_customModel{};
    QWidget *m_customModelFields{};
    QLineEdit *m_modelPath{};
    QComboBox *m_compute{};

    QWidget *m_remote{};
    QPushButton *m_connect{};
    QLabel *m_remoteStatus{};
    QCheckBox *m_autoConnect{};
    QWidget *m_serverFields{};
    QLineEdit *m_serverUrl{};
    QLineEdit *m_serverToken{};
    QLabel *m_serverError{};

    QLabel *m_twitchStatus{};
    QLabel *m_twitchHint{};
    QLabel *m_twitchAvatar{};
    QLabel *m_twitchChannel{};
    QLabel *m_twitchLangLabel{};
    QLabel *m_twitchLangCount{};
    QWidget *m_twitchSelectedGrid{};
    QGridLayout *m_twitchSelectedLayout{};
    QPushButton *m_twitchAddLangButton{};
    QWidget *m_twitchCatalog{};
    QGridLayout *m_twitchCatalogLayout{};
    QList<QPushButton *> m_twitchCatalogButtons;
    QStringList m_twitchSelected;
    bool m_twitchCatalogOpen{false};
    QString m_langIn;
    QString m_langOut;
    bool m_localCanTranslate{true};
    QPushButton *m_twitchSignIn{};
    QPushButton *m_linkTwitch{};
    QToolButton *m_refreshTwitch{};
    QCheckBox *m_broadcast{};

    QTimer *m_refreshTimer{};
};

void open_translator_dock(const char *filterUuid);
bool translator_dock_registered();
bool translator_dock_visible();

extern "C" {
#endif

void init_translator_dock(void);
void free_translator_dock(void);

#ifdef __cplusplus
}
#endif
