#pragma once

#include <QObject>
#include <QString>
#include <atomic>
#include <thread>
#include "vocalis_session_manager.h"

class VocalisDeviceAuth : public QObject {
    Q_OBJECT

public:
    explicit VocalisDeviceAuth(QObject *parent = nullptr);
    ~VocalisDeviceAuth() override;

    // Start Device Code Flow (requests pairing code and begins polling)
    void startPairing();

    // Cancel pairing attempt
    void cancelPairing();

    // Check if pairing is currently in progress
    bool isPairing() const { return m_isPairing.load(); }
    QString pairingCode() const { return isPairing() ? m_pairingCode : QString(); }
    QString verificationUrl() const { return isPairing() ? m_verificationUrl : QString(); }

    // Logout and clear local credentials
    void logout();

    // Refreshes balance and profile from Vocalis backend
    void refreshProfile();

signals:
    void pairingCodeReady(const QString &userCode, const QString &verificationUri, int expiresInSeconds);
    void pairingSuccess(const VocalisSession &session);
    void pairingFailed(const QString &errorMessage);
    void pairingStatusChanged(const QString &statusMessage);
    void profileRefreshed(double newBalance, const VocalisSession &session);
    void loggedOut();

private:
    void stopPolling();
    void stopProfileRefresh();
    void pollLoop(const QString &deviceCode, int intervalSeconds, int maxSeconds);

    QString m_pairingCode;
    QString m_verificationUrl;
    std::atomic<bool> m_isPairing{false};
    std::atomic<bool> m_cancelRequested{false};
    std::thread m_pollThread;
    std::atomic<bool> m_profileRefreshInFlight{false};
    std::atomic<bool> m_profileCancelRequested{false};
    std::thread m_profileThread;
};
