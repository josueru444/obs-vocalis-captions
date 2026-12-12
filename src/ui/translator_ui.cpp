#include "translator_ui.h"
#include "m3_theme.h"
#include <QString>
#include <QFont>

// Function declared in ai_audio_filter.cpp to get real-time status
extern std::string get_filter_connection_status(void* data);

TranslatorUI::TranslatorUI(ai_filter_data* filter_data, QWidget *parent)
    : QDialog(parent), m_filter_data(filter_data)
{
    setWindowTitle("Translator Status");
    resize(420, 260);
    setStyleSheet(M3Theme::getDialogStylesheet());

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(16);

    QLabel* titleLabel = new QLabel("Translator Control Panel", this);
    QFont titleFont = titleLabel->font();
    titleFont.setPointSize(14);
    titleFont.setBold(true);
    titleLabel->setFont(titleFont);
    titleLabel->setStyleSheet(QString("color: %1; margin-bottom: 4px;").arg(M3Theme::ColorOnSurface));
    layout->addWidget(titleLabel);

    m_statusLabel = new QLabel("Status: Initializing...", this);
    QFont statusFont = m_statusLabel->font();
    statusFont.setPointSize(11);
    m_statusLabel->setFont(statusFont);
    m_statusLabel->setStyleSheet(
        QString("color: %1; padding: 12px; background-color: %2; border: 1px solid %3; border-radius: 12px;")
            .arg(M3Theme::ColorOnSurfaceVariant, M3Theme::ColorSurfaceContainer, M3Theme::ColorOutlineVariant));
    layout->addWidget(m_statusLabel);

    layout->addStretch();

    m_closeButton = new QPushButton("Close", this);
    m_closeButton->setStyleSheet(M3Theme::styleFilledButton());
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::accept);
    layout->addWidget(m_closeButton);

    // Setup timer for real-time updates (every 500ms)
    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, &TranslatorUI::updateStatus);
    m_timer->start(500);

    // Initial update
    updateStatus();
}

TranslatorUI::~TranslatorUI()
{
}

void TranslatorUI::updateStatus()
{
    if (m_filter_data) {
        std::string status = get_filter_connection_status(m_filter_data);
        m_statusLabel->setText(QString::fromStdString("Status: " + status));
    }
}
