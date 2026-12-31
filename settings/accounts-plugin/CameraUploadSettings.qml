// SPDX-FileCopyrightText: 2026 huggymann
//
// SPDX-License-Identifier: BSD-3-Clause

import QtQuick 2.6
import QtDocGallery 5.0
import Sailfish.Silica 1.0
import Sailfish.Accounts 1.0

// The options of the camera upload service, for the settings page of an account.
//
// OnlineSyncAccountSettingsAgent has no place for the options of a single service. attachTo() adds them
// below the other settings on its page. The upload folder is added to its advanced settings dialog,
// where the folders of the other services are.
Column {
    id: root

    readonly property string _serviceName: "nextcloud-cameraupload"
    // Values of Sync::InternetConnectionType in Buteo
    readonly property string _wlanConnectionTypes: "1,2"
    readonly property string _allConnectionTypes: "1,2,3,4,5,6,7,8,9,10,11,12"

    property Item _display // StandardAccountSettingsDisplay
    property Account _account: _display ? _display.account : null
    property Item _advancedSettingsDialog

    function attachTo(item) {
        if (item.aboutToSaveAccount !== undefined && item.account !== undefined) {
            _display = item
        } else if (_display && item.itemAt !== undefined && item.itemAdded !== undefined) {
            // The switches of the services
            root.parent = item.parent
            if (_account.status === Account.Initialized) {
                _load()
            }
            return true
        }
        var children = item.children
        for (var i = 0; children && i < children.length; ++i) {
            if (attachTo(children[i])) {
                return true
            }
        }
        return false
    }

    function _load() {
        var values = _account.configurationValues(_serviceName)
        videosSwitch.checked = values["upload_videos"] !== false
        wlanSwitch.checked = values["upload_wlan_only"] !== false
        monthSwitch.checked = values["upload_by_month"] === true
        existingSwitch.checked = values["upload_existing"] === true
    }

    function _save(key, value) {
        _account.setConfigurationValue(_serviceName, key, value)
    }

    function _addPathField(item) {
        if (item.backupsPath !== undefined) {
            // OnlineSyncAccountAdvancedSettings
            return pathFieldComponent.createObject(item)
        }
        var children = item.children
        for (var i = 0; children && i < children.length; ++i) {
            var field = _addPathField(children[i])
            if (field) {
                return field
            }
        }
        return null
    }

    width: parent ? parent.width : 0

    Connections {
        target: pageStack
        onCurrentPageChanged: {
            var page = pageStack.currentPage
            if (page && page.settingsChanged !== undefined && root._account && page.account === root._account
                    && page !== root._advancedSettingsDialog) {
                root._advancedSettingsDialog = page
                root._addPathField(page)
            }
        }
    }

    Connections {
        target: root._display
        onAccountInitialized: root._load()
        onAboutToSaveAccount: {
            var profileIds = syncManager.profileIds(root._account.identifier, root._serviceName)
            if (profileIds.length > 0) {
                syncManager.updateProfile(profileIds[0], {
                    "internet_connection_types": wlanSwitch.checked ? root._wlanConnectionTypes
                                                                    : root._allConnectionTypes
                }, null)
            }
        }
    }

    AccountSyncManager {
        id: syncManager
    }

    SectionHeader {
        //: Section header for the options of the service that uploads photos and videos taken with the camera
        //% "Camera upload"
        text: qsTrId("settings_accounts_nextcloud-he-camera_upload")
    }

    TextSwitch {
        id: videosSwitch

        //% "Upload videos"
        text: qsTrId("settings_accounts_nextcloud-la-upload_videos")
        onClicked: root._save("upload_videos", checked)
    }

    TextSwitch {
        id: wlanSwitch

        //% "Upload over WLAN only"
        text: qsTrId("settings_accounts_nextcloud-la-upload_wlan_only")
        //% "Do not use mobile data for uploading photos and videos"
        description: qsTrId("settings_accounts_nextcloud-la-upload_wlan_only_description")
        onClicked: root._save("upload_wlan_only", checked)
    }

    TextSwitch {
        id: existingSwitch

        //% "Upload existing photos and videos"
        text: qsTrId("settings_accounts_nextcloud-la-upload_existing")
        description: checked && existingFiles.ready
                ? //: %1 is the number of files, %2 their total size, e.g. "1.2 GB"
                  //% "%1 files, %2. Turned off again when all of them are uploaded."
                  qsTrId("settings_accounts_nextcloud-la-upload_existing_size")
                    .arg(existingFiles.count).arg(Format.formatFileSize(existingFiles.size))
                : //% "By default only new ones are uploaded"
                  qsTrId("settings_accounts_nextcloud-la-upload_existing_description")
        onClicked: root._save("upload_existing", checked)
    }

    TextSwitch {
        id: monthSwitch

        //% "Sort into folders by year and month"
        text: qsTrId("settings_accounts_nextcloud-la-upload_by_month")
        //% "For example 2026/12 for December 2026"
        description: qsTrId("settings_accounts_nextcloud-la-upload_by_month_description")
        onClicked: root._save("upload_by_month", checked)
    }

    Component {
        id: pathFieldComponent

        TextField {
            id: pathField

            property string _originalText

            inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
            //: The folder on the server that photos and videos taken with the camera are uploaded to
            //% "Camera upload path"
            label: qsTrId("settings_accounts_nextcloud-la-camera_upload_path")
            //% "If empty, SailfishOS/Camera in the images path is used"
            description: qsTrId("settings_accounts_nextcloud-la-camera_upload_path_description")

            // The dialog saves the account as soon as it is accepted, so the text has to be set before.
            onTextChanged: {
                if (activeFocus) {
                    root._save("upload_path", text)
                }
            }

            EnterKey.iconSource: "image://theme/icon-m-enter-close"
            EnterKey.onClicked: focus = false

            Component.onCompleted: {
                _originalText = root._account.configurationValues(root._serviceName)["upload_path"] || ""
                text = _originalText
            }

            Connections {
                target: root._advancedSettingsDialog
                onRejected: {
                    if (pathField.text !== pathField._originalText) {
                        root._save("upload_path", pathField._originalText)
                    }
                }
            }
        }
    }

    QtObject {
        id: existingFiles

        readonly property bool ready: images.status === DocumentGalleryModel.Finished
                                      && videos.status === DocumentGalleryModel.Finished
        readonly property int count: images.count + (videosSwitch.checked ? videos.count : 0)
        readonly property real size: ready ? _size(images) + (videosSwitch.checked ? _size(videos) : 0) : 0

        function _size(model) {
            var size = 0
            for (var i = 0; i < model.count; ++i) {
                size += model.get(i).fileSize
            }
            return size
        }
    }

    DocumentGalleryModel {
        id: images

        rootType: DocumentGallery.Image
        properties: ["fileSize"]
        filter: GalleryContainsFilter {
            property: "filePath"
            value: "/Pictures/Camera/"
        }
    }

    DocumentGalleryModel {
        id: videos

        rootType: DocumentGallery.Video
        properties: ["fileSize"]
        filter: GalleryContainsFilter {
            property: "filePath"
            value: "/Videos/Camera/"
        }
    }
}
