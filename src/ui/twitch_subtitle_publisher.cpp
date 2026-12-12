#include "twitch_subtitle_publisher.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>

namespace {

constexpr size_t kMaxQueue = 64;
constexpr int kMaxTextLength = 500;

QString normalizedLang(const QString &value, const QString &fallback)
{
	QString lang = value.trimmed().toLower();
	if (lang.isEmpty())
		lang = fallback.trimmed().toLower();
	return lang;
}

QStringList normalizedTargets(const QStringList &values, const QString &langIn)
{
	QStringList out;
	for (const QString &value : values) {
		const QString lang = value.trimmed().toLower();
		if (!lang.isEmpty() && !out.contains(lang))
			out.append(lang);
	}
	if (out.isEmpty())
		out.append(langIn);
	return out;
}

bool isKnownStatus(const QString &status)
{
	return status == "translated" || status == "cached" || status == "same_language" ||
	       status == "skipped_partial" || status == "fallback_error";
}

} // namespace

TwitchSubtitlePublisher::TwitchSubtitlePublisher(Transport transport)
	: m_transport(transport ? std::move(transport)
				: [](const QUrl &url, const QMap<QString, QString> &headers, const QByteArray &body) {
					  return VocalisHttp::performHttpRequest("POST", url, headers, body);
				  })
{
}

TwitchSubtitlePublisher::~TwitchSubtitlePublisher()
{
	stop();
}

void TwitchSubtitlePublisher::start()
{
	bool expected = false;
	if (!m_started.compare_exchange_strong(expected, true))
		return;
	m_running.store(true);
	m_thread = std::thread([this] { workerLoop(); });
}

void TwitchSubtitlePublisher::stop()
{
	m_running.store(false);
	{
		std::lock_guard<std::mutex> lock(m_mutex);
	}
	m_cv.notify_all();
	if (m_thread.joinable())
		m_thread.join();
	m_started.store(false);
}

void TwitchSubtitlePublisher::setState(const QString &state, const QString &reason)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	m_state = state;
	m_reason = reason;
}

QString TwitchSubtitlePublisher::state() const
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return m_state;
}

QString TwitchSubtitlePublisher::reason() const
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return m_reason;
}

bool TwitchSubtitlePublisher::authBlocked() const
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return m_authBlocked;
}

bool TwitchSubtitlePublisher::isAuthBlockedFor(const QString &streamerKey) const
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return m_authBlocked && !streamerKey.isEmpty() && streamerKey == m_blockedKey;
}

size_t TwitchSubtitlePublisher::pendingCount() const
{
	std::lock_guard<std::mutex> lock(m_mutex);
	return m_queue.size();
}

QUrl TwitchSubtitlePublisher::endpointUrl(const QString &apiBaseUrl)
{
	QString base = apiBaseUrl.trimmed();
	while (base.endsWith('/'))
		base.chop(1);
	return QUrl(base + "/api/v1/twitch/local-subtitles");
}

QString TwitchSubtitlePublisher::computeTranslationStatus(const TwitchCaptionEvent &event, const QStringList &targets,
							  const QMap<QString, QString> &translations)
{
	const QString declared = event.translationStatus.trimmed().toLower();
	if (isKnownStatus(declared)) {
		// Coherence: a partial without any real translation cannot claim to
		// be translated (mirrors the dashboard client).
		if (!event.isFinal) {
			const QString langIn = normalizedLang(event.langIn, event.effectiveLang);
			const bool transcriptionOnly = std::all_of(targets.begin(), targets.end(),
								   [&langIn](const QString &t) { return t == langIn; });
			const bool hasReal = std::any_of(targets.begin(), targets.end(), [&](const QString &t) {
				return t != langIn && translations.value(t).trimmed() != "";
			});
			if (!transcriptionOnly && !hasReal)
				return "skipped_partial";
		}
		return declared;
	}

	const QString langIn = normalizedLang(event.langIn, event.effectiveLang);
	const bool transcriptionOnly =
		std::all_of(targets.begin(), targets.end(), [&langIn](const QString &t) { return t == langIn; });
	const bool hasReal = std::any_of(targets.begin(), targets.end(), [&](const QString &t) {
		return t != langIn && translations.value(t).trimmed() != "";
	});
	if (hasReal)
		return "translated";
	if (transcriptionOnly)
		return "same_language";
	return event.isFinal ? "fallback_error" : "skipped_partial";
}

QJsonObject TwitchSubtitlePublisher::buildPayload(const TwitchCaptionEvent &event)
{
	const QString effective = normalizedLang(event.effectiveLang, event.langIn);
	const QString langIn = normalizedLang(event.langIn, effective);
	const QString text = event.text.trimmed();
	QString original = event.originalText.trimmed();
	if (original.isEmpty())
		original = text;

	const QStringList targets = normalizedTargets(event.targetLanguages, langIn);

	QMap<QString, QString> translations;
	for (auto it = event.translations.constBegin(); it != event.translations.constEnd(); ++it) {
		const QString lang = it.key().trimmed().toLower();
		const QString value = it.value().trimmed().left(kMaxTextLength);
		if (lang.isEmpty() || value.isEmpty())
			continue;
		if (lang != langIn && !targets.contains(lang))
			continue;
		translations.insert(lang, value);
	}
	if (!translations.contains(effective) && !text.isEmpty())
		translations.insert(effective, text.left(kMaxTextLength));
	if (!translations.contains(langIn) && !original.isEmpty())
		translations.insert(langIn, original.left(kMaxTextLength));

	const QString status = computeTranslationStatus(event, targets, translations);
	QStringList realLangs;
	for (const QString &target : targets) {
		if (target != langIn && !translations.value(target).isEmpty())
			realLangs.append(target);
	}
	std::sort(realLangs.begin(), realLangs.end());

	QJsonArray targetArray;
	for (const QString &target : targets)
		targetArray.append(target);
	QJsonArray realArray;
	for (const QString &lang : realLangs)
		realArray.append(lang);
	QJsonObject translationObject;
	for (auto it = translations.constBegin(); it != translations.constEnd(); ++it)
		translationObject.insert(it.key(), it.value());

	QJsonObject payload;
	QString channel = event.channelId.trimmed().toLower();
	payload["channel_id"] = channel.isEmpty() ? "default" : channel;
	payload["text"] = original.left(kMaxTextLength);
	payload["original_text"] = original.left(kMaxTextLength);
	payload["lang_in"] = langIn;
	payload["target_languages"] = targetArray;
	payload["translations"] = translationObject;
	payload["sentence_id"] = event.sentenceId > 0 ? event.sentenceId : 1;
	if (!event.sessionId.trimmed().isEmpty() && event.sessionId.size() <= 128)
		payload["session_id"] = event.sessionId.trimmed();
	payload["is_final"] = event.isFinal;
	payload["allow_offline"] = event.allowOffline;
	payload["translation_status"] = status;
	payload["translation_pending"] = (status == "skipped_partial");
	payload["translated_languages"] = realArray;
	payload["timestamp"] = QDateTime::currentMSecsSinceEpoch();
	return payload;
}

void TwitchSubtitlePublisher::enqueue(TwitchCaptionEvent event)
{
	if (event.text.trimmed().isEmpty())
		return;
	// While auth is blocked, drop partials but let finals through: a final
	// retries once, so re-signing-in (same key) recovers without a restart.
	if (!event.isFinal && isAuthBlockedFor(event.streamerKey))
		return;

	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!event.isFinal) {
			// Coalesce superseded partials of the same sentence: only the
			// newest hypothesis is worth a POST.
			m_queue.erase(std::remove_if(m_queue.begin(), m_queue.end(),
						     [&event](const TwitchCaptionEvent &queued) {
							     return !queued.isFinal &&
								    queued.sentenceId == event.sentenceId;
						     }),
				      m_queue.end());
		}
		if (m_queue.size() >= kMaxQueue) {
			auto oldestPartial =
				std::find_if(m_queue.begin(), m_queue.end(),
					     [](const TwitchCaptionEvent &queued) { return !queued.isFinal; });
			if (oldestPartial != m_queue.end())
				m_queue.erase(oldestPartial);
			else
				m_queue.pop_front();
		}
		m_queue.push_back(std::move(event));
	}
	m_cv.notify_one();
}

int TwitchSubtitlePublisher::publishNow(const TwitchCaptionEvent &event)
{
	if (event.text.trimmed().isEmpty())
		return 0;

	const QString key = event.streamerKey.trimmed();
	if (key.isEmpty()) {
		setState("error", "not_signed_in");
		return 401;
	}
	if (isAuthBlockedFor(key)) {
		if (!event.isFinal) {
			setState("error", "auth");
			return 403;
		}
		// A final event retries the blocked credential exactly once per
		// final: if it still fails, publishNow re-blocks below.
		std::lock_guard<std::mutex> lock(m_stateMutex);
		m_authBlocked = false;
		m_blockedKey.clear();
	}

	const QUrl url = endpointUrl(event.apiBaseUrl);
	if (!url.isValid() || url.host().isEmpty()) {
		setState("error", "invalid_url");
		return 0;
	}

	const QJsonObject payload = buildPayload(event);
	const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);

	QMap<QString, QString> headers;
	headers["Content-Type"] = "application/json";
	headers["X-Streamer-Key"] = key;
	headers["User-Agent"] = "VocalisOBS/1.0";

	setState("publishing", "");
	const VocalisHttp::VocalisHttpResult result = m_transport(url, headers, body);
	m_lastPublishMs.store(QDateTime::currentMSecsSinceEpoch());
	const int status = result.statusCode;

	if (status == 401 || status == 403) {
		std::lock_guard<std::mutex> lock(m_stateMutex);
		m_state = "error";
		m_reason = "auth";
		m_authBlocked = true;
		m_blockedKey = key;
		return status;
	}
	if (status == 429) {
		setState("error", "rate_limited");
		return status;
	}
	if (status >= 500 || status == 0) {
		setState("error", status == 0 ? "network" : "unavailable");
		return status;
	}
	if (status >= 200 && status < 300) {
		QString broadcastReason;
		const QJsonDocument doc = QJsonDocument::fromJson(result.body);
		if (doc.isObject())
			broadcastReason = doc.object().value("broadcast_reason").toString();
		// offline_skipped / translation_pending_skipped are expected,
		// non-error outcomes: the caption simply was not broadcast.
		{
			std::lock_guard<std::mutex> lock(m_stateMutex);
			if (m_authBlocked && m_blockedKey == key) {
				m_authBlocked = false;
				m_blockedKey.clear();
			}
		}
		setState("ready", broadcastReason);
		return status;
	}

	setState("error", QString("http_%1").arg(status));
	return status;
}

void TwitchSubtitlePublisher::workerLoop()
{
	while (m_running.load()) {
		TwitchCaptionEvent event;
		{
			std::unique_lock<std::mutex> lock(m_mutex);
			m_cv.wait_for(lock, std::chrono::milliseconds(100),
				      [this] { return !m_queue.empty() || !m_running.load(); });
			if (!m_running.load() || m_queue.empty())
				continue;

			const int interval = m_minIntervalMs.load();
			const qint64 last = m_lastPublishMs.load();
			const qint64 waitMs = interval - (QDateTime::currentMSecsSinceEpoch() - last);
			if (interval > 0 && last > 0 && waitMs > 0) {
				m_cv.wait_for(lock, std::chrono::milliseconds(waitMs));
				continue; // re-evaluate head (it may have been coalesced)
			}

			event = m_queue.front();
			m_queue.pop_front();
		}

		const int status = publishNow(event);
		if ((status == 429 || status == 503) && event.isFinal && event.retryCount == 0 && m_running.load()) {
			event.retryCount++;
			std::lock_guard<std::mutex> lock(m_mutex);
			m_queue.push_front(std::move(event));
		}
	}
}
