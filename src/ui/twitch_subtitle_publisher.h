#pragma once

// Publishes already-transcribed captions (local Whisper or a custom server)
// to the Vocalis backend endpoint POST /api/v1/twitch/local-subtitles.
// That endpoint creates NO billing session and runs no STT/LLM: the only
// credential required is the Vocalis account session (streamer key), sent
// exclusively in the X-Streamer-Key header.
//
// The publisher owns a worker thread with a bounded queue. Partials for the
// same sentence are coalesced (only the newest is kept) and posts are
// throttled so they stay under the backend rate limit (60/minute). The
// transcription worker therefore never blocks on HTTP.

#include "http_client.h"

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

struct TwitchCaptionEvent {
	QString apiBaseUrl;    // e.g. VocalisEndpoints::getDefaultApiUrl()
	QString streamerKey;   // Vocalis account session key (header only)
	QString channelId;     // linked Twitch channel id ("default" if unknown)
	QString text;          // effective caption text (what the viewer reads)
	QString originalText;  // spoken-language text; empty -> text
	QString langIn;        // spoken language code (lowercase ISO)
	QString effectiveLang; // language of `text`
	QStringList targetLanguages;
	QMap<QString, QString> translations;
	qint64 sentenceId{1};
	bool isFinal{true};
	bool allowOffline{false};
	QString sessionId;
	QString translationStatus; // optional override; computed when empty
	int retryCount{0};
};

class TwitchSubtitlePublisher {
public:
	using Transport = std::function<VocalisHttp::VocalisHttpResult(const QUrl &, const QMap<QString, QString> &,
								       const QByteArray &)>;

	explicit TwitchSubtitlePublisher(Transport transport = nullptr);
	~TwitchSubtitlePublisher();

	TwitchSubtitlePublisher(const TwitchSubtitlePublisher &) = delete;
	TwitchSubtitlePublisher &operator=(const TwitchSubtitlePublisher &) = delete;

	void start();
	void stop();

	void enqueue(TwitchCaptionEvent event);

	// Synchronous single publish on the calling thread (used by the worker
	// thread and by unit tests). Returns the HTTP status code, or 0 when the
	// event was rejected locally (empty text / missing key / auth blocked).
	int publishNow(const TwitchCaptionEvent &event);

	static QUrl endpointUrl(const QString &apiBaseUrl);
	static QJsonObject buildPayload(const TwitchCaptionEvent &event);
	static QString computeTranslationStatus(const TwitchCaptionEvent &event, const QStringList &targets,
						const QMap<QString, QString> &translations);

	QString state() const;  // idle | publishing | ready | error
	QString reason() const; // broadcast_reason or a short error code
	bool authBlocked() const;
	size_t pendingCount() const;

	void setMinIntervalMs(int ms) { m_minIntervalMs.store(ms); }

private:
	void workerLoop();
	void setState(const QString &state, const QString &reason);
	bool isAuthBlockedFor(const QString &streamerKey) const;

	Transport m_transport;
	std::thread m_thread;
	std::atomic<bool> m_running{false};
	std::atomic<bool> m_started{false};
	std::atomic<int> m_minIntervalMs{950};
	std::atomic<qint64> m_lastPublishMs{0};

	mutable std::mutex m_mutex;
	std::condition_variable m_cv;
	std::deque<TwitchCaptionEvent> m_queue;

	mutable std::mutex m_stateMutex;
	QString m_state{"idle"};
	QString m_reason;
	bool m_authBlocked{false};
	QString m_blockedKey;
};
