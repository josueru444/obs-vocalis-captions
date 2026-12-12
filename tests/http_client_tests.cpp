#include "../src/ui/http_client.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include <chrono>
#include <future>

class HttpClientTests : public QObject {
	Q_OBJECT

private slots:
	void rejectsRemoteHttp();
	void rejectsInvalidUrl();
	void loopbackHttpRoundTrip();
};

void HttpClientTests::rejectsRemoteHttp()
{
	const VocalisHttp::VocalisHttpResult result =
		VocalisHttp::performHttpRequest("GET", QUrl("http://example.com/api"));
	QVERIFY(!result.success);
	QCOMPARE(result.statusCode, 0);
	QVERIFY(result.errorMessage.contains("insecure", Qt::CaseInsensitive));
}

void HttpClientTests::rejectsInvalidUrl()
{
	const VocalisHttp::VocalisHttpResult result = VocalisHttp::performHttpRequest("GET", QUrl("::::not a url"));
	QVERIFY(!result.success);
	QCOMPARE(result.statusCode, 0);
}

void HttpClientTests::loopbackHttpRoundTrip()
{
	QTcpServer server;
	QVERIFY(server.listen(QHostAddress::LocalHost, 0));
	const quint16 port = server.serverPort();

	connect(&server, &QTcpServer::newConnection, &server, [&server] {
		QTcpSocket *socket = server.nextPendingConnection();
		if (!socket)
			return;
		connect(socket, &QTcpSocket::readyRead, socket, [socket] {
			socket->readAll();
			const QByteArray response(
				"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 11\r\n"
				"Connection: close\r\n\r\n{\"ok\":true}");
			socket->write(response);
			socket->disconnectFromHost();
		});
	});

	const QUrl url(QString("http://127.0.0.1:%1/api/v1/ping").arg(port));
	auto request = std::async(std::launch::async, [url] { return VocalisHttp::performHttpRequest("GET", url); });
	QTRY_VERIFY_WITH_TIMEOUT(request.wait_for(std::chrono::seconds(0)) == std::future_status::ready, 4000);
	const VocalisHttp::VocalisHttpResult result = request.get();
	QVERIFY2(result.success, qPrintable(result.errorMessage));
	QCOMPARE(result.statusCode, 200);
	QVERIFY(result.body.contains("\"ok\":true"));
}

QTEST_MAIN(HttpClientTests)
#include "http_client_tests.moc"
