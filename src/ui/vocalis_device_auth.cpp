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

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

struct WinHttpResult {
    bool success{false};
    int statusCode{0};
    QByteArray body;
    QString errorMessage;
};

static WinHttpResult performHttpRequest(const QString &verb, const QUrl &url,
                                        const QMap<QString, QString> &headers = {},
                                        const QByteArray &postData = QByteArray())
{
    WinHttpResult result;
    if (!url.isValid()) {
        result.errorMessage = "Invalid URL";
        return result;
    }

    HINTERNET hSession = WinHttpOpen(L"VocalisOBS/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        result.errorMessage = QString("Failed to init WinHTTP (code %1)").arg(GetLastError());
        return result;
    }

    // Set 5-second timeouts for resolve, connect, send, and receive to prevent UI hangs
    WinHttpSetTimeouts(hSession, 5000, 5000, 5000, 5000);

    bool isHttps = (url.scheme().toLower() == "https");
    int port = url.port(isHttps ? 443 : 80);

    HINTERNET hConnect = WinHttpConnect(hSession, url.host().toStdWString().c_str(),
                                        static_cast<INTERNET_PORT>(port), 0);
    if (!hConnect) {
        result.errorMessage = QString("Failed to connect to host (code %1)").arg(GetLastError());
        WinHttpCloseHandle(hSession);
        return result;
    }

    DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    QString pathAndQuery = url.path();
    if (pathAndQuery.isEmpty()) pathAndQuery = "/";
    if (!url.query().isEmpty()) pathAndQuery += "?" + url.query();

    HINTERNET hRequest = WinHttpOpenRequest(hConnect,
                                            verb.toStdWString().c_str(),
                                            pathAndQuery.toStdWString().c_str(),
                                            NULL,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            flags);
    if (!hRequest) {
        result.errorMessage = QString("Failed to create request (code %1)").arg(GetLastError());
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    for (auto it = headers.begin(); it != headers.end(); ++it) {
        QString headerLine = QString("%1: %2\r\n").arg(it.key(), it.value());
        std::wstring wHeader = headerLine.toStdWString();
        WinHttpAddRequestHeaders(hRequest, wHeader.c_str(), -1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    LPVOID pPostData = postData.isEmpty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)postData.constData();
    DWORD dwPostDataSize = static_cast<DWORD>(postData.size());

    BOOL bSend = WinHttpSendRequest(hRequest,
                                    WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                    pPostData, dwPostDataSize,
                                    dwPostDataSize, 0);
    if (!bSend) {
        result.errorMessage = QString("Error sending HTTP request (code %1)").arg(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    BOOL bRecv = WinHttpReceiveResponse(hRequest, NULL);
    if (!bRecv) {
        result.errorMessage = QString("Error receiving HTTP response (code %1)").arg(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX,
                        &statusCode, &statusSize,
                        WINHTTP_NO_HEADER_INDEX);
    result.statusCode = static_cast<int>(statusCode);

    DWORD bytesAvailable = 0;
    const int MAX_RESPONSE_SIZE = 5 * 1024 * 1024; // 5 MB maximum
    while (WinHttpQueryDataAvailable(hRequest, &bytesAvailable) && bytesAvailable > 0) {
        if (result.body.size() + static_cast<int>(bytesAvailable) > MAX_RESPONSE_SIZE) {
            result.errorMessage = "Response exceeded maximum permitted size (5 MB).";
            result.success = false;
            break;
        }
        QByteArray chunk(bytesAvailable, 0);
        DWORD bytesRead = 0;
        if (WinHttpReadData(hRequest, chunk.data(), bytesAvailable, &bytesRead)) {
            chunk.resize(bytesRead);
            result.body.append(chunk);
        } else {
            break;
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    result.success = (result.statusCode >= 200 && result.statusCode < 300);
    return result;
}
#endif

VocalisDeviceAuth::VocalisDeviceAuth(QObject *parent)
    : QObject(parent)
{
}

VocalisDeviceAuth::~VocalisDeviceAuth()
{
    cancelPairing();
}

void VocalisDeviceAuth::startPairing()
{
    if (m_isPairing.load()) {
        return;
    }

    stopPolling();
    m_cancelRequested.store(false);
    m_isPairing.store(true);

    emit pairingStatusChanged("Requesting pairing code from Vocalis Cloud...");

    m_pollThread = std::thread([this]() {
        QString apiBase = VocalisEndpoints::getDefaultApiUrl();
        QUrl codeUrl(apiBase + "/api/v1/auth/device/code");

        QMap<QString, QString> headers;
        headers["Content-Type"] = "application/json";

        QJsonObject reqObj;
        reqObj["client_name"] = "OBS Studio";
        QByteArray postData = QJsonDocument(reqObj).toJson(QJsonDocument::Compact);

        WinHttpResult res = performHttpRequest("POST", codeUrl, headers, postData);
        if (!res.success) {
            QString err = res.errorMessage.isEmpty()
                ? QString("HTTP %1: %2").arg(res.statusCode).arg(QString::fromUtf8(res.body))
                : res.errorMessage;
            blog(LOG_WARNING, "[VocalisAuth] Device code request failed: %s", err.toUtf8().constData());
            m_isPairing.store(false);
            QMetaObject::invokeMethod(this, [this, err]() {
                emit pairingFailed("Could not connect to Vocalis Cloud: " + err);
            }, Qt::QueuedConnection);
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(res.body);
        if (!doc.isObject()) {
            m_isPairing.store(false);
            QMetaObject::invokeMethod(this, [this]() {
                emit pairingFailed("Invalid JSON response from Vocalis Cloud.");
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
        WinHttpResult res = performHttpRequest("GET", pollUrl);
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

            // Cache avatar if provided
            QString avatarUrl = obj["avatar_url"].toString();
            if (!avatarUrl.isEmpty()) {
                WinHttpResult imgRes = performHttpRequest("GET", QUrl(avatarUrl));
                if (imgRes.success && !imgRes.body.isEmpty()) {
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
    VocalisSessionManager::clear();
    emit loggedOut();
}

void VocalisDeviceAuth::refreshProfile()
{
    VocalisSession current;
    if (!VocalisSessionManager::load(current) || current.streamerKey.isEmpty()) {
        return;
    }

    std::thread([this, current]() {
        QString apiBase = VocalisEndpoints::getDefaultApiUrl();
        QUrl url(apiBase + "/api/v1/billing/profile");
        QMap<QString, QString> headers;
        headers["Authorization"] = "Bearer " + current.streamerKey;

        WinHttpResult res = performHttpRequest("GET", url, headers);
        if (res.success) {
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

                // Cache avatar if provided
                QString avatarUrl = obj["avatar_url"].toString();
                if (!avatarUrl.isEmpty()) {
                    WinHttpResult imgRes = performHttpRequest("GET", QUrl(avatarUrl));
                    if (imgRes.success && !imgRes.body.isEmpty()) {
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

                VocalisSessionManager::save(updated);
                blog(LOG_INFO, "[VocalisAuth] Profile refreshed: balance=%.4f USD, twitch_connected=%s (@%s)",
                     newBal, updated.twitchConnected ? "true" : "false",
                     updated.twitchUsername.toUtf8().constData());

                QMetaObject::invokeMethod(this, [this, newBal, updated]() {
                    emit profileRefreshed(newBal, updated);
                }, Qt::QueuedConnection);
            }
        }
    }).detach();
}

