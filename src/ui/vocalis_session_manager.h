#pragma once

#include <QString>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaType>
#include <QPixmap>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include "vector_icons.h"
#include <obs-module.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

struct VocalisSession {
    QString userId;
    QString displayName;
    QString email;
    QString streamerKey;
    double creditBalance = 0.0;
    QString operatingMode = "vocalis"; // "vocalis", "local", "custom"

    // Connected accounts (e.g. Twitch)
    bool twitchConnected = false;
    QString twitchChannelId;
    QString twitchUsername;
    bool twitchBroadcastEnabled = true;
    QString twitchTargetLangs = "en,fr,pt,ja";
    bool allowOffline = false;

    // Custom Server configuration
    QString customWsUrl;
    QString customWsToken;
};

Q_DECLARE_METATYPE(VocalisSession)

class VocalisSessionManager {
public:
    static QString encryptToken(const QString &plain)
    {
        if (plain.isEmpty()) return QString();
#ifdef _WIN32
        QByteArray plainBytes = plain.toUtf8();
        DATA_BLOB inBlob;
        inBlob.pbData = reinterpret_cast<BYTE*>(plainBytes.data());
        inBlob.cbData = static_cast<DWORD>(plainBytes.size());

        DATA_BLOB outBlob;
        if (CryptProtectData(&inBlob, L"VocalisDataKey", NULL, NULL, NULL, 0, &outBlob)) {
            QByteArray cipher(reinterpret_cast<const char*>(outBlob.pbData), static_cast<int>(outBlob.cbData));
            LocalFree(outBlob.pbData);
            return QString::fromLatin1(cipher.toBase64());
        }
        return plain;
#else
        return plain;
#endif
    }

    static QString decryptToken(const QString &cipherBase64)
    {
        if (cipherBase64.isEmpty()) return QString();
#ifdef _WIN32
        QByteArray cipher = QByteArray::fromBase64(cipherBase64.toLatin1());
        if (cipher.isEmpty()) return cipherBase64;
        DATA_BLOB inBlob;
        inBlob.pbData = reinterpret_cast<BYTE*>(cipher.data());
        inBlob.cbData = static_cast<DWORD>(cipher.size());

        DATA_BLOB outBlob;
        if (CryptUnprotectData(&inBlob, NULL, NULL, NULL, NULL, 0, &outBlob)) {
            QByteArray plain(reinterpret_cast<const char*>(outBlob.pbData), static_cast<int>(outBlob.cbData));
            LocalFree(outBlob.pbData);
            return QString::fromUtf8(plain);
        }
        return cipherBase64;
#else
        return cipherBase64;
#endif
    }

    static QString getConfigPath()
    {
        char *path = obs_module_config_path("vocalis_session.json");
        if (!path) return QString();
        QString res = QString::fromUtf8(path);
        bfree(path);
        return res;
    }

    static QString getLegacyConfigPath()
    {
        char *path = obs_module_config_path("twitch_session.json");
        if (!path) return QString();
        QString res = QString::fromUtf8(path);
        bfree(path);
        return res;
    }

    static QString getAvatarPath()
    {
        char *path = obs_module_config_path("vocalis_avatar.png");
        if (!path) return QString();
        QString res = QString::fromUtf8(path);
        bfree(path);
        return res;
    }

    static bool load(VocalisSession &session)
    {
        QString path = getConfigPath();
        if (path.isEmpty() || !QFile::exists(path)) {
            // Check for legacy migration from twitch_session.json
            QString legacyPath = getLegacyConfigPath();
            if (!legacyPath.isEmpty() && QFile::exists(legacyPath)) {
                QFile legFile(legacyPath);
                if (legFile.open(QIODevice::ReadOnly)) {
                    QJsonDocument legDoc = QJsonDocument::fromJson(legFile.readAll());
                    legFile.close();
                    if (legDoc.isObject()) {
                        QJsonObject legObj = legDoc.object();
                        session.twitchChannelId = legObj["channel_id"].toString();
                        session.twitchUsername = legObj["username"].toString();
                        session.displayName = legObj["username"].toString();
                        session.streamerKey = decryptToken(legObj["streamer_key"].toString());
                        session.creditBalance = legObj.contains("credit_balance") ? legObj["credit_balance"].toDouble() : 0.0;
                        session.twitchTargetLangs = legObj["target_langs"].toString();
                        session.twitchBroadcastEnabled = legObj["twitch_enabled"].toBool();
                        session.twitchConnected = !session.twitchChannelId.trimmed().isEmpty();
                        session.operatingMode = "vocalis";
                        save(session);
                        return true;
                    }
                }
            }
            return false;
        }

        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return false;

        QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        file.close();

        if (!doc.isObject()) return false;
        QJsonObject obj = doc.object();

        session.userId = obj["user_id"].toString();
        session.displayName = obj["display_name"].toString();
        session.email = obj["email"].toString();
        session.streamerKey = decryptToken(obj["streamer_key"].toString());
        session.creditBalance = obj.contains("credit_balance") ? obj["credit_balance"].toDouble() : 0.0;
        session.operatingMode = obj.value("operating_mode").toString("vocalis");

        session.twitchConnected = obj["twitch_connected"].toBool();
        session.twitchChannelId = obj["twitch_channel_id"].toString();
        session.twitchUsername = obj["twitch_username"].toString();
        session.twitchBroadcastEnabled = obj.value("twitch_broadcast_enabled").toBool(true);
        session.twitchTargetLangs = obj.value("twitch_target_langs").toString("en,fr,pt,ja");
        session.allowOffline = obj["allow_offline"].toBool();

        session.customWsUrl = obj["custom_ws_url"].toString();
        session.customWsToken = decryptToken(obj["custom_ws_token"].toString());

        return !session.streamerKey.trimmed().isEmpty() || !session.userId.trimmed().isEmpty();
    }

    static bool save(const VocalisSession &session)
    {
        QString path = getConfigPath();
        if (path.isEmpty()) return false;

        QFileInfo fi(path);
        QDir().mkpath(fi.absolutePath());

        QJsonObject obj;
        obj["user_id"] = session.userId.trimmed();
        obj["display_name"] = session.displayName.trimmed();
        obj["email"] = session.email.trimmed();
        if (!session.streamerKey.trimmed().isEmpty()) {
            obj["streamer_key"] = encryptToken(session.streamerKey.trimmed());
        }
        obj["credit_balance"] = session.creditBalance;
        obj["operating_mode"] = session.operatingMode;

        obj["twitch_connected"] = session.twitchConnected;
        obj["twitch_channel_id"] = session.twitchChannelId.trimmed();
        obj["twitch_username"] = session.twitchUsername.trimmed();
        obj["twitch_broadcast_enabled"] = session.twitchBroadcastEnabled;
        obj["twitch_target_langs"] = session.twitchTargetLangs.trimmed();
        obj["allow_offline"] = session.allowOffline;

        obj["custom_ws_url"] = session.customWsUrl.trimmed();
        if (!session.customWsToken.trimmed().isEmpty()) {
            obj["custom_ws_token"] = encryptToken(session.customWsToken.trimmed());
        }

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) return false;

        QJsonDocument doc(obj);
        file.write(doc.toJson(QJsonDocument::Indented));
        file.close();
        QFile::setPermissions(path,
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        return true;
    }

    static bool isLoggedIn()
    {
        VocalisSession s;
        if (load(s)) {
            return !s.streamerKey.trimmed().isEmpty();
        }
        return false;
    }

    static QString getStoredStreamerKey()
    {
        VocalisSession s;
        if (load(s)) {
            return s.streamerKey;
        }
        return QString();
    }

    static double getStoredCreditBalance()
    {
        VocalisSession s;
        if (load(s)) {
            return s.creditBalance;
        }
        return 0.0;
    }

    static QPixmap getCircularAvatar(int size = 26, const QColor &borderColor = QColor("#a855f7"))
    {
        QString avatarPath = getAvatarPath();
        QPixmap srcPixmap;
        bool hasAvatar = (!avatarPath.isEmpty() && QFile::exists(avatarPath) && srcPixmap.load(avatarPath));

        int renderSize = size * 2;
        QPixmap target(renderSize, renderSize);
        target.fill(Qt::transparent);

        QPainter painter(&target);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

        // Circular clipping
        QPainterPath clipPath;
        clipPath.addEllipse(2.0, 2.0, renderSize - 4.0, renderSize - 4.0);
        painter.setClipPath(clipPath);

        if (hasAvatar) {
            painter.drawPixmap(QRect(0, 0, renderSize, renderSize),
                               srcPixmap.scaled(renderSize, renderSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
        } else {
            painter.fillRect(0, 0, renderSize, renderSize, QColor("#1e1b2e"));
            QPixmap vocLogo = VectorIcons::iconVocalis(QColor("#c084fc"), renderSize * 0.6).pixmap(renderSize * 0.6, renderSize * 0.6);
            painter.drawPixmap(QRect(renderSize * 0.2, renderSize * 0.2, renderSize * 0.6, renderSize * 0.6), vocLogo);
        }

        painter.setClipping(false);

        // Circular border
        QPen pen(borderColor, 2.0);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(1.5, 1.5, renderSize - 3.0, renderSize - 3.0));

        target.setDevicePixelRatio(2.0);
        return target;
    }

    static void clear()
    {
        QString path = getConfigPath();
        if (!path.isEmpty() && QFile::exists(path)) {
            QFile::remove(path);
        }
        QString legacy = getLegacyConfigPath();
        if (!legacy.isEmpty() && QFile::exists(legacy)) {
            QFile::remove(legacy);
        }
        QString avatarPath = getAvatarPath();
        if (!avatarPath.isEmpty() && QFile::exists(avatarPath)) {
            QFile::remove(avatarPath);
        }
    }
};
