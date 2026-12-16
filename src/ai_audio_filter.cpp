#include "ai_audio_filter.h"
#include "audio_processor.h"
#include "remote_transcriber.h"
#include "vocalis_endpoints.h"
#include "ui/vocalis_session_manager.h"
#include "ui/twitch_subtitle_publisher.h"
#include "ui/twitch_session_manager.h"
#include "ui/translator_dock.h"
#include "ui/whisper_model_manager.h"

#include <QFileInfo>
#include <QStringList>
#include <QUuid>
#include <QUrlQuery>

#include <obs-frontend-api.h>
#include <media-io/audio-resampler.h>
#include <obs-module.h>
#include <util/threading.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <obs.hpp>

#include "subtitle_animator.h"
#include <string.h>
#include <thread>
#include <mutex>
#include <vector>
#include <atomic>
#include <queue>
#include <deque>
#include <condition_variable>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <unordered_set>
#include <unordered_map>
#include <map>

// Define VAD parameters
static const size_t MAX_SEGMENT_MS = 6000;      // Original: 15000
static const size_t PREROLL_MS = 200;
static const size_t OVERLAP_MS = 200;



// Define data structures
struct VadState {
	std::atomic<bool> speaking{false};
	std::vector<float> speech_frames;
	std::vector<float> preroll;
	std::vector<float> overlap_buffer;
	size_t silence_ms = 0;
	size_t speech_ms = 0;
	size_t last_partial_ms = 0;
	// atomic: leído desde el worker y escrito también desde el UI thread (clear_active_filter_subtitles)
	std::atomic<size_t> sentence_id{0};
};

struct AudioSegment {
	std::vector<float>* audio;
	bool is_final;
	size_t sentence_id;
};

struct ai_filter_data {
	// Manage active transcription backend
	audio_processor *processor;       // Local Whisper processor instance
	RemoteTranscriber *remote_client; // Remote WebSocket client instance

	// Store configuration parameters
	TranslatorEngine engine{TranslatorEngine::Local};
	bool use_remote_transcription{false};
	bool auto_connect{false};      // Connect automatically on filter startup
	std::string ws_url;            // WebSocket server target URL
	std::string ws_token;          // Authentication token
	std::string connection_status{"Disconnected"};
	std::mutex status_mutex;
	std::mutex backend_mutex;
	std::mutex configuration_mutex;
	obs_source_t *self_source{nullptr};
	std::string current_language;
	std::string target_language;
	bool local_translation;
	bool use_gpu{true};
	int whisper_threads;
	std::string current_model_path;
	std::string target_source_name;

	// Publishing of already-transcribed captions to Twitch (local/custom
	// engines). In Vocalis engine mode the /ws/audio gateway publishes.
	TwitchSubtitlePublisher *twitch_publisher{nullptr};
	std::string twitch_session_id; // immutable after creation
	std::mutex last_caption_mutex;
	std::string last_caption;

	// Twitch Extension configuration
	bool twitch_enabled{false};
	bool allow_offline_subtitles{false};
	std::atomic<bool> twitch_active{false};
	std::atomic<bool> can_connect{false};
	std::string twitch_target_langs;

	// Configure partial update interval
	std::atomic<size_t> partial_send_interval_ms{1000};

	// Queue raw PCM frames for worker thread
	std::deque<std::vector<float>> pcm_raw_queue;
	std::mutex raw_pcm_mutex;
	std::condition_variable raw_cv;
	uint32_t obs_sample_rate{0};

	// Manage VAD and segment queue
	std::atomic<float> vad_threshold{0.50f};
	std::atomic<float> vad_silence_rms_threshold{0.003f};
	std::atomic<size_t> vad_min_speech_ms{250};
	std::atomic<size_t> vad_silence_hangover_ms{500};
	std::atomic<float> current_vad_prob{0.0f};
	VadState vad;
	std::vector<float> vad_accum_buffer;
	std::queue<AudioSegment> segment_queue;
	std::mutex queue_mutex;
	std::condition_variable cv;
	std::thread worker_thread;
	std::atomic<bool> stop_worker;

	std::vector<std::vector<float>*> buffer_pool;
	std::mutex pool_mutex;

	audio_resampler_t *resampler;
	uint32_t resampler_src_rate;

	struct whisper_vad_context *vad_ctx{nullptr};

	// ── Auto-clear & Performance ──────────────────────────────────────────
	obs_weak_source_t *subtitle_weak_ref{nullptr};
	int auto_clear_seconds{0};
	size_t max_lines{3};

	SubtitleAnimator *animator{nullptr};
	obs_source_t *context{nullptr};

	// ── Partial transcription mode ──────────────────────────────────────────
	std::string partial_mode{"balanced"};

	bool was_skipping{false};
	std::atomic<bool> is_paused{false};
	// Señal del UI thread al worker para que aplique un reset VAD thread-safe.
	// El UI thread solo activa este flag; el worker lo consume en su próxima iteración (≤50 ms).
	std::atomic<bool> clear_requested{false};

	int last_synced_max_lines{0};
	int last_synced_width{0};
	int last_synced_font_size{0};
	uint64_t last_source_enum_time{0};
};

static std::mutex s_filters_mutex;
static std::vector<ai_filter_data*> s_active_filters;

const char *translator_engine_key(TranslatorEngine engine)
{
    switch (engine) {
    case TranslatorEngine::Vocalis: return "vocalis";
    case TranslatorEngine::Local: return "local";
    case TranslatorEngine::Custom: return "custom";
    }
    return "local";
}

TranslatorEngine get_translator_engine(obs_data_t *settings)
{
    const std::string engine = obs_data_get_string(settings, "engine_mode");
    if (engine == "vocalis")
        return TranslatorEngine::Vocalis;
    if (engine == "custom")
        return TranslatorEngine::Custom;
    if (engine == "local" || !obs_data_get_bool(settings, "use_remote_transcription"))
        return TranslatorEngine::Local;

    const QString url = QString::fromUtf8(obs_data_get_string(settings, "ws_url")).trimmed();
    if (url.isEmpty() || url == "default" || url == VocalisEndpoints::getDefaultWsUrl())
        return TranslatorEngine::Vocalis;
    return TranslatorEngine::Custom;
}

static bool valid_server_url(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == "ws" || url.scheme() == "wss");
}

bool valid_translator_server(const std::string &url)
{
    return valid_server_url(QUrl(QString::fromStdString(url).trimmed()));
}

struct RemoteEndpoint {
    std::string url;
    std::string token;
};

// English-only Whisper models (ggml-*.en.bin, distil-*) cannot translate.
// Filename heuristic for UI/settings; audio_processor's runtime check via
// whisper_is_multilingual() is authoritative during inference.
static bool english_only_model_name(const std::string &path)
{
    const QString name = QFileInfo(QString::fromStdString(path)).fileName().toLower();
    return name.contains(".en.") || name.contains("distil");
}

std::string limit_twitch_languages(const std::string &languages, const std::string &input,
                                  const std::string &output)
{
    const QString caption = QString::fromStdString(output);
    const QString spoken = QString::fromStdString(input).trimmed().toLower();
    const bool translated = !output.empty() && output != "original" && input != output;
    // At most 4 translated languages in total: a translated caption uses
    // one slot (3 extras remain); otherwise 4 destination slots. The spoken
    // (input) language is never a destination and never counts.
    int remaining = translated ? 3 : 4;
    QStringList selected;
    for (const auto &value : QString::fromStdString(languages).split(',', Qt::SkipEmptyParts)) {
        const auto language = value.trimmed().toLower();
        if (language.isEmpty() || language == spoken || selected.contains(language))
            continue;
        const bool extra = !translated || language != caption;
        if (extra && remaining == 0)
            continue;
        selected.append(language);
        if (extra)
            --remaining;
    }
    return selected.join(',').toStdString();
}

static RemoteEndpoint remote_endpoint(ai_filter_data &filter, bool streaming)
{
    std::lock_guard<std::mutex> lock(filter.configuration_mutex);
    RemoteEndpoint endpoint;
    const bool useVocalis = filter.engine == TranslatorEngine::Vocalis;
    bool linked = false;
    QString channel;
    QUrl url;

    if (useVocalis) {
        VocalisSession session;
        if (VocalisSessionManager::load(session)) {
            endpoint.token = session.streamerKey.trimmed().toStdString();
            channel = session.twitchChannelId.trimmed();
            linked = session.twitchConnected && !channel.isEmpty();
        } else {
            endpoint.token = TwitchSessionManager::getStoredStreamerKey().trimmed().toStdString();
        }
        if (!endpoint.token.empty())
            url.setUrl(VocalisEndpoints::getDefaultWsUrl());
    } else {
        endpoint.token = QString::fromStdString(filter.ws_token).trimmed().toStdString();
        url.setUrl(QString::fromStdString(filter.ws_url).trimmed());
    }

    filter.can_connect = valid_server_url(url);
    // No offline publishing: the Twitch extension is only visible while the
    // channel is live, so allow_offline has no effect and no UI anymore.
    filter.twitch_active = filter.can_connect && useVocalis && linked && filter.twitch_enabled && streaming;
    if (!filter.can_connect)
        return endpoint;

    QUrlQuery query(url);
    auto setParam = [&query](const QString &key, const QString &value) {
        query.removeAllQueryItems(key);
        if (!value.isEmpty())
            query.addQueryItem(key, value);
    };

    setParam("lang_in", QString::fromStdString(filter.current_language));
    setParam("lang_out", QString::fromStdString(filter.target_language));
    setParam("show_partial", "true");
    setParam("twitch_enabled", useVocalis ? (filter.twitch_active ? "true" : "false") : "");
    setParam("broadcaster_id", channel);
    if (filter.twitch_active) {
        const auto languages = limit_twitch_languages(filter.twitch_target_langs, filter.current_language,
                                                     filter.target_language);
        // Send target_langs even when empty ("target_langs="): an absent
        // parameter makes the backend apply its legacy default destinations,
        // which would resurrect languages the user removed in the dock.
        query.removeAllQueryItems("target_langs");
        query.addQueryItem("target_langs", QString::fromStdString(languages));
    } else {
        setParam("target_langs", QString());
    }

    url.setQuery(query);
    endpoint.url = url.toEncoded().toStdString();
    return endpoint;
}

static void update_remote_endpoint(ai_filter_data &filter, bool streaming, bool connectNow = false)
{
    const RemoteEndpoint endpoint = remote_endpoint(filter, streaming);
    filter.remote_client->update_endpoint(endpoint.url, endpoint.token, connectNow);
}

// Format and sanitize transcription text
static std::string format_subtitles(const std::string &text, size_t max_chars = 150)
{
	if (text.length() <= max_chars)
		return text;

	size_t start_pos = text.length() - max_chars;
	size_t space_pos = text.find_first_of(" \t\n", start_pos);

	if (space_pos != std::string::npos && space_pos < text.length() - 1)
		return text.substr(space_pos + 1);

	return text.substr(start_pos);
}

static bool is_repetitive(const std::string &text)
{
	std::vector<std::string> words;
	std::string current;
	for (char c : text) {
		if (std::isalnum(static_cast<unsigned char>(c))) {
			current += std::tolower(static_cast<unsigned char>(c));
		} else if (!current.empty()) {
			words.push_back(current);
			current.clear();
		}
	}
	if (!current.empty())
		words.push_back(current);

	if (words.size() < 4)
		return false;

	// 1. Detect consecutive single-word loops (e.g. "gracias gracias gracias gracias")
	int consec_word = 1;
	for (size_t i = 1; i < words.size(); ++i) {
		if (words[i] == words[i - 1]) {
			consec_word++;
			if (consec_word >= 3)
				return true;
		} else {
			consec_word = 1;
		}
	}

	// 2. Detect consecutive bigram loops (e.g. "thank you thank you thank you")
	if (words.size() >= 6) {
		int consec_bigram = 1;
		for (size_t i = 2; i + 1 < words.size(); i += 2) {
			if (words[i] == words[i - 2] && words[i + 1] == words[i - 1]) {
				consec_bigram++;
				if (consec_bigram >= 3)
					return true;
			} else {
				consec_bigram = 1;
			}
		}
	}

	// 3. Detect consecutive trigram loops (e.g. "suscribete a mi canal suscribete a mi canal")
	if (words.size() >= 9) {
		int consec_trigram = 1;
		for (size_t i = 3; i + 2 < words.size(); i += 3) {
			if (words[i] == words[i - 3] && words[i + 1] == words[i - 2] && words[i + 2] == words[i - 1]) {
				consec_trigram++;
				if (consec_trigram >= 3)
					return true;
			} else {
				consec_trigram = 1;
			}
		}
	}

	// 4. Low vocabulary diversity only on short segments (hallucination burst)
	if (words.size() >= 8 && words.size() <= 35) {
		std::unordered_set<std::string> unique_words(words.begin(), words.end());
		float unique_ratio = (float)unique_words.size() / (float)words.size();
		if (unique_ratio < 0.28f)
			return true;
	}

	return false;
}

static std::string sanitize_text(const std::string &text)
{
	std::string result;
	bool in_bracket = false;
	bool in_paren = false;
	bool in_asterisk = false;

	for (char c : text) {
		if (c == '[')
			in_bracket = true;
		else if (c == ']') {
			in_bracket = false;
			continue;
		} else if (c == '(')
			in_paren = true;
		else if (c == ')') {
			in_paren = false;
			continue;
		} else if (c == '*') {
			in_asterisk = !in_asterisk;
			continue;
		} else if (c == '\\') {
			continue;
		}

		if (!in_bracket && !in_paren && !in_asterisk)
			result += c;
	}

	size_t start = result.find_first_not_of(" \t\n\r");
	if (start == std::string::npos)
		return "";
	size_t end = result.find_last_not_of(" \t\n\r");
	result = result.substr(start, end - start + 1);

	if (result.length() <= 2)
		return "";

	std::string lower_res;
	for (char c : result) {
		lower_res += std::tolower(static_cast<unsigned char>(c));
	}
	// Filter common Whisper hallucination artifacts (only when the segment is short and predominantly the artifact)
	if (result.length() < 50) {
		if (lower_res.find("thanks for watching") != std::string::npos ||
		    lower_res.find("subtitles by") != std::string::npos ||
		    lower_res.find("subtitled by") != std::string::npos ||
		    lower_res.find("amara.org") != std::string::npos ||
		    lower_res.find("subscribe") != std::string::npos ||
		    lower_res.find("suscríbete") != std::string::npos) {
			return "";
		}
	}

	if (is_repetitive(result)) {
		blog(LOG_DEBUG, "[AI Translator] Suppressed repetitive text: '%s'", result.c_str());
		return "";
	}

	return result;
}

// Update subtitle display source
static void update_subtitle_source(ai_filter_data *data, const std::string &text, bool is_final, size_t sentence_id)
{
	if (!data || !data->animator)
		return;

	data->animator->update_text(text, is_final, sentence_id);
}

struct LocalCaptionLanguage {
	std::string source;
	bool has_english_output;
};

// Single fan-out for every caption result: burned-in OBS source always, and
// (for non-Vocalis engines) the Twitch extension via the no-billing
// /api/v1/twitch/local-subtitles endpoint. In Vocalis engine mode the
// /ws/audio gateway already publishes to Twitch, so the publisher is skipped
// to avoid duplicate subtitles. Publishing requires only a Vocalis account
// session (streamer key) with Twitch linked; it never routes audio through
// the Vocalis transcription engine.
static void emit_caption(ai_filter_data *data, const std::string &text, bool is_final, size_t sentence_id,
                         const std::map<std::string, std::string> &translations = {},
                         const std::string &original_text = "", const LocalCaptionLanguage *local = nullptr)
{
	update_subtitle_source(data, text, is_final, sentence_id);
	if (!data)
		return;
	{
		std::lock_guard<std::mutex> lock(data->last_caption_mutex);
		data->last_caption = text;
	}
	if (!data->twitch_publisher || text.empty())
		return;

	TranslatorEngine engine;
	bool twitch_enabled;
	std::string lang_in;
	std::string lang_out;
	std::string twitch_langs;
	{
		std::lock_guard<std::mutex> lock(data->configuration_mutex);
		engine = data->engine;
		twitch_enabled = data->twitch_enabled;
		lang_in = data->current_language;
		lang_out = data->target_language;
		twitch_langs = data->twitch_target_langs;
	}
	if (engine == TranslatorEngine::Vocalis || !twitch_enabled || data->is_paused.load())
		return;
	if ((engine == TranslatorEngine::Local) != (local != nullptr))
		return;
	if (local && (local->source.empty() || original_text.empty()))
		return;

	VocalisSession session;
	QString streamer_key;
	QString channel_id;
	if (VocalisSessionManager::load(session) && session.twitchConnected) {
		streamer_key = session.streamerKey.trimmed();
		channel_id = session.twitchChannelId.trimmed();
	}
	if (streamer_key.isEmpty()) // legacy fallback, mirrors remote_endpoint()
		streamer_key = TwitchSessionManager::getStoredStreamerKey().trimmed();
	if (streamer_key.isEmpty() || channel_id.isEmpty())
		return;

	QString effective_lang = QString::fromStdString(lang_out).trimmed().toLower();
	if (effective_lang.isEmpty() || effective_lang == "original")
		effective_lang = QString::fromStdString(lang_in).trimmed().toLower();
	QString payload_lang_in = QString::fromStdString(lang_in).trimmed().toLower();
	if (payload_lang_in == "auto" || payload_lang_in.isEmpty())
		payload_lang_in = effective_lang;
	if (local) {
		payload_lang_in = QString::fromStdString(local->source);
		effective_lang = local->has_english_output ? QStringLiteral("en") : payload_lang_in;
	}

	QMap<QString, QString> translation_map;
	for (const auto &[lang, value] : translations) {
		const QString key = QString::fromStdString(lang).trimmed().toLower();
		if (!key.isEmpty() && !value.empty())
			translation_map.insert(key, QString::fromStdString(value));
	}
	const QString caption_text = QString::fromStdString(text);
	if (!translation_map.contains(effective_lang))
		translation_map.insert(effective_lang.isEmpty() ? payload_lang_in : effective_lang, caption_text);

	QStringList targets;
	const std::string limited = limit_twitch_languages(twitch_langs, payload_lang_in.toStdString(),
	                                                   effective_lang.toStdString());
	for (const QString &lang : QString::fromStdString(limited).split(',', Qt::SkipEmptyParts)) {
		const QString trimmed = lang.trimmed().toLower();
		if (!trimmed.isEmpty() && !targets.contains(trimmed))
			targets.append(trimmed);
	}
	if (targets.isEmpty())
		targets.append(payload_lang_in);
	if (local) {
		targets = {payload_lang_in};
		if (effective_lang != payload_lang_in)
			targets.append(effective_lang);
	}

	TwitchCaptionEvent event;
	event.apiBaseUrl = VocalisEndpoints::getDefaultApiUrl();
	event.streamerKey = streamer_key;
	event.channelId = channel_id;
	event.text = caption_text;
	event.originalText = QString::fromStdString(original_text);
	event.langIn = payload_lang_in;
	event.effectiveLang = effective_lang;
	event.targetLanguages = targets;
	event.translations = translation_map;
	event.sentenceId = static_cast<qint64>(sentence_id);
	event.isFinal = is_final;
	event.allowOffline = false; // no offline publishing (see remote_endpoint)
	event.sessionId = QString::fromStdString(data->twitch_session_id);
	data->twitch_publisher->enqueue(std::move(event));
}

// Forward declarations — defined later in this file, used by transcription_worker
static std::vector<float> *get_audio_buffer(ai_filter_data *data);
static void _flush_segment(ai_filter_data *filter_data);

// Process queued PCM frames and dispatch audio segments
static void transcription_worker(ai_filter_data *data)
{
	while (!data->stop_worker.load()) {

		// ── Aplicar clear solicitado desde el UI thread de forma thread-safe ─────────────────
		// El UI thread solo activa clear_requested; el worker lo aplica aquí donde es el único
		// propietario del estado VAD (speech_frames, preroll, overlap_buffer, vad_accum_buffer).
		if (data->clear_requested.exchange(false, std::memory_order_acq_rel)) {
			blog(LOG_INFO, "[AI Translator] Worker: aplicando clear VAD solicitado desde UI thread");

			// 1. Resetear máquina de estados VAD
			data->vad.speaking = false;
			data->vad.speech_frames.clear();
			data->vad.preroll.clear();
			data->vad.overlap_buffer.clear();
			data->vad_accum_buffer.clear();
			data->vad.speech_ms = 0;
			data->vad.silence_ms = 0;
			data->vad.last_partial_ms = 0;
			data->current_vad_prob.store(0.0f, std::memory_order_relaxed);

			// 2. Resetear contexto Silero VAD si está cargado
			if (data->vad_ctx)
				whisper_vad_reset_state(data->vad_ctx);

			// 3. Purgar segment_queue y devolver buffers al pool
			{
				std::lock_guard<std::mutex> q_lock(data->queue_mutex);
				while (!data->segment_queue.empty()) {
					AudioSegment &front = data->segment_queue.front();
					if (front.audio) {
						front.audio->clear();
						std::lock_guard<std::mutex> pool_lock(data->pool_mutex);
						data->buffer_pool.push_back(front.audio);
					}
					data->segment_queue.pop();
				}
			}

			blog(LOG_INFO, "[AI Translator] Worker: clear VAD completado, sentence_id=%zu",
			     data->vad.sentence_id.load(std::memory_order_relaxed));
		}

		// Consume raw PCM frames from queue
		{
			std::unique_lock<std::mutex> raw_lock(data->raw_pcm_mutex);
			data->raw_cv.wait_for(raw_lock, std::chrono::milliseconds(50), [data] {
				return !data->pcm_raw_queue.empty() || data->stop_worker.load();
			});

			while (!data->pcm_raw_queue.empty()) {
				std::vector<float> raw_frame = std::move(data->pcm_raw_queue.front());
				data->pcm_raw_queue.pop_front();
				uint32_t src_rate = data->obs_sample_rate;
				raw_lock.unlock();

				// Resample audio to 16kHz
				std::vector<float> pcmf32;
				if (src_rate != 0 && src_rate != 16000) {
					if (!data->resampler || data->resampler_src_rate != src_rate) {
						if (data->resampler)
							audio_resampler_destroy(data->resampler);
						struct resample_info src_info = {src_rate, AUDIO_FORMAT_FLOAT, SPEAKERS_MONO};
						struct resample_info dst_info = {16000, AUDIO_FORMAT_FLOAT, SPEAKERS_MONO};
						data->resampler = audio_resampler_create(&dst_info, &src_info);
						data->resampler_src_rate = src_rate;
					}
					if (data->resampler) {
						const uint8_t *in[MAX_AV_PLANES] = {(const uint8_t *)raw_frame.data()};
						uint8_t *out[MAX_AV_PLANES] = {nullptr};
						uint32_t out_frames = 0;
						uint64_t ts_offset = 0;
						if (audio_resampler_resample(data->resampler, out, &out_frames,
						                             &ts_offset, in,
						                             (uint32_t)raw_frame.size())) {
							if (out_frames > 0 && out[0])
								pcmf32.assign((float *)out[0], (float *)out[0] + out_frames);
						}
					}
				} else {
					pcmf32 = std::move(raw_frame);
				}

				if (pcmf32.empty()) {
					raw_lock.lock();
					continue;
				}

				// Remove DC offset from audio frame
				float mean = 0.0f;
				for (float s : pcmf32) mean += s;
				mean /= (float)pcmf32.size();
				for (float &s : pcmf32) s -= mean;

				// Append resampled audio to VAD accumulator
				data->vad_accum_buffer.insert(data->vad_accum_buffer.end(), pcmf32.begin(), pcmf32.end());

				// Process audio in strict 512-sample windows (32 ms @ 16 kHz) required by Silero VAD v5
				const size_t VAD_CHUNK_SAMPLES = 512;
				const size_t CHUNK_MS = 32;

				while (data->vad_accum_buffer.size() >= VAD_CHUNK_SAMPLES) {
					std::vector<float> chunk(data->vad_accum_buffer.begin(),
					                         data->vad_accum_buffer.begin() + VAD_CHUNK_SAMPLES);
					data->vad_accum_buffer.erase(data->vad_accum_buffer.begin(),
					                             data->vad_accum_buffer.begin() + VAD_CHUNK_SAMPLES);

					// Compute RMS energy for this chunk
					float sum = 0.0f;
					for (float s : chunk) sum += s * s;
					float rms = std::sqrt(sum / (float)VAD_CHUNK_SAMPLES);

					// Evaluate speech presence with Silero VAD or RMS fallback
					bool is_speech = false;
					float speech_prob = 0.0f;

					if (data->vad_ctx) {
						if (whisper_vad_detect_speech_no_reset(data->vad_ctx, chunk.data(), (int)VAD_CHUNK_SAMPLES)) {
							int n_probs = whisper_vad_n_probs(data->vad_ctx);
							float *probs = whisper_vad_probs(data->vad_ctx);
							if (probs && n_probs > 0) {
								speech_prob = probs[0];
							}
						}
						data->current_vad_prob.store(speech_prob, std::memory_order_relaxed);

						// Dual-threshold hysteresis for fast and accurate live transcription
						float onset_thold = data->vad_threshold;
						float offset_thold = std::max(0.10f, onset_thold - 0.15f);

						if (data->vad.speaking) {
							is_speech = (speech_prob >= offset_thold);
						} else {
							is_speech = (speech_prob >= onset_thold);
						}
					} else {
						is_speech = (rms > data->vad_silence_rms_threshold);
						speech_prob = is_speech ? 1.0f : 0.0f;
						data->current_vad_prob.store(speech_prob, std::memory_order_relaxed);
					}

					// Update VAD speech state machine
					if (is_speech) {
						if (!data->vad.speaking) {
							data->vad.speaking = true;
							data->vad.speech_frames = data->vad.overlap_buffer;
							data->vad.speech_frames.insert(data->vad.speech_frames.end(),
							                               data->vad.preroll.begin(),
							                               data->vad.preroll.end());
							data->vad.overlap_buffer.clear();
							data->vad.speech_ms =
								(data->vad.speech_frames.size() * 1000) / 16000;
						}
						data->vad.speech_frames.insert(data->vad.speech_frames.end(),
						                               chunk.begin(), chunk.end());
						data->vad.speech_ms += CHUNK_MS;
						data->vad.silence_ms = 0;

						const size_t interval = data->partial_send_interval_ms;
						if (interval > 0 &&
						    data->vad.speech_ms - data->vad.last_partial_ms >= interval) {
							data->vad.last_partial_ms = data->vad.speech_ms;
							AudioSegment seg;
							seg.audio = get_audio_buffer(data);
							*seg.audio = data->vad.speech_frames;
							seg.is_final = false;
							seg.sentence_id = data->vad.sentence_id.load(std::memory_order_relaxed);
							{
								std::lock_guard<std::mutex> lock(data->queue_mutex);
								data->segment_queue.push(seg);
							}
							data->cv.notify_one();
						}
					} else {
						data->vad.preroll.insert(data->vad.preroll.end(), chunk.begin(), chunk.end());
						if (data->vad.preroll.size() > (PREROLL_MS * 16)) {
							data->vad.preroll.erase(
								data->vad.preroll.begin(),
								data->vad.preroll.begin() +
									(data->vad.preroll.size() - (PREROLL_MS * 16)));
						}
						if (data->vad.speaking) {
							data->vad.speech_frames.insert(data->vad.speech_frames.end(),
							                               chunk.begin(), chunk.end());
							data->vad.silence_ms += CHUNK_MS;
							if (data->vad.silence_ms >= data->vad_silence_hangover_ms) {
								_flush_segment(data);
							} else {
								const size_t interval = data->partial_send_interval_ms;
								if (interval > 0 &&
								    data->vad.speech_ms - data->vad.last_partial_ms >= interval) {
									data->vad.last_partial_ms = data->vad.speech_ms;
									AudioSegment seg;
									seg.audio = get_audio_buffer(data);
									*seg.audio = data->vad.speech_frames;
									seg.is_final = false;
									seg.sentence_id = data->vad.sentence_id.load(std::memory_order_relaxed);
									{
										std::lock_guard<std::mutex> lock(data->queue_mutex);
										data->segment_queue.push(seg);
									}
									data->cv.notify_one();
								}
							}
						}
					}
					if (data->vad.speaking && data->vad.speech_ms >= MAX_SEGMENT_MS)
						_flush_segment(data);
				}

				raw_lock.lock();
			} // end while pcm_raw_queue
		} // end Stage 1 lock scope

		// Check auto-clear condition
		if (data->animator)
			data->animator->trigger_auto_clear();

		// Dispatch segments from queue
		AudioSegment segment;
		bool has_segment = false;
		{
			std::unique_lock<std::mutex> lock(data->queue_mutex);
			if (!data->segment_queue.empty()) {
				segment = data->segment_queue.front();
				data->segment_queue.pop();
				has_segment = true;

				// Discard obsolete partial segments for same sentence_id
				while (!segment.is_final && !data->segment_queue.empty()) {
					AudioSegment &next = data->segment_queue.front();
					if (!next.is_final && next.sentence_id == segment.sentence_id) {
						if (segment.audio) {
							std::lock_guard<std::mutex> pool_lock(data->pool_mutex);
							data->buffer_pool.push_back(segment.audio);
						}
						segment = next;
						data->segment_queue.pop();
					} else {
						break;
					}
				}
			}
		}

		if (has_segment) {
			if (!segment.audio || segment.audio->empty()) {
				if (segment.audio) {
					std::lock_guard<std::mutex> pool_lock(data->pool_mutex);
					data->buffer_pool.push_back(segment.audio);
				}
			} else if (data->remote_client) {
				// Send segment to remote WebSocket server
				blog(LOG_DEBUG,
				     "[AI Translator] -> Remote: send segment %zu (%s, %zu samples)",
				     segment.sentence_id, segment.is_final ? "FINAL" : "PARTIAL",
				     segment.audio->size());
				data->remote_client->send_audio(*segment.audio, segment.sentence_id,
				                                segment.is_final);
			} else if (data->processor) {
				// Process segment with local Whisper model
				const auto transcription_started = std::chrono::steady_clock::now();
                std::string language;
                bool translate;
                bool publish_to_twitch;
                int threads;
                {
                    std::lock_guard<std::mutex> lock(data->configuration_mutex);
                    language = data->current_language;
                    translate = data->local_translation;
                    publish_to_twitch = data->twitch_enabled;
                    threads = data->whisper_threads;
                }
				translate = translate && data->processor->can_translate() && language != "en";
				std::string source_language;
				std::string text = sanitize_text(data->processor->process_audio(
					*segment.audio, language, translate, "", threads, &source_language));
				std::string original_text;
				const bool needs_original = translate && source_language != "en";
				if (!needs_original) {
					original_text = text;
				} else if (publish_to_twitch && data->twitch_publisher && !source_language.empty()) {
					original_text = sanitize_text(data->processor->process_audio(
						*segment.audio, source_language, false, "", threads));
				}
				const LocalCaptionLanguage local{source_language, needs_original && !text.empty()};
				if (text.empty())
					text = original_text;
				const auto transcription_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now() - transcription_started);
				size_t queued_segments = 0;
				{
					std::lock_guard<std::mutex> queue_lock(data->queue_mutex);
					queued_segments = data->segment_queue.size();
				}
				const char *source_name = data->context ? obs_source_get_name(data->context) : "(unknown)";
				blog(LOG_INFO,
				     "[AI Translator] Local segment source='%s' id=%zu kind=%s audio_ms=%zu elapsed_ms=%lld queued=%zu",
				     source_name ? source_name : "(unknown)",
				     segment.sentence_id,
				     segment.is_final ? "FINAL" : "PARTIAL",
				     (segment.audio->size() * 1000) / 16000,
				     (long long)transcription_elapsed.count(),
				     queued_segments);
				if (!text.empty() || segment.is_final)
					emit_caption(data, text, segment.is_final, segment.sentence_id, {}, original_text, &local);
			}

			// Return buffer to pool
			if (segment.audio) {
				segment.audio->clear();
				std::lock_guard<std::mutex> pool_lock(data->pool_mutex);
				data->buffer_pool.push_back(segment.audio);
			}
		}
	}
}

std::string get_filter_connection_status(void *data)
{
    auto *filter = static_cast<ai_filter_data *>(data);
    if (!filter)
        return "Disconnected";
    std::lock_guard<std::mutex> lock(filter->status_mutex);
    return filter->connection_status;
}

static bool filter_is_attached(obs_source_t *source)
{
    if (!source || obs_source_removed(source))
        return false;
    obs_source_t *parent = obs_filter_get_parent(source);
    return parent && !obs_source_removed(parent);
}

static ai_filter_data *find_filter_locked(const std::string &uuid)
{
    if (uuid.empty())
        return nullptr;
    for (ai_filter_data *filter : s_active_filters) {
        if (filter_is_attached(filter->context) && uuid == obs_source_get_uuid(filter->context))
            return filter;
    }
    return nullptr;
}

std::vector<ActiveFilterItem> get_active_filter_list()
{
    std::lock_guard<std::mutex> lock(s_filters_mutex);
    std::vector<ActiveFilterItem> filters;
    for (ai_filter_data *filter : s_active_filters) {
        obs_source_t *source = filter->context;
        if (!filter_is_attached(source))
            continue;
        std::string name = obs_source_get_name(obs_filter_get_parent(source));
        const std::string filterName = obs_source_get_name(source);
        if (!filterName.empty() && filterName != "Translator" && filterName != "Traductor" && filterName != "Traductor IA")
            name += " (" + filterName + ")";
        filters.push_back({obs_source_get_uuid(source), name});
    }
    return filters;
}

obs_source_t *get_translator_filter(const std::string &uuid)
{
    std::lock_guard<std::mutex> lock(s_filters_mutex);
    ai_filter_data *filter = find_filter_locked(uuid);
    return filter ? obs_source_get_ref(filter->context) : nullptr;
}

obs_source_t *get_active_filter_source()
{
    std::lock_guard<std::mutex> lock(s_filters_mutex);
    return s_active_filters.empty() ? nullptr : s_active_filters.front()->context;
}


FilterStatusInfo get_active_filter_status(const std::string &uuid)
{
    FilterStatusInfo info;
    std::lock_guard<std::mutex> lock(s_filters_mutex);
    ai_filter_data *filter = find_filter_locked(uuid);
    if (!filter)
        return info;

    info.has_active_filter = true;
    info.can_connect = filter->can_connect;
    info.twitch_active = filter->twitch_active;
    info.is_paused = filter->is_paused.load();
    info.in_speech = filter->vad.speaking;
    info.vad_model_loaded = filter->vad_ctx != nullptr;
    info.speech_probability = filter->current_vad_prob.load(std::memory_order_relaxed);
    obs_source_t *parent = obs_filter_get_parent(filter->context);
    info.is_muted = obs_source_muted(parent) || !obs_source_active(parent);

    std::lock_guard<std::mutex> backendLock(filter->backend_mutex);
    info.model_ready = filter->processor && filter->processor->is_ready();
    if (filter->remote_client) {
        info.is_connected = filter->remote_client->is_connected();
        info.is_connecting = filter->remote_client->is_connecting();
        info.remaining_seconds = filter->remote_client->get_remaining_seconds();
        info.expires_at_ms = filter->remote_client->get_expires_at_ms();
        info.server_offset_ms = filter->remote_client->get_server_offset_ms();
        std::lock_guard<std::mutex> statusLock(filter->status_mutex);
        info.connection_status = filter->connection_status;
    }

    {
        std::lock_guard<std::mutex> captionLock(filter->last_caption_mutex);
        info.last_caption = filter->last_caption;
    }
    if (filter->twitch_publisher) {
        info.twitch_state = filter->twitch_publisher->state().toStdString();
        info.twitch_reason = filter->twitch_publisher->reason().toStdString();
        info.twitch_publishing = info.twitch_state == "ready" || info.twitch_state == "publishing";
    }
    {
        std::lock_guard<std::mutex> cfgLock(filter->configuration_mutex);
        if (filter->engine != TranslatorEngine::Vocalis)
            info.twitch_active = info.twitch_publishing;
    }
    return info;
}

void trigger_active_filter_connect(const std::string &uuid)
{
    const bool streaming = obs_frontend_streaming_active();
    std::vector<OBSSource> others;
    {
        std::lock_guard<std::mutex> lock(s_filters_mutex);
        ai_filter_data *filter = find_filter_locked(uuid);
        if (!filter || !filter->remote_client)
            return;
        for (ai_filter_data *other : s_active_filters) {
            if (other != filter && filter_is_attached(other->context) && other->remote_client) {
                other->remote_client->trigger_disconnect();
                if (other->auto_connect)
                    others.emplace_back(other->context);
            }
        }
        update_remote_endpoint(*filter, streaming, true);
    }

    OBSDataAutoRelease changes = obs_data_create();
    obs_data_set_bool(changes, "auto_connect", false);
    for (const OBSSource &source : others)
        obs_source_update(source, changes);
    if (!others.empty())
        obs_frontend_save();
}

void trigger_active_filter_disconnect(const std::string &uuid)
{
    OBSSourceAutoRelease source = get_translator_filter(uuid);
    if (!source)
        return;
    {
        std::lock_guard<std::mutex> lock(s_filters_mutex);
        ai_filter_data *filter = find_filter_locked(uuid);
        if (!filter || !filter->remote_client)
            return;
        filter->remote_client->trigger_disconnect();
    }
    OBSDataAutoRelease changes = obs_data_create();
    obs_data_set_bool(changes, "auto_connect", false);
    obs_source_update(source, changes);
    obs_frontend_save();
}

void refresh_translator_connections()
{
    const bool streaming = obs_frontend_streaming_active();
    std::lock_guard<std::mutex> lock(s_filters_mutex);
    for (ai_filter_data *filter : s_active_filters) {
        if (filter_is_attached(filter->context) && filter->remote_client)
            update_remote_endpoint(*filter, streaming);
    }
}

void refresh_translator_model(const std::string &fileName)
{
    for (const auto &item : get_active_filter_list()) {
        OBSSourceAutoRelease source = get_translator_filter(item.uuid);
        if (!source)
            continue;
        OBSDataAutoRelease settings = obs_source_get_settings(source);
        if (get_translator_engine(settings) == TranslatorEngine::Local &&
            !obs_data_get_bool(settings, "use_custom_model") &&
            fileName == obs_data_get_string(settings, "model_settings"))
            obs_source_update(source, nullptr);
    }
}

void toggle_active_filter_pause(const std::string &uuid) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = find_filter_locked(uuid);
	if (fd) {
		bool current = fd->is_paused.load();
		fd->is_paused.store(!current);
		blog(LOG_INFO, "[AI Translator] Filter translation %s from UI", !current ? "PAUSED" : "RESUMED");
	}
}


void clear_active_filter_subtitles(const std::string &uuid) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = find_filter_locked(uuid);
	if (fd) {
		blog(LOG_INFO, "[AI Translator] Clear solicitado desde UI — señalizando worker thread...");

		// 1. Purgar raw PCM queue (seguro: raw_pcm_mutex protege este deque)
		{
			std::lock_guard<std::mutex> raw_lock(fd->raw_pcm_mutex);
			fd->pcm_raw_queue.clear();
		}

		// 2. Avanzar sentence_id atómicamente para invalidar respuestas en vuelo del servidor.
		//    El worker leerá el nuevo ID en su próxima iteración.
		fd->vad.sentence_id.fetch_add(1, std::memory_order_relaxed);

		// 3. Señalizar al worker thread para que aplique el reset VAD de forma thread-safe.
		//    El worker es el único propietario legítimo de vad.speaking, vad.speech_frames,
		//    vad.preroll, vad.overlap_buffer y vad_accum_buffer. Modificarlos desde el UI
		//    thread sin sincronización es una data race (UB en C++). El worker aplicará
		//    el reset al inicio de su próxima iteración (latencia máxima: 50 ms).
		fd->clear_requested.store(true, std::memory_order_release);

		// 4. Limpiar el estado del animator (tiene su propio mutex interno — thread-safe)
		if (fd->animator) {
			fd->animator->clear();
		}

		// 5. Enviar clear inmediato al source de subtítulos para que la pantalla se vacíe
		update_subtitle_source(fd, "", true, (size_t)-1);

		blog(LOG_INFO, "[AI Translator] Clear UI completado. Worker aplicará reset VAD en próxima iteración (<50ms).");
	}
}

static bool open_dock_clicked(obs_properties_t *, obs_property_t *property, void *data)
{
    const auto *filter = static_cast<const ai_filter_data *>(data);
    const bool registered = translator_dock_registered();
    if (!registered)
        init_translator_dock();
    open_translator_dock(filter ? obs_source_get_uuid(filter->context) : nullptr);
    if (property && (registered || translator_dock_registered())) {
        obs_property_set_description(property, obs_module_text("DockAdded"));
        obs_property_set_enabled(property, false);
    }
    return false;
}

static obs_properties_t *ai_filter_get_properties(void *data)
{
    obs_properties_t *properties = obs_properties_create();
    const bool dockVisible = translator_dock_visible();
    const char *label = dockVisible ? obs_module_text("DockAdded")
                        : translator_dock_registered() ? obs_module_text("OpenDock")
                                                       : obs_module_text("AddDock");
    auto *dockButton = obs_properties_add_button2(properties, "open_vocalis_dock", label,
                                                  open_dock_clicked, data);
    obs_property_set_enabled(dockButton, !dockVisible);
    obs_property_set_long_description(dockButton, obs_module_text("DockHint"));
    return properties;
}

// Return filter name string
static const char *ai_filter_get_name(void *data)
{
	(void)data;
	return obs_module_text("Translator");
}

static void start_transcription_backend(ai_filter_data *filter)
{
    if (!filter->use_remote_transcription) {
        std::lock_guard<std::mutex> lock(filter->backend_mutex);
        filter->processor = new audio_processor(filter->current_model_path, filter->use_gpu);
        return;
    }

    bool autoConnect = filter->auto_connect;
    if (autoConnect) {
        std::lock_guard<std::mutex> lock(s_filters_mutex);
        for (const ai_filter_data *other : s_active_filters) {
            if (other != filter && other->use_remote_transcription &&
                (other->auto_connect || (other->remote_client && other->remote_client->is_connected()))) {
                autoConnect = false;
                break;
            }
        }
    }
    if (!autoConnect)
        filter->auto_connect = false;

    const RemoteEndpoint endpoint = remote_endpoint(*filter, obs_frontend_streaming_active());
    auto result = [filter](const TranscriptionResult &response) {
        std::string chosen = response.text.empty() ? response.original_text : response.text;
        std::string language;
        {
            std::lock_guard<std::mutex> lock(filter->configuration_mutex);
            language = filter->target_language;
        }
        if (language == "original" && !response.original_text.empty()) {
            chosen = response.original_text;
        } else if (!language.empty()) {
            auto translation = response.translations.find(language);
            if (translation != response.translations.end() && !translation->second.empty())
                chosen = translation->second;
        }
        std::string text = sanitize_text(chosen);
        if (!text.empty() || response.is_final)
            emit_caption(filter, text, response.is_final, response.sentence_id,
                         response.translations, response.original_text);
    };
    auto status = [filter](const std::string &message) {
        std::lock_guard<std::mutex> lock(filter->status_mutex);
        filter->connection_status = message;
    };
    status("Disconnected");

    std::lock_guard<std::mutex> lock(filter->backend_mutex);
    filter->remote_client = new RemoteTranscriber(endpoint.url, result, status, autoConnect, endpoint.token);
}

// Apply updated plugin settings.
static void ai_filter_update(void *data, obs_data_t *settings)
{
	ai_filter_data *fd = static_cast<ai_filter_data *>(data);

    const bool old_use_remote = fd->use_remote_transcription;
    const bool old_use_gpu = fd->use_gpu;
    const bool old_auto_connect = fd->auto_connect;
    const auto engine = get_translator_engine(settings);
    fd->use_remote_transcription = engine != TranslatorEngine::Local;
    obs_data_set_bool(settings, "use_remote_transcription", fd->use_remote_transcription);

    {
        std::lock_guard<std::mutex> lock(fd->configuration_mutex);
        fd->engine = engine;
        fd->target_source_name = obs_data_get_string(settings, "target_source_name");
        fd->current_language = obs_data_get_string(settings, "lang_in");
        fd->target_language = obs_data_get_string(settings, "lang_out");
        if (engine == TranslatorEngine::Local && fd->target_language != "en")
            fd->target_language = "original";
        fd->local_translation = fd->target_language == "en";
        fd->whisper_threads = int(obs_data_get_int(settings, "whisper_threads"));

        fd->ws_url = obs_data_get_string(settings, "ws_url");
        fd->ws_token = obs_data_get_string(settings, "ws_token");
        fd->twitch_enabled = obs_data_get_bool(settings, "twitch_enabled");
        fd->allow_offline_subtitles = obs_data_get_bool(settings, "allow_offline_subtitles");
        fd->twitch_target_langs = obs_data_get_string(settings, "twitch_target_langs");
    }
    fd->use_gpu = std::string(obs_data_get_string(settings, "local_compute")) != "cpu";
	fd->auto_clear_seconds = (int)obs_data_get_int(settings, "auto_clear_seconds");
	fd->max_lines = (size_t)obs_data_get_int(settings, "max_lines");
	double cfg_vad_thold = obs_data_get_double(settings, "vad_threshold");
	fd->vad_threshold = (cfg_vad_thold > 0.0) ? (float)cfg_vad_thold : 0.50f;
	fd->vad_silence_rms_threshold = (float)obs_data_get_double(settings, "vad_rms");
	fd->vad_min_speech_ms = (size_t)obs_data_get_int(settings, "vad_min_speech");
	fd->vad_silence_hangover_ms = (size_t)obs_data_get_int(settings, "vad_hangover");

	// Map partial_mode string -> synchronized timing presets
	{
		const char *mode = obs_data_get_string(settings, "partial_mode");
		int custom_ms = (int)obs_data_get_int(settings, "custom_partial_interval_ms");
		if (custom_ms < 500) custom_ms = 500;

		if (mode && strcmp(mode, "realtime") == 0) {
			fd->partial_send_interval_ms = 500;
			fd->vad_silence_hangover_ms = 350;
			fd->vad_min_speech_ms = 150;
			if (fd->animator) {
				fd->animator->set_partial_throttle_ms(300);
				fd->animator->set_final_display_lock_ms(150);
			}
		} else if (mode && strcmp(mode, "precision") == 0) {
			fd->partial_send_interval_ms = 1800;
			fd->vad_silence_hangover_ms = 750;
			fd->vad_min_speech_ms = 300;
			if (fd->animator) {
				fd->animator->set_partial_throttle_ms(1000);
				fd->animator->set_final_display_lock_ms(350);
			}
		} else if (mode && strcmp(mode, "custom") == 0) {
			fd->partial_send_interval_ms = (size_t)custom_ms;
			fd->vad_min_speech_ms = (size_t)obs_data_get_int(settings, "vad_min_speech");
			fd->vad_silence_hangover_ms = (size_t)obs_data_get_int(settings, "vad_hangover");
			if (fd->animator) {
				int throttle = (int)fd->partial_send_interval_ms * 2 / 3;
				if (throttle < 300) throttle = 300;
				fd->animator->set_partial_throttle_ms(throttle);
				fd->animator->set_final_display_lock_ms(250);
			}
		} else { // "balanced" or default
			fd->partial_send_interval_ms = 1300;
			fd->vad_silence_hangover_ms = 500;
			fd->vad_min_speech_ms = 250;
			if (fd->animator) {
				fd->animator->set_partial_throttle_ms(800);
				fd->animator->set_final_display_lock_ms(250);
			}
		}

		// Ensure strictly at least 500 ms floor under any circumstance
		if (fd->partial_send_interval_ms < 500) {
			fd->partial_send_interval_ms = 500;
		}

		fd->partial_mode = mode ? mode : "balanced";
	}

	if (fd->animator) {
		fd->animator->set_auto_clear_seconds(fd->auto_clear_seconds);
		fd->animator->set_max_lines(fd->max_lines);
	}

    const std::string oldPath = fd->current_model_path;
    if (engine == TranslatorEngine::Local) {
        QString modelPath;
        if (obs_data_get_bool(settings, "use_custom_model")) {
            const QString custom = QString::fromUtf8(obs_data_get_string(settings, "custom_model_path"));
            const QFileInfo model(custom);
            if ((model.suffix().compare("bin", Qt::CaseInsensitive) == 0 ||
                 model.suffix().compare("gguf", Qt::CaseInsensitive) == 0) && model.isFile() && model.isReadable())
                modelPath = custom;
        } else {
            const QString model = QString::fromUtf8(obs_data_get_string(settings, "model_settings"));
            modelPath = WhisperModelManager::modelPath(model.isEmpty() ? QString("ggml-tiny.bin") : model);
        }

        // Keep a loaded model available while the newly selected one downloads.
        if (modelPath.isEmpty() && !old_use_remote && fd->processor &&
            fd->processor->is_ready() && QFileInfo(QString::fromStdString(oldPath)).isFile())
            modelPath = QString::fromStdString(oldPath);
        fd->current_model_path = modelPath.toStdString();

        // English-only models cannot translate to English: caption stays Original.
        {
            std::lock_guard<std::mutex> lock(fd->configuration_mutex);
            if (fd->target_language == "en" && english_only_model_name(fd->current_model_path)) {
                fd->target_language = "original";
                fd->local_translation = false;
            }
        }
    }

    fd->auto_connect = obs_data_get_bool(settings, "auto_connect");

    if (fd->use_remote_transcription && fd->remote_client) {
        if (fd->auto_connect != old_auto_connect)
            fd->remote_client->set_auto_connect(fd->auto_connect);
        update_remote_endpoint(*fd, obs_frontend_streaming_active());
        return;
    }

    // Creation initializes the backend after loading settings.
    if (!fd->processor && !fd->remote_client)
        return;
    if (old_use_remote == fd->use_remote_transcription && oldPath == fd->current_model_path && old_use_gpu == fd->use_gpu)
        return;

    fd->stop_worker.store(true);
    fd->raw_cv.notify_all();
    fd->cv.notify_all();
    if (fd->worker_thread.joinable())
        fd->worker_thread.join();

    {
        std::lock_guard<std::mutex> backendLock(fd->backend_mutex);
        delete fd->remote_client;
        fd->remote_client = nullptr;
        delete fd->processor;
        fd->processor = nullptr;
    }
    start_transcription_backend(fd);
    if (fd->use_remote_transcription)
        obs_data_set_bool(settings, "auto_connect", fd->auto_connect);

    fd->stop_worker.store(false);
    fd->worker_thread = std::thread(transcription_worker, fd);
}

// ─────────────────────────────────────────────────────────────────────────────
// ai_filter_create
// ─────────────────────────────────────────────────────────────────────────────
static void update_obs_text_source(ai_filter_data *data, const std::string &display_text,
				    bool is_partial)
{
	if (!data) return;

    std::unique_lock<std::mutex> lock(data->configuration_mutex);
	obs_source_t *custom_source = nullptr;
	if (data->subtitle_weak_ref) {
		custom_source = obs_weak_source_get_source(data->subtitle_weak_ref);
		if (!custom_source) {
			obs_weak_source_release(data->subtitle_weak_ref);
			data->subtitle_weak_ref = nullptr;
		} else {
			if (strcmp(obs_source_get_name(custom_source), data->target_source_name.c_str()) != 0) {
				obs_source_release(custom_source);
				custom_source = nullptr;
				obs_weak_source_release(data->subtitle_weak_ref);
				data->subtitle_weak_ref = nullptr;
			}
		}
	}
	
	if (!custom_source && !data->target_source_name.empty()) {
		using EnumParam = std::pair<obs_source_t **, std::string>;
		EnumParam param = {&custom_source, data->target_source_name};

		obs_enum_sources(
			[](void *p, obs_source_t *source) {
				auto *search = (EnumParam *)p;
				if (strcmp(obs_source_get_unversioned_id(source), "fuente_subtitulos_ia") == 0 &&
				    strcmp(obs_source_get_name(source), search->second.c_str()) == 0) {
					*(search->first) = obs_source_get_ref(source);
					return false;
				}
				return true;
			},
			&param);
		if (custom_source) {
			data->subtitle_weak_ref = obs_source_get_weak_source(custom_source);
		}
	}

	// Automatic fallback: if target source not found or deleted, bind to any available fuente_subtitulos_ia
	uint64_t now_ms = os_gettime_ns() / 1000000ULL;
	if (!custom_source && (now_ms - data->last_source_enum_time > 1500ULL)) {
		data->last_source_enum_time = now_ms;
		obs_enum_sources(
			[](void *p, obs_source_t *source) {
				auto *target = (obs_source_t **)p;
				if (strcmp(obs_source_get_unversioned_id(source), "fuente_subtitulos_ia") == 0) {
					*target = obs_source_get_ref(source);
					return false;
				}
				return true;
			},
			&custom_source);
		if (custom_source) {
			data->target_source_name = obs_source_get_name(custom_source);
			data->subtitle_weak_ref = obs_source_get_weak_source(custom_source);
			blog(LOG_INFO, "[AI Translator] Target subtitle source automatically rebound to active source '%s'",
			     data->target_source_name.c_str());
		}
	}

	if (custom_source != nullptr) {
		std::string lang = data->target_language;
		if (lang.empty() || lang == "original") lang = data->current_language;
		if (lang == "auto" || lang.empty()) lang = "AUTO";
		for (auto &c : lang) c = toupper(c);

		obs_data_t *settings = obs_source_get_settings(custom_source);

		// Synchronize the subtitle source layout when its values change.
		int src_max_lines = (int)obs_data_get_int(settings, "max_lines");
		int src_width = (int)obs_data_get_int(settings, "custom_width");
		obs_data_t *font_obj = obs_data_get_obj(settings, "font");
		int src_font_size = font_obj ? (int)obs_data_get_int(font_obj, "size") : 45;
		if (font_obj) obs_data_release(font_obj);

		if (data->animator) {
			if (src_max_lines > 0 && src_max_lines != data->last_synced_max_lines) {
				data->last_synced_max_lines = src_max_lines;
				data->animator->set_max_lines((size_t)src_max_lines);
			}
			if (src_width > 0 && src_font_size > 0 &&
			    (src_width != data->last_synced_width || src_font_size != data->last_synced_font_size)) {
				data->last_synced_width = src_width;
				data->last_synced_font_size = src_font_size;
				data->animator->set_layout_metrics(src_width, src_font_size);
			}
		}

		obs_data_set_string(settings, "text", display_text.c_str());
		obs_data_set_string(settings, "lang_code", lang.c_str());
		
		// Pass is_partial flag so the source can apply partial/final color
		obs_data_set_bool(settings, "_is_partial", is_partial);
        lock.unlock();
		obs_source_update(custom_source, settings);
		obs_data_release(settings);
		obs_source_release(custom_source);
	}
}

static void *ai_filter_create(obs_data_t *settings, obs_source_t *source)
{
	ai_filter_data *data = new ai_filter_data();
	data->context = source;

	// Animator Initialization
	auto update_cb = [data](const std::string &display_text, bool is_partial) {
		update_obs_text_source(data, display_text, is_partial);
	};
	data->animator = new SubtitleAnimator(update_cb);
	data->resampler = nullptr;
	data->resampler_src_rate = 0;
	data->stop_worker.store(false);
	data->processor = nullptr;
	data->remote_client = nullptr;
	data->use_remote_transcription = false;
	data->ws_url = "";
	data->ws_token = "";
	data->twitch_session_id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
	data->twitch_publisher = new TwitchSubtitlePublisher();
	data->twitch_publisher->start();

    // Older scenes stored Twitch preferences with the account. Seed only fields
    // without a saved user value so each source can keep its own choices.
    VocalisSession session;
    if (VocalisSessionManager::load(session) && session.twitchConnected) {
        if (!obs_data_has_user_value(settings, "twitch_enabled"))
            obs_data_set_bool(settings, "twitch_enabled", session.twitchBroadcastEnabled);
        if (!obs_data_has_user_value(settings, "allow_offline_subtitles"))
            obs_data_set_bool(settings, "allow_offline_subtitles", session.allowOffline);
        if (!obs_data_has_user_value(settings, "twitch_target_langs"))
            obs_data_set_string(settings, "twitch_target_langs", session.twitchTargetLangs.toUtf8().constData());
    }
    obs_data_erase(settings, "twitch_access_token");

    ai_filter_update(data, settings);
    obs_data_set_string(settings, "engine_mode", translator_engine_key(data->engine));
    start_transcription_backend(data);
    if (data->use_remote_transcription)
        obs_data_set_bool(settings, "auto_connect", data->auto_connect);

	// Initialize Silero VAD
	struct whisper_vad_context_params vad_params = whisper_vad_default_context_params();
	std::string resolved_vad_path;
	char *vad_file_path = obs_module_file("models/silero_vad.bin");
	if (vad_file_path && os_file_exists(vad_file_path)) {
		resolved_vad_path = vad_file_path;
	}
	if (vad_file_path) bfree(vad_file_path);

	if (resolved_vad_path.empty()) {
		char *vad_cfg_path = obs_module_config_path("models/silero_vad.bin");
		if (vad_cfg_path && os_file_exists(vad_cfg_path)) {
			resolved_vad_path = vad_cfg_path;
		}
		if (vad_cfg_path) bfree(vad_cfg_path);
	}

	if (resolved_vad_path.empty() && os_file_exists("models/silero_vad.bin")) {
		resolved_vad_path = "models/silero_vad.bin";
	}

	if (!resolved_vad_path.empty()) {
		blog(LOG_INFO, "[AI Translator] Loading Silero VAD model from: '%s'", resolved_vad_path.c_str());
		data->vad_ctx = whisper_vad_init_from_file_with_params(resolved_vad_path.c_str(), vad_params);
		if (data->vad_ctx) {
			blog(LOG_INFO, "[AI Translator] Silero VAD v5 initialized successfully.");
		} else {
			blog(LOG_WARNING, "[AI Translator] Failed to load Silero VAD model from '%s'. Using RMS fallback.", resolved_vad_path.c_str());
		}
	} else {
		data->vad_ctx = nullptr;
		blog(LOG_WARNING, "[AI Translator] Silero VAD model (models/silero_vad.bin) not found. Using RMS fallback.");
	}

	// Spawn worker thread for asynchronous transcription
	data->worker_thread = std::thread(transcription_worker, data);

	{
		std::lock_guard<std::mutex> lock(s_filters_mutex);
		s_active_filters.push_back(data);
	}

	data->vad.speech_frames.reserve(16000 * 30);
	data->vad.preroll.reserve(16000);
	data->vad.overlap_buffer.reserve(16000);

	// Overwrite any hallucinated text saved in OBS scene collection from previous sessions
	update_subtitle_source(data, "", true, (size_t)-1);

	return data;
}

// Destroy filter instance and release resources
static void ai_filter_destroy(void *data)
{
	ai_filter_data *fd = static_cast<ai_filter_data *>(data);

	{
		std::lock_guard<std::mutex> lock(s_filters_mutex);
		auto it = std::find(s_active_filters.begin(), s_active_filters.end(), fd);
		if (it != s_active_filters.end()) {
			s_active_filters.erase(it);
		}
	}

	// 1. Stop worker threads
	fd->stop_worker.store(true);
	fd->raw_cv.notify_all();
	fd->cv.notify_all();
	if (fd->worker_thread.joinable())
		fd->worker_thread.join();

    // Wait for remote callbacks before releasing the subtitle animator.
    delete fd->remote_client;
    fd->remote_client = nullptr;

    // Stop the Twitch publisher (joins its thread) before anything it could
    // touch is released; it keeps no reference back to this filter.
    delete fd->twitch_publisher;
    fd->twitch_publisher = nullptr;

	if (fd->animator) {
		delete fd->animator;
		fd->animator = nullptr;
	}
		
	if (fd->subtitle_weak_ref) {
		obs_weak_source_release(fd->subtitle_weak_ref);
		fd->subtitle_weak_ref = nullptr;
	}

	// Clean up segment queue and buffer pool
	{
		std::lock_guard<std::mutex> lock(fd->queue_mutex);
		while (!fd->segment_queue.empty()) {
			if (fd->segment_queue.front().audio) {
				delete fd->segment_queue.front().audio;
			}
			fd->segment_queue.pop();
		}
	}
	{
		std::lock_guard<std::mutex> lock(fd->pool_mutex);
		for (auto* buf : fd->buffer_pool) {
			delete buf;
		}
		fd->buffer_pool.clear();
	}

	// 3. Destroy Whisper processor
	if (fd->processor) {
		delete fd->processor;
		fd->processor = nullptr;
	}

	// 4. Free VAD context and resampler
	if (fd->vad_ctx)
		whisper_vad_free(fd->vad_ctx);
	if (fd->resampler) {
		audio_resampler_destroy(fd->resampler);
		fd->resampler = nullptr;
	}

	// 5. Delete main data structure
	delete fd;
}

// Set default filter settings
static void ai_filter_get_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "target_source_name", "");
	obs_data_set_default_string(settings, "lang_in", "es");
	obs_data_set_default_string(settings, "lang_out", "en");
	obs_data_set_default_string(settings, "model_settings", "ggml-tiny.bin");
	obs_data_set_default_string(settings, "custom_model_path", "");
	obs_data_set_default_int(settings, "whisper_threads", 4);
	obs_data_set_default_bool(settings, "use_custom_model", false);
	obs_data_set_default_string(settings, "local_compute", "auto");
	obs_data_set_default_bool(settings, "local_translation", false);
	// Remote mode defaults
	obs_data_set_default_bool(settings, "use_remote_transcription", false);
	obs_data_set_default_bool(settings, "auto_connect", false);
	obs_data_set_default_string(settings, "ws_url", "");
	obs_data_set_default_string(settings, "ws_token", "");
	obs_data_set_default_int(settings, "auto_clear_seconds", 0);
	obs_data_set_default_int(settings, "max_lines", 3);
	obs_data_set_default_string(settings, "partial_mode", "balanced");
	obs_data_set_default_int(settings, "custom_partial_interval_ms", 1000);
	obs_data_set_default_double(settings, "vad_threshold", 0.50);
	obs_data_set_default_double(settings, "vad_rms", 0.003);
	obs_data_set_default_int(settings, "vad_min_speech", 250);
	obs_data_set_default_int(settings, "vad_hangover", 500);
	obs_data_set_default_bool(settings, "twitch_enabled", false);
	obs_data_set_default_bool(settings, "allow_offline_subtitles", false);
	obs_data_set_default_string(settings, "twitch_channel_id", "");
	obs_data_set_default_string(settings, "twitch_target_langs", "en,fr,pt,ja");
}

// Fetch audio buffer from pool
static std::vector<float>* get_audio_buffer(ai_filter_data *data)
{
	std::lock_guard<std::mutex> lock(data->pool_mutex);
	if (!data->buffer_pool.empty()) {
		auto* buf = data->buffer_pool.back();
		data->buffer_pool.pop_back();
		return buf;
	}
	auto* buf = new std::vector<float>();
	buf->reserve(16000 * 30);
	return buf;
}

// Flush active speech segment to queue
static void _flush_segment(ai_filter_data *filter_data)
{
	if (filter_data->vad.speech_ms >= filter_data->vad_min_speech_ms) {
		AudioSegment seg;
		seg.audio = get_audio_buffer(filter_data);
		*seg.audio = filter_data->vad.speech_frames;
		seg.is_final = true;
		seg.sentence_id = filter_data->vad.sentence_id.load(std::memory_order_relaxed);

		{
			std::lock_guard<std::mutex> lock(filter_data->queue_mutex);
			filter_data->segment_queue.push(seg);
		}
		filter_data->cv.notify_one();

		filter_data->vad.sentence_id.fetch_add(1, std::memory_order_relaxed);

		size_t overlap_samples = OVERLAP_MS * 16;
		if (filter_data->vad.speech_frames.size() > overlap_samples) {
			filter_data->vad.overlap_buffer.assign(
				filter_data->vad.speech_frames.end() - overlap_samples,
				filter_data->vad.speech_frames.end());
		} else {
			filter_data->vad.overlap_buffer = filter_data->vad.speech_frames;
		}
	}

	filter_data->vad.speaking = false;
	filter_data->vad.speech_frames.clear();
	filter_data->vad.speech_ms = 0;
	filter_data->vad.silence_ms = 0;
	filter_data->vad.last_partial_ms = 0;
	filter_data->vad_accum_buffer.clear();
	filter_data->current_vad_prob.store(0.0f, std::memory_order_relaxed);

	if (filter_data->vad_ctx)
		whisper_vad_reset_state(filter_data->vad_ctx);
}

// Process incoming audio frame on OBS audio thread
static struct obs_audio_data *ai_filter_audio(void *data, struct obs_audio_data *audio)
{
	ai_filter_data *filter_data = static_cast<ai_filter_data *>(data);

	bool remote_active = false;
	bool local_active = false;
	{
		std::lock_guard<std::mutex> backend_lock(filter_data->backend_mutex);
		remote_active = filter_data->remote_client != nullptr && filter_data->remote_client->is_connected();
		local_active = filter_data->processor != nullptr;
	}
	bool has_backend = remote_active || local_active;
	bool should_skip = !has_backend;

	// Check if parent source is muted or inactive
	obs_source_t *parent = obs_filter_get_parent(filter_data->context);
	if (parent) {
		bool is_muted = obs_source_muted(parent);
		bool is_active = obs_source_active(parent);
		should_skip = should_skip || is_muted || !is_active;
	}

	if (filter_data->was_skipping != should_skip) {
		blog(LOG_INFO, "[AI Translator] Audio processing %s (no_backend=%d)", 
			should_skip ? "PAUSED" : "RESUMED", !has_backend);
		filter_data->was_skipping = should_skip;
		if (should_skip) {
			filter_data->vad.speaking = false;
			filter_data->vad.speech_ms = 0;
			filter_data->vad.silence_ms = 0;
			filter_data->vad_accum_buffer.clear();
			filter_data->current_vad_prob.store(0.0f, std::memory_order_relaxed);
			if (filter_data->vad_ctx)
				whisper_vad_reset_state(filter_data->vad_ctx);
		}
	}

	if (should_skip || filter_data->is_paused.load()) {
		return audio;
	}

	if (has_backend) {
		size_t num_samples = audio->frames;

		struct obs_audio_info oai;
		if (obs_get_audio_info(&oai) && num_samples > 0) {
			// Capture sample rate for the worker thread
			filter_data->obs_sample_rate = oai.samples_per_sec;

			// Downmix all available channels to a single mono frame
			std::vector<float> mixed_frame(num_samples, 0.0f);
			uint32_t channels = get_audio_channels(oai.speakers);
			int active_channels = 0;
			
			for (uint32_t c = 0; c < channels && c < MAX_AV_PLANES; c++) {
				if (audio->data[c] != nullptr) {
					float *chan_data = (float *)audio->data[c];
					for (size_t i = 0; i < num_samples; i++) {
						mixed_frame[i] += chan_data[i];
					}
					active_channels++;
				}
			}

			if (active_channels > 1) {
				float inv_channels = 1.0f / (float)active_channels;
				for (size_t i = 0; i < num_samples; i++) {
					mixed_frame[i] *= inv_channels;
				}
			}

			if (active_channels > 0) {
				std::lock_guard<std::mutex> lock(filter_data->raw_pcm_mutex);
				// Bound the ring buffer to avoid unbounded memory growth
				// if the worker thread falls behind (drop oldest frames)
				if (filter_data->pcm_raw_queue.size() < 200) {
					filter_data->pcm_raw_queue.push_back(std::move(mixed_frame));
				}
				filter_data->raw_cv.notify_one();
			}
		}
	}

	return audio;
}

// Register OBS filter source info
extern "C" struct obs_source_info get_ai_filter_info()
{
	struct obs_source_info info = {0};
	info.id = "ai_translation_filter";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_AUDIO;
	info.get_name = ai_filter_get_name;
	info.get_defaults = ai_filter_get_defaults;
	info.update = ai_filter_update;
	info.create = ai_filter_create;
	info.destroy = ai_filter_destroy;
	info.get_properties = ai_filter_get_properties;
	info.filter_audio = ai_filter_audio;
	return info;
}
