#pragma once

// Shared synchronous HTTP client used by VocalisDeviceAuth and
// TwitchSubtitlePublisher. One implementation per platform behind the same
// signature: WinHTTP on Windows, QNetworkAccessManager on Linux/macOS.
// Safe to capture from a std::thread (blocking call, no GUI thread affinity).
// Only HTTPS endpoints are accepted, except loopback (localhost/127.0.0.1/::1)
// which may use HTTP for local development.

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QUrl>

namespace VocalisHttp {

struct VocalisHttpResult {
	bool success{false};
	int statusCode{0};
	QByteArray body;
	QString errorMessage;
};

VocalisHttpResult performHttpRequest(const QString &verb, const QUrl &url, const QMap<QString, QString> &headers = {},
				     const QByteArray &postData = QByteArray());

} // namespace VocalisHttp
