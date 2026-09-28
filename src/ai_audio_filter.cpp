#include "ai_audio_filter.h"
#include "audio_processor.h"
#include "remote_transcriber.h"
#include "vocalis_endpoints.h"
#include "ui/vocalis_session_manager.h"
#include "ui/twitch_session_manager.h"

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
	bool speaking = false;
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
	bool use_remote_transcription; // Enable remote WebSocket server
	bool auto_connect{false};      // Connect automatically on filter startup
	std::string ws_url;            // WebSocket server target URL
	std::string ws_token;          // Authentication token
	std::string connection_status{"Disconnected"};
	std::mutex status_mutex;
	obs_source_t *self_source{nullptr};
	std::string current_language;
	std::string target_language;
	bool local_translation;
	bool use_gpu;
	int whisper_threads;
	std::string current_model_path;
	std::string target_source_name;

	// Twitch Extension configuration
	bool twitch_enabled{false};
	bool allow_offline_subtitles{false};
	std::string twitch_channel_id;
	std::string twitch_target_langs;

	// Configure partial update interval
	size_t partial_send_interval_ms{1000};

	// Queue raw PCM frames for worker thread
	std::deque<std::vector<float>> pcm_raw_queue;
	std::mutex raw_pcm_mutex;
	std::condition_variable raw_cv;
	uint32_t obs_sample_rate{0};

	// Manage VAD and segment queue
	float vad_threshold{0.50f};
	float vad_silence_rms_threshold{0.003f};
	size_t vad_min_speech_ms{250};
	size_t vad_silence_hangover_ms{500};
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
	int auto_clear_seconds{5};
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
	int last_synced_auto_clear{-1};
	int last_synced_width{0};
	int last_synced_font_size{0};
	uint64_t last_source_enum_time{0};
};

static std::mutex s_filters_mutex;
static std::vector<ai_filter_data*> s_active_filters;

// Construct WebSocket URL with parameters
static std::string build_full_ws_url(const std::string &url, const std::string &token,
				    const std::string &lang_in, const std::string &lang_out,
				    const std::string &show_partial, bool twitch_enabled = false,
				    const std::string &broadcaster_id = "", const std::string &target_langs = "",
				    bool allow_offline = false)
{
	auto trim_string = [](std::string s) {
		s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return std::isspace(c); }), s.end());
		return s;
	};

	std::string clean_url = trim_string(url);
	std::string clean_token = trim_string(token);

	if (clean_url.empty() || clean_url == "default") {
		clean_url = VocalisEndpoints::getDefaultWsUrl().toStdString();
	}
	if (clean_url.empty()) return clean_url;
	std::string full_url = clean_url;
	bool has_query = (full_url.find('?') != std::string::npos);

	auto append_param = [&](const std::string &key, const std::string &val) {
		if (val.empty()) return;
		// Do not duplicate parameter if already present in full_url
		if (has_query && (full_url.find("?" + key + "=") != std::string::npos || full_url.find("&" + key + "=") != std::string::npos))
			return;

		if (has_query) full_url += "&" + key + "=" + val;
		else { full_url += "?" + key + "=" + val; has_query = true; }
	};

	std::string final_token = clean_token;
	std::string final_broadcaster = trim_string(broadcaster_id);
	std::string final_target_langs = trim_string(target_langs);
	bool final_twitch = twitch_enabled;
	bool final_allow_offline = allow_offline;

	// Consultar VocalisSessionManager para sincronizar datos de Twitch de la sesión activa
	VocalisSession vocSession;
	if (VocalisSessionManager::load(vocSession)) {
		if (vocSession.twitchConnected && !vocSession.twitchChannelId.trimmed().isEmpty()) {
			final_broadcaster = vocSession.twitchChannelId.trimmed().toStdString();
		}
		if (final_target_langs.empty() && !vocSession.twitchTargetLangs.trimmed().isEmpty()) {
			final_target_langs = vocSession.twitchTargetLangs.trimmed().toStdString();
		}
		if (!final_twitch && vocSession.twitchConnected && vocSession.twitchBroadcastEnabled) {
			final_twitch = true;
		}
		if (!final_allow_offline && vocSession.allowOffline) {
			final_allow_offline = true;
		}
	}

	if (final_token.empty() && final_broadcaster.rfind("voc_live_", 0) == 0) {
		final_token = final_broadcaster;
		final_broadcaster = "";
	}
	if (final_token.empty()) {
		QString vocalisKey = VocalisSessionManager::getStoredStreamerKey();
		if (!vocalisKey.isEmpty()) {
			final_token = vocalisKey.trimmed().toStdString();
		} else {
			QString storedKey = TwitchSessionManager::getStoredStreamerKey();
			if (!storedKey.isEmpty()) {
				final_token = storedKey.trimmed().toStdString();
			}
		}
	}

	// Comprobar si OBS está transmitiendo en vivo actualmente
	bool is_live = false;
	try {
		is_live = obs_frontend_streaming_active();
	} catch (...) {
		is_live = false;
	}

	// Por defecto (allow_offline=false), si el stream no está en vivo, no emitir a Twitch
	bool effective_twitch = final_twitch && (final_allow_offline || is_live);

	// Streamer Key token is transmitted securely via WebSocket HTTP headers (Authorization / X-Streamer-Key).
	// Do NOT append token to query parameters to prevent token leakage in proxy logs, server logs, and URLs.
	append_param("lang_in", trim_string(lang_in));
	append_param("lang_out", trim_string(lang_out));
	append_param("show_partial", show_partial);
	append_param("twitch_enabled", effective_twitch ? "true" : "false");
	append_param("allow_offline", final_allow_offline ? "true" : "false");

	if (!final_broadcaster.empty()) {
		append_param("broadcaster_id", final_broadcaster);
	}
	if (effective_twitch) {
		if (!final_target_langs.empty()) {
			append_param("target_langs", final_target_langs);
		}
	}

	return full_url;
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
			} else if (data->use_remote_transcription && data->remote_client) {
				// Send segment to remote WebSocket server
				blog(LOG_DEBUG,
				     "[AI Translator] -> Remote: send segment %zu (%s, %zu samples)",
				     segment.sentence_id, segment.is_final ? "FINAL" : "PARTIAL",
				     segment.audio->size());
				data->remote_client->send_audio(*segment.audio, segment.sentence_id,
				                                segment.is_final);
			} else if (data->processor) {
				// Process segment with local Whisper model
				std::string raw_texto = data->processor->process_audio(
					*segment.audio, data->current_language, data->local_translation, "",
					data->whisper_threads);
				std::string texto = sanitize_text(raw_texto);
				if (!texto.empty() || segment.is_final)
					update_subtitle_source(data, texto, segment.is_final, segment.sentence_id);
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

// Disconnect all other filters in OBS to enforce strict single-connection rule
static void disconnect_other_filters_locked(ai_filter_data *current_filter)
{
	for (ai_filter_data *other : s_active_filters) {
		if (other != current_filter && other != nullptr) {
			if (other->remote_client) {
				blog(LOG_INFO, "[AI Translator] Disconnecting conflicting filter instance to enforce single active connection.");
				other->remote_client->trigger_disconnect();
				{
					std::lock_guard<std::mutex> slock(other->status_mutex);
					other->connection_status = "Disconnected";
				}
			}
			if (other->auto_connect) {
				other->auto_connect = false;
				if (other->context) {
					obs_data_t *s = obs_source_get_settings(other->context);
					if (s) {
						obs_data_set_bool(s, "auto_connect", false);
						obs_source_update(other->context, s);
						obs_data_release(s);
					}
				}
			}
		}
	}
}

// Handle connect button click event
static bool on_connect_clicked(obs_properties_t *props, obs_property_t *p, void *data)
{
	(void)props;
	(void)p;
	ai_filter_data *fd = static_cast<ai_filter_data *>(data);
	if (!fd || !fd->remote_client)
		return false;

	{
		std::lock_guard<std::mutex> lock(s_filters_mutex);
		disconnect_other_filters_locked(fd);
	}

	std::string show_partial = "true";
	std::string full_url = build_full_ws_url(fd->ws_url, fd->ws_token,
	                                          fd->current_language, fd->target_language, show_partial,
	                                          fd->twitch_enabled, fd->twitch_channel_id, fd->twitch_target_langs,
	                                          fd->allow_offline_subtitles);

	if (full_url.empty()) {
		blog(LOG_INFO, "[AI Translator] Connect button pressed with empty URL -> Disconnecting");
	} else {
		blog(LOG_INFO, "[AI Translator] Connect button pressed");
	}
	std::string effective_token = fd->ws_token;
	if (effective_token.empty()) {
		QString storedKey = VocalisSessionManager::getStoredStreamerKey();
		if (storedKey.isEmpty()) {
			storedKey = TwitchSessionManager::getStoredStreamerKey();
		}
		if (!storedKey.isEmpty()) {
			effective_token = storedKey.trimmed().toStdString();
		}
	}
	fd->remote_client->set_auth_token(effective_token);
	fd->remote_client->update_url(full_url);

	bool url_changed = (full_url != fd->remote_client->get_url());
	bool is_connected = fd->remote_client->is_connected();

	// Optimistically update the UI to show that an action is taking place.
	// The true status will be updated asynchronously.
	std::string optimistic_status;
	if (full_url.empty()) {
		optimistic_status = "Disconnected";
	} else if (url_changed || !is_connected) {
		optimistic_status = "Connecting...";
	} else {
		// URL didn't change and we are already connected. Fetch the true status from the background thread safely.
		std::lock_guard<std::mutex> lock(fd->status_mutex);
		optimistic_status = fd->connection_status;
	}

	obs_property_t *status_prop = obs_properties_get(props, "status_label");
	if (status_prop) {
		obs_property_set_description(status_prop, ("Status: " + optimistic_status).c_str());
	}

	return true; // Force UI refresh
}

// Exported getter for the Qt UI
std::string get_filter_connection_status(void* data) {
	ai_filter_data* fd = static_cast<ai_filter_data*>(data);
	if (!fd) return "Unknown";
	std::lock_guard<std::mutex> lock(fd->status_mutex);
	return fd->connection_status;
}

static ai_filter_data* get_filter_locked(void *filter_ptr) {
	if (s_active_filters.empty()) return nullptr;
	if (filter_ptr) {
		for (ai_filter_data *fd : s_active_filters) {
			if (static_cast<void*>(fd) == filter_ptr) return fd;
		}
	}
	return s_active_filters.front();
}

std::vector<ActiveFilterItem> get_active_filter_list() {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	std::vector<ActiveFilterItem> list;
	for (ai_filter_data *fd : s_active_filters) {
		if (!fd) continue;
		ActiveFilterItem item;
		item.filter_ptr = static_cast<void*>(fd);
		std::string name;
		if (fd->context) {
			obs_source_t *parent = obs_filter_get_parent(fd->context);
			const char *pname = parent ? obs_source_get_name(parent) : nullptr;
			const char *fname = obs_source_get_name(fd->context);
			if (pname && pname[0] != '\0') {
				name = std::string(pname);
				if (fname && strcmp(fname, "Translator") != 0 && strcmp(fname, "Traductor") != 0 && strcmp(fname, "Traductor IA") != 0 && fname[0] != '\0') {
					name += " (" + std::string(fname) + ")";
				}
			} else if (fname && fname[0] != '\0') {
				name = fname;
			}
		}
		if (name.empty()) {
			name = "Microphone " + std::to_string(list.size() + 1);
		}
		item.display_name = name;
		list.push_back(item);
	}
	return list;
}

FilterStatusInfo get_active_filter_status(void *filter_ptr) {
	FilterStatusInfo info;
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
	if (!fd) {
		info.has_active_filter = false;
		return info;
	}

	info.has_active_filter = true;
	info.filter_ptr = static_cast<void*>(fd);
	info.is_remote = fd->use_remote_transcription;
	info.auto_connect = fd->auto_connect;
	info.twitch_enabled = fd->twitch_enabled;
	info.allow_offline_subtitles = fd->allow_offline_subtitles;
	info.is_connected = (fd->remote_client != nullptr && fd->remote_client->is_connected());
	{
		std::lock_guard<std::mutex> slock(fd->status_mutex);
		info.connection_status = fd->connection_status;
	}
	info.server_url = fd->ws_url;
	info.in_speech = fd->vad.speaking;
	info.vad_prob = fd->current_vad_prob.load(std::memory_order_relaxed);
	info.vad_model_loaded = (fd->vad_ctx != nullptr);
	info.input_lang = fd->current_language.empty() ? "auto" : fd->current_language;
	info.target_lang = fd->target_language.empty() ? "en" : fd->target_language;
	info.is_paused = fd->is_paused.load();
	info.source_context = fd->context;
	if (fd->context) {
		obs_source_t *parent = obs_filter_get_parent(fd->context);
		if (parent) {
			info.is_muted = obs_source_muted(parent) || !obs_source_active(parent);
		}
	}
	if (fd->remote_client) {
		info.remaining_seconds = fd->remote_client->get_remaining_seconds();
		info.expires_at_ms = fd->remote_client->get_expires_at_ms();
		info.server_offset_ms = fd->remote_client->get_server_offset_ms();
	}
	return info;
}

void trigger_active_filter_connect(void *filter_ptr) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
	if (fd && fd->use_remote_transcription && fd->remote_client) {
		// Enforce single connection: disconnect all other filters in OBS first
		disconnect_other_filters_locked(fd);

		blog(LOG_INFO, "[AI Translator] Triggering manual connect from UI");
		std::string effective_token = fd->ws_token;
		if (effective_token.empty()) {
			QString storedKey = VocalisSessionManager::getStoredStreamerKey();
			if (storedKey.isEmpty()) {
				storedKey = TwitchSessionManager::getStoredStreamerKey();
			}
			if (!storedKey.isEmpty()) {
				effective_token = storedKey.trimmed().toStdString();
			}
		}
		std::string full_url = build_full_ws_url(fd->ws_url, effective_token,
		                                         fd->current_language, fd->target_language, "true",
		                                         fd->twitch_enabled, fd->twitch_channel_id, fd->twitch_target_langs,
		                                         fd->allow_offline_subtitles);
		{
			std::lock_guard<std::mutex> slock(fd->status_mutex);
			fd->connection_status = "Connecting...";
		}
		fd->remote_client->set_auth_token(effective_token);
		fd->remote_client->update_url(full_url, true);
	}
}

void trigger_active_filter_disconnect(void *filter_ptr) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
	if (fd && fd->use_remote_transcription && fd->remote_client) {
		blog(LOG_INFO, "[AI Translator] Triggering manual disconnect from UI");
		fd->auto_connect = false;
		if (fd->context) {
			obs_data_t *s = obs_source_get_settings(fd->context);
			if (s) {
				obs_data_set_bool(s, "auto_connect", false);
				obs_source_update(fd->context, s);
				obs_data_release(s);
			}
		}
		fd->remote_client->trigger_disconnect();
		{
			std::lock_guard<std::mutex> slock(fd->status_mutex);
			fd->connection_status = "Disconnected";
		}
	}
}

void trigger_active_filter_reconnect(void *filter_ptr) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
	if (fd && fd->use_remote_transcription && fd->remote_client) {
		// Enforce single connection: disconnect all other filters in OBS first
		disconnect_other_filters_locked(fd);

		blog(LOG_INFO, "[AI Translator] Triggering manual reconnect from UI");
		std::string effective_token = fd->ws_token;
		if (effective_token.empty()) {
			QString storedKey = VocalisSessionManager::getStoredStreamerKey();
			if (storedKey.isEmpty()) {
				storedKey = TwitchSessionManager::getStoredStreamerKey();
			}
			if (!storedKey.isEmpty()) {
				effective_token = storedKey.trimmed().toStdString();
			}
		}
		std::string full_url = build_full_ws_url(fd->ws_url, effective_token,
		                                         fd->current_language, fd->target_language, "true",
		                                         fd->twitch_enabled, fd->twitch_channel_id, fd->twitch_target_langs,
		                                         fd->allow_offline_subtitles);
		{
			std::lock_guard<std::mutex> slock(fd->status_mutex);
			fd->connection_status = "Connecting...";
		}
		fd->remote_client->set_auth_token(effective_token);
		fd->remote_client->update_url(full_url, true);
	}
}

void toggle_active_filter_twitch(void *filter_ptr) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
	if (fd && fd->context) {
		obs_data_t *settings = obs_source_get_settings(fd->context);
		if (settings) {
			bool current = obs_data_get_bool(settings, "twitch_enabled");
			obs_data_set_bool(settings, "twitch_enabled", !current);
			obs_source_update(fd->context, settings);
			obs_data_release(settings);
			blog(LOG_INFO, "[AI Translator] Twitch broadcast toggled to: %s", !current ? "ON" : "OFF");
		}
	}
}

void sync_global_twitch_to_all_filters(const std::string &channel_id, const std::string &username,
                                       const std::string &token, const std::string &target_langs,
                                       bool twitch_enabled)
{
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	for (ai_filter_data *fd : s_active_filters) {
		if (!fd) continue;
		fd->twitch_channel_id = channel_id;
		fd->twitch_target_langs = target_langs;
		fd->twitch_enabled = twitch_enabled;
		if (fd->context) {
			obs_data_t *settings = obs_source_get_settings(fd->context);
			if (settings) {
				obs_data_set_string(settings, "twitch_channel_id", channel_id.c_str());
				obs_data_set_string(settings, "twitch_username", username.c_str());
				obs_data_erase(settings, "twitch_access_token");
				obs_data_set_string(settings, "twitch_target_langs", target_langs.c_str());
				obs_data_set_bool(settings, "twitch_enabled", twitch_enabled);
				obs_source_update(fd->context, settings);
				obs_data_release(settings);
			}
		}
	}
}

void sync_global_twitch_enabled_to_all_filters(bool twitch_enabled)
{
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	for (ai_filter_data *fd : s_active_filters) {
		if (!fd) continue;
		fd->twitch_enabled = twitch_enabled;
		if (fd->context) {
			obs_data_t *settings = obs_source_get_settings(fd->context);
			if (settings) {
				obs_data_set_bool(settings, "twitch_enabled", twitch_enabled);
				obs_source_update(fd->context, settings);
				obs_data_release(settings);
			}
		}
	}
}

void sync_global_allow_offline_to_all_filters(bool allow_offline)
{
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	for (ai_filter_data *fd : s_active_filters) {
		if (!fd) continue;
		fd->allow_offline_subtitles = allow_offline;
		if (fd->context) {
			obs_data_t *settings = obs_source_get_settings(fd->context);
			if (settings) {
				obs_data_set_bool(settings, "allow_offline_subtitles", allow_offline);
				obs_source_update(fd->context, settings);
				obs_data_release(settings);
			}
		}
	}
}

void set_active_filter_auto_connect(void *filter_ptr, bool auto_connect) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
	if (fd) {
		fd->auto_connect = auto_connect;
		if (fd->remote_client) {
			fd->remote_client->set_auto_connect(auto_connect);
		}
		if (fd->context) {
			obs_data_t *settings = obs_source_get_settings(fd->context);
			if (settings) {
				obs_data_set_bool(settings, "auto_connect", auto_connect);
				obs_source_update(fd->context, settings);
				obs_data_release(settings);
			}
		}

		// Enforce single auto-connect rule across all filters
		if (auto_connect) {
			for (ai_filter_data *other : s_active_filters) {
				if (other != fd && other != nullptr) {
					other->auto_connect = false;
					if (other->remote_client) {
						other->remote_client->set_auto_connect(false);
					}
					if (other->context) {
						obs_data_t *s = obs_source_get_settings(other->context);
						if (s) {
							obs_data_set_bool(s, "auto_connect", false);
							obs_source_update(other->context, s);
							obs_data_release(s);
						}
					}
				}
			}
		}
	}
}

void toggle_active_filter_pause(void *filter_ptr) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
	if (fd) {
		bool current = fd->is_paused.load();
		fd->is_paused.store(!current);
		blog(LOG_INFO, "[AI Translator] Filter translation %s from UI", !current ? "PAUSED" : "RESUMED");
	}
}


void clear_active_filter_subtitles(void *filter_ptr) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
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

obs_source_t* get_active_filter_source(void *filter_ptr) {
	std::lock_guard<std::mutex> lock(s_filters_mutex);
	ai_filter_data* fd = get_filter_locked(filter_ptr);
	if (fd) {
		return fd->context;
	}
	return nullptr;
}

// Handle remote transcription toggle event
static bool on_remote_transcription_toggled(obs_properties_t *props, obs_property_t *p,
                                             obs_data_t *settings)
{
	(void)p;
	bool use_remote = obs_data_get_bool(settings, "use_remote_transcription");
	obs_property_t *model_group = obs_properties_get(props, "grp_models");
	if (model_group)
		obs_property_set_visible(model_group, !use_remote);
	return true;
}

// Build OBS plugin properties UI
obs_properties_t *ai_filter_get_properties(void *data)
{
	(void)data;
	obs_properties_t *props = obs_properties_create();

	// ── Group 1: Local Speech Engine (Whisper) ─────────────────────────
	obs_properties_t *group_model = obs_properties_create();

	obs_property_t *combo_model =
		obs_properties_add_list(group_model, "model_settings", "Default Model:",
		                        OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(combo_model, "Tiny (Fast)", "ggml-tiny.bin");
	obs_property_list_add_string(combo_model, "Base (Balanced)", "ggml-base.bin");
	obs_property_list_add_string(combo_model, "Small (High Accuracy)", "ggml-small.bin");
	obs_properties_add_text(
		group_model, "model_help",
		"Larger models (Small) offer higher accuracy but consume more resources.",
		OBS_TEXT_INFO);

	obs_properties_add_bool(group_model, "use_custom_model", "Use custom model");
	obs_properties_add_path(group_model, "custom_model_path", "Or use a local model (.bin):",
	                        OBS_PATH_FILE,
	                        "Whisper Models (*.bin);;All Files (*.*)", NULL);

	obs_properties_add_bool(group_model, "processing_mode", "Use GPU Acceleration");
	obs_properties_add_text(
		group_model, "gpu_help",
		"Note: If transcription fails, uncheck this box to use your CPU.",
		OBS_TEXT_INFO);

	obs_properties_add_group(props, "grp_models", "1. Local Speech Engine (Whisper)",
	                          OBS_GROUP_NORMAL, group_model);

	// ── Group 2: Language & Output ───────────────────────────────────────────
	obs_properties_t *group_translation = obs_properties_create();

	obs_property_t *combo_in =
		obs_properties_add_list(group_translation, "lang_in", "Spoken Language:",
		                        OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(combo_in, "Automatic", "auto");
	obs_property_list_add_string(combo_in, "Spanish", "es");
	obs_property_list_add_string(combo_in, "English", "en");
	obs_property_list_add_string(combo_in, "Polish", "pl");

	obs_property_t *combo_out =
		obs_properties_add_list(group_translation, "lang_out", "Target Translation Language:",
		                        OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(combo_out, "Same as spoken (Original)", "original");
	obs_property_list_add_string(combo_out, "English", "en");
	obs_property_list_add_string(combo_out, "Spanish", "es");
	obs_property_list_add_string(combo_out, "Polish", "pl");

	obs_properties_add_text(
		group_translation, "trans_help",
		"Note: The local speech engine (Whisper) only supports translating to English. The remote server supports all languages.", OBS_TEXT_INFO);

	obs_property_t *combo_target =
		obs_properties_add_list(group_translation, "target_source_name", "OBS Subtitle Source (vocalis-captions):",
		                        OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(combo_target, "(Not selected / Inactive)", "");

	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			obs_property_t *list = (obs_property_t *)param;
			if (strcmp(obs_source_get_unversioned_id(source), "fuente_subtitulos_ia") == 0) {
				const char *name = obs_source_get_name(source);
				obs_property_list_add_string(list, name, name);
			}
			return true;
		},
		combo_target);
	
	obs_properties_add_group(props, "grp_translation", "2. Language & Output", OBS_GROUP_NORMAL,
	                         group_translation);


	// ── Group 3: Remote Transcription via WebSocket ───────────────────────────
	obs_properties_t *group_remote = obs_properties_create();

	obs_properties_add_text(group_remote, "ws_url", "WebSocket Server URL:",
	                        OBS_TEXT_DEFAULT);
	obs_properties_add_text(group_remote, "ws_token", "Authentication Token (Optional):",
	                        OBS_TEXT_PASSWORD);
	obs_properties_add_bool(group_remote, "auto_connect", "Connect automatically when OBS starts");
	obs_properties_add_bool(group_remote, "twitch_enabled", "Broadcast captions to Twitch Extension");
	obs_properties_add_bool(group_remote, "allow_offline_subtitles", "Transmit captions to Twitch while stream is offline (Testing)");

	std::string status_msg = "Disconnected";
	if (data) {
		ai_filter_data *fd = static_cast<ai_filter_data *>(data);
		if (fd->use_remote_transcription) {
			std::lock_guard<std::mutex> lock(fd->status_mutex);
			status_msg = fd->connection_status;
		} else {
			status_msg = "Inactive (Local mode active)";
		}
	}
	obs_properties_add_text(group_remote, "status_label", ("Status: " + status_msg).c_str(),
	                        OBS_TEXT_INFO);
	obs_properties_add_button2(group_remote, "connect_btn", "Connect / Refresh",
	                          on_connect_clicked, data);

	obs_properties_add_text(
		group_remote, "remote_info",
		"The server should respond with JSON:\n"
		"{\"text\": \"...\", \"sentence_id\": N, \"is_final\": true}\n"
		"Audio is streamed encoded in Opus (16kHz, mono, 24kbps).",
		OBS_TEXT_INFO);

	obs_property_t *remote_group = obs_properties_add_group(
		props, "use_remote_transcription", "3. Remote Server (WebSocket / Vocalis Cloud)",
		OBS_GROUP_CHECKABLE, group_remote);
	obs_property_set_modified_callback(remote_group, on_remote_transcription_toggled);

	obs_properties_add_int(props, "auto_clear_seconds", "Auto-clear delay in seconds (0 = never):", 0, 30, 1);

	// ── Group 4: Subtitle Display & Sampling ─────────────────────────────────
	obs_properties_t *group_partial = obs_properties_create();

	obs_property_t *combo_partial =
		obs_properties_add_list(group_partial, "partial_mode",
		                        "Subtitle update mode:",
		                        OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(combo_partial, "Real-time  —  500 ms (Continuous stream)", "realtime");
	obs_property_list_add_string(combo_partial, "Balanced   —  1300 ms (Recommended)", "balanced");
	obs_property_list_add_string(combo_partial, "High Accuracy —  1800 ms (Full sentences)", "precision");
	obs_property_list_add_string(combo_partial, "Custom  —  Configure exact milliseconds (Min 500 ms)", "custom");

	obs_properties_add_int_slider(group_partial, "custom_partial_interval_ms",
	                              "Custom interval (ms):", 500, 5000, 50);

	obs_properties_add_text(
		group_partial, "partial_mode_help",
		"⚠️ Warning: Modifying the text sampling interval is not recommended (default is 1300 ms).\n\n"
		"• Balanced (1300 ms - Recommended): Optimal balance between speed and stability.\n"
		"• Real-time (500 ms): Immediate responsiveness without pauses.\n"
		"• High Accuracy (1800 ms): Waits for more audio for context and syntactic accuracy.\n"
		"• Custom: Allows manually adjusting the sampling milliseconds (Minimum: 500 ms).",
		OBS_TEXT_INFO);

	obs_properties_add_group(props, "grp_partial", "4. Subtitle Display & Sampling",
	                         OBS_GROUP_NORMAL, group_partial);

	// ── Group 5: Advanced Settings ───────────────────────────────────────────
	obs_properties_t *group_advanced = obs_properties_create();
	obs_properties_add_int(group_advanced, "whisper_threads", "CPU Threads (Whisper):", 1, 8, 1);
	obs_properties_add_float_slider(group_advanced, "vad_threshold", "Voice Detection Sensitivity (Silero VAD):", 0.10, 0.90, 0.05);
	obs_properties_add_float_slider(group_advanced, "vad_rms", "Silence Threshold (RMS):", 0.001, 0.02, 0.001);
	obs_properties_add_int_slider(group_advanced, "vad_min_speech", "Minimum Speech Duration (ms):", 100, 2000, 100);
	obs_properties_add_int_slider(group_advanced, "vad_hangover", "Speech Hangover Delay (ms):", 100, 2000, 100);
	
	obs_properties_add_group(props, "grp_advanced", "5. Advanced Settings", OBS_GROUP_NORMAL, group_advanced);

	return props;
}

// Return filter name string
static const char *ai_filter_get_name(void *data)
{
	(void)data;
	return "Translator";
}

// Apply updated plugin settings
static void ai_filter_update(void *data, obs_data_t *settings)
{
	ai_filter_data *fd = static_cast<ai_filter_data *>(data);

	std::string old_lang_in = fd->current_language;
	std::string old_lang_out = fd->target_language;

	// Update basic settings (no backend restart required)
	fd->target_source_name = obs_data_get_string(settings, "target_source_name");
	fd->current_language = obs_data_get_string(settings, "lang_in");
	fd->target_language = obs_data_get_string(settings, "lang_out");
	fd->local_translation = (fd->target_language == "en");
	fd->use_gpu = obs_data_get_bool(settings, "processing_mode");
	fd->whisper_threads = (int)obs_data_get_int(settings, "whisper_threads");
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

	// Determine Whisper model path
	std::string old_path = fd->current_model_path;
	std::string new_path;
	bool use_custom = obs_data_get_bool(settings, "use_custom_model");
	const char *custom_path = obs_data_get_string(settings, "custom_model_path");

	if (use_custom && custom_path && custom_path[0] != '\0') {
		new_path = custom_path;
	} else {
		const char *model_size = obs_data_get_string(settings, "model_settings");
		char rel[256];
		snprintf(rel, sizeof(rel), "models/%s", (model_size && *model_size) ? model_size : "ggml-tiny.bin");

		char *cfg_path = obs_module_config_path(rel);
		if (cfg_path && os_file_exists(cfg_path)) {
			new_path = cfg_path;
			bfree(cfg_path);
		} else {
			if (cfg_path) bfree(cfg_path);
			char *abs_path = obs_module_file(rel);
			if (abs_path && os_file_exists(abs_path)) {
				new_path = abs_path;
				bfree(abs_path);
			} else {
				if (abs_path) bfree(abs_path);
				blog(LOG_ERROR, "[AI Translator] Model file not found: %s", rel);
			}
		}
	}

	// Read remote mode settings
	std::string old_show_partial = "true";
	std::string old_full_url = build_full_ws_url(fd->ws_url, fd->ws_token, old_lang_in, old_lang_out, old_show_partial,
						      fd->twitch_enabled, fd->twitch_channel_id, fd->twitch_target_langs,
						      fd->allow_offline_subtitles);
	bool old_use_remote = fd->use_remote_transcription;
	bool old_use_gpu = fd->use_gpu;

	bool new_use_remote = obs_data_get_bool(settings, "use_remote_transcription");
	bool new_use_gpu = obs_data_get_bool(settings, "processing_mode");
	std::string new_ws_url = obs_data_get_string(settings, "ws_url");
	std::string new_ws_token = obs_data_get_string(settings, "ws_token");

	bool new_twitch_enabled = obs_data_get_bool(settings, "twitch_enabled");
	bool new_allow_offline = obs_data_get_bool(settings, "allow_offline_subtitles");
	std::string new_twitch_channel_id = obs_data_get_string(settings, "twitch_channel_id");
	std::string new_twitch_target_langs = obs_data_get_string(settings, "twitch_target_langs");

	std::string new_show_partial = "true";
	std::string new_full_url = build_full_ws_url(new_ws_url, new_ws_token, fd->current_language, fd->target_language, new_show_partial,
						      new_twitch_enabled, new_twitch_channel_id, new_twitch_target_langs,
						      new_allow_offline);
	// Save updated values in data struct
	fd->current_model_path = new_path;
	fd->use_remote_transcription = new_use_remote;
	fd->auto_connect = obs_data_get_bool(settings, "auto_connect");
	fd->use_gpu = new_use_gpu;
	fd->ws_url = new_ws_url;
	fd->ws_token = new_ws_token;
	fd->twitch_enabled = new_twitch_enabled;
	fd->allow_offline_subtitles = new_allow_offline;
	fd->twitch_channel_id = new_twitch_channel_id;
	fd->twitch_target_langs = new_twitch_target_langs;

	// Update auto_connect state on existing client if active
	if (fd->remote_client) {
		fd->remote_client->set_auto_connect(fd->auto_connect);
	}

	// ── Detect backend restart requirement ───────────────────────────────────
	bool has_backend = (fd->processor != nullptr || fd->remote_client != nullptr);
	bool mode_changed = has_backend && (new_use_remote != old_use_remote);
	bool path_changed = has_backend && !new_use_remote && (new_path != old_path);
	bool gpu_changed = has_backend && !new_use_remote && (new_use_gpu != old_use_gpu);

	// If remote mode is active and URL, token, or language parameters changed, update the remote client immediately.
	if (has_backend && !mode_changed && new_use_remote && fd->remote_client) {
		std::string effective_token = new_ws_token;
		if (effective_token.empty()) {
			QString stored = VocalisSessionManager::getStoredStreamerKey();
			if (stored.isEmpty()) {
				stored = TwitchSessionManager::getStoredStreamerKey();
			}
			if (!stored.isEmpty()) {
				effective_token = stored.trimmed().toStdString();
			}
		}
		fd->remote_client->set_auth_token(effective_token);
		if (new_full_url != old_full_url) {
			blog(LOG_INFO, "[AI Translator] Remote settings updated");
			{
				std::lock_guard<std::mutex> slock(fd->status_mutex);
				fd->connection_status = "Connecting...";
			}
			fd->remote_client->update_url(new_full_url);
		}
		return;
	}

	if (!has_backend || (!mode_changed && !path_changed && !gpu_changed))
		return; // First call or no structural backend change

	blog(LOG_INFO, "[AI Translator] Reconfigure backend (mode=%s, path=%s, gpu=%s)",
	     mode_changed ? "changed" : "-", path_changed ? "changed" : "-", gpu_changed ? "changed" : "-");

	// ── 1. Stop worker thread ────────────────────────────────────────────
	fd->stop_worker.store(true);
	fd->cv.notify_all();
	if (fd->worker_thread.joinable())
		fd->worker_thread.join();

	// ── 2. Destroy previous backend ──────────────────────────────────────────
	if (fd->remote_client) {
		delete fd->remote_client;
		fd->remote_client = nullptr;
	}
	if (fd->processor) {
		delete fd->processor;
		fd->processor = nullptr;
	}

	// ── 3. Create new backend ────────────────────────────────────────────────
	if (new_use_remote) {
		bool allow_auto = fd->auto_connect;
		if (allow_auto) {
			std::lock_guard<std::mutex> lock(s_filters_mutex);
			for (ai_filter_data *existing : s_active_filters) {
				if (existing != fd && existing != nullptr && existing->use_remote_transcription && existing->auto_connect) {
					blog(LOG_WARNING, "[AI Translator] Another filter already has auto_connect active. Disabling on this filter to enforce single connection.");
					allow_auto = false;
					fd->auto_connect = false;
					break;
				}
			}
		}
		blog(LOG_INFO, "[AI Translator] Start remote mode (auto_connect=%s)", allow_auto ? "true" : "false");
		auto result_cb = [fd](const TranscriptionResult &r) {
			std::string chosen = r.text;
			if (!fd->target_language.empty() && fd->target_language != "original") {
				auto it = r.translations.find(fd->target_language);
				if (it != r.translations.end() && !it->second.empty()) {
					chosen = it->second;
				}
			}
			std::string texto = sanitize_text(chosen);
			if (!texto.empty() || r.is_final) {
				update_subtitle_source(fd, texto, r.is_final, r.sentence_id);
			}
		};
		auto status_cb = [fd](const std::string &status_text) {
			std::lock_guard<std::mutex> lock(fd->status_mutex);
			fd->connection_status = status_text;
		};
		fd->remote_client = new RemoteTranscriber(new_full_url, result_cb, status_cb, allow_auto, fd->ws_token);
	} else {
		blog(LOG_INFO, "[AI Translator] Start local mode (Whisper) model: '%s' (GPU: %s)",
		     fd->current_model_path.c_str(), fd->use_gpu ? "ON" : "OFF");
		fd->processor = new audio_processor(fd->current_model_path, fd->use_gpu);
	}

	// ── 4. Restart worker thread ─────────────────────────────────────────────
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

		// Synchronize max_lines, auto_clear, and layout metrics only when values change
		int src_max_lines = (int)obs_data_get_int(settings, "max_lines");
		int src_auto_clear = (int)obs_data_get_int(settings, "auto_clear_seconds");
		int src_width = (int)obs_data_get_int(settings, "custom_width");
		obs_data_t *font_obj = obs_data_get_obj(settings, "font");
		int src_font_size = font_obj ? (int)obs_data_get_int(font_obj, "size") : 45;
		if (font_obj) obs_data_release(font_obj);

		if (data->animator) {
			if (src_max_lines > 0 && src_max_lines != data->last_synced_max_lines) {
				data->last_synced_max_lines = src_max_lines;
				data->animator->set_max_lines((size_t)src_max_lines);
			}
			if (src_auto_clear >= 0 && src_auto_clear != data->last_synced_auto_clear) {
				data->last_synced_auto_clear = src_auto_clear;
				data->animator->set_auto_clear_seconds(src_auto_clear);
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

	// Sincronizar credenciales y configuración global de Vocalis / Twitch si el filtro no tiene configuración explícita
	VocalisSession sess;
	if (VocalisSessionManager::load(sess) && sess.twitchConnected) {
		obs_data_set_string(settings, "twitch_channel_id", sess.twitchChannelId.toUtf8().constData());
		obs_data_set_string(settings, "twitch_username", sess.twitchUsername.toUtf8().constData());
		obs_data_set_string(settings, "twitch_target_langs", sess.twitchTargetLangs.toUtf8().constData());
		obs_data_set_bool(settings, "twitch_enabled", sess.twitchBroadcastEnabled);
		obs_data_set_bool(settings, "allow_offline_subtitles", sess.allowOffline);
	} else {
		// Fallback para migración de archivo legado twitch_session.json
		const char *saved_ch = obs_data_get_string(settings, "twitch_channel_id");
		if (!saved_ch || strlen(saved_ch) == 0) {
			char *cfg_path = obs_module_config_path("twitch_session.json");
			if (cfg_path) {
				if (os_file_exists(cfg_path)) {
					char *file_data = os_quick_read_utf8_file(cfg_path);
					if (file_data) {
						obs_data_t *json_obj = obs_data_create_from_json(file_data);
						if (json_obj) {
							const char *g_ch = obs_data_get_string(json_obj, "channel_id");
							const char *g_user = obs_data_get_string(json_obj, "username");
							const char *g_langs = obs_data_get_string(json_obj, "target_langs");
							bool g_en = obs_data_get_bool(json_obj, "twitch_enabled");

							if (g_ch && strlen(g_ch) > 0) {
								obs_data_set_string(settings, "twitch_channel_id", g_ch);
								obs_data_set_string(settings, "twitch_username", g_user ? g_user : "");
								obs_data_erase(settings, "twitch_access_token");
								obs_data_set_string(settings, "twitch_target_langs", g_langs ? g_langs : "");
								obs_data_set_bool(settings, "twitch_enabled", g_en);
							}
							obs_data_release(json_obj);
						}
						bfree(file_data);
					}
				}
				bfree(cfg_path);
			}
		}
	}


	// Read initial settings into data struct
	ai_filter_update(data, settings);
	
	// Clear timer logic is now in transcription_worker

	// Create appropriate backend based on initial configuration
	std::string show_partial_create = "true";
	std::string full_url = build_full_ws_url(data->ws_url, data->ws_token, data->current_language, data->target_language, show_partial_create,
						  data->twitch_enabled, data->twitch_channel_id, data->twitch_target_langs);
	if (data->use_remote_transcription) {
		bool allow_auto = data->auto_connect;
		if (allow_auto) {
			std::lock_guard<std::mutex> lock(s_filters_mutex);
			for (ai_filter_data *existing : s_active_filters) {
				if (existing && existing->use_remote_transcription && existing->auto_connect) {
					blog(LOG_WARNING, "[AI Translator] Another filter already has auto_connect active. Disabling on new filter to enforce single connection.");
					allow_auto = false;
					data->auto_connect = false;
					break;
				}
			}
		}
		blog(LOG_INFO, "[AI Translator] Create with remote mode (auto_connect=%s)", allow_auto ? "true" : "false");
		auto result_cb = [data](const TranscriptionResult &r) {
			std::string chosen = r.text;
			if (!data->target_language.empty() && data->target_language != "original") {
				auto it = r.translations.find(data->target_language);
				if (it != r.translations.end() && !it->second.empty()) {
					chosen = it->second;
				}
			}
			std::string texto = sanitize_text(chosen);
			if (!texto.empty() || r.is_final) {
				update_subtitle_source(data, texto, r.is_final, r.sentence_id);
			}
		};
		auto status_cb = [data](const std::string &status_text) {
			std::lock_guard<std::mutex> lock(data->status_mutex);
			data->connection_status = status_text;
		};
		std::string initial_token = data->ws_token;
		if (initial_token.empty()) {
			QString storedKey = VocalisSessionManager::getStoredStreamerKey();
			if (storedKey.isEmpty()) {
				storedKey = TwitchSessionManager::getStoredStreamerKey();
			}
			if (!storedKey.isEmpty()) {
				initial_token = storedKey.trimmed().toStdString();
			}
		}
		data->remote_client = new RemoteTranscriber(full_url, result_cb, status_cb, allow_auto, initial_token);
	} else {
		blog(LOG_INFO, "[AI Translator] Create with local mode (Whisper) model: '%s' (GPU: %s)",
		     data->current_model_path.c_str(), data->use_gpu ? "ON" : "OFF");
		data->processor = new audio_processor(data->current_model_path, data->use_gpu);
	}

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
	fd->cv.notify_all();
	if (fd->worker_thread.joinable())
		fd->worker_thread.join();

	if (fd->animator) {
		delete fd->animator;
		fd->animator = nullptr;
	}
		
	if (fd->subtitle_weak_ref) {
		obs_weak_source_release(fd->subtitle_weak_ref);
		fd->subtitle_weak_ref = nullptr;
	}

	// 2. Destroy RemoteTranscriber (destructor waits for network thread)
	//    MUST happen before freeing fd to prevent callbacks to dangling memory.
	if (fd->remote_client) {
		delete fd->remote_client;
		fd->remote_client = nullptr;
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
	obs_data_set_default_bool(settings, "processing_mode", false);
	obs_data_set_default_bool(settings, "local_translation", false);
	// Remote mode defaults
	obs_data_set_default_bool(settings, "use_remote_transcription", false);
	obs_data_set_default_bool(settings, "auto_connect", false);
	obs_data_set_default_string(settings, "ws_url", "");
	obs_data_set_default_string(settings, "ws_token", "");
	obs_data_set_default_int(settings, "auto_clear_seconds", 5);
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
	obs_data_set_default_string(settings, "twitch_target_langs", "");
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

	bool remote_active = filter_data->remote_client != nullptr && filter_data->remote_client->is_connected();
	bool local_active = filter_data->processor != nullptr;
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