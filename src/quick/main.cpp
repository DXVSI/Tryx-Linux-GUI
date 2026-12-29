#include "appsettingscontroller.h"
#include "cachemanagementcontroller.h"
#include "devicemediaworkflowcontroller.h"
#include "firmwarecontroller.h"
#include "linuxtraycontroller.h"
#include "mediaeditorcontroller.h"
#include "mediapreviewcontroller.h"
#include "releaseupdatecontroller.h"
#include "runtimebootstrap.h"
#include "runtimeclient.h"
#include "startupvisibilitycontroller.h"
#include "supportbundlecontroller.h"
#include "systemmetricsmodel.h"
#include "windowchromecontroller.h"
#include "packagingcontext.h"
#include "portalfilechooser.h"
#include "portaldropresolver.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QLibraryInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTextStream>
#include <QTimer>
#include <QTranslator>
#include <QVariantMap>
#include <QWindow>

#include <panorama/config.hpp>

#include <cstdio>

namespace {

void configureApplicationIdentity(QCoreApplication &app) {
    app.setApplicationName(QStringLiteral("TRYX Panorama Manager"));
    app.setApplicationVersion(QStringLiteral(TRYX_APP_VERSION));
    app.setOrganizationName(QStringLiteral("DXVSI"));
}

bool hasArgument(const QStringList &arguments,
                 const QString &value) {
    return arguments.contains(value);
}

QString configuredLanguage() {
    const auto config = panorama::ConfigManager::load_config();
    return config
        ? QString::fromStdString(config->language)
        : QStringLiteral("en");
}

QLocale applicationLocale(const QStringList &preferences) {
    bool sawTraditionalChinese = false;
    for (const QString &tag : preferences) {
        const QLocale candidate(tag);
        // English is provided by the source text, so it has no .qm file.
        if (candidate.language() == QLocale::English ||
            candidate.language() == QLocale::Russian) {
            return candidate;
        }
        if (candidate.language() != QLocale::Chinese) {
            continue;
        }
        // Qt can append a bare zh fallback for zh-Hant. A later explicit
        // zh-Hans preference (including zh-SG) is still eligible.
        if (candidate.script() == QLocale::TraditionalHanScript) {
            sawTraditionalChinese = true;
        } else if (candidate.script() == QLocale::SimplifiedHanScript &&
                   !(sawTraditionalChinese &&
                     tag.compare(QStringLiteral("zh"), Qt::CaseInsensitive) == 0)) {
            return QLocale(QLocale::Chinese, QLocale::China);
        }
    }
    return QLocale(QLocale::English);
}

void applyLanguage(QCoreApplication &app, QTranslator &translator,
                   QTranslator &controls, const QString &language) {
    app.removeTranslator(&controls);
    app.removeTranslator(&translator);
    const QLocale catalogLocale = applicationLocale(
        language == QStringLiteral("system")
            ? QLocale::system().uiLanguages()
            : QStringList{language});
    if (catalogLocale.language() == QLocale::English) {
        return;
    }
    if (!translator.load(
            catalogLocale, QStringLiteral("tryx-panorama"),
            QStringLiteral("_"), QStringLiteral(":/i18n"))) {
        return;
    }
    // Standard dialog buttons come from Qt, when its translations are installed.
    if (catalogLocale.language() == QLocale::Chinese &&
        controls.load(catalogLocale, QStringLiteral("qtbase"),
                      QStringLiteral("_"),
                      QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        app.installTranslator(&controls);
    }
    app.installTranslator(&translator);
}

bool rawArgumentPresent(int argc, char *argv[],
                        const char *expected) {
    for (int index = 1; index < argc; ++index) {
        if (qstrcmp(argv[index], expected) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

int main(int argc, char *argv[]) {
    if (argc > 1 &&
        qstrcmp(argv[1], "--internal-stage-copy") == 0) {
        QStringList helperArguments;
        for (int index = 2; index < argc; ++index) {
            helperArguments.append(
                QString::fromLocal8Bit(argv[index]));
        }
        return MediaPreviewController::runStageCopyHelper(
            helperArguments);
    }
    if (argc > 1 &&
        qstrcmp(
            argv[1],
            "--internal-export-device-media") == 0) {
        QStringList helperArguments;
        for (int index = 2; index < argc; ++index) {
            helperArguments.append(
                QString::fromLocal8Bit(argv[index]));
        }
        return DeviceMediaWorkflowController::runExportHelper(
            helperArguments);
    }
    if (rawArgumentPresent(argc, argv, "--version")) {
        std::fputs(
            "tryx-panorama-manager " TRYX_APP_VERSION "\n",
            stdout);
        return 0;
    }

    QQuickStyle::setStyle(QStringLiteral("Material"));
    // Packaged builds share one version and one changelog date, so rcc stamps
    // the embedded QML with the same timestamp in every build and Qt's on-disk
    // QML cache keeps serving the interface compiled from an earlier package.
    // The runtime compiler is fast enough for this UI; skip the cache unless
    // the environment asks for it explicitly.
    if (!qEnvironmentVariableIsSet("QML_DISK_CACHE") &&
        !qEnvironmentVariableIsSet("QML_DISABLE_DISK_CACHE")) {
        qputenv("QML_DISABLE_DISK_CACHE", "1");
    }
    QGuiApplication app(argc, argv);
    configureApplicationIdentity(app);
    app.setWindowIcon(
        QIcon(QStringLiteral(":/icons/tryx-panorama.png")));
    app.setDesktopFileName(
        tryx::packaging::isFlatpak() ? tryx::packaging::appId()
                                   : QStringLiteral("tryx-panorama-manager"));

    const QStringList arguments = app.arguments();
    const bool smokeTest =
        hasArgument(arguments, QStringLiteral("--smoke-test"));
    const bool autostartRequested =
        hasArgument(arguments, QStringLiteral("--autostart"));

    QTranslator translator;
    QTranslator controls;
    applyLanguage(app, translator, controls, configuredLanguage());

    const QString instanceSocketPath =
        quickbootstrap::instanceSocketPath();
    quickbootstrap::SingleInstanceGuard instanceGuard(
        instanceSocketPath);
    QLocalServer instanceServer;
    if (!smokeTest) {
        using quickbootstrap::SingleInstanceAcquireResult;

        const quickbootstrap::InstanceLaunchIntent launchIntent =
            autostartRequested
                ? quickbootstrap::InstanceLaunchIntent::Autostart
                : quickbootstrap::InstanceLaunchIntent::Manual;
        QString socketError;
        const SingleInstanceAcquireResult acquireResult =
            instanceGuard.acquire(
                &instanceServer, launchIntent, &socketError);
        if (acquireResult ==
            SingleInstanceAcquireResult::NotifiedExisting) {
            return 0;
        }
        if (acquireResult != SingleInstanceAcquireResult::Primary) {
            qCritical().noquote()
                << "Could not acquire the desktop client single-instance lease:"
                << socketError;
            return 1;
        }

        QString runtimeError;
        if (!quickbootstrap::ensureRuntimeService(&runtimeError)) {
            qCritical().noquote()
                << "Could not start the TRYX runtime:"
                << runtimeError;
            return 1;
        }
    }

    RuntimeClient runtime(smokeTest);
    SupportBundleController supportBundle(&runtime);
    MediaEditorController mediaEditor(&runtime);
    CacheManagementController cacheManagement(
        &runtime, &mediaEditor);
    DeviceMediaWorkflowController deviceMedia(
        &runtime, &mediaEditor);
    FirmwareController firmware;
    SystemMetricsModel systemMetrics;
    AppSettingsController settings(smokeTest);
    WindowChromeController windowChrome;
    StartupVisibilityController startupVisibility(
        &windowChrome);
    LinuxTrayController tray;
    ReleaseUpdateController releaseUpdates;
    QObject::connect(&app, &QCoreApplication::aboutToQuit,
                     &releaseUpdates, &ReleaseUpdateController::stop);
    QObject::connect(
        &releaseUpdates, &ReleaseUpdateController::newReleaseAvailable,
        &tray, [&tray](const QString &version) {
            // Failure or desktop DND never clears the confirmed Settings row.
            tray.showNotification(
                ReleaseUpdateController::tr("TRYX Panorama Manager update"),
                ReleaseUpdateController::tr(
                    "Version %1 is available. Open Settings to view the release.").arg(version));
        });

    windowChrome.setHideToTrayOnClose(
        settings.hideToTrayOnClose());
    QObject::connect(
        &settings, &AppSettingsController::closeBehaviorChanged,
        &windowChrome, [&settings, &windowChrome]() {
            windowChrome.setHideToTrayOnClose(
                settings.hideToTrayOnClose());
        });

    const auto updateTrayPresentation =
        [&tray, &runtime]() {
            tray.setLabels(
                LinuxTrayController::tr("Open"),
                LinuxTrayController::tr("Quit"));
            tray.setToolTip(
                QStringLiteral("TRYX Panorama Manager"),
                runtime.connectionStatus());
        };
    updateTrayPresentation();
    startupVisibility.setTrayAvailable(tray.available());
    QObject::connect(
        &tray, &LinuxTrayController::availableChanged,
        &startupVisibility,
        [&tray, &startupVisibility]() {
            startupVisibility.setTrayAvailable(
                tray.available());
        });
    QObject::connect(
        &tray, &LinuxTrayController::quitRequested,
        &windowChrome,
        &WindowChromeController::requestExplicitQuit,
        Qt::QueuedConnection);
    // Approval is emitted only after Main.qml has either found no dirty
    // display draft or resolved the guard. Exit directly so the normal
    // close-to-tray policy cannot intercept an explicit Quit.
    QObject::connect(
        &windowChrome, &WindowChromeController::explicitQuitApproved,
        &app,
        []() { QCoreApplication::exit(0); },
        Qt::QueuedConnection);
    QObject::connect(
        &runtime, &RuntimeClient::connectionChanged,
        &tray, updateTrayPresentation);

    std::unique_ptr<PortalFileChooser> mediaSourceChooser;
    std::unique_ptr<PortalFileChooser> mediaExportChooser;
    std::unique_ptr<PortalFileChooser> supportExportChooser;
    std::unique_ptr<PortalDropResolver> mediaDropResolver;
    if (tryx::packaging::isFlatpak()) {
        mediaDropResolver = std::make_unique<PortalDropResolver>();
        mediaSourceChooser = std::make_unique<PortalFileChooser>(PortalFileChooser::Mode::MediaFile);
        mediaExportChooser = std::make_unique<PortalFileChooser>(PortalFileChooser::Mode::Directory);
        supportExportChooser = std::make_unique<PortalFileChooser>(PortalFileChooser::Mode::Directory);
    }
    QQmlApplicationEngine engine;
    QObject::connect(
        &settings, &AppSettingsController::languageChanged,
        &engine,
        [&app, &translator, &controls, &settings, &engine, &runtime, &firmware,
         &supportBundle, &cacheManagement,
         &updateTrayPresentation]() {
            applyLanguage(
                app, translator, controls, settings.language());
            engine.retranslate();
            runtime.retranslate();
            firmware.retranslate();
            supportBundle.retranslate();
            cacheManagement.retranslate();
            updateTrayPresentation();
        });
    engine.setInitialProperties({
        {QStringLiteral("mediaSourceChooser"),
         QVariant::fromValue(static_cast<QObject *>(mediaSourceChooser.get()))},
        {QStringLiteral("mediaDropResolver"),
         QVariant::fromValue(static_cast<QObject *>(mediaDropResolver.get()))},
        {QStringLiteral("mediaExportChooser"),
         QVariant::fromValue(static_cast<QObject *>(mediaExportChooser.get()))},
        {QStringLiteral("supportExportChooser"),
         QVariant::fromValue(static_cast<QObject *>(supportExportChooser.get()))},
        {QStringLiteral("runtime"),
         QVariant::fromValue(static_cast<QObject *>(&runtime))},
        {QStringLiteral("mediaEditor"),
         QVariant::fromValue(static_cast<QObject *>(&mediaEditor))},
        {QStringLiteral("deviceMedia"),
         QVariant::fromValue(static_cast<QObject *>(&deviceMedia))},
        {QStringLiteral("firmware"),
         QVariant::fromValue(static_cast<QObject *>(&firmware))},
        {QStringLiteral("systemMetrics"),
         QVariant::fromValue(
             static_cast<QObject *>(&systemMetrics))},
        {QStringLiteral("settings"),
         QVariant::fromValue(static_cast<QObject *>(&settings))},
        {QStringLiteral("windowChrome"),
         QVariant::fromValue(
             static_cast<QObject *>(&windowChrome))},
        {QStringLiteral("supportBundle"),
         QVariant::fromValue(
             static_cast<QObject *>(&supportBundle))},
        {QStringLiteral("cacheManagement"),
         QVariant::fromValue(
             static_cast<QObject *>(&cacheManagement))},
        {QStringLiteral("quickSmokeTest"), smokeTest},
        {QStringLiteral("releaseUpdates"),
         QVariant::fromValue(static_cast<QObject *>(&releaseUpdates))},
        {QStringLiteral("autostartRequested"),
         autostartRequested},
    });

    const QUrl entry(QStringLiteral("qrc:/qml/Main.qml"));
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed,
        &app, []() { QCoreApplication::exit(2); },
        Qt::QueuedConnection);
    engine.load(entry);
    if (engine.rootObjects().isEmpty()) {
        return 2;
    }
    // QQmlApplicationEngine loads the system Qt translator during load().
    // Give the selected controls catalog precedence over the system locale.
    if (app.removeTranslator(&controls)) {
        app.installTranslator(&controls);
        engine.retranslate();
    }
    auto *rootWindow =
        qobject_cast<QWindow *>(engine.rootObjects().constFirst());
    windowChrome.setWindow(rootWindow);

    QObject::connect(
        &tray, &LinuxTrayController::showRequested,
        &startupVisibility,
        &StartupVisibilityController::showWindow);

    if (autostartRequested && !smokeTest) {
        startupVisibility.beginAutostart();
    }
    const auto drainInstanceLaunchConnections =
        [&instanceServer, &app, &startupVisibility]() {
            quickbootstrap::drainPendingInstanceLaunchConnections(
                &instanceServer, &app,
                [&startupVisibility](
                    quickbootstrap::InstanceLaunchIntent intent) {
                    if (quickbootstrap::
                            instanceLaunchIntentRequestsWindow(intent)) {
                        startupVisibility.showWindow();
                    }
                });
        };
    QObject::connect(
        &instanceServer, &QLocalServer::newConnection, &app,
        drainInstanceLaunchConnections);
    // The server starts listening before the QML engine is ready. A launch
    // can therefore already be pending by the time this signal handler is
    // installed.
    drainInstanceLaunchConnections();
    if (smokeTest) {
        QTimer::singleShot(0, &app, [&app]() { app.exit(0); });
    } else {
        // Primary GUI only, after successful QML startup, including hidden
        // autostart/tray sessions. Secondary launches and helpers returned above.
        releaseUpdates.start();
    }
    return app.exec();
}
