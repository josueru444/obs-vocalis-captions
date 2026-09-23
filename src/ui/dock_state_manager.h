#pragma once

#include <QString>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <obs-module.h>

class DockStateManager {
public:
    static QString getConfigPath()
    {
        char *path = obs_module_config_path("dock_state.json");
        if (!path) return QString();
        QString res = QString::fromUtf8(path);
        bfree(path);
        return res;
    }

    static QString getSelectedFilterName()
    {
        QString path = getConfigPath();
        if (path.isEmpty() || !QFile::exists(path)) return QString();

        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return QString();

        QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        file.close();

        if (!doc.isObject()) return QString();
        return doc.object()["last_selected_filter"].toString();
    }

    static void setSelectedFilterName(const QString &filterName)
    {
        if (filterName.trimmed().isEmpty()) return;
        QString path = getConfigPath();
        if (path.isEmpty()) return;

        QFileInfo fi(path);
        QDir().mkpath(fi.absolutePath());

        QJsonObject obj;
        QFile readFile(path);
        if (readFile.open(QIODevice::ReadOnly)) {
            QJsonDocument doc = QJsonDocument::fromJson(readFile.readAll());
            readFile.close();
            if (doc.isObject()) {
                obj = doc.object();
            }
        }

        obj["last_selected_filter"] = filterName.trimmed();

        QFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            QJsonDocument doc(obj);
            file.write(doc.toJson(QJsonDocument::Indented));
            file.close();
        }
    }
};
