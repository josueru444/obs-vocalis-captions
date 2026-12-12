#pragma once

#include <QString>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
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

class TwitchSessionManager {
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
        if (CryptProtectData(&inBlob, L"VocalisTwitchToken", NULL, NULL, NULL, 0, &outBlob)) {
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
        // Fallback transparent: si la clave era texto claro legado, devolverla tal cual
        return cipherBase64;
#else
        return cipherBase64;
#endif
    }

    static QString getConfigPath()
    {
        char *path = obs_module_config_path("twitch_session.json");
        if (!path) return QString();
        QString res = QString::fromUtf8(path);
        bfree(path);
        return res;
    }

    static QString getAvatarPath()
    {
        char *path = obs_module_config_path("twitch_avatar.png");
        if (!path) return QString();
        QString res = QString::fromUtf8(path);
        bfree(path);
        return res;
    }

    static bool load(QString &channelId, QString &username, QString &accessToken, QString &targetLangs, bool &twitchEnabled, QString &streamerKey, double &creditBalance)
    {
        QString path = getConfigPath();
        if (path.isEmpty() || !QFile::exists(path)) return false;

        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return false;

        QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        file.close();

        if (!doc.isObject()) return false;
        QJsonObject obj = doc.object();

        channelId = obj["channel_id"].toString();
        username = obj["username"].toString();
        accessToken = decryptToken(obj["access_token"].toString());
        targetLangs = obj["target_langs"].toString();
        twitchEnabled = obj["twitch_enabled"].toBool();
        streamerKey = decryptToken(obj["streamer_key"].toString());
        creditBalance = obj.contains("credit_balance") ? obj["credit_balance"].toDouble() : 0.0;

        return !channelId.trimmed().isEmpty();
    }

    static bool load(QString &channelId, QString &username, QString &accessToken, QString &targetLangs, bool &twitchEnabled)
    {
        QString dummyKey;
        double dummyBalance = 0.0;
        return load(channelId, username, accessToken, targetLangs, twitchEnabled, dummyKey, dummyBalance);
    }

    static bool save(const QString &channelId, const QString &username, const QString &accessToken, const QString &targetLangs, bool twitchEnabled, const QString &streamerKey = QString(), double creditBalance = -1.0)
    {
        QString path = getConfigPath();
        if (path.isEmpty()) return false;

        double finalBalance = creditBalance;
        QString finalKey = streamerKey;
        if (QFile::exists(path) && (creditBalance < 0.0 || streamerKey.isEmpty())) {
            QFile existingFile(path);
            if (existingFile.open(QIODevice::ReadOnly)) {
                QJsonDocument existingDoc = QJsonDocument::fromJson(existingFile.readAll());
                existingFile.close();
                if (existingDoc.isObject()) {
                    QJsonObject exObj = existingDoc.object();
                    if (finalBalance < 0.0 && exObj.contains("credit_balance")) {
                        finalBalance = exObj["credit_balance"].toDouble();
                    }
                    if (finalKey.isEmpty() && exObj.contains("streamer_key")) {
                        finalKey = decryptToken(exObj["streamer_key"].toString());
                    }
                }
            }
        }
        if (finalBalance < 0.0) finalBalance = 0.0;

        QFileInfo fi(path);
        QDir().mkpath(fi.absolutePath());

        QJsonObject obj;
        obj["channel_id"] = channelId.trimmed();
        obj["username"] = username.trimmed();
        obj["access_token"] = encryptToken(accessToken.trimmed());
        obj["target_langs"] = targetLangs.trimmed();
        obj["twitch_enabled"] = twitchEnabled;
        if (!finalKey.trimmed().isEmpty()) {
            obj["streamer_key"] = encryptToken(finalKey.trimmed());
        }
        obj["credit_balance"] = finalBalance;

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) return false;

        QJsonDocument doc(obj);
        file.write(doc.toJson(QJsonDocument::Indented));
        file.close();
        QFile::setPermissions(path,
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        return true;
    }

    static QString getStoredStreamerKey()
    {
        QString ch, user, tok, langs, key;
        double bal = 0.0;
        bool en = false;
        if (load(ch, user, tok, langs, en, key, bal)) {
            return key;
        }
        return QString();
    }

    static double getStoredCreditBalance()
    {
        QString ch, user, tok, langs, key;
        double bal = 0.0;
        bool en = false;
        if (load(ch, user, tok, langs, en, key, bal)) {
            return bal;
        }
        return 0.0;
    }

    static QPixmap getCircularAvatar(int size = 26, const QColor &borderColor = QColor("#9146ff"))
    {
        QString avatarPath = getAvatarPath();
        QPixmap srcPixmap;
        bool hasAvatar = (!avatarPath.isEmpty() && QFile::exists(avatarPath) && srcPixmap.load(avatarPath));

        int renderSize = size * 2; // Render in 2x for sharp DPI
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
            painter.drawPixmap(QRect(0, 0, renderSize, renderSize), srcPixmap.scaled(renderSize, renderSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
        } else {
            painter.fillRect(0, 0, renderSize, renderSize, QColor("#1f1a3a"));
            QPixmap twitchIcon = VectorIcons::iconTwitch(QColor("#a970ff"), renderSize * 0.6).pixmap(renderSize * 0.6, renderSize * 0.6);
            painter.drawPixmap(QRect(renderSize * 0.2, renderSize * 0.2, renderSize * 0.6, renderSize * 0.6), twitchIcon);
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
        QString avatarPath = getAvatarPath();
        if (!avatarPath.isEmpty() && QFile::exists(avatarPath)) {
            QFile::remove(avatarPath);
        }
    }
};
