# SPDX-FileCopyrightText: 2019 - 2023 Jolla Ltd.
# SPDX-FileCopyrightText: 2025 Jolla Mobile Ltd
# SPDX-FileCopyrightText: 2026 huggymann
#
# SPDX-License-Identifier: BSD-3-Clause

TARGET = nextcloud-cameraupload-client

include($$PWD/../buteo-common/buteo-common.pri)

QT -= gui
QT += network
CONFIG += link_pkgconfig
PKGCONFIG += accounts-qt5 buteosyncfw5 Qt5DocGallery

INCLUDEPATH += $$PWD

SOURCES += \
    $$PWD/nextcloudcamerauploadclient.cpp \
    $$PWD/syncer.cpp

HEADERS += \
    $$PWD/nextcloudcamerauploadclient.h \
    $$PWD/syncer_p.h

OTHER_FILES += \
    $$PWD/nextcloud-cameraupload.xml \
    $$PWD/nextcloud.CameraUpload.xml

TEMPLATE = lib
CONFIG += plugin
target.path = $$[QT_INSTALL_LIBS]/buteo-plugins-qt5/oopp

sync.path = /etc/buteo/profiles/sync
sync.files = nextcloud.CameraUpload.xml

client.path = /etc/buteo/profiles/client
client.files = nextcloud-cameraupload.xml

INSTALLS += target sync client
