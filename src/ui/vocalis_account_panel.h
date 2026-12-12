#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QStackedWidget;
class QToolButton;
class VocalisDeviceAuth;

class VocalisAccountActions : public QWidget {
public:
    explicit VocalisAccountActions(VocalisDeviceAuth &auth, QWidget *parent = nullptr);

private:
    void refresh();

    VocalisDeviceAuth &m_auth;
    QStackedWidget *m_stack{};
    QPushButton *m_signIn{};
    QPushButton *m_openBrowser{};
    QPushButton *m_cancel{};
    QPushButton *m_dashboard{};
    QToolButton *m_signOut{};
};

class VocalisAccountPanel : public QWidget {
public:
    explicit VocalisAccountPanel(VocalisDeviceAuth &auth, QWidget *parent = nullptr,
                                 bool includeActions = true, bool compact = false);

    bool hasMessage() const;

private:
    void refresh();

    VocalisDeviceAuth &m_auth;
    bool m_compact{};
    QWidget *m_identity{};
    QLabel *m_avatar{};
    QLabel *m_name{};
    QLabel *m_balance{};
    QLabel *m_status{};
    QLabel *m_code{};
};
