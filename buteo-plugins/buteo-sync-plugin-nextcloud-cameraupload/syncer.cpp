// SPDX-FileCopyrightText: 2026 huggymann
//
// SPDX-License-Identifier: BSD-3-Clause

#include "syncer_p.h"

#include "networkrequestgenerator_p.h"
#include "networkreplyparser_p.h"
#include "logging.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QGalleryMetaDataFilter>
#include <QGalleryResource>
#include <QNetworkConfigurationManager>
#include <QNetworkReply>
#include <QUrl>

#include <algorithm>

// buteo
#include <SyncLog.h>
#include <SyncProfile.h>
#include <TargetResults.h>

// libaccounts-qt5
#include <Accounts/Account>
#include <Accounts/Manager>
#include <Accounts/Service>

namespace {

const QString ImagesServiceName = QStringLiteral("nextcloud-images");
const QString ServiceName = QStringLiteral("nextcloud-cameraupload");
const QString UploadExistingKey = QStringLiteral("upload_existing");
const QString DefaultSubDirectory = QStringLiteral("SailfishOS/Camera");

// A file modified more recently than this may still be written (e.g. a video being recorded).
const int MinimumFileAgeSeconds = 30;
// Tracker may index a file only after a sync that should have covered it, so look back further.
const int IndexingDelaySeconds = 10 * 60;
const int FailedFileRetrySeconds = 24 * 60 * 60;
// The server refuses an existing file only after having received all of it. Up to this size that is
// cheaper than an additional request for each new file.
const qint64 UncheckedUploadMaximumSize = 10 * 1024 * 1024;

const int HTTP_UNAUTHORIZED_ACCESS = 401;
const int HTTP_NOT_FOUND = 404;
const int HTTP_PRECONDITION_FAILED = 412;
const int HTTP_LOCKED = 423;
const int HTTP_TOO_MANY_REQUESTS = 429;
const int HTTP_INTERNAL_SERVER_ERROR = 500;
const int HTTP_SERVICE_UNAVAILABLE = 503;
const int HTTP_INSUFFICIENT_STORAGE = 507;

int httpStatusCode(QNetworkReply *reply)
{
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

bool isVideo(const QString &path)
{
    return path.contains(QStringLiteral("/Videos/Camera/"));
}

bool isCameraFile(const QString &path)
{
    // Jolla Camera saves to these folders, in the home directory or on a memory card.
    return path.contains(QStringLiteral("/Pictures/Camera/"))
            || isVideo(path);
}

// A path setting may hold a full URL (as written by the account creation UI) or just a path.
QString pathFromSetting(const QString &value)
{
    const QUrl url(value.trimmed());
    return QDir::cleanPath(url.scheme().isEmpty() ? value.trimmed() : url.path());
}

}

Syncer::Syncer(QObject *parent, Buteo::SyncProfile *syncProfile)
    // Files are uploaded to the images of the account, so sign in with the configuration of that
    // service. Accounts created before there was camera upload have none for it.
    : WebDavSyncer(parent, syncProfile, ImagesServiceName)
{
    m_query.setGallery(&m_gallery);
    m_query.setPropertyNames(QStringList()
                             << QDocumentGallery::filePath
                             << QDocumentGallery::mimeType
                             << QDocumentGallery::lastModified);
    connect(&m_query, &QGalleryQueryRequest::finished, this, &Syncer::handleQueryFinished);
    connect(&m_query, static_cast<void (QGalleryQueryRequest::*)(int, const QString &)>(&QGalleryQueryRequest::error),
            this, [this](int error, const QString &errorString) {
        finishWithError(QStringLiteral("Tracker query failed: %1 %2").arg(error).arg(errorString));
    });
}

Syncer::~Syncer()
{
    cleanUp();
}

void Syncer::loadSettings()
{
    QString imagesPath;
    QString uploadPath;
    Accounts::Manager manager;
    if (Accounts::Account *account = manager.account(m_accountId)) {
        const Accounts::ServiceList services = account->services();
        for (const Accounts::Service &service : services) {
            account->selectService(service);
            if (service.name() == ImagesServiceName) {
                imagesPath = pathFromSetting(account->value(QStringLiteral("images_path")).toString());
            } else if (service.name() == ServiceName) {
                uploadPath = pathFromSetting(account->value(QStringLiteral("upload_path")).toString());
                m_uploadVideos = account->value(QStringLiteral("upload_videos"), true).toBool();
                m_uploadByMonth = account->value(QStringLiteral("upload_by_month"), false).toBool();
                m_uploadExisting = account->value(UploadExistingKey, false).toBool();
            }
        }
        account->selectService(Accounts::Service());
    }

    if (imagesPath.isEmpty()) {
        imagesPath = QDir(webDavPath()).filePath(QStringLiteral("Photos"));
    }
    if (uploadPath.isEmpty()) {
        // Below the images folder the files also show up in Gallery.
        m_remoteRootPath = QDir(imagesPath).filePath(DefaultSubDirectory);
    } else if (uploadPath.startsWith(QDir::cleanPath(webDavPath()) + '/')) {
        m_remoteRootPath = uploadPath;
    } else {
        // Just a folder, e.g. InstantUpload or /InstantUpload.
        m_remoteRootPath = QDir::cleanPath(webDavPath() + '/' + uploadPath);
    }
}

// Turns the setting off, so that the next sync only looks for new files again.
void Syncer::existingFilesUploaded()
{
    Accounts::Manager manager;
    if (Accounts::Account *account = manager.account(m_accountId)) {
        account->selectService(manager.service(ServiceName));
        account->setValue(UploadExistingKey, false);
        account->selectService(Accounts::Service());
        account->syncAndBlock();
    }
}

// Buteo checks the connection types set in the profile only for scheduled syncs.
bool Syncer::connectionAllowed() const
{
    const QList<Sync::InternetConnectionType> allowedTypes = m_syncProfile->internetConnectionTypes();
    const int type = QNetworkConfigurationManager().defaultConfiguration().bearerType();
    return allowedTypes.isEmpty() || type == Sync::INTERNET_CONNECTION_UNKNOWN
            || allowedTypes.contains(static_cast<Sync::InternetConnectionType>(type));
}

void Syncer::loadPreviousResults()
{
    m_previousUploads.clear();
    m_failedFiles.clear();
    const Buteo::SyncLog *log = m_syncProfile->log();
    if (!log) {
        return;
    }

    for (const Buteo::SyncResults *syncResults : log->allResults()) {
        for (const Buteo::TargetResults &results : syncResults->targetResults()) {
            for (const QString &path : results.remoteDetails(Buteo::TargetResults::ITEM_ADDED,
                                                             Buteo::TargetResults::ITEM_OPERATION_SUCCEEDED)) {
                m_previousUploads.insert(path, syncResults->syncTime().toUTC());
            }
        }
    }

    // An unsuccessful sync is repeated as a whole, so only the last successful one matters here.
    if (const Buteo::SyncResults *syncResults = log->lastSuccessfulResults()) {
        for (const Buteo::TargetResults &results : syncResults->targetResults()) {
            for (const QString &path : results.remoteDetails(Buteo::TargetResults::ITEM_ADDED,
                                                             Buteo::TargetResults::ITEM_OPERATION_FAILED)) {
                m_failedFiles.insert(path, results.remoteMessage(path));
            }
        }
    }
}

Buteo::SyncResults Syncer::results() const
{
    // The files added with details below are counted by TargetResults.
    Buteo::TargetResults targetResults(QStringLiteral("nextcloud-cameraupload"), Buteo::ItemCounts(),
                                       Buteo::ItemCounts(m_uploadedCount - m_uploadedFiles.count(), 0, 0));
    for (const QString &path : m_uploadedFiles) {
        targetResults.addRemoteDetails(path, Buteo::TargetResults::ITEM_ADDED);
    }
    for (QMap<QString, QString>::const_iterator it = m_failedFiles.constBegin(); it != m_failedFiles.constEnd(); ++it) {
        targetResults.addRemoteDetails(it.key(), Buteo::TargetResults::ITEM_ADDED,
                                       Buteo::TargetResults::ITEM_OPERATION_FAILED, it.value());
    }

    // The next sync looks for files modified since the time of this one, so it has to be the time this
    // one looked for them. It is successful even if there are failed files: with ITEM_FAILURES it would
    // not become the last successful one, and all files after a failed one would be looked at again.
    Buteo::SyncResults results(m_syncTime, Buteo::SyncResults::SYNC_RESULT_SUCCESS, Buteo::SyncResults::NO_ERROR);
    results.addTargetResults(targetResults);
    return results;
}

void Syncer::beginSync()
{
    m_syncTime = QDateTime::currentDateTimeUtc();
    m_uploadedCount = 0;
    m_pending.clear();
    m_createdDirs.clear();
    m_uploadedFiles.clear();
    loadSettings();
    loadPreviousResults();

    const QDateTime lastSync = m_syncProfile->lastSuccessfulSyncTime();
    if (m_uploadExisting) {
        m_since = QDateTime::fromMSecsSinceEpoch(0, Qt::UTC);
    } else if (lastSync.isValid()) {
        m_since = lastSync.toUTC().addSecs(-IndexingDelaySeconds);
    } else {
        // Only files taken from now on are uploaded.
        qCDebug(lcNextcloud) << "Camera upload: first sync, nothing to upload yet";
        finishWithSuccess();
        return;
    }

    queryFiles(QDocumentGallery::Image.name());
}

void Syncer::queryFiles(const QString &type)
{
    m_query.setRootType(type);
    m_query.setFilter(QDocumentGallery::lastModified >= m_since);
    m_query.execute();
}

void Syncer::handleQueryFinished()
{
    if (m_syncAborted) {
        return;
    }

    const QDateTime newestAllowed = m_syncTime.addSecs(-MinimumFileAgeSeconds);
    const QDateTime lastSync = m_syncProfile->lastSuccessfulSyncTime().toUTC();
    while (m_query.next()) {
        LocalFile file;
        file.path = m_query.metaData(QDocumentGallery::filePath).toString();
        file.mimeType = m_query.metaData(QDocumentGallery::mimeType).toString();
        file.modified = m_query.metaData(QDocumentGallery::lastModified).toDateTime().toUTC();
        if (!isCameraFile(file.path) || file.modified > newestAllowed) {
            continue;
        }
        if (file.modified > lastSync) {
            // New, or changed since it failed.
            m_failedFiles.remove(file.path);
        } else if (m_failedFiles.contains(file.path) || file.modified <= m_previousUploads.value(file.path)) {
            continue;
        }
        // Many of them may have been uploaded by a sync that was interrupted.
        file.checkRemote = m_uploadExisting;
        m_pending.append(file);
    }

    if (m_uploadVideos && m_query.rootType() == QDocumentGallery::Image.name()) {
        queryFiles(QDocumentGallery::Video.name());
        return;
    }

    addFailedFiles();
    std::stable_sort(m_pending.begin(), m_pending.end(), [](const LocalFile &a, const LocalFile &b) {
        return a.modified < b.modified;
    });

    qCDebug(lcNextcloud) << "Camera upload:" << m_pending.count() << "files modified since"
                         << m_since.toString(Qt::ISODate);
    processNextFile();
}

void Syncer::addFailedFiles()
{
    const QStringList paths = m_failedFiles.keys();
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists()) {
            m_failedFiles.remove(path);
        } else if ((m_uploadVideos || !isVideo(path))
                   && QDateTime::fromString(m_failedFiles.value(path).section(' ', 0, 0), Qt::ISODate)
                       .secsTo(m_syncTime) >= FailedFileRetrySeconds) {
            LocalFile file;
            file.path = path;
            file.modified = info.lastModified().toUTC();
            file.checkRemote = true;
            m_pending.append(file);
        }
    }
}

void Syncer::processNextFile()
{
    if (m_pending.isEmpty()) {
        qCDebug(lcNextcloud) << "Camera upload: uploaded" << m_uploadedCount << "files,"
                             << m_failedFiles.count() << "files refused by the server";
        if (m_uploadExisting) {
            existingFilesUploaded();
        }
        finishWithSuccess();
        return;
    }

    // Checked for each file, as the connection may change during the sync.
    if (!connectionAllowed()) {
        finishWithError(QStringLiteral("Camera upload is not allowed over this connection"));
        return;
    }

    m_current = m_pending.takeFirst();
    const QFileInfo info(m_current.path);
    m_current.size = info.size();
    m_currentFile.close();
    m_currentFile.setFileName(m_current.path);
    if (m_current.size == 0 || !m_currentFile.open(QIODevice::ReadOnly)) {
        qCDebug(lcNextcloud) << "Camera upload: file is empty or gone, skipping" << m_current.path;
        processNextFile();
        return;
    }

    m_currentRemoteDir = m_remoteRootPath;
    if (m_uploadByMonth) {
        m_currentRemoteDir += m_current.modified.toLocalTime().toString(QStringLiteral("/yyyy/MM"));
    }
    if (m_createdDirs.contains(m_currentRemoteDir)) {
        processCurrentFile();
    } else {
        createRemoteDirectory(m_currentRemoteDir);
    }
}

void Syncer::remoteDirectoryCreated(const QString &remoteDirPath, bool success, int httpCode)
{
    if (!success) {
        finishWithHttpError(QStringLiteral("Cannot create camera upload directory"), httpCode);
        return;
    }
    m_createdDirs.insert(remoteDirPath);
    processCurrentFile();
}

void Syncer::processCurrentFile()
{
    if (m_current.checkRemote || m_current.size > UncheckedUploadMaximumSize) {
        checkRemoteFile();
    } else {
        uploadCurrentFile();
    }
}

QString Syncer::currentRemoteFilePath() const
{
    const QFileInfo info(m_current.path);
    QString fileName = info.fileName();
    if (m_current.suffix > 1) {
        fileName = QStringLiteral("%1_%2.%3").arg(info.completeBaseName()).arg(m_current.suffix).arg(info.suffix());
    }
    return m_currentRemoteDir + '/' + fileName;
}

// Uploads the file if there is no remote file with its name, else continues with the next name or,
// if the remote file is the same, the next file.
void Syncer::checkRemoteFile()
{
    QNetworkReply *reply = m_requestGenerator->fileInfo(currentRemoteFilePath());
    trackReply(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (m_syncAborted) {
            return;
        }
        const int httpCode = httpStatusCode(reply);
        if (httpCode == HTTP_NOT_FOUND) {
            uploadCurrentFile();
        } else if (reply->error() != QNetworkReply::NoError) {
            currentFileFailed(QStringLiteral("Remote file check failed"), httpCode);
        } else if (isCurrentFile(reply->readAll())) {
            qCDebug(lcNextcloud) << "Camera upload: already on the server:" << currentRemoteFilePath();
            currentFileFinished();
        } else {
            ++m_current.suffix;
            checkRemoteFile();
        }
    });
}

bool Syncer::isCurrentFile(const QByteArray &fileInfoReply)
{
    const QList<NetworkReplyParser::Resource> resources = XmlReplyParser::parsePropFindResponse(fileInfoReply);
    if (resources.isEmpty() || resources.first().isCollection || resources.first().size != m_current.size) {
        return false;
    }

    const NetworkReplyParser::Resource &remote = resources.first();
    if (remote.checksums.contains(QStringLiteral("SHA1:"))) {
        return remote.checksums.split(' ').contains(QString::fromLatin1(currentChecksum()), Qt::CaseInsensitive);
    }
    // Uploaded by a client that does not send checksums, but maybe the modification time.
    return remote.lastModified.toMSecsSinceEpoch() / 1000 == m_current.modified.toMSecsSinceEpoch() / 1000;
}

QByteArray Syncer::currentChecksum()
{
    if (m_current.checksum.isEmpty()) {
        QCryptographicHash hash(QCryptographicHash::Sha1);
        m_currentFile.seek(0);
        if (hash.addData(&m_currentFile)) {
            m_current.checksum = "SHA1:" + hash.result().toHex();
        }
        m_currentFile.seek(0);
    }
    return m_current.checksum;
}

void Syncer::uploadCurrentFile()
{
    const QString remoteFilePath = currentRemoteFilePath();
    const QByteArray checksum = currentChecksum();
    m_currentFile.seek(0);
    qCDebug(lcNextcloud) << "Camera upload: uploading" << m_current.path << "to" << remoteFilePath;
    QNetworkReply *reply = m_requestGenerator->uploadFile(m_current.mimeType, &m_currentFile, m_current.size,
                                                          remoteFilePath, m_current.modified, checksum);
    trackReply(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (m_syncAborted) {
            return;
        }
        const int httpCode = httpStatusCode(reply);
        if (reply->error() == QNetworkReply::NoError) {
            ++m_uploadedCount;
            currentFileFinished();
        } else if (httpCode == HTTP_PRECONDITION_FAILED) {
            checkRemoteFile();
        } else {
            currentFileFailed(QStringLiteral("Upload of %1 failed").arg(m_current.path), httpCode);
        }
    });
}

void Syncer::currentFileFinished()
{
    m_failedFiles.remove(m_current.path);
    if (m_current.modified >= m_syncTime.addSecs(-IndexingDelaySeconds)) {
        m_uploadedFiles.append(m_current.path);
    }
    processNextFile();
}

void Syncer::currentFileFailed(const QString &errorMessage, int httpCode)
{
    if (!connectionAllowed()) {
        // The connection has changed, so it is not the fault of this file.
        finishWithError(errorMessage);
        return;
    }
    if (httpCode == HTTP_UNAUTHORIZED_ACCESS
            || httpCode == HTTP_LOCKED
            || httpCode == HTTP_TOO_MANY_REQUESTS
            || httpCode == HTTP_SERVICE_UNAVAILABLE
            || httpCode == HTTP_INSUFFICIENT_STORAGE) {
        // Not specific to this file, or just temporary, like the lock that remains for a while after an
        // interrupted upload. It is tried again at the next sync, as are the remaining ones.
        finishWithHttpError(errorMessage, httpCode);
        return;
    }

    const auto skipFile = [this, errorMessage, httpCode] {
        qCWarning(lcNextcloud) << "Camera upload:" << errorMessage << "http status:" << httpCode
                               << "- continuing with the next file";
        m_failedFiles.insert(m_current.path, QStringLiteral("%1 http status=%2")
                             .arg(m_syncTime.toString(Qt::ISODate)).arg(httpCode));
        processNextFile();
    };
    if (httpCode > 0 && httpCode < HTTP_INTERNAL_SERVER_ERROR) {
        skipFile();
        return;
    }

    // Either the server cannot be reached or does not work, or it cannot handle this file. Some web
    // servers just close the connection if a file is too large. See if it answers other requests.
    QNetworkReply *reply = m_requestGenerator->fileInfo(m_remoteRootPath);
    trackReply(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, skipFile, errorMessage, httpCode] {
        if (m_syncAborted) {
            return;
        }
        if (reply->error() == QNetworkReply::NoError) {
            skipFile();
        } else {
            finishWithHttpError(errorMessage, httpCode);
        }
    });
}

void Syncer::trackReply(QNetworkReply *reply)
{
    m_currentReply = reply;
    connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void Syncer::abortSync()
{
    WebDavSyncer::abortSync();
    m_query.cancel();
    if (m_currentReply) {
        m_currentReply->abort();
    }
}

void Syncer::cleanUp()
{
    if (m_currentReply) {
        m_currentReply->disconnect(this);
        m_currentReply->abort();
    }
    m_currentFile.close();
    m_pending.clear();
}

void Syncer::purgeAccount(int)
{
    // Uploaded files stay on the server.
}
