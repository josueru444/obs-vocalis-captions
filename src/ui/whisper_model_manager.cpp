#include "whisper_model_manager.h"
#include <obs-module.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <functional>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <memory>
#else
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#endif

namespace {

constexpr qint64 mebibyte = 1024 * 1024;
constexpr int chunkSize = 64 * 1024;
const QByteArray modelMagic = QByteArrayLiteral("lmgg");

const WhisperModelInfo *findModel(const QString &fileName)
{
    const auto &models = WhisperModelManager::getModels();
    auto it = std::find_if(models.begin(), models.end(), [&fileName](const WhisperModelInfo &model) {
        return model.fileName == fileName;
    });
    return it == models.end() ? nullptr : &*it;
}

bool isModelFileName(const QString &fileName)
{
    return fileName.endsWith(".bin", Qt::CaseInsensitive) &&
           !fileName.contains('/') && !fileName.contains('\\') && !fileName.contains(':');
}

QStringList userModelDirectories()
{
    QStringList directories;
    if (char *path = obs_module_config_path("models")) {
        directories.append(QDir::cleanPath(QString::fromUtf8(path)));
        bfree(path);
    }
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!appData.isEmpty()) {
        const QString fallback = QDir::cleanPath(appData + "/obs-plugins/obs-vocalis-captions/models");
        if (!directories.contains(fallback))
            directories.append(fallback);
    }
    return directories;
}

QStringList modelPaths(const QString &fileName)
{
    if (!isModelFileName(fileName))
        return {};

    QStringList paths;
    for (const QString &directory : userModelDirectories())
        paths.append(QDir(directory).filePath(fileName));

    const QByteArray relativePath = ("models/" + fileName).toUtf8();
    if (char *path = obs_module_file(relativePath.constData())) {
        const QString installedPath = QDir::cleanPath(QString::fromUtf8(path));
        bfree(path);
        if (!paths.contains(installedPath))
            paths.append(installedPath);
    }
    return paths;
}

bool readableModel(const QString &path, qint64 expectedBytes)
{
    if (!QFileInfo(path).isFile())
        return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const bool complete = expectedBytes > 0 ? file.size() == expectedBytes : file.size() >= mebibyte;
    return complete && file.read(modelMagic.size()) == modelMagic;
}

using IsCanceled = std::function<bool()>;
using WriteBlock = std::function<bool(const char *, qint64, qint64)>;

// On success the transport has reached EOF for the complete HTTP response.
QString downloadModel(const QUrl &url, const IsCanceled &isCanceled, const WriteBlock &write)
{
#ifdef _WIN32
    using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    HttpHandle session(WinHttpOpen(L"Vocalis Captions", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0),
                       WinHttpCloseHandle);
    if (!session)
        return "Could not open HTTP session.";
    WinHttpSetTimeouts(session.get(), 10000, 10000, 10000, 10000);

    const auto host = url.host().toStdWString();
    HttpHandle connection(WinHttpConnect(session.get(), host.c_str(),
                                         static_cast<INTERNET_PORT>(url.port(443)), 0),
                          WinHttpCloseHandle);
    if (!connection)
        return "Could not open HTTP connection.";

    QString resource = url.path(QUrl::FullyEncoded);
    if (url.hasQuery())
        resource += '?' + url.query(QUrl::FullyEncoded);
    HttpHandle request(WinHttpOpenRequest(connection.get(), L"GET", resource.toStdWString().c_str(),
                                         nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                         WINHTTP_FLAG_SECURE),
                       WinHttpCloseHandle);
    if (!request)
        return "Could not open HTTP request.";

    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)))
        return "Could not set HTTPS redirect policy.";
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        return "Could not download model.";

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (status != 200)
        return QString("HTTP %1").arg(status);

    wchar_t length[64]{};
    DWORD lengthSize = sizeof(length);
    qint64 total = 0;
    if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                            length, &lengthSize, WINHTTP_NO_HEADER_INDEX))
        total = QString::fromWCharArray(length).toLongLong();

    QByteArray buffer(chunkSize, '\0');
    while (!isCanceled()) {
        DWORD bytesRead = 0;
        if (!WinHttpReadData(request.get(), buffer.data(), chunkSize, &bytesRead))
            return "Could not read download.";
        if (!bytesRead)
            break;
        if (!write(buffer.constData(), bytesRead, total))
            return "Could not write model.";
    }
    return {};
#else
    QNetworkAccessManager network;
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "Vocalis Captions");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(15000);
    QNetworkReply *reply = network.get(request);
    reply->setReadBufferSize(chunkSize * 4);

    QString error;
    auto read = [&] {
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 200)
            return;
        const auto total = reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        while (!isCanceled() && reply->bytesAvailable() > 0) {
            const QByteArray bytes = reply->read(chunkSize);
            if (bytes.isEmpty() || !write(bytes.constData(), bytes.size(), total)) {
                error = "Could not write model.";
                reply->abort();
                break;
            }
        }
    };

    QEventLoop loop;
    QTimer cancelTimer;
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, read);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&cancelTimer, &QTimer::timeout, &loop, [&] {
        if (isCanceled())
            reply->abort();
    });
    cancelTimer.start(100);
    if (!reply->isFinished())
        loop.exec();
    if (!error.isEmpty())
        return error;
    if (reply->error() != QNetworkReply::NoError)
        return reply->errorString();
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
        return "Unexpected HTTP response.";

    read();
    return error;
#endif
}

} // namespace

QString WhisperDownload::statusText() const
{
    if (fileName.isEmpty())
        return {};
    QString name = fileName;
    if (const auto *model = findModel(fileName))
        name = model->name;
    if (!received)
        return QString("Downloading %1…").arg(name);
    if (total > 0)
        return QString("Downloading %1 · %2%").arg(name).arg(std::min<qint64>(received * 100 / total, 100));
    return QString("Downloading %1 · %2 MB").arg(name).arg(double(received) / mebibyte, 0, 'f', 1);
}

WhisperModelManager &WhisperModelManager::instance()
{
    static WhisperModelManager manager;
    return manager;
}

WhisperModelManager::WhisperModelManager(QObject *parent)
    : QObject(parent)
{
}

WhisperModelManager::~WhisperModelManager()
{
    shutdown();
}

const std::vector<WhisperModelInfo> &WhisperModelManager::getModels()
{
    // Byte counts and SHA-256 values from the upstream Whisper model pointers.
    static const std::vector<WhisperModelInfo> models = {
        {"Tiny", "ggml-tiny.bin", "75 MB", 77691713LL,
         "be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21"},
        {"Base", "ggml-base.bin", "142 MB", 147951465LL,
         "60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe"},
        {"Small", "ggml-small.bin", "466 MB", 487601967LL,
         "1be3a9b2063867b937e64e2ec7483364a79917e157fa98c5d94b5c1fffea987b"},
        {"Medium", "ggml-medium.bin", "1.5 GB", 1533763059LL,
         "6c14d5adee5f86394037b4e4e8b59f1673b6cee10e3cf0b11bbdbee79c156208"},
        {"Large v3 Turbo", "ggml-large-v3-turbo.bin", "1.5 GB", 1624555275LL,
         "1fc70f774d38eb169993ac391eea357ef47c88757ef72ee5943879b7e8e2bc69"},
        {"Large v3", "ggml-large-v3.bin", "2.9 GB", 3095033483LL,
         "64d182b440b98d5203c4f9bd541544d84c605196c4f7b845dfa11fb23594d1e2"},
        {"Base Q5_1", "ggml-base-q5_1.bin", "57 MB", 59707625LL,
         "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898"},
        {"Small Q5_1", "ggml-small-q5_1.bin", "182 MB", 190085487LL,
         "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb"},
        {"Medium Q5_0", "ggml-medium-q5_0.bin", "515 MB", 539212467LL,
         "19fea4b380c3a618ec4723c3eef2eb785ffba0d0538cf43f8f235e7b3b34220f"},
        {"Large v3 Turbo Q5_0", "ggml-large-v3-turbo-q5_0.bin", "547 MB", 574041195LL,
         "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2"},
        {"Tiny.en", "ggml-tiny.en.bin", "75 MB", 77704715LL,
         "921e4cf8686fdd993dcd081a5da5b6c365bfde1162e72b08d75ac75289920b1f"},
        {"Base.en", "ggml-base.en.bin", "142 MB", 147964211LL,
         "a03779c86df3323075f5e796cb2ce5029f00ec8869eee3fdfb897afe36c6d002"},
        {"Small.en", "ggml-small.en.bin", "466 MB", 487614201LL,
         "c6138d6d58ecc8322097e0f987c32f1be8bb0a18532a3f88f734d1bbf9c41e5d"}
    };
    return models;
}

QString WhisperModelManager::modelPath(const QString &fileName)
{
    const auto *model = findModel(fileName);
    for (const QString &path : modelPaths(fileName)) {
        if (readableModel(path, model ? model->bytes : 0))
            return path;
    }
    return {};
}

QString WhisperModelManager::removablePath(const QString &fileName)
{
    const QString path = modelPath(fileName);
    const QFileInfo file(path);
    if (!path.isEmpty() && file.isWritable() && QFileInfo(file.absolutePath()).isWritable())
        return path;
    return {};
}

bool WhisperModelManager::canDeleteModel(const QString &fileName)
{
    return !removablePath(fileName).isEmpty();
}

bool WhisperModelManager::startDownload(const QString &fileName)
{
    const auto *model = findModel(fileName);
    if (!model || !m_download.fileName.isEmpty() || !modelPath(fileName).isEmpty())
        return false;

    if (m_downloadThread.joinable())
        m_downloadThread.join();
    m_cancelRequested = false;
    m_failedModel.clear();
    m_download = {fileName};
    try {
        m_downloadThread = std::thread(&WhisperModelManager::downloadWorker, this, *model);
    } catch (const std::system_error &error) {
        blog(LOG_WARNING, "[Vocalis Captions] Could not start model download: %s", error.what());
        m_download = {};
        m_failedModel = fileName;
        emit downloadChanged();
        return false;
    }
    emit downloadChanged();
    return true;
}

void WhisperModelManager::cancelDownload()
{
    m_cancelRequested = true;
}

void WhisperModelManager::shutdown()
{
    cancelDownload();
    if (m_downloadThread.joinable())
        m_downloadThread.join();
}

bool WhisperModelManager::deleteModel(const QString &fileName)
{
    if (m_download.fileName == fileName)
        return false;
    const QString path = removablePath(fileName);
    if (path.isEmpty() || !QFile::remove(path))
        return false;

    emit modelsChanged(fileName);
    return true;
}

void WhisperModelManager::downloadWorker(const WhisperModelInfo &model)
{
    const QUrl url("https://huggingface.co/ggerganov/whisper.cpp/resolve/main/" + model.fileName);
    QSaveFile file;
    QString error = "Could not create model file.";
    for (const QString &directory : userModelDirectories()) {
        if (!QDir().mkpath(directory))
            continue;
        file.setFileName(QDir(directory).filePath(model.fileName));
        if (file.open(QIODevice::WriteOnly)) {
            error.clear();
            break;
        }
    }

    bool completed = false;
    if (error.isEmpty()) {
        qint64 received = 0, reported = 0;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        error = downloadModel(url, [this] { return m_cancelRequested.load(); },
                              [&](const char *data, qint64 length, qint64 total) {
            if (received + length > model.bytes || file.write(data, length) != length)
                return false;
            hash.addData(QByteArrayView(data, length));
            received += length;
            if (received - reported >= mebibyte || reported == 0) {
                reported = received;
                QMetaObject::invokeMethod(this, [this, received, total] {
                    m_download.received = received;
                    m_download.total = total;
                    emit downloadChanged();
                }, Qt::QueuedConnection);
            }
            return true;
        });

        if (error.isEmpty() && !m_cancelRequested.load()) {
            if (received != model.bytes || hash.result().toHex() != model.sha256) {
                error = "Incomplete or invalid model file.";
            } else {
                completed = file.commit();
                if (!completed)
                    error = file.errorString();
            }
        }
    }

    const bool canceled = m_cancelRequested.load();
    if (!error.isEmpty() && !canceled)
        blog(LOG_WARNING, "[Vocalis Captions] Model download failed for %s: %s",
             model.fileName.toUtf8().constData(), error.toUtf8().constData());
    QMetaObject::invokeMethod(this, [this, name = model.fileName, completed, canceled] {
        m_failedModel = completed || canceled ? QString() : name;
        m_download = {};
        if (completed)
            emit modelsChanged(name);
        emit downloadChanged();
    }, Qt::QueuedConnection);
}
