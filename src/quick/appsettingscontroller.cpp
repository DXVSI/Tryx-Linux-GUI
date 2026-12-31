#include "appsettingscontroller.h"
#include "guiautostart.h"

#include <panorama/config.hpp>

#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include <exception>

AppSettingsController::AppSettingsController(
    bool offline, QObject *parent)
    : QObject(parent),
      offline_(offline) {
    try {
        const auto config =
            panorama::ConfigManager::load_config();
        if (!config) {
            setConfigError(
                tr("The application settings file is unreadable or invalid"));
        } else {
            const QString configured =
                QString::fromStdString(config->language)
                    .trimmed()
                    .toLower();
            if (isSupportedLanguage(configured)) {
                language_ = configured;
            } else {
                setConfigError(
                    tr("Unsupported application language setting: %1")
                        .arg(configured));
            }
            hideToTrayOnClose_ =
                config->close_behavior == "hide-to-tray";
            devicePort_ =
                QString::fromStdString(config->port).trimmed();
            keepaliveInterval_ =
                qBound(5, config->keepalive_interval, 60);
        }
    } catch (const std::exception &error) {
        setConfigError(
            tr("Failed to read application settings: %1")
                .arg(QString::fromLocal8Bit(error.what())));
    }

    if (!offline_) {
        refreshSerialPorts();
        refreshAutostart();
    }
}

QLocale AppSettingsController::applicationLocale(
    const QString &language, const QLocale &systemLocale,
    const QString &languagePreferences) {
    const bool useSystem = language == QStringLiteral("system");
    QStringList preferences{language};
    if (useSystem) {
        // Qt can expand LANGUAGE=zh to zh-Hans-CN before listing the
        // desktop's zh-Hant tags. Keep the original preference order.
        preferences = languagePreferences.split(QLatin1Char(':'), Qt::SkipEmptyParts);
        if (preferences.isEmpty()) {
            preferences = systemLocale.uiLanguages();
        } else {
            preferences.append(systemLocale.bcp47Name());
        }
    }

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
        // The application's explicit "zh" setting always means 简体中文.
        const bool bareSystemTag = useSystem &&
            tag.compare(QStringLiteral("zh"), Qt::CaseInsensitive) == 0;
        const auto script = bareSystemTag ? systemLocale.script() : candidate.script();
        if (script == QLocale::SimplifiedHanScript) {
            return QLocale(QLocale::Chinese, QLocale::China);
        }
    }
    return QLocale(QLocale::English);
}

QString AppSettingsController::language() const {
    return language_;
}

bool AppSettingsController::hideToTrayOnClose() const {
    return hideToTrayOnClose_;
}

QString AppSettingsController::devicePort() const {
    return devicePort_;
}

int AppSettingsController::keepaliveInterval() const {
    return keepaliveInterval_;
}

QStringList AppSettingsController::serialPorts() const {
    return serialPorts_;
}

bool AppSettingsController::autostartEnabled() const {
    return autostartEnabled_;
}

bool AppSettingsController::autostartAvailable() const {
    return autostartAvailable_;
}

bool AppSettingsController::busy() const {
    return busy_;
}

QString AppSettingsController::errorMessage() const {
    return errorMessage_;
}

void AppSettingsController::setLanguage(
    const QString &code) {
    const QString normalized =
        code.trimmed().toLower();
    if (!isSupportedLanguage(normalized)) {
        setConfigError(
            tr("Unsupported application language: %1")
                .arg(code));
        return;
    }

    try {
        const auto loaded =
            panorama::ConfigManager::load_config();
        if (!loaded) {
            setConfigError(
                tr("The application settings file is unreadable or invalid"));
            return;
        }

        panorama::Config config = *loaded;
        config.language = normalized.toStdString();
        if (!panorama::ConfigManager::save_config(config)) {
            setConfigError(
                tr("Failed to save the application language"));
            return;
        }
    } catch (const std::exception &error) {
        setConfigError(
            tr("Failed to save application settings: %1")
                .arg(QString::fromLocal8Bit(error.what())));
        return;
    }

    setConfigError({});
    if (language_ == normalized) {
        return;
    }
    language_ = normalized;
    emit languageChanged();
}

void AppSettingsController::setHideToTrayOnClose(
    bool enabled) {
    if (hideToTrayOnClose_ == enabled) {
        return;
    }

    try {
        const auto loaded =
            panorama::ConfigManager::load_config();
        if (!loaded) {
            setConfigError(
                tr("The application settings file is unreadable or invalid"));
            return;
        }

        panorama::Config config = *loaded;
        config.close_behavior =
            enabled ? "hide-to-tray" : "quit-gui";
        if (!panorama::ConfigManager::save_config(config)) {
            setConfigError(
                tr("Failed to save the close behavior"));
            return;
        }
    } catch (const std::exception &error) {
        setConfigError(
            tr("Failed to save application settings: %1")
                .arg(QString::fromLocal8Bit(error.what())));
        return;
    }

    setConfigError({});
    hideToTrayOnClose_ = enabled;
    emit closeBehaviorChanged();
}

void AppSettingsController::setDevicePort(
    const QString &port) {
    const QString normalized = port.trimmed();
    if (!normalized.isEmpty() &&
        (!normalized.startsWith(QStringLiteral("/dev/ttyACM")) ||
         normalized.contains(QStringLiteral("/../")))) {
        setConfigError(
            tr("Only Auto or a /dev/ttyACM device can be selected"));
        return;
    }
    if (devicePort_ == normalized) {
        return;
    }
    if (!saveDeviceSettings(normalized, keepaliveInterval_)) {
        return;
    }
    devicePort_ = normalized;
    emit deviceSettingsChanged();
}

void AppSettingsController::setKeepaliveInterval(
    int seconds) {
    const int bounded = qBound(5, seconds, 60);
    if (keepaliveInterval_ == bounded) {
        return;
    }
    if (!saveDeviceSettings(devicePort_, bounded)) {
        return;
    }
    keepaliveInterval_ = bounded;
    emit deviceSettingsChanged();
}

void AppSettingsController::refreshSerialPorts() {
    QStringList ports;
    const QDir devices(QStringLiteral("/dev"));
    const QFileInfoList entries = devices.entryInfoList(
        {QStringLiteral("ttyACM*")},
        QDir::System | QDir::Files | QDir::Readable,
        QDir::Name);
    for (const QFileInfo &entry : entries) {
        ports.append(
            QStringLiteral("/dev/") + entry.fileName());
    }
    if (!devicePort_.isEmpty() &&
        !ports.contains(devicePort_)) {
        ports.prepend(devicePort_);
    }
    ports.removeDuplicates();
    if (serialPorts_ == ports) {
        return;
    }
    serialPorts_ = ports;
    emit serialPortsChanged();
}

void AppSettingsController::setAutostartEnabled(
    bool enabled) {
    if (offline_) {
        setAutostartError(
            tr("Autostart management is unavailable in offline mode"));
        return;
    }
    if (autostartAvailable_ &&
        autostartEnabled_ == enabled) {
        setAutostartError({});
        return;
    }

    QString error;
    if (!gui_autostart::setEnabled(enabled, &error)) {
        const gui_autostart::State current =
            gui_autostart::query();
        setAutostartAvailableState(current.available);
        setAutostartEnabledState(current.enabled);
        setAutostartError(error);
        return;
    }

    const gui_autostart::State current =
        gui_autostart::query();
    setAutostartAvailableState(current.available);
    setAutostartEnabledState(current.enabled);
    setAutostartError(current.error);
}

void AppSettingsController::refreshAutostart() {
    if (offline_) {
        setAutostartAvailableState(false);
        setAutostartEnabledState(false);
        return;
    }
    const gui_autostart::State current =
        gui_autostart::query();
    setAutostartAvailableState(current.available);
    setAutostartEnabledState(current.enabled);
    setAutostartError(current.error);
}

bool AppSettingsController::isSupportedLanguage(
    const QString &code) {
    return code == QStringLiteral("en") ||
           code == QStringLiteral("ru") ||
           code == QStringLiteral("zh") ||
           code == QStringLiteral("system");
}

bool AppSettingsController::saveDeviceSettings(
    const QString &port, int keepaliveInterval) {
    try {
        const auto loaded =
            panorama::ConfigManager::load_config();
        if (!loaded) {
            setConfigError(
                tr("The application settings file is unreadable or invalid"));
            return false;
        }
        panorama::Config config = *loaded;
        config.port = port.toStdString();
        config.keepalive_interval = keepaliveInterval;
        if (!panorama::ConfigManager::save_config(config)) {
            setConfigError(
                tr("Failed to save device connection settings"));
            return false;
        }
    } catch (const std::exception &error) {
        setConfigError(
            tr("Failed to save device connection settings: %1")
                .arg(QString::fromLocal8Bit(error.what())));
        return false;
    }
    setConfigError({});
    return true;
}

void AppSettingsController::setAutostartEnabledState(
    bool enabled) {
    if (autostartEnabled_ == enabled) {
        return;
    }
    autostartEnabled_ = enabled;
    emit autostartEnabledChanged();
}

void AppSettingsController::setAutostartAvailableState(
    bool available) {
    if (autostartAvailable_ == available) {
        return;
    }
    autostartAvailable_ = available;
    emit autostartAvailableChanged();
}

void AppSettingsController::setConfigError(
    const QString &message) {
    if (configError_ == message) {
        return;
    }
    configError_ = message;
    updateErrorMessage();
}

void AppSettingsController::setAutostartError(
    const QString &message) {
    if (autostartError_ == message) {
        return;
    }
    autostartError_ = message;
    updateErrorMessage();
}

void AppSettingsController::updateErrorMessage() {
    QStringList messages;
    if (!configError_.isEmpty()) {
        messages.append(configError_);
    }
    if (!autostartError_.isEmpty()) {
        messages.append(autostartError_);
    }
    const QString combined =
        messages.join(QLatin1Char('\n'));
    if (errorMessage_ == combined) {
        return;
    }
    errorMessage_ = combined;
    emit errorMessageChanged();
}
