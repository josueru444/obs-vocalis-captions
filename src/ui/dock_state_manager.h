#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <obs-module.h>

class DockStateManager {
public:
    static QJsonObject load()
    {
        QFile file(configPath());
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QJsonDocument::fromJson(file.readAll()).object();
    }

    static void saveFilter(const QString &uuid, const QString &name)
    {
        const auto path = configPath();
        if (uuid.isEmpty() || path.isEmpty())
            return;

        auto state = load();
        state["last_selected_filter_uuid"] = uuid;
        state["last_selected_filter"] = name;
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            const auto data = QJsonDocument(state).toJson(QJsonDocument::Compact);
            if (file.write(data) == data.size())
                file.commit();
        }
    }

private:
    static QString configPath()
    {
        char *path = obs_module_config_path("dock_state.json");
        const QString result = QString::fromUtf8(path);
        bfree(path);
        return result;
    }
};
