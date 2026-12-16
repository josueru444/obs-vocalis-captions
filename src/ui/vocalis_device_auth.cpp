#include "vocalis_device_auth.h"
#include "../vocalis_endpoints.h"
#include <obs-module.h>
#include <QUrl>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFileInfo>
#include <QDir>
#include <QDateTime>

#include "http_client.h"

VocalisDeviceAuth::VocalisDeviceAuth(QObject *parent)
    : QObject(parent)
{
}

VocalisDeviceAuth::~VocalisDeviceAuth()
{
    cancelPairing();
    stopProfileRefresh();
}

void VocalisDeviceAuth::startPairing()
{
    if (m_isPairing.load()) {
        return;
    }

    stopPolling();
    m_cancelRequested.store(false);
    m_pairingCode.clear();
    m_verificationUrl.clear();
    m_isPairing.store(true);

    emit pairingStatusChanged("Requesting pairing code from Vocalis Captions...");

    m_pollThread = std::thread([this]() {
        QString apiBase = VocalisEndpoints::getDefaultApiUrl();
        QUrl codeUrl(apiBase + "/api/v1/auth/device/code");

        QMap<QString, QString> headers;
        headers["Content-Type"] = "application/json";

        QJsonObject reqObj;
        reqObj["client_name"] = "OBS Studio";
        QByteArray postData = QJsonDocument(reqObj).toJson(QJsonDocument::Compact);

        VocalisHttp::VocalisHttpResult res = VocalisHttp::performHttpRequest("POST", codeUrl, headers, postData);
        if (!res.success) {
            QString err = res.errorMessage.isEmpty()
                ? QString("HTTP %1: %2").arg(res.statusCode).arg(QString::fromUtf8(res.body))
                : res.errorMessage;
            blog(LOG_WARNING, "[VocalisAuth] Device code request failed: %s", err.toUtf8().constData());
            m_isPairing.store(false);
            QMetaObject::invokeMethod(this, [this, err]() {
                emit pairingFailed("Could not connect to Vocalis Captions: " + err);
            }, Qt::QueuedConnection);
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(res.body);
        if (!doc.isObject()) {
            m_isPairing.store(false);
            QMetaObject::invokeMethod(this, [this]() {
                emit pairingFailed("Invalid JSON response from Vocalis Captions.");
            }, Qt::QueuedConnection);
            return;
        }

        QJsonObject obj = doc.object();
        QString deviceCode = obj["device_code"].toString();
        QString userCode = obj["user_code"].toString();
        QString verificationUri = obj["verification_uri"].toString();
        int expiresIn = obj.value("expires_in").toInt(600);
        int interval = obj.value("interval").toInt(2);

        QString localPairingUrl = VocalisEndpoints::getPairingWebUrl(userCode);
        if (verificationUri.trimmed().isEmpty()) {
            verificationUri = localPairingUrl;
        }

        if (deviceCode.isEmpty() || userCode.isEmpty()) {
            m_isPairing.store(false);
            QMetaObject::invokeMethod(this, [this]() {
                emit pairingFailed("Failed to parse device pairing code.");
            }, Qt::QueuedConnection);
            return;
        }

        blog(LOG_INFO, "[VocalisAuth] Device code acquired: %s (expires in %ds)",
             userCode.toUtf8().constData(), expiresIn);

        QMetaObject::invokeMethod(this, [this, userCode, verificationUri, expiresIn]() {
            if (m_cancelRequested.load())
                return;
            m_pairingCode = userCode;
            m_verificationUrl = verificationUri;
            emit pairingCodeReady(userCode, verificationUri, expiresIn);
        }, Qt::QueuedConnection);

        // Begin polling in background
        this->pollLoop(deviceCode, interval, expiresIn);
    });
}

void VocalisDeviceAuth::pollLoop(const QString &deviceCode, int intervalSeconds, int maxSeconds)
{
    int pollInterval = qBound(1, intervalSeconds, 10);
    int elapsed = 0;
    QString apiBase = VocalisEndpoints::getDefaultApiUrl();

    while (!m_cancelRequested.load() && elapsed < maxSeconds) {
        for (int i = 0; i < pollInterval * 10; ++i) {
            if (m_cancelRequested.load()) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        elapsed += pollInterval;

        QUrl pollUrl(QString("%1/api/v1/auth/device/poll?device_code=%2").arg(apiBase, deviceCode));
        VocalisHttp::VocalisHttpResult res = VocalisHttp::performHttpRequest("GET", pollUrl);
        if (!res.success) {
            continue;
        }

        QJsonDocument doc = QJsonDocument::fromJson(res.body);
        if (!doc.isObject()) continue;

        QJsonObject obj = doc.object();
        QString status = obj["status"].toString();

        if (status == "pending") {
            continue;
        }

        if (status == "approved") {
            VocalisSession session;
            session.userId = obj["user_id"].toString();
            session.displayName = obj["display_name"].toString();
            session.email = obj["email"].toString();
            session.streamerKey = obj["streamer_key"].toString();
            session.creditBalance = obj.value("credit_balance").toDouble(0.0);
            session.operatingMode = "vocalis";

            if (obj.contains("linked_accounts") && obj["linked_accounts"].isObject()) {
                QJsonObject linked = obj["linked_accounts"].toObject();
                if (linked.contains("twitch") && linked["twitch"].isObject()) {
                    QJsonObject twitchObj = linked["twitch"].toObject();
                    session.twitchConnected = twitchObj.value("connected").toBool(false);
                    session.twitchChannelId = twitchObj.value("channel_id").toString();
                    session.twitchUsername = twitchObj.value("username").toString();
                    session.twitchBroadcastEnabled = true;
                }
            }

            // Cache avatar if provided (solo https, máx 2 MB para evitar SSRF/DoS)
            QString avatarUrl = obj["avatar_url"].toString().trimmed();
            if (!avatarUrl.isEmpty()) {
                QUrl avatarQ(avatarUrl);
                if (avatarQ.isValid() && avatarQ.scheme().toLower() == "https") {
                    VocalisHttp::VocalisHttpResult imgRes = VocalisHttp::performHttpRequest("GET", avatarQ);
                    if (imgRes.success && !imgRes.body.isEmpty() && imgRes.body.size() <= 2 * 1024 * 1024) {
                    QString avatarPath = VocalisSessionManager::getAvatarPath();
                    if (!avatarPath.isEmpty()) {
                        QFileInfo fi(avatarPath);
                        QDir().mkpath(fi.absolutePath());
                        QFile imgFile(avatarPath);
                        if (imgFile.open(QIODevice::WriteOnly)) {
                            imgFile.write(imgRes.body);
                            imgFile.close();
                        }
                    }
                    }
                }
            }

            VocalisSessionManager::save(session);
            m_isPairing.store(false);

            blog(LOG_INFO, "[VocalisAuth] Pairing successful for user %s (@%s), balance=%.4f USD",
                 session.userId.toUtf8().constData(),
                 session.displayName.toUtf8().constData(),
                 session.creditBalance);

            QMetaObject::invokeMethod(this, [this, session]() {
                emit pairingSuccess(session);
            }, Qt::QueuedConnection);
            return;
        }

        if (status == "expired") {
            m_isPairing.store(false);
            QMetaObject::invokeMethod(this, [this]() {
                emit pairingFailed("Pairing code has expired. Please try again.");
            }, Qt::QueuedConnection);
            return;
        }
    }

    if (!m_cancelRequested.load()) {
        m_isPairing.store(false);
        QMetaObject::invokeMethod(this, [this]() {
            emit pairingFailed("Pairing timed out. Please try again.");
        }, Qt::QueuedConnection);
    }
}

void VocalisDeviceAuth::cancelPairing()
{
    m_cancelRequested.store(true);
    m_isPairing.store(false);
    stopPolling();
    emit pairingStatusChanged("Pairing cancelled.");
}

void VocalisDeviceAuth::stopPolling()
{
    m_cancelRequested.store(true);
    if (m_pollThread.joinable()) {
        if (std::this_thread::get_id() != m_pollThread.get_id()) {
            m_pollThread.join();
        } else {
            m_pollThread.detach();
        }
    }
}

void VocalisDeviceAuth::logout()
{
    cancelPairing();
    stopProfileRefresh();
    VocalisSessionManager::clear();
    emit loggedOut();
}

void VocalisDeviceAuth::refreshProfile()
{
    VocalisSession current;
    if (!VocalisSessionManager::load(current) || current.streamerKey.isEmpty()) {
        return;
    }

    if (m_profileRefreshInFlight.load()) {
        return;
    }
    if (m_profileThread.joinable()) {
        m_profileThread.join();
    }

    m_profileCancelRequested.store(false);
    m_profileRefreshInFlight.store(true);
    m_profileThread = std::thread([this, current]() {
        QString apiBase = VocalisEndpoints::getDefaultApiUrl();
        QUrl url(apiBase + "/api/v1/billing/profile");
        QMap<QString, QString> headers;
        headers["Authorization"] = "Bearer " + current.streamerKey;

        VocalisHttp::VocalisHttpResult res = VocalisHttp::performHttpRequest("GET", url, headers);
        if (res.success && !m_profileCancelRequested.load()) {
            QJsonDocument doc = QJsonDocument::fromJson(res.body);
            if (doc.isObject()) {
                QJsonObject obj = doc.object();
                double newBal = obj.value("credit_balance").toDouble(current.creditBalance);
                VocalisSession updated = current;
                updated.creditBalance = newBal;

                if (obj.contains("display_name") && !obj["display_name"].toString().isEmpty()) {
                    updated.displayName = obj["display_name"].toString();
                }
                if (obj.contains("email") && !obj["email"].toString().isEmpty()) {
                    updated.email = obj["email"].toString();
                }

                // Synchronize linked accounts (Twitch, etc.)
                if (obj.contains("linked_accounts") && obj["linked_accounts"].isObject()) {
                    QJsonObject linked = obj["linked_accounts"].toObject();
                    if (linked.contains("twitch") && linked["twitch"].isObject()) {
                        QJsonObject twitchObj = linked["twitch"].toObject();
                        updated.twitchConnected = twitchObj.value("connected").toBool(false);
                        updated.twitchChannelId = twitchObj.value("channel_id").toString();
                        updated.twitchUsername = twitchObj.value("username").toString();
                        if (updated.twitchConnected && updated.twitchTargetLangs.isEmpty()) {
                            updated.twitchTargetLangs = "en,fr,pt,ja";
                        }
                    }
                } else if (obj.contains("twitch_id") && !obj["twitch_id"].toString().isEmpty()) {
                    updated.twitchConnected = true;
                    updated.twitchChannelId = obj["twitch_id"].toString();
                    updated.twitchUsername = obj.value("twitch_login").toString();
                }

                // Cache avatar if provided (solo https, máx 2 MB)
                QString avatarUrl = obj["avatar_url"].toString().trimmed();
                if (!avatarUrl.isEmpty()) {
                    QUrl avatarQ(avatarUrl);
                    if (avatarQ.isValid() && avatarQ.scheme().toLower() == "https") {
                        VocalisHttp::VocalisHttpResult imgRes = VocalisHttp::performHttpRequest("GET", avatarQ);
                        if (imgRes.success && !imgRes.body.isEmpty() && imgRes.body.size() <= 2 * 1024 * 1024) {
                        QString avatarPath = VocalisSessionManager::getAvatarPath();
                        if (!avatarPath.isEmpty()) {
                            QFileInfo fi(avatarPath);
                            QDir().mkpath(fi.absolutePath());
                            QFile imgFile(avatarPath);
                            if (imgFile.open(QIODevice::WriteOnly)) {
                                imgFile.write(imgRes.body);
                                imgFile.close();
                            }
                        }
                        }
                    }
                }

                VocalisSessionManager::save(updated);
                blog(LOG_INFO, "[VocalisAuth] Profile refreshed: balance=%.4f USD, twitch_connected=%s (@%s)",
                     newBal, updated.twitchConnected ? "true" : "false",
                     updated.twitchUsername.toUtf8().constData());

                if (!m_profileCancelRequested.load()) {
                    QMetaObject::invokeMethod(this, [this, newBal, updated]() {
                        if (!m_profileCancelRequested.load())
                            emit profileRefreshed(newBal, updated);
                    }, Qt::QueuedConnection);
                }
            }
        }
        m_profileRefreshInFlight.store(false);
    });
}

void VocalisDeviceAuth::stopProfileRefresh()
{
    m_profileCancelRequested.store(true);
    if (m_profileThread.joinable() &&
        std::this_thread::get_id() != m_profileThread.get_id()) {
        m_profileThread.join();
    }
    m_profileRefreshInFlight.store(false);
}

