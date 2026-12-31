QT += concurrent core dbus gui network qml quick quickcontrols2

CONFIG += c++17 lrelease embed_translations
TARGET = tryx-panorama-manager
TEMPLATE = app
contains(CONFIG, flatpak): DEFINES += TRYX_FLATPAK

!versionAtLeast(QT_VERSION, 6.4.0) {
    error("tryx-panorama-manager requires Qt 6.4 or newer")
}

VERSION = $$cat($$PWD/VERSION, lines)
isEmpty(VERSION): error("VERSION is empty or missing")
DEFINES += TRYX_APP_VERSION=\\\"$$VERSION\\\"

INCLUDEPATH += $$PWD/src $$PWD/src/quick
INCLUDEPATH += $$PWD/include

TRANSLATIONS += translations/tryx-panorama_ru.ts translations/tryx-panorama_zh_CN.ts
LRELEASE_DIR = build/quick/i18n

DESTDIR = $$PWD/build/quick
OBJECTS_DIR = $$PWD/build/quick/obj
MOC_DIR = $$PWD/build/quick/moc
RCC_DIR = $$PWD/build/quick/rcc
DEFINES += TRYX_BUILD_QUICK_DIRECTORY=\\\"$$clean_path($$DESTDIR)\\\"

HEADERS += \
    src/applicationpaths.h \
    src/gpuinventory.h \
    src/nvidiaprocesssupervisor.h \
    src/nvidiasmiparser.h \
    src/nvidiasmiprovider.h \
    src/systemmonitor.h \
    src/printerproductprofile.h \
    src/runtimecontract.h \
    src/supportsnapshot.h \
    src/quick/supportbundle.h \
    src/quick/supportbundlecontroller.h \
    src/mediatransform.h \
    src/turrismediaformat.h \
    src/quick/appsettingscontroller.h \
    src/quick/cachemanagementcontroller.h \
    src/quick/guiautostart.h \
    src/quick/devicemediaworkflowcontroller.h \
    src/quick/firmwarecontroller.h \
    src/quick/linuxtraycontroller.h \
    src/quick/mediacatalogmodel.h \
    src/quick/mediaeditorcontroller.h \
    src/quick/mediapreviewcontroller.h \
    src/quick/operationlistmodel.h \
    src/quick/portalfilechooser.h \
    src/quick/portaldropresolver.h \
    src/quick/releaseinfo.h \
    src/quick/releaseupdatecontroller.h \
    src/quick/runtimebootstrap.h \
    src/quick/runtimeclient.h \
    src/quick/savedlayoutlistmodel.h \
    src/quick/startupvisibilitycontroller.h \
    src/quick/systemmetricsmodel.h \
    src/quick/windowchromecontroller.h

SOURCES += \
    src/gpuinventory.cpp \
    src/nvidiaprocesssupervisor.cpp \
    src/nvidiasmiparser.cpp \
    src/nvidiasmiprovider.cpp \
    src/systemmonitor.cpp \
    src/runtimebadgetext.cpp \
    src/printerproductprofile.cpp \
    src/runtimecontract.cpp \
    src/supportsnapshot.cpp \
    src/quick/supportbundle.cpp \
    src/quick/supportbundlecontroller.cpp \
    src/mediatransform.cpp \
    src/turrismediaformat.cpp \
    src/core/config.cpp \
    src/quick/appsettingscontroller.cpp \
    src/quick/cachemanagementcontroller.cpp \
    src/quick/guiautostart.cpp \
    src/quick/devicemediaworkflowcontroller.cpp \
    src/quick/firmwarecontroller.cpp \
    src/quick/linuxtraycontroller.cpp \
    src/quick/main.cpp \
    src/quick/mediacatalogmodel.cpp \
    src/quick/mediaeditorcontroller.cpp \
    src/quick/mediapreviewcontroller.cpp \
    src/quick/operationlistmodel.cpp \
    src/quick/portalfilechooser.cpp \
    src/quick/portaldropresolver.cpp \
    src/quick/releaseinfo.cpp \
    src/quick/releaseupdatecontroller.cpp \
    src/quick/runtimebootstrap.cpp \
    src/quick/runtimeclient.cpp \
    src/quick/savedlayoutlistmodel.cpp \
    src/quick/startupvisibilitycontroller.cpp \
    src/quick/systemmetricsmodel.cpp \
    src/quick/windowchromecontroller.cpp

RESOURCES += resources/quick.qrc

QML_FILES = \
    qml/Main.qml \
    qml/components/BadgeTextEditor.qml \
    qml/components/DialogActions.qml \
    qml/components/DirtyDraftGuard.qml \
    qml/components/MediaEditor.qml \
    qml/components/MediaExportPicker.qml \
    qml/components/MediaFilePicker.qml \
    qml/components/FirmwareFilePicker.qml \
    qml/components/FirmwarePanel.qml \
    qml/components/MetricCard.qml \
    qml/components/MetricSelector.qml \
    qml/components/NavButton.qml \
    qml/components/OperationBanner.qml \
    qml/components/PortalChooserError.qml \
    qml/components/OverlayStyleEditor.qml \
    qml/components/PrimaryButton.qml \
    qml/components/SavedLayoutsPanel.qml \
    qml/components/SupportBundleExportPicker.qml \
    qml/components/WindowResizeHandle.qml \
    qml/pages/HomePage.qml \
    qml/pages/PanoramaPage.qml \
    qml/pages/SettingsPage.qml

QML_TEST_FILES = \
    tests/quick/qml/tst_dirtydraftguard.qml \
    tests/quick/qml/tst_firmwarefilepickerlayout.qml \
    tests/quick/qml/tst_homepagelayout.qml \
    tests/quick/qml/tst_mainlifecycleguard.qml \
    tests/quick/qml/tst_mediaeditorlayout.qml \
    tests/quick/qml/tst_mediaexportpickerlayout.qml \
    tests/quick/qml/tst_mediafilepickerlayout.qml \
    tests/quick/qml/tst_metricselector.qml \
    tests/quick/qml/tst_panoramalayout.qml \
    tests/quick/qml/tst_savedlayoutspanel.qml \
    tests/quick/qml/tst_settingslayout.qml \
    tests/quick/qml/tst_supportbundleexportpickerlayout.qml

QML_ALL_FILES = $$QML_FILES $$QML_TEST_FILES
QML_LINT_FILES =
for(qml_file, QML_ALL_FILES) {
    QML_LINT_FILES += $$shell_path($$absolute_path($$qml_file, $$PWD))
}

DISTFILES += \
    $$QML_FILES \
    resources/tryx-panorama.png \
    resources/devices/README.md \
    tests/quick/quick_tests.pro \
    tests/quick/runtimebootstrap_tests.pro \
    tests/quick/runtimebootstrap_tests.cpp \
    tests/quick/runtimeclient_handshake_tests.pro \
    tests/quick/runtimeclient_handshake_tests.cpp \
    tests/quick/linuxtraycontroller_tests.pro \
    tests/quick/linuxtraycontroller_tests.cpp \
    tests/quick/releaseupdatecontroller_tests.pro \
    tests/quick/releaseupdatecontroller_tests.cpp \
    tests/quick/tst_quickmodels.cpp \
    tests/quick/fixtures/supportbundle-picker/reports/.gitkeep \
    $$QML_TEST_FILES

QMLLINT = $$[QT_HOST_BINS]/qmllint
QMLTESTRUNNER = $$[QT_HOST_BINS]/qmltestrunner
QMLIMPORTSCANNER = $$[QT_HOST_LIBEXECS]/qmlimportscanner
QMLLINT_FLAGS =
versionAtLeast(QT_VERSION, 6.8.0) {
    QMLLINT_FLAGS += -W 0
} else {
    QMLLINT_FLAGS += --deferred-property-id info
}
exists($$QMLLINT) {
    qml_lint.target = qml-lint
    qml_lint.commands = \
        $$QMLLINT $$QMLLINT_FLAGS $$QML_LINT_FILES
    QMAKE_EXTRA_TARGETS += qml_lint
}

quick_tests.target = quick-check
quick_tests.depends = \
    $$relative_path($$DESTDIR/$$TARGET, $$OUT_PWD)
quick_tests.commands = \
    $$QMLLINT $$QMLLINT_FLAGS $$QML_LINT_FILES && \
    QT_QPA_PLATFORM=offscreen \
        QT_QUICK_CONTROLS_STYLE=Material $$QMLTESTRUNNER \
        -input $$shell_path($$PWD/tests/quick/qml) \
        -import $$shell_path($$PWD/qml) -o -,txt && \
    cd $$shell_path($$PWD/tests/quick) && \
        $$QMAKE_QMAKE quick_tests.pro && $(MAKE) && \
        TRYX_QMLIMPORTSCANNER=$$shell_path($$QMLIMPORTSCANNER) \
        TRYX_QML_ROOT=$$shell_path($$PWD/qml) \
        TRYX_QML_IMPORT_PATH=$$shell_path($$[QT_INSTALL_QML]) \
            $$shell_path($$PWD/build/quick-tests/tryx-quick-tests) && \
        $$QMAKE_QMAKE releaseupdatecontroller_tests.pro && $(MAKE) && \
        TRYX_RELEASE_UPDATE_TEST_ISOLATED=1 dbus-run-session -- \
            $$shell_path($$PWD/build/releaseupdate-tests/releaseupdatecontroller-tests) \
                -txt && \
        $$QMAKE_QMAKE runtimebootstrap_tests.pro && $(MAKE) && \
        TRYX_RUNTIMEBOOTSTRAP_TEST_ISOLATED=1 dbus-run-session -- \
            $$shell_path($$PWD/build/runtimebootstrap-tests/quick/tryx-runtimebootstrap-tests) \
                -txt && \
        $$QMAKE_QMAKE runtimeclient_handshake_tests.pro && $(MAKE) && \
        dbus-run-session -- \
            $$shell_path($$PWD/build/runtimeclient-handshake-tests/runtimeclient-handshake-tests) \
                -txt && \
        $$QMAKE_QMAKE linuxtraycontroller_tests.pro && $(MAKE) && \
        dbus-run-session -- \
            $$shell_path($$PWD/build/linuxtray-tests/linuxtraycontroller-tests) \
                -txt && \
    env -u DBUS_SESSION_BUS_ADDRESS QT_QPA_PLATFORM=offscreen \
        $$shell_path($$PWD/build/quick/tryx-panorama-manager) \
        --smoke-test
QMAKE_EXTRA_TARGETS += quick_tests

unix {
    target.path = /usr/bin
    contains(CONFIG, flatpak): target.path = /app/bin
    INSTALLS += target
}
