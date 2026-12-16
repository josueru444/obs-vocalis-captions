#ifndef AI_AUDIO_FILTER_H
#define AI_AUDIO_FILTER_H

#include <obs-module.h>

#ifdef __cplusplus
#include <string>
#include <vector>

enum class TranslatorEngine { Vocalis, Local, Custom };

struct ActiveFilterItem {
    std::string uuid;
    std::string display_name;
};

struct FilterStatusInfo {
    bool has_active_filter{false};
    bool is_connected{false};
    bool is_connecting{false};
    bool can_connect{false};
    bool twitch_active{false};
    bool twitch_publishing{false};
    std::string twitch_state{"idle"};
    std::string twitch_reason;
    std::string last_caption;
    bool model_ready{false};
    std::string connection_status{"Disconnected"};
    bool in_speech{false};
    bool vad_model_loaded{false};
    float speech_probability{0.0f};
    bool is_paused{false};
    bool is_muted{false};
    int remaining_seconds{0};
    int64_t expires_at_ms{0};
    int64_t server_offset_ms{0};
};

TranslatorEngine get_translator_engine(obs_data_t *settings);
const char *translator_engine_key(TranslatorEngine engine);
bool valid_translator_server(const std::string &url);
std::string limit_twitch_languages(const std::string &languages, const std::string &input,
                                  const std::string &output);

std::vector<ActiveFilterItem> get_active_filter_list();
FilterStatusInfo get_active_filter_status(const std::string &uuid);
obs_source_t *get_translator_filter(const std::string &uuid); // Caller releases the reference.
obs_source_t *get_active_filter_source();                  // Legacy OAuth helper.

void trigger_active_filter_connect(const std::string &uuid);
void trigger_active_filter_disconnect(const std::string &uuid);
void toggle_active_filter_pause(const std::string &uuid);
void clear_active_filter_subtitles(const std::string &uuid);
void refresh_translator_connections();
void refresh_translator_model(const std::string &fileName);

extern "C" {
#endif

struct obs_source_info get_ai_filter_info();

#ifdef __cplusplus
}
#endif

#endif
