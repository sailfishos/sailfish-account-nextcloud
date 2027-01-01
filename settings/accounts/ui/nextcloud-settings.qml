// SPDX-FileCopyrightText: 2019 Open Mobile Platform LLC
// SPDX-FileCopyrightText: 2019 - 2023 Jolla Ltd.
// SPDX-FileCopyrightText: 2024 - 2025 Jolla Mobile Ltd
//
// SPDX-License-Identifier: BSD-3-Clause

import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Accounts 1.0
import com.jolla.settings.accounts 1.0
import com.jolla.settings.accounts.nextcloud 1.0

OnlineSyncAccountSettingsAgent {
    id: root

    Component.onCompleted: cameraUploadSettings.attachTo(initialPage)

    services: [
        accountManager.service("nextcloud-backup"),
        accountManager.service("nextcloud-cameraupload"),
        accountManager.service("nextcloud-carddav"),
        accountManager.service("nextcloud-caldav"),
        accountManager.service("nextcloud-images"),
        accountManager.service("nextcloud-posts"),
        accountManager.service("nextcloud-sharing")
    ]

    sharedScheduleServices: [
        accountManager.service("nextcloud-cameraupload"),
        accountManager.service("nextcloud-carddav"),
        accountManager.service("nextcloud-caldav"),
        accountManager.service("nextcloud-images"),
        accountManager.service("nextcloud-posts"),
    ]

    CameraUploadSettings {
        id: cameraUploadSettings
    }
}
