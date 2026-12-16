#include "twitch_oauth_manager.h"
#include "twitch_credentials.h"
#include "twitch_session_manager.h"
#include "../ai_audio_filter.h"

#include <QUrl>
#include <QUrlQuery>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUuid>
#include <QRegularExpression>
#include <obs-module.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#include <thread>
#pragma comment(lib, "winhttp.lib")
#else
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QEventLoop>
#include <QTimer>
#include <thread>
#endif

TwitchOAuthManager::TwitchOAuthManager(QObject *parent)
    : QObject(parent),
      m_tcpServer(new QTcpServer(this))
{
    connect(m_tcpServer, &QTcpServer::newConnection, this, &TwitchOAuthManager::onNewConnection);
}

TwitchOAuthManager::~TwitchOAuthManager()
{
    stopServer();
}

bool TwitchOAuthManager::isLoggedIn() const
{
    return !m_channelId.trimmed().isEmpty();
}

void TwitchOAuthManager::setCredentials(const QString &channelId, const QString &displayName,
                                        const QString &login, const QString &accessToken)
{
    m_channelId = channelId.trimmed();
    m_displayName = displayName.trimmed();
    m_login = login.trimmed();
    m_accessToken = accessToken.trimmed();
}

void TwitchOAuthManager::logout()
{
    stopServer();
    m_channelId.clear();
    m_displayName.clear();
    m_login.clear();
    m_accessToken.clear();
    m_isAuthenticating = false;

    emit loggedOut();
    emit statusChanged("Not logged in with Twitch");
}

void TwitchOAuthManager::cancelLogin()
{
    stopServer();
    m_isAuthenticating = false;
    emit statusChanged("Sign-in canceled");
}

void TwitchOAuthManager::stopServer()
{
    if (m_tcpServer && m_tcpServer->isListening()) {
        m_tcpServer->close();
    }
}

void TwitchOAuthManager::startLogin()
{
    QString clientId = QString::fromUtf8(VOCALIS_TWITCH_CLIENT_ID).trimmed();

    if (clientId.isEmpty()) {
        blog(LOG_WARNING, "[TwitchOAuth] Client ID not configured in twitch_credentials.h");
        emit loginFailed(
            "Twitch Client ID is missing.\n\n"
            "You must configure your Client ID in:\n"
            "src/ui/twitch_credentials.h\n\n"
            "To get one, register at https://dev.twitch.tv/console/apps"
        );
        return;
    }

    // Stop any previous server if active
    stopServer();

    quint16 port = static_cast<quint16>(VOCALIS_TWITCH_REDIRECT_PORT);
    if (!m_tcpServer->listen(QHostAddress::LocalHost, port)) {
        QString errorMsg = QString("Failed to start local server on port %1 (%2). "
                                   "Please verify no other application is using this port.")
                               .arg(port)
                               .arg(m_tcpServer->errorString());
        blog(LOG_ERROR, "[TwitchOAuth] %s", errorMsg.toUtf8().constData());
        emit loginFailed(errorMsg);
        return;
    }

    m_isAuthenticating = true;
    m_expectedState = QUuid::createUuid().toString(QUuid::WithoutBraces);

    emit statusChanged("Waiting for browser authorization...");

    // Build Twitch authorization URL with implicit grant flow (response_type=token)
    QUrl authUrl("https://id.twitch.tv/oauth2/authorize");
    QUrlQuery query;
    query.addQueryItem("client_id", clientId);
    query.addQueryItem("redirect_uri", QString::fromUtf8(VOCALIS_TWITCH_REDIRECT_URI));
    query.addQueryItem("response_type", "token");
    query.addQueryItem("scope", QString::fromUtf8(VOCALIS_TWITCH_SCOPES));
    query.addQueryItem("state", m_expectedState);
    query.addQueryItem("force_verify", "true");
    authUrl.setQuery(query);

    blog(LOG_INFO, "[TwitchOAuth] Opening browser for Twitch authorization on port %d", port);
    QDesktopServices::openUrl(authUrl);
}

void TwitchOAuthManager::sendRedirectTrampoline(QTcpSocket *socket)
{
    QString html = 
        "<!DOCTYPE html>"
        "<html lang=\"en\">"
        "<head>"
        "  <meta charset=\"utf-8\">"
        "  <title>Connecting to Vocalis...</title>"
        "  <style>"
        "    body { background-color: #0e0e10; color: #efeff1; font-family: sans-serif; display: flex; align-items: center; justify-content: center; height: 100vh; margin: 0; }"
        "    .card { background-color: #18181b; border: 1px solid #9146ff; border-radius: 12px; padding: 36px 48px; max-width: 460px; text-align: center; box-shadow: 0 10px 30px rgba(0,0,0,0.6); }"
        "    h1 { color: #bf94ff; font-size: 20px; margin: 0 0 10px 0; font-weight: 700; }"
        "    p { color: #adadb8; font-size: 14px; margin: 0; line-height: 1.5; }"
        "  </style>"
        "</head>"
        "<body>"
        "  <div class=\"card\">"
        "    <h1>Authenticating with Twitch...</h1>"
        "    <p>Completing account link, please wait a moment...</p>"
        "  </div>"
        "  <script>"
        "    if (window.location.hash) {"
        "      var hash = window.location.hash.substring(1);"
        "      window.location.href = '/token?' + hash;"
        "    } else if (window.location.search) {"
        "      window.location.href = '/token' + window.location.search;"
        "    } else {"
        "      document.querySelector('h1').innerText = 'Authorization Error';"
        "      document.querySelector('p').innerText = 'No authentication data received from Twitch. You can close this tab and try again in OBS.';"
        "    }"
        "  </script>"
        "</body>"
        "</html>";

    QByteArray bodyUtf8 = html.toUtf8();
    QString httpResponse = QString(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %1\r\n"
        "Connection: close\r\n"
        "\r\n"
    ).arg(bodyUtf8.size());

    socket->write(httpResponse.toUtf8());
    socket->write(bodyUtf8);
    socket->flush();
}

void TwitchOAuthManager::onNewConnection()
{
    QTcpSocket *socket = m_tcpServer->nextPendingConnection();
    if (!socket) return;

    connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
        QByteArray requestData = socket->readAll();
        QString requestStr = QString::fromUtf8(requestData);

        // Extraer la primera línea HTTP: ej. GET /callback HTTP/1.1 o GET /token?access_token=... HTTP/1.1
        int firstLineEnd = requestStr.indexOf("\r\n");
        if (firstLineEnd == -1) firstLineEnd = requestStr.indexOf("\n");
        QString firstLine = (firstLineEnd != -1) ? requestStr.left(firstLineEnd) : requestStr;

        QRegularExpression regex(R"(GET\s+(\S+)\s+HTTP)");
        QRegularExpressionMatch match = regex.match(firstLine);

        if (!match.hasMatch()) {
            sendHttpResponse(socket, false, "Invalid HTTP request");
            socket->disconnectFromHost();
            return;
        }

        // Validate Host header to mitigate DNS Rebinding attacks and cross-origin CSRF requests
        QRegularExpression hostRegex(R"((?mi)^Host:\s*([^\r\n]+))");
        QRegularExpressionMatch hostMatch = hostRegex.match(requestStr);
        if (hostMatch.hasMatch()) {
            QString hostVal = hostMatch.captured(1).trimmed().toLower();
            quint16 port = static_cast<quint16>(VOCALIS_TWITCH_REDIRECT_PORT);
            QString expectedHost1 = QString("localhost:%1").arg(port);
            QString expectedHost2 = QString("127.0.0.1:%1").arg(port);
            if (hostVal != expectedHost1 && hostVal != expectedHost2 && hostVal != "localhost" && hostVal != "127.0.0.1") {
                blog(LOG_WARNING, "[TwitchOAuth] Unauthorized Host header in HTTP request: %s", hostVal.toUtf8().constData());
                sendHttpResponse(socket, false, "Unauthorized Host");
                socket->disconnectFromHost();
                return;
            }
        }

        QString rawPath = match.captured(1);
        QUrl url("http://localhost" + rawPath);
        QUrlQuery query(url.query());

        // Case 1: Twitch redirects to /callback (hash fragment resides in the browser)
        if (url.path() == "/callback") {
            if (query.hasQueryItem("error")) {
                QString error = query.queryItemValue("error");
                QString errorDesc = query.queryItemValue("error_description");
                blog(LOG_WARNING, "[TwitchOAuth] Error returned by Twitch: %s (%s)",
                     error.toUtf8().constData(), errorDesc.toUtf8().constData());

                sendHttpResponse(socket, false, "Twitch authorization was canceled or denied.");
                socket->disconnectFromHost();
                stopServer();
                m_isAuthenticating = false;
                emit loginFailed("Authorization denied or canceled by user on Twitch.");
                return;
            }

            // Send trampoline script that extracts window.location.hash and redirects to /token?...
            sendRedirectTrampoline(socket);
            socket->disconnectFromHost();
            return;
        }

        // Case 2: Trampoline script forwards parameters to /token?access_token=...&state=...
        if (url.path() == "/token") {
            if (query.hasQueryItem("error")) {
                QString error = query.queryItemValue("error");
                QString errorDesc = query.queryItemValue("error_description");
                blog(LOG_WARNING, "[TwitchOAuth] Error received in /token: %s (%s)",
                     error.toUtf8().constData(), errorDesc.toUtf8().constData());

                sendHttpResponse(socket, false, "Twitch authorization was canceled or denied.");
                socket->disconnectFromHost();
                stopServer();
                m_isAuthenticating = false;
                emit loginFailed("Authorization denied or canceled by user on Twitch.");
                return;
            }

            QString returnedToken = query.queryItemValue("access_token");
            QString returnedState = query.queryItemValue("state");

            if (returnedState != m_expectedState) {
                blog(LOG_ERROR, "[TwitchOAuth] CSRF state mismatch");
                sendHttpResponse(socket, false, "Security validation error (CSRF state mismatch).");
                socket->disconnectFromHost();
                stopServer();
                m_isAuthenticating = false;
                emit loginFailed("CSRF security check failed in Twitch response.");
                return;
            }

            if (returnedToken.isEmpty()) {
                sendHttpResponse(socket, false, "Access token not found in response.");
                socket->disconnectFromHost();
                stopServer();
                m_isAuthenticating = false;
                emit loginFailed("No access token was received from Twitch.");
                return;
            }

            // Success response to streamer browser
            sendHttpResponse(socket, true, "Twitch connection successful. You can close this tab and return to OBS Studio.");
            socket->disconnectFromHost();
            stopServer();

            emit statusChanged("Fetching Twitch profile...");

            // Proceed to fetch user profile with access_token
            fetchUserProfile(returnedToken);
            return;
        }

        // Any other unexpected path
        sendHttpResponse(socket, false, "Path not found.");
        socket->disconnectFromHost();
    });
}

void TwitchOAuthManager::sendHttpResponse(QTcpSocket *socket, bool success, const QString &message)
{
    QString pageTitle = success ? "Connection Successful - Vocalis Captions" : "Connection Error - Vocalis Captions";
    QString accentColor = success ? "#9146ff" : "#e74c3c";
    QString titleColor = success ? "#bf94ff" : "#ff6b6b";

    QString htmlBody = QString(
        "<!DOCTYPE html>"
        "<html lang=\"en\">"
        "<head>"
        "  <meta charset=\"utf-8\">"
        "  <title>%1</title>"
        "  <style>"
        "    body { background-color: #0e0e10; color: #efeff1; font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, Helvetica, Arial, sans-serif; display: flex; align-items: center; justify-content: center; height: 100vh; margin: 0; }"
        "    .card { background-color: #18181b; border: 1px solid %2; border-radius: 12px; padding: 36px 48px; max-width: 460px; text-align: center; box-shadow: 0 10px 30px rgba(0,0,0,0.6); }"
        "    h1 { color: %3; font-size: 22px; margin-top: 0; margin-bottom: 12px; font-weight: 700; }"
        "    p { color: #adadb8; font-size: 15px; line-height: 1.5; margin: 0; }"
        "  </style>"
        "</head>"
        "<body>"
        "  <div class=\"card\">"
        "    <h1>%1</h1>"
        "    <p>%4</p>"
        "  </div>"
        "</body>"
        "</html>"
    ).arg(pageTitle, accentColor, titleColor, message);

    QByteArray bodyUtf8 = htmlBody.toUtf8();
    QString httpResponse = QString(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %1\r\n"
        "Connection: close\r\n"
        "\r\n"
    ).arg(bodyUtf8.size());

    socket->write(httpResponse.toUtf8());
    socket->write(bodyUtf8);
    socket->flush();
}

struct WinHttpResponse {
    bool success = false;
    int statusCode = 0;
    QByteArray body;
    QString errorMessage;
};

#ifdef _WIN32
static WinHttpResponse performWinHttpRequest(const QString &verb, const QUrl &url,
                                             const QMap<QString, QString> &headers = QMap<QString, QString>(),
                                             const QByteArray &postData = QByteArray())
{
    WinHttpResponse result;
    HINTERNET hSession = WinHttpOpen(L"Vocalis-OBS/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        result.errorMessage = QString("Failed to initialize WinHttp (code %1)").arg(GetLastError());
        return result;
    }

    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));

    std::wstring host = url.host().toStdWString();
    INTERNET_PORT port = static_cast<INTERNET_PORT>(url.port(url.scheme().toLower() == "https" ? 443 : 80));

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), port, 0);
    if (!hConnect) {
        result.errorMessage = QString("Failed to connect to server %1 (code %2)").arg(url.host()).arg(GetLastError());
        WinHttpCloseHandle(hSession);
        return result;
    }

    std::wstring pathWithQuery = url.path().toStdWString();
    if (url.hasQuery()) {
        pathWithQuery += L"?" + url.query(QUrl::FullyEncoded).toStdWString();
    }

    DWORD flags = (url.scheme().toLower() == "https") ? WINHTTP_FLAG_SECURE : 0;
    std::wstring wVerb = verb.toStdWString();

    HINTERNET hRequest = WinHttpOpenRequest(hConnect,
                                           wVerb.c_str(),
                                           pathWithQuery.c_str(),
                                           NULL,
                                           WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                                           flags);
    if (!hRequest) {
        result.errorMessage = QString("Failed to create HTTP request (code %1)").arg(GetLastError());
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
        result.errorMessage = QString("Error sending HTTPS request (code %1)").arg(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    BOOL bRecv = WinHttpReceiveResponse(hRequest, NULL);
    if (!bRecv) {
        result.errorMessage = QString("Error receiving HTTPS response (code %1)").arg(GetLastError());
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
    while (WinHttpQueryDataAvailable(hRequest, &bytesAvailable) && bytesAvailable > 0) {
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

#else
// Linux/macOS: synchronous HTTP via QtNetwork (QNetworkAccessManager + QEventLoop).
// Se usa solo desde hilos de trabajo (fetchUserProfile/sync), no desde el hilo UI.
static WinHttpResponse performWinHttpRequest(const QString &verb, const QUrl &url,
                                             const QMap<QString, QString> &headers = QMap<QString, QString>(),
                                             const QByteArray &postData = QByteArray())
{
    WinHttpResponse result;
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        request.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    }
    // User-Agent equivalente al de Windows
    if (!headers.contains("User-Agent")) {
        request.setRawHeader("User-Agent", "Vocalis-OBS/1.0");
    }

    QNetworkReply *reply = nullptr;
    if (verb.compare("POST", Qt::CaseInsensitive) == 0) {
        reply = manager.post(request, postData);
    } else if (verb.compare("PUT", Qt::CaseInsensitive) == 0) {
        reply = manager.put(request, postData);
    } else {
        reply = manager.get(request);
    }
    if (!reply) {
        result.errorMessage = "Failed to create network request";
        return result;
    }

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(15000);
    loop.exec();
    timer.stop();

    if (!reply->isFinished()) {
        reply->abort();
        result.errorMessage = "HTTP request timed out";
        reply->deleteLater();
        return result;
    }
    result.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    result.body = reply->readAll();
    if (reply->error() != QNetworkReply::NoError && (result.statusCode < 200 || result.statusCode >= 300)) {
        result.errorMessage = reply->errorString();
    }
    result.success = (result.statusCode >= 200 && result.statusCode < 300);
    reply->deleteLater();
    return result;
}
#endif

bool TwitchOAuthManager::syncWithVocalisBackend(const QString &accessToken, QString &outStreamerKey, double &outBalance)
{
    QString wsUrl;
    obs_source_t *source = get_active_filter_source();
    if (source) {
        obs_data_t *settings = obs_source_get_settings(source);
        if (settings) {
            wsUrl = QString::fromUtf8(obs_data_get_string(settings, "ws_url")).trimmed();
            obs_data_release(settings);
        }
    }

    QString baseUrl = "http://127.0.0.1:8000";
    if (!wsUrl.isEmpty()) {
        QUrl parsed(wsUrl);
        if (parsed.isValid() && !parsed.host().isEmpty()) {
            QString scheme = parsed.scheme().toLower();
            QString httpScheme = (scheme == "wss") ? "https" : "http";
            int port = parsed.port();
            if (port <= 0) {
                port = (httpScheme == "https") ? 443 : 80;
            }
            baseUrl = QString("%1://%2:%3").arg(httpScheme, parsed.host()).arg(port);
        }
    }

    QUrl authUrl(baseUrl + "/api/v1/auth/obs-twitch-login");
    QJsonObject authReqObj;
    authReqObj["twitch_access_token"] = accessToken.trimmed();
    QJsonDocument authReqDoc(authReqObj);

    QMap<QString, QString> authHeaders;
    authHeaders["Content-Type"] = "application/json";
    authHeaders["Authorization"] = "Bearer " + accessToken.trimmed();

    WinHttpResponse authRes = performWinHttpRequest("POST", authUrl, authHeaders, authReqDoc.toJson(QJsonDocument::Compact));
    if (authRes.success) {
        QJsonDocument authDoc = QJsonDocument::fromJson(authRes.body);
        if (authDoc.isObject()) {
            QJsonObject resObj = authDoc.object();
            outStreamerKey = resObj["streamer_key"].toString();
            outBalance = resObj["credit_balance"].toDouble();
            blog(LOG_INFO, "[TwitchOAuth] Vocalis auto-login successful: user_id=%s, streamer_key=%s..., balance=%.4f USD",
                 resObj["user_id"].toString().toUtf8().constData(),
                 outStreamerKey.left(12).toUtf8().constData(),
                 outBalance);
            return true;
        }
    }
    blog(LOG_WARNING, "[TwitchOAuth] Could not connect to Vocalis Central Backend (%s, HTTP %d: %s)",
         authUrl.toString().toUtf8().constData(), authRes.statusCode,
         authRes.errorMessage.isEmpty() ? QString::fromUtf8(authRes.body).toUtf8().constData() : authRes.errorMessage.toUtf8().constData());
    return false;
}

void TwitchOAuthManager::fetchUserProfile(const QString &accessToken)
{
    QString clientId = QString::fromUtf8(VOCALIS_TWITCH_CLIENT_ID).trimmed();

    std::thread([this, accessToken, clientId]() {
        // 1. Fetch channel info using access token and Client-Id
        QUrl usersUrl("https://api.twitch.tv/helix/users");
        QMap<QString, QString> userHeaders;
        userHeaders["Authorization"] = QString("Bearer %1").arg(accessToken);
        userHeaders["Client-Id"] = clientId;

        WinHttpResponse userRes = performWinHttpRequest("GET", usersUrl, userHeaders);
        if (!userRes.success) {
            QString err = QString("Error fetching Twitch channel profile (HTTP %1): %2")
                              .arg(userRes.statusCode)
                              .arg(userRes.errorMessage.isEmpty() ? QString::fromUtf8(userRes.body) : userRes.errorMessage);
            blog(LOG_ERROR, "[TwitchOAuth] %s", err.toUtf8().constData());
            QMetaObject::invokeMethod(this, [this, err]() {
                m_isAuthenticating = false;
                emit loginFailed(err);
            }, Qt::QueuedConnection);
            return;
        }

        QJsonDocument userDoc = QJsonDocument::fromJson(userRes.body);
        if (!userDoc.isObject() || !userDoc.object().contains("data") || !userDoc.object()["data"].isArray()) {
            QMetaObject::invokeMethod(this, [this]() {
                m_isAuthenticating = false;
                emit loginFailed("Unexpected format when fetching channel data from Twitch Helix.");
            }, Qt::QueuedConnection);
            return;
        }

        QJsonArray dataArray = userDoc.object()["data"].toArray();
        if (dataArray.isEmpty() || !dataArray[0].isObject()) {
            QMetaObject::invokeMethod(this, [this]() {
                m_isAuthenticating = false;
                emit loginFailed("No profile found associated with this Twitch account.");
            }, Qt::QueuedConnection);
            return;
        }

        QJsonObject userObj = dataArray[0].toObject();
        QString channelId = userObj["id"].toString();
        QString login = userObj["login"].toString();
        QString displayName = userObj["display_name"].toString();
        QString profileImageUrl = userObj["profile_image_url"].toString();

        if (channelId.isEmpty()) {
            QMetaObject::invokeMethod(this, [this]() {
                m_isAuthenticating = false;
                emit loginFailed("Twitch channel ID was empty.");
            }, Qt::QueuedConnection);
            return;
        }

        // 2. Cache streamer avatar locally
        if (!profileImageUrl.isEmpty()) {
            QUrl avatarUrl(profileImageUrl);
            WinHttpResponse imgRes = performWinHttpRequest("GET", avatarUrl);
            if (imgRes.success && !imgRes.body.isEmpty()) {
                QString avatarPath = TwitchSessionManager::getAvatarPath();
                if (!avatarPath.isEmpty()) {
                    QFileInfo fi(avatarPath);
                    QDir().mkpath(fi.absolutePath());
                    QFile imgFile(avatarPath);
                    if (imgFile.open(QIODevice::WriteOnly)) {
                        imgFile.write(imgRes.body);
                        imgFile.close();
                        blog(LOG_INFO, "[TwitchOAuth] Twitch avatar cached locally: %s", avatarPath.toUtf8().constData());
                    }
                }
            }
        }

        // 3. Auto-provision account in Vocalis Central Backend and obtain Streamer Key
        QString vocalisStreamerKey;
        double vocalisBalance = 0.0;
        bool vocalisOk = syncWithVocalisBackend(accessToken, vocalisStreamerKey, vocalisBalance);
        if (vocalisOk && !vocalisStreamerKey.isEmpty()) {
            QString gCh, gUser, gTok, gLangs, exKey;
            double exBal = 0.0;
            bool gEnabled = false;
            TwitchSessionManager::load(gCh, gUser, gTok, gLangs, gEnabled, exKey, exBal);
            TwitchSessionManager::save(channelId, displayName.isEmpty() ? login : displayName,
                                      accessToken, gLangs, gEnabled, vocalisStreamerKey, vocalisBalance);
        }

        // 4. Notify on main thread
        QMetaObject::invokeMethod(this, [this, channelId, displayName, login, accessToken, vocalisStreamerKey, vocalisBalance]() {
            m_channelId = channelId;
            m_displayName = displayName;
            m_login = login;
            m_accessToken = accessToken;
            m_isAuthenticating = false;

            blog(LOG_INFO, "[TwitchOAuth] Login successful: channel_id=%s, login=%s, display_name=%s, has_vocalis_key=%s, balance=%.4f",
                 m_channelId.toUtf8().constData(), m_login.toUtf8().constData(), m_displayName.toUtf8().constData(),
                 vocalisStreamerKey.isEmpty() ? "no" : "yes", vocalisBalance);

            emit loginSuccess(m_channelId, m_displayName, m_login, m_accessToken, vocalisStreamerKey, vocalisBalance);
            emit statusChanged(QString("Connected as @%1").arg(m_displayName));
        }, Qt::QueuedConnection);

    }).detach();
}

