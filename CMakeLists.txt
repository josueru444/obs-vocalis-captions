cmake_minimum_required(VERSION 3.28...3.30)
cmake_policy(SET CMP0177 NEW)

message(STATUS ">>> PROJECT NAME IS: ${CMAKE_PROJECT_NAME} <<<")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

set(ENABLE_FRONTEND_API ON CACHE BOOL "Use obs-frontend-api for UI functionality" FORCE)
option(ENABLE_QT "Use Qt functionality" ON)

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE
        src/ai_audio_filter.cpp
        src/ai_audio_filter.h
        src/ui/translator_dock.cpp
        src/ui/translator_dock.h
        src/ui/vector_icons.h
        src/ui/whisper_model_manager.cpp
        src/ui/whisper_model_manager.h
        src/ui/twitch_credentials.h
        src/ui/twitch_oauth_manager.cpp
        src/ui/twitch_oauth_manager.h
        src/ui/vocalis_session_manager.h
        src/ui/vocalis_device_auth.cpp
        src/ui/vocalis_device_auth.h
        src/ui/vocalis_account_panel.cpp
        src/ui/vocalis_account_panel.h
        src/ui/http_client.cpp
        src/ui/http_client.h
        src/ui/twitch_subtitle_publisher.cpp
        src/ui/twitch_subtitle_publisher.h
        src/vocalis_endpoints.h
        src/ui/translator_settings_dialog.cpp
        src/ui/translator_settings_dialog.h
        src/ai_subtitle_source.cpp
        src/ai_subtitle_source.h
        src/subtitle_animator.cpp
        src/subtitle_animator.h
        src/audio_processor.cpp
        src/audio_processor.h
        src/remote_transcriber.cpp
        src/remote_transcriber.h)

# Vocalis Cloud Endpoints (seguro por defecto: localhost, sin secretos en el repo).
# Orden de prioridad (mayor a menor):
#   1. -D en linea de cmake (CI usa GitHub Secrets, nada queda commiteado)
#   2. Variable de entorno (dev local sin editar archivos)
#   3. src/vocalis_secrets_local.h (untracked, ver .h.example)
#   4. Fallback localhost (codigo abierto, funciona offline/dev)
# Por defecto: pairing -> http://localhost:3000/dashboard/pair,
#              dashboard -> http://localhost:3000/dashboard
if(DEFINED ENV{VOCALIS_DEFAULT_WS_URL} AND NOT VOCALIS_DEFAULT_WS_URL)
    set(VOCALIS_DEFAULT_WS_URL "$ENV{VOCALIS_DEFAULT_WS_URL}" CACHE STRING "Default Vocalis Cloud WebSocket URL")
endif()
if(DEFINED ENV{VOCALIS_DEFAULT_API_URL} AND NOT VOCALIS_DEFAULT_API_URL)
    set(VOCALIS_DEFAULT_API_URL "$ENV{VOCALIS_DEFAULT_API_URL}" CACHE STRING "Default Vocalis Cloud HTTP API URL")
endif()
if(DEFINED ENV{VOCALIS_PAIRING_WEB_URL} AND NOT VOCALIS_PAIRING_WEB_URL)
    set(VOCALIS_PAIRING_WEB_URL "$ENV{VOCALIS_PAIRING_WEB_URL}" CACHE STRING "Default Vocalis Web Pairing URL")
endif()
if(DEFINED ENV{VOCALIS_DEFAULT_DASHBOARD_URL} AND NOT VOCALIS_DEFAULT_DASHBOARD_URL)
    set(VOCALIS_DEFAULT_DASHBOARD_URL "$ENV{VOCALIS_DEFAULT_DASHBOARD_URL}" CACHE STRING "Default Vocalis Web Dashboard URL")
endif()
if(NOT VOCALIS_DEFAULT_WS_URL)
    set(VOCALIS_DEFAULT_WS_URL "ws://127.0.0.1:8000/ws/audio" CACHE STRING "Default Vocalis Cloud WebSocket URL")
endif()
if(NOT VOCALIS_DEFAULT_API_URL)
    set(VOCALIS_DEFAULT_API_URL "http://127.0.0.1:8000" CACHE STRING "Default Vocalis Cloud HTTP API URL")
endif()
if(NOT VOCALIS_PAIRING_WEB_URL)
    set(VOCALIS_PAIRING_WEB_URL "http://localhost:3000/dashboard/pair" CACHE STRING "Default Vocalis Web Pairing URL")
endif()
if(NOT VOCALIS_DEFAULT_DASHBOARD_URL)
    set(VOCALIS_DEFAULT_DASHBOARD_URL "http://localhost:3000/dashboard" CACHE STRING "Default Vocalis Web Dashboard URL")
endif()

target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    VOCALIS_DEFAULT_WS_URL="${VOCALIS_DEFAULT_WS_URL}"
    VOCALIS_DEFAULT_API_URL="${VOCALIS_DEFAULT_API_URL}"
    VOCALIS_PAIRING_WEB_URL="${VOCALIS_PAIRING_WEB_URL}"
    VOCALIS_DEFAULT_DASHBOARD_URL="${VOCALIS_DEFAULT_DASHBOARD_URL}"
)
message(STATUS "[vocalis] WS=${VOCALIS_DEFAULT_WS_URL} API=${VOCALIS_DEFAULT_API_URL}")
message(STATUS "[vocalis] PAIR=${VOCALIS_PAIRING_WEB_URL} DASH=${VOCALIS_DEFAULT_DASHBOARD_URL}")

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

if (ENABLE_FRONTEND_API)
    find_package(obs-frontend-api REQUIRED)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif ()

# === Dependencias de red por SO ==================================================
# Windows: WinHTTP (sistema) + Winsock2 + Crypt32 (Asio, DPAPI, root store)
# Linux/macOS: Qt6::Network (QNetworkAccessManager) + OpenSSL del sistema
if(WIN32)
    # winhttp.lib esta en el SDK de Windows, no requiere busqueda
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE winhttp ws2_32 mswsock crypt32)
    message(STATUS "[deps] Windows: usando WinHTTP + Winsock2 + Crypt32 del sistema")
elseif(UNIX)
    # En Linux/macOS el HTTP se hace con QtNetwork (ya linkeado abajo).
    # Solo se necesita el stack de sockets del sistema si Asio lo pide.
    find_package(Threads REQUIRED)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    message(STATUS "[deps] UNIX: usando QtNetwork + Threads (sin WinHTTP)")
endif()

if (ENABLE_QT)
    find_package(Qt6 COMPONENTS Widgets Core Network)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets Qt6::Network)
    target_compile_options(
            ${CMAKE_PROJECT_NAME}
            PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
    )
    set_target_properties(
            ${CMAKE_PROJECT_NAME}
            PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
    )
endif ()

include(FetchContent)
# Allow direct FetchContent_Populate (avoid processing dependency CMakeLists.txt)
cmake_policy(SET CMP0169 OLD)

# === Asio standalone (without Boost) ===
# NOTA: solo se descarga en configure; el parche OpenSSL es idempotente
# (se aplica una sola vez aunque se reconfigure varias veces).
FetchContent_Declare(
        asio
        URL https://github.com/chriskohlhoff/asio/archive/refs/tags/asio-1-30-2.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_GetProperties(asio)
if(NOT asio_POPULATED)
    FetchContent_Populate(asio)
    # Patch Asio rfc2818_verification.ipp para OpenSSL 3.0+/4.x (solo una vez)
    set(ASIO_IPP "${asio_SOURCE_DIR}/asio/include/asio/ssl/impl/rfc2818_verification.ipp")
    if(EXISTS "${ASIO_IPP}")
        file(READ "${ASIO_IPP}" asio_rfc)
        if(NOT asio_rfc MATCHES "ASN1_STRING_get0_data")
            string(REPLACE "domain->type == V_ASN1_IA5STRING && domain->data && domain->length" "domain && ASN1_STRING_type(domain) == V_ASN1_IA5STRING && ASN1_STRING_get0_data(domain) && ASN1_STRING_length(domain)" asio_rfc "${asio_rfc}")
            string(REPLACE "reinterpret_cast<const char*>(domain->data)" "reinterpret_cast<const char*>(ASN1_STRING_get0_data(domain))" asio_rfc "${asio_rfc}")
            string(REPLACE "domain->length" "ASN1_STRING_length(domain)" asio_rfc "${asio_rfc}")
            string(REPLACE "ip_address->type == V_ASN1_OCTET_STRING && ip_address->data" "ip_address && ASN1_STRING_type(ip_address) == V_ASN1_OCTET_STRING && ASN1_STRING_get0_data(ip_address)" asio_rfc "${asio_rfc}")
            string(REPLACE "ip_address->length" "ASN1_STRING_length(ip_address)" asio_rfc "${asio_rfc}")
            string(REPLACE "ip_address->data" "ASN1_STRING_get0_data(ip_address)" asio_rfc "${asio_rfc}")
            string(REPLACE "common_name && common_name->data && common_name->length" "common_name && ASN1_STRING_get0_data(common_name) && ASN1_STRING_length(common_name)" asio_rfc "${asio_rfc}")
            string(REPLACE "reinterpret_cast<const char*>(common_name->data)" "reinterpret_cast<const char*>(ASN1_STRING_get0_data(common_name))" asio_rfc "${asio_rfc}")
            string(REPLACE "common_name->length" "ASN1_STRING_length(common_name)" asio_rfc "${asio_rfc}")
            if(NOT asio_rfc MATCHES "const X509_NAME\\* name = X509_get_subject_name")
                string(REPLACE "X509_NAME* name = X509_get_subject_name(cert);" "const X509_NAME* name = X509_get_subject_name(cert);" asio_rfc "${asio_rfc}")
            endif()
            if(NOT asio_rfc MATCHES "const ASN1_STRING\\* common_name = 0")
                string(REPLACE "ASN1_STRING* common_name = 0;" "const ASN1_STRING* common_name = 0;" asio_rfc "${asio_rfc}")
            endif()
            if(NOT asio_rfc MATCHES "const X509_NAME_ENTRY\\* name_entry")
                string(REPLACE "X509_NAME_ENTRY* name_entry = X509_NAME_get_entry(name, i);" "const X509_NAME_ENTRY* name_entry = X509_NAME_get_entry(name, i);" asio_rfc "${asio_rfc}")
            endif()
            file(WRITE "${ASIO_IPP}" "${asio_rfc}")
            message(STATUS "[deps] Asio parcheado para OpenSSL 3/4")
        else()
            message(STATUS "[deps] Asio ya parcheado, se omite")
        endif()
    endif()
endif()

# === websocket++ (header-only, avoid processing legacy CMakeLists.txt) ===
FetchContent_Declare(
        websocketpp
        URL https://github.com/zaphoyd/websocketpp/archive/refs/tags/0.8.2.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_GetProperties(websocketpp)
if(NOT websocketpp_POPULATED)
    FetchContent_Populate(websocketpp)
    # Do not call add_subdirectory here: websocketpp is header-only
    # and its CMakeLists.txt is incompatible with modern CMake
endif()

# Add websocketpp and Asio include directories to plugin.
# SYSTEM evita que warnings de terceros (Asio/websocketpp/OpenSSL 4.x) rompan
# la compilacion cuando el template de OBS activa -Werror.
target_include_directories(${CMAKE_PROJECT_NAME} SYSTEM PRIVATE
        ${websocketpp_SOURCE_DIR}
        ${asio_SOURCE_DIR}/asio/include
)
# Required definitions: use standalone Asio (without Boost) and C++11 STL
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
        ASIO_STANDALONE
        _WEBSOCKETPP_CPP11_STL_
)

# --- Sockets del SO ------------------------------------------------------------
if(WIN32)
    # Windows: Winsock2 + Crypt32 (requeridos por Asio standalone, DPAPI y root store)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ws2_32 mswsock crypt32)
elseif(UNIX)
    # Linux/macOS: nada extra (Asio usa pthreads, ya linkeado arriba)
endif()

# --- libopus (codec de audio para stream de voz al servidor) --------------------
# Windows: obs-deps no trae Opus standalone -> compilar via FetchContent
# macOS: framework/Homebrew via find_package(Opus)
# Linux: paquete del sistema via pkg-config
if(WIN32)
    # Windows obs-deps does not include standalone Opus, build it via FetchContent
    set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        opus
        URL https://github.com/xiph/opus/archive/refs/tags/v1.5.2.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(opus)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE opus)
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${opus_SOURCE_DIR}/include ${opus_SOURCE_DIR})
elseif(APPLE)
    find_package(Opus REQUIRED)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Opus::opus)
else()
    # Linux: use pkg-config as Opus is typically installed system-wide
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE PkgConfig::OPUS)
endif()

# === OpenSSL (requerido para wss:// TLS) ==========================================
# Windows: buscar en rutas comunes si no se encuentra automaticamente
# Linux/macOS: usar el OpenSSL del sistema (libssl-dev / brew)
find_package(OpenSSL QUIET)

if(NOT OpenSSL_FOUND AND WIN32)
    # Check common Windows OpenSSL locations if not found automatically
    foreach(_path "C:/Program Files/OpenSSL-Win64" "C:/Program Files (x86)/OpenSSL-Win32" "C:/OpenSSL-Win64" "C:/OpenSSL-Win32")
        if(EXISTS "${_path}/include/openssl/ssl.h")
            set(OPENSSL_ROOT_DIR "${_path}")
            find_package(OpenSSL QUIET)
            if(OpenSSL_FOUND)
                break()
            endif()
        endif()
    endforeach()
endif()

if(OpenSSL_FOUND)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE HAVE_OPENSSL=1)
    message(STATUS "OpenSSL found: ${OPENSSL_VERSION}")

    # OpenSSL 4.x marca X509_check_host/ASN1_STRING_length como deprecated.
    # Asio/websocketpp los usan: no convertir esos warnings en errores.
    if(UNIX AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE
            -Wno-error=deprecated-declarations
            -Wno-error=deprecated-copy
        )
    endif()

    if(WIN32 AND OPENSSL_INCLUDE_DIR)
        get_filename_component(_ssl_root_dir "${OPENSSL_INCLUDE_DIR}" DIRECTORY)
        file(GLOB OPENSSL_DLLS "${_ssl_root_dir}/bin/libssl*.dll" "${_ssl_root_dir}/bin/libcrypto*.dll" "${_ssl_root_dir}/bin/zlib*.dll")
        if(OPENSSL_DLLS)
            install(FILES ${OPENSSL_DLLS} DESTINATION "${CMAKE_PROJECT_NAME}/bin/64bit")
        endif()
    endif()
else()
    if(WIN32)
        message(STATUS "OpenSSL no encontrado en Windows. Compilando SIN soporte WSS TLS.")
    else()
        message(STATUS "OpenSSL no encontrado en UNIX. Instala libssl-dev (apt) / openssl (brew). Compilando SIN soporte WSS TLS.")
    endif()
endif()


target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-main.c)

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

# Qt6 es obligatorio en ambos SO (Widgets + Core + Network para HTTP multiplataforma).
# En Windows viene de obs-deps; en Linux del sistema (qt6-base-dev).
find_package(Qt6 REQUIRED COMPONENTS Widgets Core Network)
target_link_libraries(${CMAKE_PROJECT_NAME}
        PRIVATE
        OBS::libobs
        Qt6::Widgets
        Qt6::Core
        Qt6::Network
)
#target_sources(${CMAKE_PROJECT_NAME} PRIVATE
#        ui/setup.ui
#        ui/setup.cpp
#        ui/setup.h
#        ui/ui_setup.h
#)


set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES AUTOMOC ON AUTOUIC ON)

# Directorio de instalacion del plugin OBS segun SO
# Windows: C:/ProgramData/obs-studio/plugins/<plugin> (estandar OBS 28+)
# macOS: ~/Library/Application Support/obs-studio/plugins/<plugin>
# Linux: ~/.config/obs-studio/plugins/<plugin>
if(WIN32)
    if(DEFINED ENV{ProgramData})
        set(OBS_PLUGIN_INSTALL_DIR "$ENV{ProgramData}/obs-studio/plugins/${CMAKE_PROJECT_NAME}")
    else()
        set(OBS_PLUGIN_INSTALL_DIR "C:/ProgramData/obs-studio/plugins/${CMAKE_PROJECT_NAME}")
    endif()
elseif(APPLE)
    if(DEFINED ENV{HOME})
        set(OBS_PLUGIN_INSTALL_DIR "$ENV{HOME}/Library/Application Support/obs-studio/plugins/${CMAKE_PROJECT_NAME}")
    else()
        set(OBS_PLUGIN_INSTALL_DIR "~/Library/Application Support/obs-studio/plugins/${CMAKE_PROJECT_NAME}")
    endif()
elseif(UNIX)
    if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
        set(OBS_PLUGIN_INSTALL_DIR "$ENV{HOME}/.config/obs-studio/plugins/${CMAKE_PROJECT_NAME}")
    else()
        # Fallback si HOME no esta definido (CI/contenedores)
        set(OBS_PLUGIN_INSTALL_DIR "${CMAKE_BINARY_DIR}/install-plugins/${CMAKE_PROJECT_NAME}")
        message(WARNING "[install] $HOME no definido; usando ${OBS_PLUGIN_INSTALL_DIR}")
    endif()
endif()

# Copia automatica del plugin a OBS en post-build (por SO)
if(WIN32)
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
            # Create directories according to modern OBS plugin structure
            COMMAND ${CMAKE_COMMAND} -E make_directory "${OBS_PLUGIN_INSTALL_DIR}/bin/64bit/"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${OBS_PLUGIN_INSTALL_DIR}/data/models/"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${OBS_PLUGIN_INSTALL_DIR}/data/locale/"

            # Copy compiled binary and debug symbols (graceful copy if running non-admin)
            COMMAND ${CMAKE_COMMAND}
                    -DSRC="$<TARGET_FILE:${CMAKE_PROJECT_NAME}>"
                    -DDST="${OBS_PLUGIN_INSTALL_DIR}/bin/64bit"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_if_admin.cmake"
            COMMAND ${CMAKE_COMMAND}
                    -DSRC="$<TARGET_FILE_DIR:${CMAKE_PROJECT_NAME}>/$<TARGET_FILE_BASE_NAME:${CMAKE_PROJECT_NAME}>.pdb"
                    -DDST="${OBS_PLUGIN_INSTALL_DIR}/bin/64bit"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_if_admin.cmake"

            # Copy models directory recursively only if it exists (models are optional in CI)
            COMMAND ${CMAKE_COMMAND}
                    -DSRC="${CMAKE_CURRENT_SOURCE_DIR}/models"
                    -DDST="${OBS_PLUGIN_INSTALL_DIR}/data/models"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_if_admin.cmake"
                    
            # Copy locale directory
            COMMAND ${CMAKE_COMMAND}
                    -DSRC="${CMAKE_CURRENT_SOURCE_DIR}/data/locale"
                    -DDST="${OBS_PLUGIN_INSTALL_DIR}/data/locale"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_if_admin.cmake"

            COMMENT "Install plugin and models into ${OBS_PLUGIN_INSTALL_DIR} automatically..."
    )
    if(OPENSSL_DLLS)
        foreach(_dll ${OPENSSL_DLLS})
            add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND}
                    -DSRC="${_dll}"
                    -DDST="${OBS_PLUGIN_INSTALL_DIR}/bin/64bit"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_if_admin.cmake"
            )
        endforeach()
    endif()
elseif(UNIX)
    # Linux/macOS: ~/.config/... o ~/Library/... segun OBS_PLUGIN_INSTALL_DIR
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${OBS_PLUGIN_INSTALL_DIR}/bin/64bit/"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${OBS_PLUGIN_INSTALL_DIR}/data/models/"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${OBS_PLUGIN_INSTALL_DIR}/data/locale/"

            COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:${CMAKE_PROJECT_NAME}>" "${OBS_PLUGIN_INSTALL_DIR}/bin/64bit/"

            COMMAND ${CMAKE_COMMAND}
                    -DSRC="${CMAKE_CURRENT_SOURCE_DIR}/models"
                    -DDST="${OBS_PLUGIN_INSTALL_DIR}/data/models"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_if_exists.cmake"

            COMMAND ${CMAKE_COMMAND}
                    -DSRC="${CMAKE_CURRENT_SOURCE_DIR}/data/locale"
                    -DDST="${OBS_PLUGIN_INSTALL_DIR}/data/locale"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_if_exists.cmake"

            COMMENT "Install plugin and models into ${OBS_PLUGIN_INSTALL_DIR}..."
    )
endif()

# Create executable for IDE run configurations (enables Build/Run buttons in CLion)
if(WIN32)
    # This dummy executable allows CLion to automatically create a Run/Build configuration in any profile (Debug, RelWithDebInfo, Release)
    if(NOT TARGET clion_dummy)
        set(DUMMY_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/clion_dummy.c")
        if(NOT EXISTS "${DUMMY_SOURCE}")
            file(WRITE "${DUMMY_SOURCE}" "int main(void) { return 0; }\n")
        endif()
        add_executable(clion_dummy "${DUMMY_SOURCE}")
        add_dependencies(clion_dummy ${CMAKE_PROJECT_NAME})
    endif()
endif()

# whisper.cpp
# For single-config generators, default to Release for whisper performance
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# CPU math optimizations (solo x86_64; en ARM/macOS dejar autodeteccion)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set(GGML_AVX ON CACHE BOOL "" FORCE)
    set(GGML_AVX2 ON CACHE BOOL "" FORCE)
    set(GGML_FMA ON CACHE BOOL "" FORCE)
    set(GGML_F16C ON CACHE BOOL "" FORCE)
else()
    message(STATUS "[whisper] Arquitectura ${CMAKE_SYSTEM_PROCESSOR}: usando defaults de ggml (sin forzar AVX)")
endif()

# Vulkan GPU acceleration support (optional, only if SDK + shader compiler and SPIRV-Headers are available)
if(DEFINED ENV{VULKAN_SDK})
    unset(Vulkan_INCLUDE_DIR CACHE)
    unset(Vulkan_LIBRARY CACHE)
    unset(Vulkan_glslc_EXECUTABLE CACHE)
    unset(Vulkan_glslangValidator_EXECUTABLE CACHE)
    set(Vulkan_ROOT "$ENV{VULKAN_SDK}")
    list(INSERT CMAKE_PREFIX_PATH 0 "$ENV{VULKAN_SDK}")
    set(SPIRV-Headers_DIR "$ENV{VULKAN_SDK}/Lib/cmake" CACHE PATH "Vulkan SDK CMake dir" FORCE)
endif()

find_package(Vulkan QUIET COMPONENTS glslc)
if(NOT Vulkan_FOUND)
    find_package(Vulkan QUIET COMPONENTS glslangValidator)
endif()
find_package(SPIRV-Headers CONFIG QUIET)

# Some Linux distributions ship Vulkan and glslc but omit the
# SPIRV-Headers CMake package. Fetch the Khronos headers in that case so
# whisper.cpp can build its Vulkan backend instead of silently falling back
# to CPU.
if(Vulkan_FOUND AND NOT SPIRV-Headers_FOUND AND NOT TARGET SPIRV-Headers::SPIRV-Headers)
    FetchContent_Declare(
        spirv_headers
        URL https://github.com/KhronosGroup/SPIRV-Headers/archive/refs/tags/vulkan-sdk-1.3.280.0.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(spirv_headers)
endif()

if(Vulkan_FOUND AND (SPIRV-Headers_FOUND OR TARGET SPIRV-Headers::SPIRV-Headers))
    set(GGML_VULKAN ON CACHE BOOL "" FORCE)
    message(STATUS "Vulkan with shader compiler and SPIRV-Headers found — enabling GPU acceleration for whisper.cpp")
else()
    set(GGML_VULKAN OFF CACHE BOOL "" FORCE)
    message(STATUS "Vulkan requirements not met (Vulkan/glslc/SPIRV-Headers) — whisper.cpp will use CPU only")
endif()

# Desactivar warnings-como-errores estrictos que rompen whisper.cpp / Asio en GCC/Clang
if(NOT MSVC)
    add_compile_options(-Wno-error=enum-conversion -Wno-error=nonnull -Wno-error=deprecated-declarations -Wno-error=format-truncation)
endif()

set(WHISPER_ALL_WARNINGS OFF) # Avoid build warnings

# Build whisper.cpp statically to prevent __create_def crash on Windows and missing DLLs
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build shared libraries" FORCE)
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS OFF CACHE BOOL "Export all symbols" FORCE)

# Ensure position-independent code (-fPIC) for static libs linked into shared module (.so)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Disable OpenMP to prevent dynamic dependency on vcomp140.dll on Windows (causes Error 126)
set(GGML_OPENMP OFF CACHE BOOL "Disable OpenMP" FORCE)

# Disable warnings as errors for 3rd party code
set(SAVE_WARNINGS_AS_ERRORS ${CMAKE_COMPILE_WARNING_AS_ERROR})
set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)

# Apply local patches to whisper.cpp without committing to the submodule
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/patches")
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/patches/CMakeLists.txt"
         DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/vendor/whisper.cpp/ggml/src/ggml-vulkan/")
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/patches/ggml-vulkan.cpp"
         DESTINATION "${CMAKE_CURRENT_SOURCE_DIR}/vendor/whisper.cpp/ggml/src/ggml-vulkan/")
endif()
add_subdirectory(vendor/whisper.cpp SYSTEM)

if(GGML_VULKAN)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE VOCALIS_WHISPER_VULKAN=1)
else()
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE VOCALIS_WHISPER_VULKAN=0)
endif()

set(CMAKE_COMPILE_WARNING_AS_ERROR ${SAVE_WARNINGS_AS_ERRORS})

# Disable WINDOWS_EXPORT_ALL_SYMBOLS on created targets if any
if(TARGET whisper)
    set_target_properties(whisper PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS OFF)
endif()
if(TARGET ggml)
    set_target_properties(ggml PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS OFF)
endif()
if(TARGET ggml-cpu)
    set_target_properties(ggml-cpu PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS OFF)
endif()

# Extra safety patch for GCC/Clang:
if(NOT MSVC)
    target_compile_options(whisper PRIVATE -Wno-error=format-truncation)
endif()

# Disable all warnings and warnings-as-errors for whisper.cpp and main target under MSVC
if(MSVC)
    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
    target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE /WX-)
    target_compile_options(whisper PRIVATE /W0 /WX-)
    if(TARGET ggml)
        target_compile_options(ggml PRIVATE /W0 /WX-)
    endif()
    if(TARGET ggml-base)
        target_compile_options(ggml-base PRIVATE /W0 /WX-)
    endif()
    if(TARGET ggml-cpu)
        target_compile_options(ggml-cpu PRIVATE /W0 /WX-)
    endif()
endif()

target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE whisper)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE vendor/whisper.cpp/include)

# Auto-download missing models (only tiny and silero_vad)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/download_models.cmake")

# Install model files into plugin data folder (only tiny and silero_vad bundled)
install(FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/models/ggml-tiny.bin"
        "${CMAKE_CURRENT_SOURCE_DIR}/models/silero_vad.bin"
        DESTINATION "${CMAKE_PROJECT_NAME}/data/models"
        OPTIONAL)

# === Unit tests (no OBS runtime required) =====================================
# Enable with -DVOCALIS_BUILD_TESTS=ON; run with ctest. The test binary links
# only the OBS-independent units (HTTP client + Twitch subtitle publisher)
# plus QtTest, so it builds/runs headless on Windows and Linux alike.
option(VOCALIS_BUILD_TESTS "Build plugin unit tests" OFF)
if(VOCALIS_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    foreach(_vocalis_test publisher http_client)
        add_executable(vocalis-${_vocalis_test}-tests
                tests/${_vocalis_test}_tests.cpp
                src/ui/http_client.cpp
                src/ui/http_client.h
                src/ui/twitch_subtitle_publisher.cpp
                src/ui/twitch_subtitle_publisher.h)
        target_link_libraries(vocalis-${_vocalis_test}-tests PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
        if(WIN32)
            target_link_libraries(vocalis-${_vocalis_test}-tests PRIVATE winhttp ws2_32)
        endif()
        set_target_properties(vocalis-${_vocalis_test}-tests PROPERTIES AUTOMOC ON)
        add_test(NAME vocalis-${_vocalis_test} COMMAND vocalis-${_vocalis_test}-tests)
    endforeach()
endif()