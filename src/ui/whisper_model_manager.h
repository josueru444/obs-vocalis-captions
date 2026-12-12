#pragma once

#include <QObject>
#include <QString>
#include <atomic>
#include <thread>
#include <vector>

struct WhisperModelInfo {
    QString name;
    QString fileName;
    QString sizeStr;
    qint64 bytes;
    const char *sha256;
};

struct WhisperDownload {
    QString fileName;
    qint64 received{0};
    qint64 total{0};

    QString statusText() const;
};

class WhisperModelManager : public QObject {
    Q_OBJECT

public:
    static WhisperModelManager &instance();

    static const std::vector<WhisperModelInfo> &getModels();
    static QString modelPath(const QString &fileName);
    static bool canDeleteModel(const QString &fileName);

    const WhisperDownload &download() const { return m_download; }
    QString failedModel() const { return m_failedModel; }
    bool cancelRequested() const { return m_cancelRequested.load(); }

    bool startDownload(const QString &fileName);
    void cancelDownload();
    bool deleteModel(const QString &fileName);
    void shutdown();

signals:
    void modelsChanged(const QString &fileName);
    void downloadChanged();

private:
    explicit WhisperModelManager(QObject *parent = nullptr);
    ~WhisperModelManager() override;

    void downloadWorker(const WhisperModelInfo &model);
    static QString removablePath(const QString &fileName);

    WhisperDownload m_download;
    QString m_failedModel;
    std::thread m_downloadThread;
    std::atomic<bool> m_cancelRequested{false};
};
