/*
 * SPDX-FileCopyrightText: 2019 Open Mobile Platform LLC
 * SPDX-FileCopyrightText: 2019 - 2023 Jolla Ltd.
 * SPDX-FileCopyrightText: 2024 - 2025 Jolla Mobile Ltd
 * SPDX-FileCopyrightText: 2026 huggymann
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef NEXTCLOUD_CAMERAUPLOAD_CLIENT_H
#define NEXTCLOUD_CAMERAUPLOAD_CLIENT_H

// Buteo
#include <ClientPlugin.h>
#include <SyncPluginLoader.h>
#include <SyncProfile.h>
#include <SyncResults.h>
#include <SyncCommonDefs.h>

#include <QtCore/QString>
#include <QtCore/QObject>

class Syncer;
class Q_DECL_EXPORT NextcloudCameraUploadClient : public Buteo::ClientPlugin
{
    Q_OBJECT

public:
    NextcloudCameraUploadClient(
            const QString &pluginName,
            const Buteo::SyncProfile &profile,
            Buteo::PluginCbInterface *cbInterface);
    ~NextcloudCameraUploadClient();

    bool init();
    bool uninit();
    bool startSync();
    void abortSync(Buteo::SyncResults::MinorCode minorErrorCode);
    Buteo::SyncResults getSyncResults() const;
    bool cleanUp();

public Q_SLOTS:
    void connectivityStateChanged(Sync::ConnectivityType aType, bool aState);

private Q_SLOTS:
    void syncSucceeded();
    void syncFailed();

private:
    void syncFinished(Buteo::SyncResults::MinorCode minorErrorCode, const QString &message);

    Syncer* m_syncer;
    Buteo::SyncResults m_results;
    int m_accountId;
};

class NextcloudCameraUploadClientLoader : public Buteo::SyncPluginLoader
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.sailfishos.plugins.sync.NextcloudCameraUploadClientLoader")
    Q_INTERFACES(Buteo::SyncPluginLoader)

public:
    Buteo::ClientPlugin* createClientPlugin(const QString& pluginName,
                                            const Buteo::SyncProfile& profile,
                                            Buteo::PluginCbInterface* cbInterface) override;
};

#endif // NEXTCLOUD_CAMERAUPLOAD_CLIENT_H
