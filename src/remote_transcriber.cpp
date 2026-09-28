#include "remote_transcriber.h"
#include <obs-module.h>

#include <asio/steady_timer.hpp>
#include <chrono>

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

#ifdef HAVE_OPENSSL
#include <openssl/x509.h>
#include <openssl/err.h>
#endif

// Helper to mask sensitive query parameters (e.g. token=) from debug logs
[[maybe_unused]] static std::string sanitize_url_for_log(const std::string &url)
{
	size_t pos = url.find("token=");
	if (pos == std::string::npos)
		return url;
	size_t end = url.find('&', pos);
	if (end == std::string::npos) {
		return url.substr(0, pos + 6) + "•••";
	}
	return url.substr(0, pos + 6) + "•••" + url.substr(end);
}

// Parse JSON response payload
TranscriptionResult RemoteTranscriber::parse_json_response(const std::string &json)
{
	TranscriptionResult result;

	QJsonDocument doc = QJsonDocument::fromJson(
		QByteArray::fromRawData(json.data(), static_cast<qsizetype>(json.size())));
	if (doc.isObject()) {
		QJsonObject obj = doc.object();
		result.text = obj.value("text").toString().toStdString();
		result.original_text = obj.value("original_text").toString().toStdString();
		result.sentence_id = static_cast<size_t>(obj.value("sentence_id").toInteger(0));
		result.is_final = obj.value("is_final").toBool(false);

		if (obj.contains("translations") && obj.value("translations").isObject()) {
			QJsonObject transObj = obj.value("translations").toObject();
			for (auto it = transObj.begin(); it != transObj.end(); ++it) {
				result.translations[it.key().toStdString()] = it.value().toString().toStdString();
			}
		}
	}
	return result;
}


// Return reference to io_service context
asio::io_service &RemoteTranscriber::get_io_service()
{
	return m_io_service;
}

// Process incoming WebSocket message payload
void RemoteTranscriber::process_message(const std::string &payload)
{
	auto extract_str = [&](const std::string &key) -> std::string {
		auto kpos = payload.find("\"" + key + "\"");
		if (kpos == std::string::npos) return "";
		auto colon = payload.find(':', kpos + key.size() + 2);
		if (colon == std::string::npos) return "";
		auto q1 = payload.find('"', colon + 1);
		if (q1 == std::string::npos) return "";
		auto q2 = payload.find('"', q1 + 1);
		if (q2 == std::string::npos) return "";
		return payload.substr(q1 + 1, q2 - q1 - 1);
	};

	auto extract_int64 = [&](const std::string &key) -> int64_t {
		auto kpos = payload.find("\"" + key + "\"");
		if (kpos == std::string::npos) return 0;
		auto colon = payload.find(':', kpos + key.size() + 2);
		if (colon == std::string::npos) return 0;
		size_t start = colon + 1;
		while (start < payload.size() && (payload[start] == ' ' || payload[start] == '\t')) start++;
		size_t end = start;
		while (end < payload.size() && (isdigit(payload[end]) || payload[end] == '-')) end++;
		if (end > start) {
			try { return std::stoll(payload.substr(start, end - start)); } catch (...) {}
		}
		return 0;
	};

	if (payload.find("\"connection_ready\"") != std::string::npos) {
		std::string rem = extract_str("formatted_time");
		int64_t server_time = extract_int64("server_time_ms");
		int64_t session_started = extract_int64("session_started_at_ms");
		int64_t expires_at = extract_int64("expires_at_ms");
		int64_t avail_sec = extract_int64("available_seconds");

		auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count();

		if (server_time > 0) {
			m_server_time_ms.store(server_time);
			m_server_offset_ms.store(server_time - now_ms);
		}
		if (session_started > 0) m_session_started_at_ms.store(session_started);
		if (expires_at > 0) m_expires_at_ms.store(expires_at);
		if (avail_sec > 0) m_remaining_seconds.store(static_cast<int>(avail_sec));
		m_credit_exhausted.store(false);

		if (m_status_cb && !rem.empty()) {
			m_status_cb("Connected (" + rem + ")");
		}
		return;
	}

	if (payload.find("\"balance_update\"") != std::string::npos) {
		int64_t s_time = extract_int64("server_time_ms");
		int64_t exp_time = extract_int64("expires_at_ms");
		int64_t rem_sec = extract_int64("remaining_seconds");
		auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count();

		if (s_time > 0) {
			m_server_time_ms.store(s_time);
			m_server_offset_ms.store(s_time - now_ms);
		}
		if (exp_time > 0) m_expires_at_ms.store(exp_time);
		m_remaining_seconds.store(static_cast<int>(rem_sec));

		if (rem_sec <= 0) {
			m_credit_exhausted.store(true);
			m_remaining_seconds.store(0);
			if (m_status_cb) m_status_cb("Balance depleted");
		}
		return;
	}

	if (payload.find("\"credit_warning\"") != std::string::npos) {
		if (m_status_cb) {
			m_status_cb("Low balance");
		}
		return;
	}

	if (payload.find("\"error\":\"emergency_maintenance\"") != std::string::npos ||
	    payload.find("\"code\":\"emergency_maintenance\"") != std::string::npos ||
	    payload.find("\"type\":\"emergency_maintenance\"") != std::string::npos) {
		m_auto_connect.store(false);
		if (m_status_cb) {
			m_status_cb("Emergency Maintenance (Live translation disabled)");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] Emergency maintenance message received. Halting connection.");
		trigger_disconnect();
		return;
	}

	if (payload.find("\"credit_exhausted\"") != std::string::npos) {
		m_credit_exhausted.store(true);
		m_remaining_seconds.store(0);
		m_auto_connect.store(false);
		if (m_status_cb) {
			m_status_cb("Balance depleted (Top up on web)");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] Credit exhausted received. Halting connection.");
		trigger_disconnect();
		return;
	}

	if (payload.find("\"connection_replaced\"") != std::string::npos) {
		m_auto_connect.store(false);
		if (m_status_cb) {
			m_status_cb("Session transferred");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] Connection replaced by another client session. Halting reconnect.");
		trigger_disconnect();
		return;
	}

	if (payload.find("\"worker_unavailable\"") != std::string::npos) {
		m_auto_connect.store(false);
		if (m_status_cb) {
			m_status_cb("AI Service Offline (Worker unavailable)");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] AI Worker node is offline. Halting reconnect.");
		trigger_disconnect();
		return;
	}

	if (payload.find("\"session_timeout\"") != std::string::npos) {
		blog(LOG_INFO, "[RemoteTranscriber] Session timeout (silence/inactivity). Keeping auto-reconnect active.");
		if (m_status_cb) {
			m_status_cb("Reconnecting...");
		}
		schedule_reconnect();
		return;
	}


	TranscriptionResult res = parse_json_response(payload);
	if (m_callback && (!res.text.empty() || res.is_final)) {
		m_callback(res);
	}
}


// Initialize network transcriber client instance
RemoteTranscriber::RemoteTranscriber(const std::string &url, ResultCallback on_result, StatusCallback on_status, bool auto_connect, const std::string &auth_token)
	: m_url(url), m_auth_token(auth_token), m_callback(std::move(on_result)), m_status_cb(std::move(on_status)),
	  m_use_tls(url.size() >= 6 && url.substr(0, 6) == "wss://"),
	  m_work_guard(asio::make_work_guard(m_io_service)),
	  m_auto_connect(auto_connect),
	  m_alive(std::make_shared<std::atomic<bool>>(true))
{
	blog(LOG_INFO, "[RemoteTranscriber] Protocol: %s", m_use_tls ? "wss (TLS)" : "ws (plain)");

	// Initialize Opus encoder
	int err = OPUS_OK;
	m_encoder = opus_encoder_create(SAMPLE_RATE, CHANNELS, OPUS_APPLICATION_VOIP, &err);
	if (err != OPUS_OK || !m_encoder) {
		blog(LOG_ERROR, "[RemoteTranscriber] opus_encoder_create failed: %s", opus_strerror(err));
		m_encoder = nullptr;
	} else {
		// Configure Opus encoder parameters
		opus_encoder_ctl(m_encoder, OPUS_SET_BITRATE(24000));
		opus_encoder_ctl(m_encoder, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
		opus_encoder_ctl(m_encoder, OPUS_SET_COMPLEXITY(5));
		opus_encoder_ctl(m_encoder, OPUS_SET_DTX(0));
		blog(LOG_INFO, "[RemoteTranscriber] Opus encoder initialized (16kHz, mono, 24kbps)");
	}

	// Configure TLS and plain WebSocket client handlers
	auto open_handler = [this](websocketpp::connection_hdl hdl) { on_open(hdl); };
	auto close_handler = [this](websocketpp::connection_hdl hdl) { on_close(hdl); };
	auto fail_handler = [this](websocketpp::connection_hdl hdl) { on_fail(hdl); };

#ifdef HAVE_OPENSSL
	// Configure TLS client with verify_peer and platform root CA integration
	m_client_tls = std::make_unique<WsClientTls>();
	m_client_tls->init_asio(&m_io_service);
	m_client_tls->set_tls_init_handler([](websocketpp::connection_hdl) -> SslContext {
		auto ctx = websocketpp::lib::make_shared<asio::ssl::context>(
			asio::ssl::context::sslv23_client);
		ctx->set_options(asio::ssl::context::default_workarounds |
				 asio::ssl::context::no_sslv2 |
				 asio::ssl::context::no_sslv3);
#ifdef _WIN32
		ctx->set_verify_mode(asio::ssl::verify_peer);
		HCERTSTORE hStore = CertOpenSystemStoreA(0, "ROOT");
		if (hStore) {
			X509_STORE *store = SSL_CTX_get_cert_store(ctx->native_handle());
			PCCERT_CONTEXT pContext = NULL;
			while ((pContext = CertEnumCertificatesInStore(hStore, pContext)) != NULL) {
				const unsigned char *pbCert = pContext->pbCertEncoded;
				X509 *x509 = d2i_X509(NULL, &pbCert, pContext->cbCertEncoded);
				if (x509) {
					X509_STORE_add_cert(store, x509);
					X509_free(x509);
				}
				ERR_clear_error();
			}
			CertCloseStore(hStore, 0);
		} else {
			ctx->set_default_verify_paths();
		}
#else
		ctx->set_default_verify_paths();
		ctx->set_verify_mode(asio::ssl::verify_peer);
#endif
		return ctx;
	});

	m_client_tls->set_socket_init_handler([this](websocketpp::connection_hdl hdl, asio::ssl::stream<asio::ip::tcp::socket>& ssl_stream) {
		websocketpp::lib::error_code ec;
		auto con = m_client_tls->get_con_from_hdl(hdl, ec);
		if (!ec && con) {
			auto uri = con->get_uri();
			if (uri) {
				std::string sni_host = uri->get_host();
				size_t colon_pos = sni_host.find(':');
				if (colon_pos != std::string::npos) {
					sni_host = sni_host.substr(0, colon_pos);
				}
				bool is_ip = !sni_host.empty();
				for (char c : sni_host) {
					if (!std::isdigit(c) && c != '.' && c != ':') {
						is_ip = false;
						break;
					}
				}
				if (!is_ip && !sni_host.empty()) {
					SSL_set_tlsext_host_name(ssl_stream.native_handle(), sni_host.c_str());
				}
			}
		}
	});

	m_client_tls->clear_access_channels(websocketpp::log::alevel::all);
	m_client_tls->clear_error_channels(websocketpp::log::elevel::all);
	m_client_tls->set_open_handler(open_handler);
	m_client_tls->set_close_handler(close_handler);
	m_client_tls->set_fail_handler(fail_handler);
	m_client_tls->set_message_handler(
		[this](websocketpp::connection_hdl, WsClientTls::message_ptr msg) {
			if (msg->get_opcode() == websocketpp::frame::opcode::text)
				process_message(msg->get_payload());
		});
#endif

	// Configure plain WS client
	m_client_plain = std::make_unique<WsClientPlain>();
	m_client_plain->init_asio(&m_io_service);
	m_client_plain->clear_access_channels(websocketpp::log::alevel::all);
	m_client_plain->clear_error_channels(websocketpp::log::elevel::all);
	m_client_plain->set_open_handler(open_handler);
	m_client_plain->set_close_handler(close_handler);
	m_client_plain->set_fail_handler(fail_handler);
	m_client_plain->set_message_handler(
		[this](websocketpp::connection_hdl, WsClientPlain::message_ptr msg) {
			if (msg->get_opcode() == websocketpp::frame::opcode::text)
				process_message(msg->get_payload());
		});

	// Run Asio event loop on dedicated network thread
	m_io_thread = std::thread([this]() {
		blog(LOG_INFO, "[RemoteTranscriber] Network thread started");
		m_io_service.run();
		blog(LOG_INFO, "[RemoteTranscriber] Network thread stopped");
	});

	// Initiate initial connection only if auto_connect is true and URL non-empty
	if (m_auto_connect.load() && !m_url.empty()) {
		asio::post(m_io_service, [this]() {
			connect();
		});
	} else if (!m_url.empty()) {
		if (m_status_cb) {
			m_status_cb("Disconnected");
		}
	}
}

// Clean up network transcriber resources
RemoteTranscriber::~RemoteTranscriber()
{
	if (m_alive) {
		*m_alive = false;
	}

	// Signal stop reconnect attempts
	m_running.store(false);
	m_connected.store(false);

	// Stop both clients cleanly
#ifdef HAVE_OPENSSL
	if (m_client_tls)
		m_client_tls->stop();
#endif
	if (m_client_plain)
		m_client_plain->stop();

	m_work_guard.reset();
	m_io_service.stop();

	// Wait for network thread to finish execution completely
	if (m_io_thread.joinable())
		m_io_thread.join();

	// Destroy Opus encoder
	if (m_encoder) {
		opus_encoder_destroy(m_encoder);
		m_encoder = nullptr;
	}
}

static bool is_same_hdl(const websocketpp::connection_hdl &h1, const websocketpp::connection_hdl &h2)
{
	return !h1.owner_before(h2) && !h2.owner_before(h1);
}

// Set and get authentication token
void RemoteTranscriber::set_auth_token(const std::string &token)
{
	std::lock_guard<std::mutex> lock(m_token_mutex);
	m_auth_token = token;
}

std::string RemoteTranscriber::get_auth_token() const
{
	std::lock_guard<std::mutex> lock(m_token_mutex);
	return m_auth_token;
}

// Update WebSocket endpoint URL and reconnect if active
void RemoteTranscriber::update_url(const std::string &new_url, bool force_connect)
{
	if (!m_running.load())
		return;

	asio::post(get_io_service(), [this, new_url, force_connect]() {
		blog(LOG_INFO, "[RemoteTranscriber] URL updated");
		bool url_changed = (m_url != new_url);
		m_url = new_url;

		if (!url_changed && m_connected.load() && !force_connect) {
			if (m_status_cb)
				m_status_cb("Connected");
			return;
		}

		if (m_auto_connect.load() || force_connect || m_connected.load()) {
			m_reconnect_attempts.store(0);
			connect();
		}
	});
}

// Trigger manual connection
void RemoteTranscriber::trigger_connect()
{
	if (!m_running.load())
		return;

	asio::post(get_io_service(), [this]() {
		blog(LOG_INFO, "[RemoteTranscriber] Manual connect requested");
		m_reconnect_attempts.store(0);
		connect();
	});
}

// Trigger manual disconnection
void RemoteTranscriber::trigger_disconnect()
{
	if (!m_running.load())
		return;

	asio::post(get_io_service(), [this]() {
		blog(LOG_INFO, "[RemoteTranscriber] Manual disconnect requested");
		m_intentional_close.store(false); // limpiar flag: este cierre no debe omitir la limpieza de estado
		m_auto_connect.store(false);
		m_reconnect_attempts.store(MAX_RECONNECT_ATTEMPTS + 10);
		m_connected.store(false);
		m_connecting.store(false);
		m_encoded_frames_cache.clear();
		m_encoded_pcm_count = 0;

		if (m_reconnect_timer) {
			asio::error_code tec;
			m_reconnect_timer->cancel(tec);
			m_reconnect_timer.reset();
		}

		if (!m_hdl.expired()) {
			websocketpp::lib::error_code ec;
#ifdef HAVE_OPENSSL
			if (m_use_tls && m_client_tls) {
				auto con = m_client_tls->get_con_from_hdl(m_hdl, ec);
				if (!ec && con) {
					if (con->get_state() == websocketpp::session::state::connecting) {
						con->terminate(ec);
					} else {
						m_client_tls->close(m_hdl, websocketpp::close::status::normal, "Manual disconnect", ec);
					}
				}
			} else
#endif
			if (!m_use_tls && m_client_plain) {
				auto con = m_client_plain->get_con_from_hdl(m_hdl, ec);
				if (!ec && con) {
					if (con->get_state() == websocketpp::session::state::connecting) {
						con->terminate(ec);
					} else {
						m_client_plain->close(m_hdl, websocketpp::close::status::normal, "Manual disconnect", ec);
					}
				}
			}
			m_hdl.reset();
		}

		if (m_status_cb)
			m_status_cb("Disconnected");
	});
}


// Initiate WebSocket connection
void RemoteTranscriber::connect()
{
	if (!m_running.load())
		return;

	if (m_connected.load())
		return;

	bool expected = false;
	if (!m_connecting.compare_exchange_strong(expected, true)) {
		blog(LOG_INFO, "[RemoteTranscriber] Connection attempt already in-flight, skipping duplicate connect()");
		return;
	}

	// Close old connection safely if active before starting a new one.
	// IMPORTANTE: activar m_intentional_close ANTES de cerrar el handle para que
	// on_close() sepa que este cierre es intencional y no debe llamar schedule_reconnect().
	// Esto evita que m_connecting quede bloqueado en true cuando on_close() dispara
	// justo mientras connect() ya está estableciendo la nueva conexión.
	m_connected.store(false);
	if (!m_hdl.expired()) {
		m_intentional_close.store(true, std::memory_order_release);
		websocketpp::lib::error_code ec;
#ifdef HAVE_OPENSSL
		if (m_use_tls && m_client_tls)
			m_client_tls->close(m_hdl, websocketpp::close::status::going_away, "Reconnecting", ec);
		else
#endif
		if (!m_use_tls && m_client_plain)
			m_client_plain->close(m_hdl, websocketpp::close::status::going_away, "Reconnecting", ec);
		m_hdl.reset();
	}

	if (m_url.empty()) {
		m_connecting.store(false);
		if (m_status_cb)
			m_status_cb("Disconnected");
		return;
	}

	// Validate URL scheme before any connection attempt.
	// websocketpp crashes on URIs like "ws:localhost" (missing "//").
	bool is_ws  = (m_url.size() >= 5 && m_url.substr(0, 5) == "ws://");
	bool is_wss = (m_url.size() >= 6 && m_url.substr(0, 6) == "wss://");
	if (!is_ws && !is_wss) {
		m_connecting.store(false);
		blog(LOG_WARNING, "[RemoteTranscriber] Invalid URL scheme (expected ws:// or wss://)");
		if (m_status_cb)
			m_status_cb("Invalid URL");
		return;
	}

	// Re-evaluate protocol for current URL
	m_use_tls = is_wss;

	if (m_status_cb)
		m_status_cb("Connecting...");


	if (m_use_tls) {
#ifdef HAVE_OPENSSL
		websocketpp::lib::error_code ec;
		auto con = m_client_tls->get_connection(m_url, ec);
		if (ec) {
			m_connecting.store(false);
			blog(LOG_ERROR, "[RemoteTranscriber] Connect error: %s", ec.message().c_str());
			if (m_status_cb)
				m_status_cb("Disconnected");
			schedule_reconnect();
			return;
		}

		// Skip ngrok free-tier browser interstitial page
		con->append_header("ngrok-skip-browser-warning", "true");
        con->replace_header("User-Agent", "OBS-Plugin-Traduccion/1.0");

        // Set Origin to avoid 400 Bad Request on strict servers/proxies
        if (auto uri = con->get_uri()) {
            std::string sni_host = uri->get_host();
            size_t colon = sni_host.find(':');
            if (colon != std::string::npos) sni_host = sni_host.substr(0, colon);
            con->append_header("Origin", "https://" + sni_host);
        }

        // Add standard Authorization Bearer and X-Streamer-Key headers
        {
            std::string token_val;
            {
                std::lock_guard<std::mutex> lock(m_token_mutex);
                token_val = m_auth_token;
            }
            if (token_val.empty()) {
                size_t token_pos = m_url.find("token=");
                if (token_pos != std::string::npos) {
                    size_t start = token_pos + 6;
                    size_t end = m_url.find('&', start);
                    if (end == std::string::npos) end = m_url.size();
                    token_val = m_url.substr(start, end - start);
                }
            }
            if (!token_val.empty()) {
                con->append_header("Authorization", "Bearer " + token_val);
                con->append_header("X-Streamer-Key", token_val);
            }
        }

		m_hdl = con->get_handle();
		m_client_tls->connect(con);
#else
		m_connecting.store(false);
		blog(LOG_WARNING, "[RemoteTranscriber] OpenSSL is disabled. Cannot connect to wss:// URL");
		if (m_status_cb)
			m_status_cb("TLS not available");
		return;
#endif
	} else {
		websocketpp::lib::error_code ec;
		auto con = m_client_plain->get_connection(m_url, ec);
		if (ec) {
			m_connecting.store(false);
			blog(LOG_ERROR, "[RemoteTranscriber] Connect error: %s", ec.message().c_str());
			if (m_status_cb)
				m_status_cb("Disconnected");
			schedule_reconnect();
			return;
		}

		con->append_header("ngrok-skip-browser-warning", "true");
        con->replace_header("User-Agent", "OBS-Plugin-Traduccion/1.0");
        if (auto uri = con->get_uri()) {
            std::string sni_host = uri->get_host();
            size_t colon = sni_host.find(':');
            if (colon != std::string::npos) sni_host = sni_host.substr(0, colon);
            con->append_header("Origin", "http://" + sni_host);
        }

        // Add standard Authorization Bearer and X-Streamer-Key headers
        {
            std::string token_val;
            {
                std::lock_guard<std::mutex> lock(m_token_mutex);
                token_val = m_auth_token;
            }
            if (token_val.empty()) {
                size_t token_pos = m_url.find("token=");
                if (token_pos != std::string::npos) {
                    size_t start = token_pos + 6;
                    size_t end = m_url.find('&', start);
                    if (end == std::string::npos) end = m_url.size();
                    token_val = m_url.substr(start, end - start);
                }
            }
            if (!token_val.empty()) {
                con->append_header("Authorization", "Bearer " + token_val);
                con->append_header("X-Streamer-Key", token_val);
            }
        }

		m_hdl = con->get_handle();
		m_client_plain->connect(con);
	}

	blog(LOG_INFO, "[RemoteTranscriber] Connecting...");
}

void RemoteTranscriber::schedule_reconnect()
{
	if (!m_running.load() || m_url.empty())
		return;

	int attempts = m_reconnect_attempts.load();
	if (attempts >= MAX_RECONNECT_ATTEMPTS) {
		blog(LOG_WARNING, "[RemoteTranscriber] Reconnect limit reached (%d). Halting auto-reconnect.", MAX_RECONNECT_ATTEMPTS);
		m_connecting.store(false);
		m_connected.store(false);
		if (m_status_cb)
			m_status_cb("Connection failed");
		return;
	}

	m_reconnect_attempts.fetch_add(1);
	int cur = m_reconnect_attempts.load();
	int delay_sec = 2 * cur;
	if (delay_sec > 5) delay_sec = 5;

	if (m_status_cb)
		m_status_cb("Connecting (" + std::to_string(cur) + "/" + std::to_string(MAX_RECONNECT_ATTEMPTS) + ")...");

	if (m_reconnect_timer) {
		asio::error_code tec;
		m_reconnect_timer->cancel(tec);
		m_reconnect_timer.reset();
	}

	// Use steady_timer to avoid blocking io_context
	m_reconnect_timer = std::make_shared<asio::steady_timer>(get_io_service(),
	                                                         std::chrono::seconds(delay_sec));
	auto timer = m_reconnect_timer;
	timer->async_wait([this, timer, alive = m_alive](const asio::error_code &ec) {
		if (!*alive) return;
		if (!ec && m_running.load() && !m_url.empty() && m_reconnect_attempts.load() <= MAX_RECONNECT_ATTEMPTS) {
			blog(LOG_INFO, "[RemoteTranscriber] Retrying connection (attempt %d/%d)...",
			     m_reconnect_attempts.load(), MAX_RECONNECT_ATTEMPTS);
			connect();
		} else if (!ec && m_running.load()) {
			blog(LOG_WARNING, "[RemoteTranscriber] Reconnect limit reached (%d). Halting auto-reconnect.", MAX_RECONNECT_ATTEMPTS);
			m_connecting.store(false);
			m_connected.store(false);
			if (m_status_cb)
				m_status_cb("Connection failed");
		}
	});
}

// Handle WebSocket connection open event
void RemoteTranscriber::on_open(websocketpp::connection_hdl hdl)
{
	if (!is_same_hdl(hdl, m_hdl))
		return;

	m_connecting.store(false);
	m_connected.store(true);
	m_reconnect_attempts.store(0);
	if (m_status_cb)
		m_status_cb("Connected");
	blog(LOG_INFO, "[RemoteTranscriber] Connected successfully");
}

void RemoteTranscriber::on_close(websocketpp::connection_hdl hdl)
{
	if (!is_same_hdl(hdl, m_hdl))
		return;

	m_connecting.store(false);
	m_connected.store(false);

	int close_code = 0;
	std::string close_reason;
#ifdef HAVE_OPENSSL
	if (m_use_tls && m_client_tls) {
		auto con = m_client_tls->get_con_from_hdl(hdl);
		if (con) {
			close_code = con->get_remote_close_code();
			close_reason = con->get_remote_close_reason();
		}
	} else
#endif
	if (!m_use_tls && m_client_plain) {
		auto con = m_client_plain->get_con_from_hdl(hdl);
		if (con) {
			close_code = con->get_remote_close_code();
			close_reason = con->get_remote_close_reason();
		}
	}

	blog(LOG_INFO, "[RemoteTranscriber] Connection closed with code %d (%s)", close_code, close_reason.c_str());

	// Halt auto-reconnect on Sesión reemplazada / transferida
	if (close_reason.find("reemplazada") != std::string::npos || close_reason.find("replaced") != std::string::npos) {
		m_auto_connect.store(false);
		if (m_status_cb) {
			m_status_cb("Session transferred");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] Session replaced by another active client. Halting reconnect.");
		return;
	}

	// Halt auto-reconnect on Saldo Agotado or Policy Violation (1008) or Invalid Parameters (4003)
	if (m_credit_exhausted.load() ||
	    close_reason.find("Saldo") != std::string::npos ||
	    close_reason.find("saldo") != std::string::npos ||
	    close_reason.find("crédito") != std::string::npos ||
	    close_reason.find("credito") != std::string::npos ||
	    close_reason.find("insuficiente") != std::string::npos ||
	    close_reason.find("agotado") != std::string::npos ||
	    close_reason.find("exhausted") != std::string::npos) {
		m_credit_exhausted.store(true);
		m_remaining_seconds.store(0);
		m_auto_connect.store(false);
		if (m_status_cb) {
			m_status_cb("Balance depleted (Top up on web)");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] Connection stopped: credits exhausted. Halting reconnect.");
		return;
	}

	if (close_reason.find("Maintenance") != std::string::npos ||
	    close_reason.find("maintenance") != std::string::npos ||
	    close_reason.find("Mantenimiento") != std::string::npos ||
	    close_reason.find("mantenimiento") != std::string::npos ||
	    close_reason.find("emergency") != std::string::npos ||
	    close_reason.find("Emergency") != std::string::npos) {
		m_auto_connect.store(false);
		if (m_status_cb) {
			m_status_cb("Emergency Maintenance (Live translation disabled)");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] Connection stopped: System in Emergency Maintenance mode. Halting reconnect.");
		return;
	}

	if (close_code == 1008 || close_code == websocketpp::close::status::policy_violation) {
		if (m_status_cb) {
			m_status_cb("Invalid token");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] Connection rejected by policy (1008). Halting reconnect.");
		return;
	}
	if (close_code == 4003) {
		if (m_status_cb) {
			m_status_cb("Invalid parameters");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] Connection rejected with 4003. Halting reconnect.");
		return;
	}

	if (close_reason.find("Worker Node unavailable") != std::string::npos ||
	    close_reason.find("worker_unavailable") != std::string::npos) {
		m_auto_connect.store(false);
		if (m_status_cb) {
			m_status_cb("AI Service Offline (Worker unavailable)");
		}
		blog(LOG_WARNING, "[RemoteTranscriber] AI Worker node is offline. Halting reconnect.");
		return;
	}

	// Verificar si este cierre fue iniciado intencionalmente por connect() para reemplazar
	// la conexión anterior. En ese caso NO debemos reconectar — ya hay una nueva conexión
	// siendo establecida. m_connecting sigue en true y será reseteado por on_open().
	if (m_intentional_close.exchange(false, std::memory_order_acq_rel)) {
		blog(LOG_INFO, "[RemoteTranscriber] Cierre intencional en on_close() — nueva conexión ya en progreso. "
		               "Omitiendo schedule_reconnect().");
		return;
	}

	if (m_status_cb)
		m_status_cb("Disconnected");
	blog(LOG_INFO, "[RemoteTranscriber] Connection closed, schedule reconnect...");
	schedule_reconnect();

}

void RemoteTranscriber::on_fail(websocketpp::connection_hdl hdl)
{
	if (!is_same_hdl(hdl, m_hdl))
		return;

	m_connecting.store(false);
	m_connected.store(false);
	if (m_status_cb)
		m_status_cb("Disconnected");

	std::string err_reason = "Unknown error";
	websocketpp::lib::error_code ec;
#ifdef HAVE_OPENSSL
	if (m_use_tls && m_client_tls) {
		auto con = m_client_tls->get_con_from_hdl(hdl, ec);
		if (!ec && con) {
			err_reason = con->get_ec().message();
			if (con->get_response_code() != websocketpp::http::status_code::uninitialized) {
				err_reason += " (HTTP " + std::to_string(con->get_response_code()) + " " +
					      con->get_response_msg() + ")";
			}
		}
	} else
#endif
	if (!m_use_tls && m_client_plain) {
		auto con = m_client_plain->get_con_from_hdl(hdl, ec);
		if (!ec && con) {
			err_reason = con->get_ec().message();
			if (con->get_response_code() != websocketpp::http::status_code::uninitialized) {
				err_reason += " (HTTP " + std::to_string(con->get_response_code()) + " " +
					      con->get_response_msg() + ")";
			}
		}
	}

	blog(LOG_WARNING, "[RemoteTranscriber] Failed to connect: %s (retry scheduled)", err_reason.c_str());
	schedule_reconnect();
}

// Encode PCM audio to Opus and send segment over WebSocket
void RemoteTranscriber::send_audio(const std::vector<float> &pcm, size_t sentence_id, bool is_final)
{
	if (!m_connected.load() || m_credit_exhausted.load()) {
		return;
	}
	if (!m_encoder) {
		blog(LOG_ERROR, "[RemoteTranscriber] send_audio: Opus encoder unavailable");
		return;
	}
	if (pcm.empty())
		return;

	// ── Incremental encoding cache management ─────────────────────────────────
	// If this is a new sentence, reset the encoder and the frame cache.
	if (sentence_id != m_cached_sentence_id) {
		opus_encoder_ctl(m_encoder, OPUS_RESET_STATE);
		m_encoded_frames_cache.clear();
		m_encoded_pcm_count = 0;
		m_cached_sentence_id = sentence_id;
		blog(LOG_DEBUG, "[RemoteTranscriber] New sentence_id=%zu, resetting Opus cache", sentence_id);
	}

	// ── Encode only the NEW PCM samples since last call ───────────────────────
	// m_encoded_pcm_count tracks how many samples have already been encoded.
	// We advance to the next complete FRAME_SIZE boundary from that offset.
	std::vector<uint8_t> frame_buf(MAX_PACKET);
	size_t offset = (m_encoded_pcm_count / FRAME_SIZE) * FRAME_SIZE; // align to frame boundary
	int frames_encoded = 0;

	while (offset + static_cast<size_t>(FRAME_SIZE) <= pcm.size()) {
		int bytes = opus_encode_float(m_encoder, pcm.data() + offset, FRAME_SIZE,
		                              frame_buf.data(), MAX_PACKET);
		if (bytes > 0) {
			auto len = static_cast<uint16_t>(bytes);
			m_encoded_frames_cache.push_back(static_cast<uint8_t>(len));
			m_encoded_frames_cache.push_back(static_cast<uint8_t>(len >> 8));
			m_encoded_frames_cache.insert(m_encoded_frames_cache.end(),
			                              frame_buf.begin(), frame_buf.begin() + bytes);
			++frames_encoded;
		} else if (bytes < 0) {
			blog(LOG_ERROR, "[RemoteTranscriber] Opus encode error: %s", opus_strerror(bytes));
		}
		offset += FRAME_SIZE;
	}
	m_encoded_pcm_count = offset; // remember up to which sample we've encoded

	// On final message: encode any remaining samples (padded to one full frame)
	if (is_final && offset < pcm.size()) {
		std::vector<float> padded_frame(FRAME_SIZE, 0.0f);
		std::copy(pcm.begin() + offset, pcm.end(), padded_frame.begin());
		int bytes = opus_encode_float(m_encoder, padded_frame.data(), FRAME_SIZE,
		                              frame_buf.data(), MAX_PACKET);
		if (bytes > 0) {
			auto len = static_cast<uint16_t>(bytes);
			m_encoded_frames_cache.push_back(static_cast<uint8_t>(len));
			m_encoded_frames_cache.push_back(static_cast<uint8_t>(len >> 8));
			m_encoded_frames_cache.insert(m_encoded_frames_cache.end(),
			                              frame_buf.begin(), frame_buf.begin() + bytes);
			++frames_encoded;
		} else if (bytes < 0) {
			blog(LOG_ERROR, "[RemoteTranscriber] Opus encode error (final pad): %s", opus_strerror(bytes));
		}
	}

	if (m_encoded_frames_cache.empty()) {
		blog(LOG_WARNING, "[RemoteTranscriber] No Opus frames in cache for segment %zu", sentence_id);
		return;
	}

	// ── Build binary message with header + ALL cached frames ──────────────────
	// The server needs the full audio context to transcribe accurately, but now
	// we build the message from the cache (already encoded) — no re-encoding.
	std::vector<uint8_t> message;
	message.reserve(5 + m_encoded_frames_cache.size());

	// Header: sentence_id (4 bytes, little-endian)
	auto sid = static_cast<uint32_t>(sentence_id);
	message.push_back(static_cast<uint8_t>(sid));
	message.push_back(static_cast<uint8_t>(sid >> 8));
	message.push_back(static_cast<uint8_t>(sid >> 16));
	message.push_back(static_cast<uint8_t>(sid >> 24));
	// Header: is_final (1 byte)
	message.push_back(is_final ? 1 : 0);

	// Body: cached Opus frames
	message.insert(message.end(), m_encoded_frames_cache.begin(), m_encoded_frames_cache.end());

	blog(LOG_DEBUG,
	     "[RemoteTranscriber] -> send_audio sid=%zu %s | new_frames=%d | total_cache=%zu bytes",
	     sentence_id, is_final ? "FINAL" : "PARTIAL", frames_encoded, m_encoded_frames_cache.size());

	// On final, clear the cache — this sentence is done.
	if (is_final) {
		m_encoded_frames_cache.clear();
		m_encoded_pcm_count = 0;
		m_cached_sentence_id = static_cast<size_t>(-1);
	}

	// ── Send to network thread via asio::post ─────────────────────────────────
	std::string payload(reinterpret_cast<const char *>(message.data()), message.size());

	asio::post(get_io_service(), [this, payload]() {
		if (!m_connected.load()) return;
		websocketpp::lib::error_code ec;
#ifdef HAVE_OPENSSL
		if (m_use_tls && m_client_tls)
			m_client_tls->send(m_hdl, payload, websocketpp::frame::opcode::binary, ec);
		else
#endif
		if (!m_use_tls && m_client_plain)
			m_client_plain->send(m_hdl, payload, websocketpp::frame::opcode::binary, ec);
		if (ec) {
			blog(LOG_ERROR, "[RemoteTranscriber] Send error: %s", ec.message().c_str());
		}
	});
}
