#include "../src/ui/twitch_subtitle_publisher.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

namespace {

TwitchCaptionEvent baseEvent()
{
	TwitchCaptionEvent event;
	event.apiBaseUrl = "http://127.0.0.1:8000";
	event.streamerKey = "voc_test_key";
	event.channelId = "1234";
	event.text = "Hola mundo";
	event.originalText = "Hola mundo";
	event.langIn = "es";
	event.effectiveLang = "es";
	event.targetLanguages = {"es"};
	event.sentenceId = 7;
	event.isFinal = true;
	event.allowOffline = false;
	event.sessionId = "sess-1";
	return event;
}

struct CapturedRequest {
	QUrl url;
	QMap<QString, QString> headers;
	QByteArray body;
};

TwitchSubtitlePublisher::Transport capturingTransport(std::vector<CapturedRequest> &captured, int statusCode,
						      const QByteArray &responseBody)
{
	return [&captured, statusCode, responseBody](const QUrl &url, const QMap<QString, QString> &headers,
						     const QByteArray &body) {
		captured.push_back({url, headers, body});
		VocalisHttp::VocalisHttpResult result;
		result.success = statusCode >= 200 && statusCode < 300;
		result.statusCode = statusCode;
		result.body = responseBody;
		return result;
	};
}

QJsonObject bodyAsJson(const QByteArray &body)
{
	return QJsonDocument::fromJson(body).object();
}

} // namespace

class PublisherTests : public QObject {
	Q_OBJECT

private slots:
	void payloadTranscriptionOnly();
	void payloadTranslatedFiltersTargets();
	void partialWithoutTranslationIsSkipped();
	void endpointUrlTrimsSlash();
	void publishSendsKeyInHeaderOnly();
	void publishAuthFailureBlocksRetries();
	void publishWithoutKeyIsRejectedLocally();
	void publishOfflineSkippedIsNotAnError();
	void enqueueCoalescesSupersededPartials();
};

void PublisherTests::payloadTranscriptionOnly()
{
	const TwitchCaptionEvent event = baseEvent();
	const QJsonObject payload = TwitchSubtitlePublisher::buildPayload(event);

	QCOMPARE(payload.value("channel_id").toString(), QString("1234"));
	QCOMPARE(payload.value("text").toString(), QString("Hola mundo"));
	QCOMPARE(payload.value("original_text").toString(), QString("Hola mundo"));
	QCOMPARE(payload.value("lang_in").toString(), QString("es"));
	QCOMPARE(payload.value("sentence_id").toInt(), 7);
	QCOMPARE(payload.value("session_id").toString(), QString("sess-1"));
	QVERIFY(payload.value("is_final").toBool());
	QVERIFY(!payload.value("allow_offline").toBool());
	QCOMPARE(payload.value("translation_status").toString(), QString("same_language"));
	QVERIFY(!payload.value("translation_pending").toBool());

	const QJsonObject translations = payload.value("translations").toObject();
	QCOMPARE(translations.value("es").toString(), QString("Hola mundo"));
	QCOMPARE(translations.size(), 1);

	const QJsonArray targets = payload.value("target_languages").toArray();
	QCOMPARE(targets.size(), 1);
	QCOMPARE(targets.at(0).toString(), QString("es"));
}

void PublisherTests::payloadTranslatedFiltersTargets()
{
	TwitchCaptionEvent event = baseEvent();
	event.text = "Hello world";
	event.effectiveLang = "en";
	event.targetLanguages = {"es", "en"};
	event.translations = {{"en", "Hello world"}, {"es", "Hola mundo"}, {"fr", "Bonjour"}};

	const QJsonObject payload = TwitchSubtitlePublisher::buildPayload(event);
	QCOMPARE(payload.value("translation_status").toString(), QString("translated"));
	QCOMPARE(payload.value("lang_in").toString(), QString("es"));
	QCOMPARE(payload.value("text").toString(), QString("Hola mundo"));
	QCOMPARE(payload.value("original_text").toString(), QString("Hola mundo"));
	QVERIFY(!payload.value("translation_pending").toBool());

	const QJsonObject translations = payload.value("translations").toObject();
	QCOMPARE(translations.value("en").toString(), QString("Hello world"));
	QCOMPARE(translations.value("es").toString(), QString("Hola mundo"));
	QVERIFY(!translations.contains("fr")); // not an allowed target

	const QJsonArray real = payload.value("translated_languages").toArray();
	QCOMPARE(real.size(), 1);
	QCOMPARE(real.at(0).toString(), QString("en"));
}

void PublisherTests::partialWithoutTranslationIsSkipped()
{
	TwitchCaptionEvent event = baseEvent();
	event.isFinal = false;
	event.targetLanguages = {"es", "en"};
	event.translations = {{"es", "Hola"}};
	event.text = "Hola";

	const QJsonObject payload = TwitchSubtitlePublisher::buildPayload(event);
	QCOMPARE(payload.value("translation_status").toString(), QString("skipped_partial"));
	QVERIFY(payload.value("translation_pending").toBool());
}

void PublisherTests::endpointUrlTrimsSlash()
{
	QCOMPARE(TwitchSubtitlePublisher::endpointUrl("http://127.0.0.1:8000/").toString(),
		 QString("http://127.0.0.1:8000/api/v1/twitch/local-subtitles"));
	QCOMPARE(TwitchSubtitlePublisher::endpointUrl("https://api.example.com").toString(),
		 QString("https://api.example.com/api/v1/twitch/local-subtitles"));
}

void PublisherTests::publishSendsKeyInHeaderOnly()
{
	std::vector<CapturedRequest> captured;
	TwitchSubtitlePublisher publisher(capturingTransport(
		captured, 200, R"({"status":"success","broadcasted":true,"broadcast_reason":"ok"})"));

	const int status = publisher.publishNow(baseEvent());
	QCOMPARE(status, 200);
	QCOMPARE(publisher.state(), QString("ready"));
	QCOMPARE(publisher.reason(), QString("ok"));

	QCOMPARE(captured.size(), size_t{1});
	QCOMPARE(captured[0].headers.value("X-Streamer-Key"), QString("voc_test_key"));
	QCOMPARE(captured[0].headers.value("Content-Type"), QString("application/json"));
	QVERIFY(!captured[0].body.contains("voc_test_key"));
	QVERIFY(!captured[0].url.toString().contains("voc_test_key"));
	QCOMPARE(captured[0].url.toString(), QString("http://127.0.0.1:8000/api/v1/twitch/local-subtitles"));
	QCOMPARE(bodyAsJson(captured[0].body).value("text").toString(), QString("Hola mundo"));
}

void PublisherTests::publishAuthFailureBlocksRetries()
{
	std::vector<CapturedRequest> captured;
	TwitchSubtitlePublisher publisher(capturingTransport(captured, 401, R"({"detail":"nope"})"));

	QCOMPARE(publisher.publishNow(baseEvent()), 401);
	QCOMPARE(publisher.state(), QString("error"));
	QCOMPARE(publisher.reason(), QString("auth"));
	QVERIFY(publisher.authBlocked());

	// Partials must not be retried against the network while blocked...
	TwitchCaptionEvent partial = baseEvent();
	partial.isFinal = false;
	QCOMPARE(publisher.publishNow(partial), 403);
	QCOMPARE(captured.size(), size_t{1});

	// ...but a final retries once (e.g. after signing in again), and a
	// repeated failure blocks the key again.
	QCOMPARE(publisher.publishNow(baseEvent()), 401);
	QCOMPARE(captured.size(), size_t{2});
	QVERIFY(publisher.authBlocked());
}

void PublisherTests::publishWithoutKeyIsRejectedLocally()
{
	std::vector<CapturedRequest> captured;
	TwitchSubtitlePublisher publisher(capturingTransport(captured, 200, "{}"));

	TwitchCaptionEvent event = baseEvent();
	event.streamerKey.clear();
	QCOMPARE(publisher.publishNow(event), 401);
	QCOMPARE(publisher.state(), QString("error"));
	QCOMPARE(publisher.reason(), QString("not_signed_in"));
	QVERIFY(captured.empty());
}

void PublisherTests::publishOfflineSkippedIsNotAnError()
{
	std::vector<CapturedRequest> captured;
	TwitchSubtitlePublisher publisher(capturingTransport(
		captured, 200, R"({"status":"success","broadcasted":false,"broadcast_reason":"offline_skipped"})"));

	QCOMPARE(publisher.publishNow(baseEvent()), 200);
	QCOMPARE(publisher.state(), QString("ready"));
	QCOMPARE(publisher.reason(), QString("offline_skipped"));
}

void PublisherTests::enqueueCoalescesSupersededPartials()
{
	std::vector<CapturedRequest> captured;
	TwitchSubtitlePublisher publisher(
		[&captured](const QUrl &, const QMap<QString, QString> &, const QByteArray &body) {
			captured.push_back({QUrl(), {}, body});
			VocalisHttp::VocalisHttpResult result;
			result.success = true;
			result.statusCode = 200;
			result.body = R"({"broadcasted":true,"broadcast_reason":"ok"})";
			return result;
		});
	publisher.setMinIntervalMs(0);

	TwitchCaptionEvent partial1 = baseEvent();
	partial1.isFinal = false;
	partial1.text = "Ho";
	partial1.originalText = "Ho";
	TwitchCaptionEvent partial2 = partial1;
	partial2.text = "Hol";
	partial2.originalText = "Hol";
	TwitchCaptionEvent finalEvent = baseEvent();
	finalEvent.text = "Hola";
	finalEvent.originalText = "Hola";

	publisher.enqueue(partial1);
	publisher.enqueue(partial2); // supersedes partial1 (same sentence)
	publisher.enqueue(finalEvent);
	QCOMPARE(publisher.pendingCount(), size_t{2});

	publisher.start();
	QTRY_VERIFY_WITH_TIMEOUT(captured.size() >= 2, 3000);
	publisher.stop();

	QCOMPARE(captured.size(), size_t{2});
	QCOMPARE(bodyAsJson(captured[0].body).value("text").toString(), QString("Hol"));
	QCOMPARE(bodyAsJson(captured[1].body).value("text").toString(), QString("Hola"));
	QVERIFY(bodyAsJson(captured[1].body).value("is_final").toBool());
}

QTEST_MAIN(PublisherTests)
#include "publisher_tests.moc"
