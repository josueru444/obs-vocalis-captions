#pragma once

// Include Windows headers before Asio
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// Define Asio macros for WebSocketPP
#ifndef ASIO_STANDALONE
#define ASIO_STANDALONE
#endif
#ifndef _WEBSOCKETPP_CPP11_STL_
#define _WEBSOCKETPP_CPP11_STL_
#endif

#include <websocketpp/config/asio_no_tls_client.hpp>
#include <websocketpp/client.hpp>

#ifdef HAVE_OPENSSL
#include <websocketpp/config/asio_client.hpp>
#include <asio/ssl.hpp>
#endif

#if defined(__has_include) && __has_include(<opus/opus.h>)
#include <opus/opus.h>
#elif defined(__has_include) && __has_include(<opus.h>)
#include <opus.h>
#else
#include <opus/opus.h>
#endif

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Represent transcription result received from remote server
struct TranscriptionResult {
	std::string text;
	std::string original_text;
	std::map<std::string, std::string> translations;
	size_t sentence_id = 0;
	bool is_final = false;
};

// Maintain WebSocket client connection and stream Opus-encoded audio
class RemoteTranscriber {
public:
	using WsClientPlain = websocketpp::client<websocketpp::config::asio_client>;
#ifdef HAVE_OPENSSL
	using WsClientTls = websocketpp::client<websocketpp::config::asio_tls_client>;
	using SslContext = websocketpp::lib::shared_ptr<asio::ssl::context>;
#endif
	using ResultCallback = std::function<void(const TranscriptionResult &)>;
	using StatusCallback = std::function<void(const std::string &)>;

	explicit RemoteTranscriber(const std::string &url, ResultCallback on_result, StatusCallback on_status = nullptr, bool auto_connect = false, const std::string &auth_token = "");
	~RemoteTranscriber();

	// Disable copy and move operations
	RemoteTranscriber(const RemoteTranscriber &) = delete;
	RemoteTranscriber &operator=(const RemoteTranscriber &) = delete;

	// Set/get authentication token (Streamer Key) passed via WebSocket headers
	void set_auth_token(const std::string &token);
	std::string get_auth_token() const;

	// Update WebSocket target URL and reconnect if active
	void update_url(const std::string &new_url, bool force_connect = false);

	// Manual connect and disconnect controls
	void trigger_connect();
	void trigger_disconnect();
	void set_auto_connect(bool enable) { m_auto_connect.store(enable); }
	bool get_auto_connect() const { return m_auto_connect.load(); }

	// Encode PCM audio to Opus and send segment to server
	void send_audio(const std::vector<float> &pcm_16khz, size_t sentence_id, bool is_final);

	bool is_connected() const { return m_connected.load(); }
	std::string get_url() const { return m_url; }

	// Server Timestamp & Synchronization getters
	int get_remaining_seconds() const { return m_remaining_seconds.load(); }
	int64_t get_expires_at_ms() const { return m_expires_at_ms.load(); }
	int64_t get_server_offset_ms() const { return m_server_offset_ms.load(); }
	bool is_credit_exhausted() const { return m_credit_exhausted.load(); }

private:
	// Manage connection
	void connect();
	void schedule_reconnect();

	// Handle WebSocket events
	void on_open(websocketpp::connection_hdl hdl);
	void on_close(websocketpp::connection_hdl hdl);
	void on_fail(websocketpp::connection_hdl hdl);

	// Process incoming text message payload (shared by both client types)
	void process_message(const std::string &payload);

	// Parse minimal JSON response from server
	static TranscriptionResult parse_json_response(const std::string &json);

	// ── Helpers for dual-client dispatch ────────────────────────────────────────
	asio::io_service &get_io_service();

	// ── WebSocket ──────────────────────────────────────────────────────────────
	std::string m_url;
	std::string m_auth_token;
	mutable std::mutex m_token_mutex;
	bool m_use_tls{false};
	ResultCallback m_callback;
	StatusCallback m_status_cb;
	asio::io_service m_io_service;
	asio::executor_work_guard<asio::io_service::executor_type> m_work_guard;
	std::unique_ptr<WsClientPlain> m_client_plain;
#ifdef HAVE_OPENSSL
	std::unique_ptr<WsClientTls> m_client_tls;
#endif
	websocketpp::connection_hdl m_hdl;
	std::thread m_io_thread;
	std::atomic<bool> m_connected{false};
	std::atomic<bool> m_connecting{false};
	std::atomic<bool> m_running{true};
	std::atomic<bool> m_auto_connect{false};
	// true cuando connect() cierra el handle viejo intencionalmente para reemplazarlo.
	// on_close() lo verifica: si es true, no llama schedule_reconnect() porque ya hay
	// una nueva conexión siendo establecida, evitando que m_connecting quede bloqueado.
	std::atomic<bool> m_intentional_close{false};
	std::atomic<int>  m_reconnect_attempts{0};
	static constexpr int MAX_RECONNECT_ATTEMPTS = 15;
	std::shared_ptr<std::atomic<bool>> m_alive;
	std::shared_ptr<asio::steady_timer> m_reconnect_timer;

	// ── Server Synchronization & Timestamps ────────────────────────────────────
	std::atomic<int64_t> m_server_time_ms{0};
	std::atomic<int64_t> m_session_started_at_ms{0};
	std::atomic<int64_t> m_expires_at_ms{0};
	std::atomic<int> m_remaining_seconds{0};
	std::atomic<int64_t> m_server_offset_ms{0};
	std::atomic<bool> m_credit_exhausted{false};

	// ── Opus ───────────────────────────────────────────────────────────────────
	OpusEncoder *m_encoder{nullptr};

	// Cache Opus encoding state incrementally
	size_t m_cached_sentence_id{static_cast<size_t>(-1)};
	std::vector<uint8_t> m_encoded_frames_cache;
	size_t m_encoded_pcm_count{0};

	static constexpr int SAMPLE_RATE = 16000; // Hz
	static constexpr int CHANNELS = 1;        // mono
	static constexpr int FRAME_SIZE = 320;    // samples per frame = 20ms at 16kHz
	static constexpr int MAX_PACKET = 4000;   // max bytes per Opus packet
};
