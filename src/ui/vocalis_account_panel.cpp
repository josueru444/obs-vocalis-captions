#include "vocalis_account_panel.h"
#include "m3_theme.h"
#include "translator_controls.h"
#include "vector_icons.h"
#include "vocalis_device_auth.h"
#include "../vocalis_endpoints.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QToolButton *iconAction(QWidget *parent, const QIcon &icon, const QString &tooltip,
                        const QString &objectName)
{
    auto *button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setIcon(icon);
    button->setIconSize(QSize(18, 18));
    button->setFixedSize(32, 32);
    button->setToolTip(tooltip);
    button->setAccessibleName(tooltip);
    button->setFocusPolicy(Qt::StrongFocus);
    return button;
}

} // namespace

VocalisAccountActions::VocalisAccountActions(VocalisDeviceAuth &auth, QWidget *parent)
    : QWidget(parent), m_auth(auth)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_stack = new QStackedWidget(this);
    m_stack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    root->addWidget(m_stack);

    const QColor actionColor(M3Theme::ColorOnSurfaceVariant);

    auto *signedOutPage = new QWidget(m_stack);
    auto *signedOut = new QHBoxLayout(signedOutPage);
    signedOut->setContentsMargins(0, 0, 0, 0);
    signedOut->setSpacing(6);
    m_signIn = new QPushButton("Sign in to Vocalis", signedOutPage);
    m_signIn->setObjectName("primary");
    m_signIn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_signIn->setMinimumHeight(36);
    m_signIn->setIcon(VectorIcons::iconVocalis(QColor(M3Theme::ColorOnPrimary), 18));
    signedOut->addWidget(m_signIn, 1);
    m_stack->addWidget(signedOutPage);

    auto *pairingPage = new QWidget(m_stack);
    auto *pairing = new QHBoxLayout(pairingPage);
    pairing->setContentsMargins(0, 0, 0, 0);
    pairing->setSpacing(6);
    m_openBrowser = new QPushButton("Open browser", pairingPage);
    m_openBrowser->setObjectName("primary");
    m_openBrowser->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_openBrowser->setMinimumHeight(36);
    m_cancel = new QPushButton("Cancel", pairingPage);
    m_cancel->setObjectName("danger");
    m_cancel->setToolTip("Cancel pairing");
    m_cancel->setAccessibleName("Cancel pairing");
    pairing->addWidget(m_openBrowser, 1);
    pairing->addWidget(m_cancel);
    m_stack->addWidget(pairingPage);

    auto *signedInPage = new QWidget(m_stack);
    auto *signedIn = new QHBoxLayout(signedInPage);
    signedIn->setContentsMargins(0, 0, 0, 0);
    signedIn->setSpacing(6);
    // Labeled tonal button instead of a lone icon: the action reads at a
    // glance and anchors the footer row next to the circular sign-out.
    m_dashboard = new QPushButton(signedInPage);
    m_dashboard->setText("Dashboard");
    m_dashboard->setIcon(VectorIcons::iconDashboard(QColor(M3Theme::ColorOnSecondaryContainer), 18));
    m_dashboard->setMinimumHeight(32);
    m_dashboard->setToolTip("Open dashboard");
    m_dashboard->setAccessibleName("Open dashboard");
    m_signOut = iconAction(signedInPage, VectorIcons::iconLogout(actionColor, 18), "Sign out",
                           "accountActionDanger");
    signedIn->addWidget(m_dashboard);
    signedIn->addWidget(m_signOut);
    signedIn->addStretch();
    m_stack->addWidget(signedInPage);

    connect(m_signIn, &QPushButton::clicked, &m_auth, &VocalisDeviceAuth::startPairing);
    connect(m_cancel, &QPushButton::clicked, &m_auth, &VocalisDeviceAuth::cancelPairing);
    connect(m_openBrowser, &QPushButton::clicked, this, [this] {
        if (!TranslatorControls::openWebPage(m_auth.verificationUrl()))
            QMessageBox::warning(this, "Sign in", "Could not open browser");
    });
    connect(m_dashboard, &QPushButton::clicked, this, [this] {
        if (!TranslatorControls::openWebPage(VocalisEndpoints::getDashboardWebUrl()))
            QMessageBox::warning(this, "Dashboard", "Could not open dashboard");
    });
    connect(m_signOut, &QToolButton::clicked, this, [this] {
        const auto answer = QMessageBox::question(this, "Sign out", "Sign out of Vocalis Captions?",
                                                   QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes)
            m_auth.logout();
    });

    connect(&m_auth, &VocalisDeviceAuth::pairingStatusChanged, this, &VocalisAccountActions::refresh);
    connect(&m_auth, &VocalisDeviceAuth::pairingCodeReady, this, &VocalisAccountActions::refresh);
    connect(&m_auth, &VocalisDeviceAuth::pairingFailed, this, &VocalisAccountActions::refresh);
    connect(&m_auth, &VocalisDeviceAuth::pairingSuccess, this, &VocalisAccountActions::refresh);
    connect(&m_auth, &VocalisDeviceAuth::profileRefreshed, this, &VocalisAccountActions::refresh);
    connect(&m_auth, &VocalisDeviceAuth::loggedOut, this, &VocalisAccountActions::refresh);
    refresh();
}

void VocalisAccountActions::refresh()
{
    VocalisSession session;
    const bool signedIn = VocalisSessionManager::load(session) && !session.streamerKey.isEmpty();
    const bool pairing = m_auth.isPairing();

    if (pairing) {
        m_stack->setCurrentIndex(1);
        m_openBrowser->setEnabled(!m_auth.verificationUrl().isEmpty());
    } else if (signedIn) {
        m_stack->setCurrentIndex(2);
    } else {
        m_stack->setCurrentIndex(0);
    }
}

VocalisAccountPanel::VocalisAccountPanel(VocalisDeviceAuth &auth, QWidget *parent, bool includeActions,
                                         bool compact)
    : QWidget(parent), m_auth(auth), m_compact(compact)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(compact ? 4 : 8);

    const int avatarSize = compact ? 28 : 32;
    m_identity = new QWidget(this);
    auto *identity = new QHBoxLayout(m_identity);
    identity->setContentsMargins(0, 0, 0, 0);
    identity->setSpacing(compact ? 8 : 10);
    m_avatar = new QLabel(m_identity);
    m_avatar->setFixedSize(avatarSize, avatarSize);
    identity->addWidget(m_avatar);
    QBoxLayout *details = nullptr;
    if (compact) {
        auto *row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        details = row;
    } else {
        auto *column = new QVBoxLayout();
        column->setSpacing(1);
        details = column;
    }
    m_name = new QLabel(m_identity);
    m_name->setObjectName("accountName");
    m_name->setTextFormat(Qt::PlainText);
    m_name->setWordWrap(!compact);
    m_balance = new QLabel(m_identity);
    m_balance->setObjectName("secondary");
    details->addWidget(m_name);
    details->addWidget(m_balance);
    if (compact)
        details->addStretch();
    identity->addLayout(details, 1);
    layout->addWidget(m_identity);

    m_status = new QLabel(this);
    m_status->setObjectName("secondary");
    m_status->setTextFormat(Qt::PlainText);
    m_status->setWordWrap(!compact);
    layout->addWidget(m_status);

    m_code = new QLabel(this);
    m_code->setObjectName(compact ? "pairingCodeCompact" : "pairingCode");
    m_code->setTextFormat(Qt::PlainText);
    m_code->setAlignment(Qt::AlignCenter);
    m_code->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    if (compact) {
        m_code->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        auto *codeRow = new QHBoxLayout();
        codeRow->setContentsMargins(0, 0, 0, 0);
        codeRow->setSpacing(0);
        codeRow->addWidget(m_code);
        codeRow->addStretch(1);
        layout->addLayout(codeRow);
    } else {
        layout->addWidget(m_code);
    }

    if (includeActions)
        layout->addWidget(new VocalisAccountActions(m_auth, this));

    connect(&m_auth, &VocalisDeviceAuth::pairingStatusChanged, this, [this] {
        m_status->clear();
        refresh();
    });
    connect(&m_auth, &VocalisDeviceAuth::pairingCodeReady, this, &VocalisAccountPanel::refresh);
    connect(&m_auth, &VocalisDeviceAuth::pairingFailed, this, [this] {
        m_status->setText("Sign-in failed");
        refresh();
    });
    connect(&m_auth, &VocalisDeviceAuth::pairingSuccess, this, [this] {
        m_status->clear();
        refresh();
    });
    connect(&m_auth, &VocalisDeviceAuth::profileRefreshed, this, &VocalisAccountPanel::refresh);
    connect(&m_auth, &VocalisDeviceAuth::loggedOut, this, [this] {
        m_status->clear();
        refresh();
    });
    refresh();
}

bool VocalisAccountPanel::hasMessage() const
{
    return m_status && !m_status->text().isEmpty();
}

void VocalisAccountPanel::refresh()
{
    VocalisSession session;
    const bool signedIn = VocalisSessionManager::load(session) && !session.streamerKey.isEmpty();
    const bool pairing = m_auth.isPairing();
    const QString code = m_auth.pairingCode();

    if (signedIn) {
        m_avatar->setPixmap(VocalisSessionManager::getCircularAvatar(m_compact ? 28 : 32));
        const auto name = session.displayName.isEmpty() ? session.email : session.displayName;
        m_name->setText(name.isEmpty() ? QString("Vocalis account") : name);
        // Balance/minutes are intentionally not shown in the plugin; the
        // Vocalis dashboard is the place for account credit details.
        m_balance->clear();
        m_balance->setVisible(false);
    }
    m_identity->setVisible(signedIn && !pairing);

    const QString requesting = QStringLiteral("Requesting code…");
    const QString enterCode = m_compact
        ? QStringLiteral("Enter code in browser")
        : QStringLiteral("Enter this code in the browser to finish signing in.");
    const QString signedOutHint = QStringLiteral("Sign in below to use Vocalis captions.");
    m_code->setText(code);
    m_code->setVisible(pairing && !code.isEmpty());
    if (pairing && code.isEmpty())
        m_status->setText(requesting);
    else if (pairing)
        m_status->setText(enterCode);
    else if (!signedIn && !m_compact && m_status->text().isEmpty())
        m_status->setText(signedOutHint);
    else if (signedIn &&
             (m_status->text() == requesting || m_status->text() == enterCode ||
              m_status->text() == signedOutHint))
        m_status->clear();
    m_status->setVisible(!m_status->text().isEmpty());
}
