#pragma once

#include <QString>
#include <QUrl>

// Include optional local secrets header if available (excluded from Git in .gitignore)
// Este es el lugar MAS SEGURO para URLs de produccion en dev local:
// copia vocalis_secrets_local.h.example a vocalis_secrets_local.h (untracked)
// y pon ahi tus URLs. Nunca commitees ese archivo.
#if __has_include("vocalis_secrets_local.h")
#undef VOCALIS_DEFAULT_WS_URL
#undef VOCALIS_DEFAULT_API_URL
#undef VOCALIS_PAIRING_WEB_URL
#undef VOCALIS_DEFAULT_DASHBOARD_URL
#include "vocalis_secrets_local.h"
#endif

// Defaults seguros para builds open-source: localhost, sin secretos.
// Se sobreescriben con -D de CMake (CI con GitHub Secrets) o con el .h local.
#ifndef VOCALIS_DEFAULT_WS_URL
#define VOCALIS_DEFAULT_WS_URL "ws://127.0.0.1:8000/ws/audio"
#endif

#ifndef VOCALIS_DEFAULT_API_URL
#define VOCALIS_DEFAULT_API_URL "http://127.0.0.1:8000"
#endif

#ifndef VOCALIS_PAIRING_WEB_URL
#define VOCALIS_PAIRING_WEB_URL "http://localhost:3000/dashboard/pair"
#endif

#ifndef VOCALIS_DEFAULT_DASHBOARD_URL
#define VOCALIS_DEFAULT_DASHBOARD_URL "http://localhost:3000/dashboard"
#endif

class VocalisEndpoints {
public:
    static QString getDefaultWsUrl()
    {
        return QString::fromUtf8(VOCALIS_DEFAULT_WS_URL).trimmed();
    }

    static QString getDefaultApiUrl()
    {
        return QString::fromUtf8(VOCALIS_DEFAULT_API_URL).trimmed();
    }

    static QString getDashboardWebUrl(const QString &section = QString())
    {
        QString base = QString::fromUtf8(VOCALIS_DEFAULT_DASHBOARD_URL).trimmed();
        while (base.endsWith('/')) {
            base.chop(1);
        }
        QString trimmedSection = section.trimmed();
        while (trimmedSection.startsWith('/')) {
            trimmedSection.remove(0, 1);
        }
        if (trimmedSection.isEmpty()) {
            return base;
        }
        return base + "/" + trimmedSection;
    }

    static QString getPairingWebUrl(const QString &userCode = QString())
    {
        QString base = QString::fromUtf8(VOCALIS_PAIRING_WEB_URL).trimmed();
        if (userCode.trimmed().isEmpty()) {
            return base;
        }
        if (base.contains("?")) {
            return QString("%1&code=%2").arg(base, QUrl::toPercentEncoding(userCode.trimmed()));
        } else {
            return QString("%1?code=%2").arg(base, QUrl::toPercentEncoding(userCode.trimmed()));
        }
    }
};
