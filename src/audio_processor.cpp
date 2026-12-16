#include "audio_processor.h"
#include "ggml-backend.h"
#include <thread>
#include <algorithm>
#include <exception>
#include <mutex>
#include <obs-module.h>

static void whisper_backend_log(enum ggml_log_level level, const char *text, void *)
{
    if (!text || (level < GGML_LOG_LEVEL_INFO && level != GGML_LOG_LEVEL_CONT))
        return;
    blog(level == GGML_LOG_LEVEL_ERROR ? LOG_ERROR : level == GGML_LOG_LEVEL_WARN ? LOG_WARNING : LOG_INFO,
         "[Vocalis Captions] Whisper: %s", text);
}

audio_processor::audio_processor(const std::string &model_path, bool automatic)
{
    if (model_path.empty())
        return;

    static std::once_flag logCallback;
    std::call_once(logCallback, [] { whisper_log_set(whisper_backend_log, nullptr); });

    auto params = whisper_context_default_params();
#if VOCALIS_WHISPER_VULKAN
    params.use_gpu = automatic &&
                     (ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_GPU) ||
                      ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_IGPU));
#else
    (void)automatic;
    params.use_gpu = false;
#endif

    const auto initialize = [&] {
        try {
            return whisper_init_from_file_with_params(model_path.c_str(), params);
        } catch (const std::exception &error) {
            blog(LOG_WARNING, "[Vocalis Captions] Whisper initialization: %s", error.what());
            return static_cast<whisper_context *>(nullptr);
        }
    };
    ctx = initialize();
    if (!ctx && params.use_gpu) {
        blog(LOG_WARNING, "[Vocalis Captions] Whisper GPU initialization failed. Retrying on CPU.");
        params.use_gpu = false;
        ctx = initialize();
    }

    if (!ctx) {
        blog(LOG_ERROR, "[Vocalis Captions] Could not load Whisper model: %s", model_path.c_str());
    } else if (!can_translate()) {
        blog(LOG_INFO,
             "[Vocalis Captions] English-only Whisper model: translation to English is not available, "
             "transcription will stay in the spoken language.");
    } else if (!params.use_gpu) {
        blog(LOG_INFO, "[Vocalis Captions] Whisper initialized on CPU.");
    }
}

audio_processor::~audio_processor()
{
	if (ctx != nullptr) {
		whisper_free(ctx);
		ctx = nullptr;
	}
}

std::string audio_processor::process_audio(const std::vector<float> &pcmf32, const std::string &language,
					   bool translate, const std::string &initial_prompt, int n_threads,
					   std::string *source_language)
{
	if (ctx == nullptr) {
		blog(LOG_WARNING, "[AI Translator] Local inference skipped: Whisper context is NULL (model not loaded).");
		return "";
	}
	if (pcmf32.empty()) {
		return "";
	}

	(void)initial_prompt;

	whisper_full_params wparams = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
	wparams.print_progress = false;
	wparams.print_special = false;
	wparams.print_realtime = false;
	wparams.print_timestamps = false;

	wparams.n_threads = (n_threads > 0) ? n_threads : (int)std::min(4u, std::thread::hardware_concurrency());
	wparams.single_segment = true;
	wparams.no_context = true;
	wparams.no_timestamps = true;
	wparams.temperature = 0.0f;
	wparams.temperature_inc = 0.0f;

	wparams.language = language.c_str();
	// Translation is only ever offered toward English, and only when the
	// loaded model is multilingual (English-only models cannot translate).
	wparams.translate = translate && can_translate();

	// Configure anti-hallucination thresholds
	wparams.suppress_blank = true;
	wparams.suppress_nst = true;
	wparams.entropy_thold = 2.40f;
	wparams.logprob_thold = -0.50f;
	wparams.no_speech_thold = 0.6f;

	if (whisper_full(ctx, wparams, pcmf32.data(), (int)pcmf32.size()) != 0) {
		blog(LOG_WARNING, "[AI Translator] whisper_full failed to process audio segment.");
		return "";
	}

	std::string final_result = "";
	if (source_language) {
		const char *detected = can_translate() ? whisper_lang_str(whisper_full_lang_id(ctx)) : "en";
		if (detected)
			*source_language = detected;
	}
	int n_segments = whisper_full_n_segments(ctx);

	for (int i = 0; i < n_segments; i++) {
		float no_speech_prob = whisper_full_get_segment_no_speech_prob(ctx, i);
		if (no_speech_prob > 0.6f) {
			continue;
		}
		const char *segment_text = whisper_full_get_segment_text(ctx, i);
		final_result += segment_text;
	}

	return final_result;
}
