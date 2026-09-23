#ifndef AI_AUDIO_FILTER_H
#define AI_AUDIO_FILTER_H

#include <obs-module.h>

#ifdef __cplusplus
#include <string>
#include <vector>

struct ActiveFilterItem {
	void *filter_ptr{nullptr};
	std::string display_name;
};

struct FilterStatusInfo {
	bool has_active_filter{false};
	bool is_remote{false};
	bool is_connected{false};
	bool auto_connect{false};
	bool twitch_enabled{false};
	bool allow_offline_subtitles{false};
	std::string connection_status{"Disconnected"};
	std::string server_url;
	bool in_speech{false};
	float vad_prob{0.0f};
	bool vad_model_loaded{false};
	std::string input_lang{"es"};
	std::string target_lang{"en"};
	bool is_paused{false};
	bool is_muted{false};
	obs_source_t *source_context{nullptr};
	void *filter_ptr{nullptr};
	int remaining_seconds{0};
	int64_t expires_at_ms{0};
	int64_t server_offset_ms{0};
};

std::vector<ActiveFilterItem> get_active_filter_list();
FilterStatusInfo get_active_filter_status(void *filter_ptr = nullptr);
void trigger_active_filter_connect(void *filter_ptr = nullptr);
void trigger_active_filter_disconnect(void *filter_ptr = nullptr);
void trigger_active_filter_reconnect(void *filter_ptr = nullptr);
void toggle_active_filter_twitch(void *filter_ptr = nullptr);
void set_active_filter_auto_connect(void *filter_ptr = nullptr, bool auto_connect = false);
void toggle_active_filter_pause(void *filter_ptr = nullptr);
void clear_active_filter_subtitles(void *filter_ptr = nullptr);
obs_source_t* get_active_filter_source(void *filter_ptr = nullptr);
void sync_global_twitch_to_all_filters(const std::string &channel_id, const std::string &username,
                                       const std::string &token, const std::string &target_langs,
                                       bool twitch_enabled);
void sync_global_twitch_enabled_to_all_filters(bool twitch_enabled);
void sync_global_allow_offline_to_all_filters(bool allow_offline);

extern "C" {
#endif

struct obs_source_info get_ai_filter_info();

#ifdef __cplusplus
}
#endif

#endif