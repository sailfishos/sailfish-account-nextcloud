/*
 * SPDX-FileCopyrightText: 2026 huggymann
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef NEXTCLOUD_CAMERAUPLOAD_SYNCER_P_H
#define NEXTCLOUD_CAMERAUPLOAD_SYNCER_P_H

#include "webdavsyncer_p.h"

#include <QDateTime>
#include <QDocumentGallery>
#include <QFile>
#include <QGalleryQueryRequest>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QStringList>

// buteo
#include <SyncResults.h>

class QNetworkReply;

QT_USE_DOCGALLERY_NAMESPACE

// Uploads photos and videos taken with the camera to the account's Nextcloud.
//
// Each sync:
//  1. asks Tracker for the files in the camera folders that were modified since the last successful
//     sync; if there are none, the sync ends without any network traffic,
//  2. uploads them one at a time, oldest first, each streamed from disk.
// Existing remote files are never overwritten. If there is one with the same name and content the
// file is skipped, and if the content is different it is uploaded with a "_n" suffix.
//
// A file the server refuses is skipped and tried again once a day, so that it does not hold up the
// others. The results of the sync, which Buteo keeps in its log, tell the next one which files these
// are, and which of the latest files are uploaded already.
class Syncer : public WebDavSyncer
{
    Q_OBJECT

public:
    Syncer(QObject *parent, Buteo::SyncProfile *profile);
    ~Syncer();

    void abortSync() override;
    void purgeAccount(int accountId) override;

    Buteo::SyncResults results() const;

private:
    struct LocalFile
    {
        QString path;
        QString mimeType;
        qint64 size = 0;
        QDateTime modified;
        QByteArray checksum;
        int suffix = 1;
        bool checkRemote = false; // look for an existing remote file before uploading
    };

    void beginSync() override;
    void cleanUp() override;

    void loadSettings();
    void existingFilesUploaded();
    bool connectionAllowed() const;
    void loadPreviousResults();
    void queryFiles(const QString &type);
    void handleQueryFinished();
    void addFailedFiles();

    void processNextFile();
    void processCurrentFile();
    void remoteDirectoryCreated(const QString &remoteDirPath, bool success, int httpCode) override;
    void checkRemoteFile();
    void uploadCurrentFile();
    void currentFileFinished();
    void currentFileFailed(const QString &errorMessage, int httpCode);

    void trackReply(QNetworkReply *reply);
    QString currentRemoteFilePath() const;
    bool isCurrentFile(const QByteArray &fileInfoReply);
    QByteArray currentChecksum();

    QDocumentGallery m_gallery;
    QGalleryQueryRequest m_query;
    QDateTime m_syncTime;
    QDateTime m_since;

    // Account settings
    QString m_remoteRootPath;
    bool m_uploadVideos = true;
    bool m_uploadExisting = false; // all files, not just those since the last sync
    bool m_uploadByMonth = false;

    QSet<QString> m_createdDirs;
    QHash<QString, QDateTime> m_previousUploads; // local path -> time of the sync
    QMap<QString, QString> m_failedFiles; // local path -> time of the last attempt and error message
    QStringList m_uploadedFiles; // only those the next sync may find again

    QList<LocalFile> m_pending;
    LocalFile m_current;
    QString m_currentRemoteDir;
    QFile m_currentFile;
    QPointer<QNetworkReply> m_currentReply;
    int m_uploadedCount = 0;
};

#endif // NEXTCLOUD_CAMERAUPLOAD_SYNCER_P_H
