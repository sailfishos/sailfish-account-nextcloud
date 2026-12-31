# SPDX-FileCopyrightText: 2026 huggymann
#
# SPDX-License-Identifier: BSD-3-Clause

TEMPLATE = lib
TARGET = nextcloudaccountsettingsplugin
TARGET = $$qtLibraryTarget($$TARGET)

TARGETPATH = $$[QT_INSTALL_QML]/com/jolla/settings/accounts/nextcloud

QT += qml
CONFIG += plugin

TS_FILE = $$OUT_PWD/settings-accounts-nextcloud.ts
EE_QM = $$OUT_PWD/settings-accounts-nextcloud_eng_en.qm

ts.commands += lupdate $$PWD/CameraUploadSettings.qml -ts $$TS_FILE
ts.CONFIG += no_check_exist no_link
ts.output = $$TS_FILE
ts.input = .

ts_install.files = $$TS_FILE
ts_install.path = /usr/share/translations/source
ts_install.CONFIG += no_check_exist

engineering_english.commands += lrelease -idbased $$TS_FILE -qm $$EE_QM
engineering_english.CONFIG += no_check_exist no_link
engineering_english.depends = ts
engineering_english.input = $$TS_FILE
engineering_english.output = $$EE_QM

qm_install.path = /usr/share/translations
qm_install.files = $$EE_QM
qm_install.CONFIG += no_check_exist

QMAKE_EXTRA_TARGETS += ts engineering_english

PRE_TARGETDEPS += ts engineering_english

import.files = \
    CameraUploadSettings.qml \
    qmldir

import.path = $$TARGETPATH
target.path = $$TARGETPATH

SOURCES += plugin.cpp

OTHER_FILES += $$import.files

INSTALLS += target import ts_install qm_install
