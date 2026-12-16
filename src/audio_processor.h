#ifndef PLUGINTEMPLATE_FOR_OBS_AUDIO_PROCESSOR_H
#define PLUGINTEMPLATE_FOR_OBS_AUDIO_PROCESSOR_H

#include "whisper.h"
#include <string>
#include <vector>

class audio_processor
{
      public:
    audio_processor(const std::string &model_path, bool automatic = true);
    ~audio_processor();

    bool is_ready() const { return ctx != nullptr; }

    // Only multilingual Whisper models can translate (to English). English-only
    // (.en / distil) models report false here.
    bool can_translate() const { return ctx != nullptr && whisper_is_multilingual(ctx) != 0; }

	std::string process_audio(const std::vector<float> &pcmf32, const std::string &language = "auto",
				  bool translate = false, const std::string &initial_prompt = "",
				  int n_threads = 4, std::string *source_language = nullptr);

      private:
    struct whisper_context *ctx = nullptr;
    // Store Whisper parameters to avoid re-creation per call
    // struct whisper_full_params wparams;
};

#endif  //PLUGINTEMPLATE_FOR_OBS_AUDIO_PROCESSOR_H
