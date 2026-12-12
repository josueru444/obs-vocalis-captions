#include "http_client.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#else
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QEventLoop>
#include <QTimer>
#endif

namespace VocalisHttp {
#ifdef _WIN32
VocalisHttpResult performHttpRequest(const QString &verb, const QUrl &url, const QMap<QString, QString> &headers,
				     const QByteArray &postData)
{
	VocalisHttpResult result;
	if (!url.isValid()) {
		result.errorMessage = "Invalid URL";
		return result;
	}
	const QString scheme = url.scheme().toLower();
	const QString host = url.host().toLower();
	const bool localHost = host == "localhost" || host == "127.0.0.1" || host == "::1";
	if (scheme != "https" && !localHost) {
		result.errorMessage = "Refusing insecure non-local HTTP endpoint";
		return result;
	}

	HINTERNET hSession = WinHttpOpen(L"VocalisOBS/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
					 WINHTTP_NO_PROXY_BYPASS, 0);
	if (!hSession) {
		result.errorMessage = QString("Failed to init WinHTTP (code %1)").arg(GetLastError());
		return result;
	}

	// Set 5-second timeouts for resolve, connect, send, and receive to prevent UI hangs
	WinHttpSetTimeouts(hSession, 5000, 5000, 5000, 5000);

	bool isHttps = (url.scheme().toLower() == "https");
	int port = url.port(isHttps ? 443 : 80);

	HINTERNET hConnect =
		WinHttpConnect(hSession, url.host().toStdWString().c_str(), static_cast<INTERNET_PORT>(port), 0);
	if (!hConnect) {
		result.errorMessage = QString("Failed to connect to host (code %1)").arg(GetLastError());
		WinHttpCloseHandle(hSession);
		return result;
	}

	DWORD flags = isHttps ? WINHTTP_FLAG_SECURE : 0;
	QString pathAndQuery = url.path();
	if (pathAndQuery.isEmpty())
		pathAndQuery = "/";
	if (!url.query().isEmpty())
		pathAndQuery += "?" + url.query();

	HINTERNET hRequest = WinHttpOpenRequest(hConnect, verb.toStdWString().c_str(),
						pathAndQuery.toStdWString().c_str(), NULL, WINHTTP_NO_REFERER,
						WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
	if (!hRequest) {
		result.errorMessage = QString("Failed to create request (code %1)").arg(GetLastError());
		WinHttpCloseHandle(hConnect);
		WinHttpCloseHandle(hSession);
		return result;
	}

	for (auto it = headers.begin(); it != headers.end(); ++it) {
		QString headerLine = QString("%1: %2\r\n").arg(it.key(), it.value());
		std::wstring wHeader = headerLine.toStdWString();
		WinHttpAddRequestHeaders(hRequest, wHeader.c_str(), -1,
					 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
	}

	LPVOID pPostData = postData.isEmpty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)postData.constData();
	DWORD dwPostDataSize = static_cast<DWORD>(postData.size());

	BOOL bSend = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, pPostData, dwPostDataSize,
					dwPostDataSize, 0);
	if (!bSend) {
		result.errorMessage = QString("Error sending HTTP request (code %1)").arg(GetLastError());
		WinHttpCloseHandle(hRequest);
		WinHttpCloseHandle(hConnect);
		WinHttpCloseHandle(hSession);
		return result;
	}

	BOOL bRecv = WinHttpReceiveResponse(hRequest, NULL);
	if (!bRecv) {
		result.errorMessage = QString("Error receiving HTTP response (code %1)").arg(GetLastError());
		WinHttpCloseHandle(hRequest);
		WinHttpCloseHandle(hConnect);
		WinHttpCloseHandle(hSession);
		return result;
	}

	DWORD statusCode = 0;
	DWORD statusSize = sizeof(statusCode);
	WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			    WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
	result.statusCode = static_cast<int>(statusCode);

	DWORD bytesAvailable = 0;
	const int MAX_RESPONSE_SIZE = 5 * 1024 * 1024; // 5 MB maximum
	while (WinHttpQueryDataAvailable(hRequest, &bytesAvailable) && bytesAvailable > 0) {
		if (result.body.size() + static_cast<int>(bytesAvailable) > MAX_RESPONSE_SIZE) {
			result.errorMessage = "Response exceeded maximum permitted size (5 MB).";
			result.success = false;
			break;
		}
		QByteArray chunk(bytesAvailable, 0);
		DWORD bytesRead = 0;
		if (WinHttpReadData(hRequest, chunk.data(), bytesAvailable, &bytesRead)) {
			chunk.resize(bytesRead);
			result.body.append(chunk);
		} else {
			break;
		}
	}

	WinHttpCloseHandle(hRequest);
	WinHttpCloseHandle(hConnect);
	WinHttpCloseHandle(hSession);

	result.success = (result.statusCode >= 200 && result.statusCode < 300);
	return result;
}
#else
// Linux/macOS: misma firma, implementada con QtNetwork (sincrona para hilos de trabajo).
VocalisHttpResult performHttpRequest(const QString &verb, const QUrl &url, const QMap<QString, QString> &headers,
				     const QByteArray &postData)
{
	VocalisHttpResult result;
	const QString scheme = url.scheme().toLower();
	const QString host = url.host().toLower();
	const bool localHost = host == "localhost" || host == "127.0.0.1" || host == "::1";
	if (!url.isValid() || (scheme != "https" && !localHost)) {
		result.errorMessage = !url.isValid() ? "Invalid URL" : "Refusing insecure non-local HTTP endpoint";
		return result;
	}
	QNetworkAccessManager manager;
	QNetworkRequest request(url);
	for (auto it = headers.begin(); it != headers.end(); ++it) {
		request.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
	}
	if (!headers.contains("User-Agent")) {
		request.setRawHeader("User-Agent", "VocalisOBS/1.0");
	}

	QNetworkReply *reply = nullptr;
	if (verb.compare("POST", Qt::CaseInsensitive) == 0) {
		reply = manager.post(request, postData);
	} else if (verb.compare("PUT", Qt::CaseInsensitive) == 0) {
		reply = manager.put(request, postData);
	} else {
		reply = manager.get(request);
	}
	if (!reply) {
		result.errorMessage = "Failed to create network request";
		return result;
	}

	QEventLoop loop;
	QTimer timer;
	timer.setSingleShot(true);
	QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
	QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
	timer.start(15000);
	loop.exec();
	timer.stop();

	if (!reply->isFinished()) {
		reply->abort();
		result.errorMessage = "HTTP request timed out";
		reply->deleteLater();
		return result;
	}
	result.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	result.body = reply->readAll();
	// Límite 5 MB (paridad con WinHTTP) para evitar DoS por respuesta gigante
	const int MAX_HTTP_BODY = 5 * 1024 * 1024;
	if (result.body.size() > MAX_HTTP_BODY) {
		result.body.clear();
		result.success = false;
		result.errorMessage = "Response exceeded maximum permitted size (5 MB).";
		reply->deleteLater();
		return result;
	}
	if (reply->error() != QNetworkReply::NoError && (result.statusCode < 200 || result.statusCode >= 300)) {
		result.errorMessage = reply->errorString();
	}
	result.success = (result.statusCode >= 200 && result.statusCode < 300);
	reply->deleteLater();
	return result;
}
#endif

} // namespace VocalisHttp
