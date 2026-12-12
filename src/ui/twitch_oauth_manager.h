#pragma once

#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

class TwitchOAuthManager : public QObject {
    Q_OBJECT

public:
    explicit TwitchOAuthManager(QObject *parent = nullptr);
    ~TwitchOAuthManager() override;

    // Inicia el proceso de autenticación abriendo el navegador y levantando el servidor local
    void startLogin();

    // Cancela cualquier intento de login en curso
    void cancelLogin();

    // Cierra la sesión y limpia las credenciales
    void logout();

    // Comprueba si hay una sesión activa
    bool isLoggedIn() const;

    // Getters de información de la cuenta
    QString getChannelId() const { return m_channelId; }
    QString getDisplayName() const { return m_displayName; }
    QString getLogin() const { return m_login; }
    QString getAccessToken() const { return m_accessToken; }

    // Restaura credenciales previamente guardadas en OBS settings
    void setCredentials(const QString &channelId, const QString &displayName,
                        const QString &login = QString(), const QString &accessToken = QString());

    // Sincroniza el token de Twitch con el Backend Central de Vocalis
    static bool syncWithVocalisBackend(const QString &accessToken, QString &outStreamerKey, double &outBalance);

signals:
    // Emitido cuando el login completa con éxito y se obtienen los datos del streamer
    void loginSuccess(const QString &channelId, const QString &displayName,
                      const QString &login, const QString &accessToken,
                      const QString &streamerKey = QString(), double creditBalance = 0.0);

    // Emitido si ocurre un error durante el proceso (cancelado, timeout, credenciales inválidas)
    void loginFailed(const QString &errorMessage);

    // Emitido para notificar cambios de estado en la interfaz
    void statusChanged(const QString &statusText);

    // Emitido al cerrar sesión
    void loggedOut();

private slots:
    void onNewConnection();

private:
    void stopServer();
    void fetchUserProfile(const QString &accessToken);
    void sendRedirectTrampoline(QTcpSocket *socket);
    void sendHttpResponse(QTcpSocket *socket, bool success, const QString &message);

    QTcpServer *m_tcpServer{nullptr};

    QString m_expectedState;
    QString m_channelId;
    QString m_displayName;
    QString m_login;
    QString m_accessToken;
    bool m_isAuthenticating{false};
};
