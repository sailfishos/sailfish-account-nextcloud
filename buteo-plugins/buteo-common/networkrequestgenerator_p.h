/*
 * SPDX-FileCopyrightText: 2019 Open Mobile Platform LLC.
 * SPDX-FileCopyrightText: 2021 - 2023 Jolla Ltd.
 * SPDX-FileCopyrightText: 2024 - 2025 Jolla Mobile Ltd
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef NEXTCLOUD_NETWORKREQUESTGENERATOR_P_H
#define NEXTCLOUD_NETWORKREQUESTGENERATOR_P_H

#include <QNetworkRequest>
#include <QNetworkReply>
#include <QNetworkAccessManager>
#include <QUrlQuery>
#include <QDateTime>

class QIODevice;

class NetworkRequestGenerator
{
public:
    NetworkRequestGenerator(QNetworkAccessManager *networkAccessManager, const QString &serverUrl,
                            const QString &username, const QString &password);
    NetworkRequestGenerator(QNetworkAccessManager *networkAccessManager, const QString &serverUrl,
                            const QString &accessToken);

    QNetworkReply *userInfo(const QByteArray &acceptContentType);
    QNetworkReply *capabilities(const QByteArray &acceptContentType);

    QNetworkReply *notificationList(const QByteArray &acceptContentType);
    QNetworkReply *deleteNotification(const QString &notificationId);
    QNetworkReply *deleteAllNotifications();

    QNetworkReply *dirListing(const QString &remoteDirPath);
    QNetworkReply *fileInfo(const QString &remoteFilePath);
    QNetworkReply *dirCreation(const QString &remoteDirPath);
    QNetworkReply *upload(const QString &dataContentType, const QByteArray &data, const QString &remoteDirPath);
    // Uploads a new file; fails with HTTP error 412 if the remote file exists already.
    QNetworkReply *uploadFile(const QString &dataContentType, QIODevice *device, qint64 size,
                              const QString &remoteFilePath, const QDateTime &lastModified = QDateTime(),
                              const QByteArray &checksum = QByteArray());
    QNetworkReply *download(const QString &remoteFilePath);

    static bool debugEnabled;

    static const QByteArray XmlContentType;
    static const QByteArray JsonContentType;

private:
    QNetworkRequest networkRequest(const QString &path,
                                   const QString &contentType = QString(),
                                   const QByteArray &requestData = QByteArray()) const;
    QUrl networkRequestUrl(const QString &path);
    QNetworkReply *sendRequest(const QNetworkRequest &request, const QByteArray &requestType,
                               const QByteArray &requestData = QByteArray()) const;

    QString m_username;
    QString m_password;
    QString m_accessToken;
    QUrl m_serverUrl;
    QNetworkAccessManager *m_networkAccessManager = nullptr;
};

#endif // NEXTCLOUD_NETWORKREQUESTGENERATOR_P_H
