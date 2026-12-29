import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import "../components"

ScrollView {
    id: root

    required property var runtime
    required property var systemMetrics
    readonly property string deviceModel: root.runtime.deviceModel || ""
    // Crops remove only the transparent padding of the original product PNGs,
    // after scaling the full image to 680 x 680. They are family illustrations,
    // not evidence of a particular color, radiator size, or ARGB configuration.
    readonly property var deviceArtwork: {
        switch (root.deviceModel) {
        case "PANORAMA":
            return {file: "panorama.png", crop: Qt.rect(21, 196, 644, 263)}
        case "PANORAMA SE":
            return {file: "panorama-se.png", crop: Qt.rect(21, 203, 642, 324)}
        case "TURRIS 620":
            return {file: "turris-620.png", crop: Qt.rect(114, 106, 452, 468)}
        // "PANORAMA WB" has no illustration yet; the AIO artwork would be
        // misleading for a water block. "PANORAMA SE V2" (391a:1071),
        // "HOLO 360" (391a:1051) and "STAGE ARGB 360" (391a:1041) have none
        // either: their look is not known, so they show the neutral fallback.
        default:
            return null
        }
    }
    property url deviceIconSource: root.deviceArtwork
        ? Qt.resolvedUrl("../../resources/devices/" + root.deviceArtwork.file)
        : ""

    signal openDisplayRequested()

    clip: true

    function percent(available, value) {
        return available ? Math.round(value) + "%" : "—"
    }

    function temperature(available, value) {
        return root.runtime.formatTemperature(available, value)
    }

    function frequency(available, value) {
        if (!available)
            return qsTr("Frequency unavailable")
        if (value >= 1000)
            return qsTr("%1 GHz").arg((value / 1000).toFixed(2))
        return qsTr("%1 MHz").arg(Math.round(value))
    }

    function power(available, value) {
        if (!available)
            return qsTr("Power unavailable")
        return qsTr("%1 W").arg(value.toFixed(1))
    }

    function vram(available, usedMB, totalMB) {
        if (!available || totalMB <= 0)
            return qsTr("VRAM unavailable")
        return qsTr("%1 / %2 GiB VRAM")
            .arg((usedMB / 1024).toFixed(1))
            .arg((totalMB / 1024).toFixed(1))
    }

    function memory(available, usedMB, totalMB) {
        if (!available || totalMB <= 0)
            return qsTr("Memory data unavailable")
        return qsTr("%1 / %2 GiB")
            .arg((usedMB / 1024).toFixed(1))
            .arg((totalMB / 1024).toFixed(1))
    }

    function storage(available, usedGB, totalGB) {
        if (!available || totalGB <= 0)
            return qsTr("Storage data unavailable")
        return qsTr("%1 / %2 GiB").arg(usedGB).arg(totalGB)
    }

    function rate(available, value) {
        if (!available)
            return "—"
        if (value >= 1024)
            return qsTr("%1 MiB/s").arg((value / 1024).toFixed(1))
        return qsTr("%1 KiB/s").arg(value.toFixed(1))
    }

    ColumnLayout {
        objectName: "dashboardContent"
        x: 28
        y: 24
        width: Math.max(0, root.availableWidth - 56)
        spacing: 20

        Frame {
            Layout.fillWidth: true
            Layout.preferredHeight: 230
            padding: 24

            background: Rectangle {
                radius: 14
                color: "#23282d"
                border.width: 1
                border.color: "#3d454c"

                Rectangle {
                    width: 5
                    height: parent.height - 36
                    anchors.left: parent.left
                    anchors.leftMargin: 1
                    anchors.verticalCenter: parent.verticalCenter
                    radius: 3
                    color: "#def750"
                }
            }

            contentItem: RowLayout {
                spacing: 24

                Rectangle {
                    Layout.preferredWidth: root.availableWidth >= 1000 ? 218 : 188
                    Layout.preferredHeight: 160
                    radius: 18
                    color: "#171a1e"
                    border.width: 1
                    border.color: "#343b42"

                    Image {
                        id: deviceImage
                        objectName: "dashboardDeviceImage"
                        anchors.centerIn: parent
                        width: parent.width - 16
                        height: parent.height - 16
                        sourceSize.width: 680
                        sourceSize.height: 680
                        sourceClipRect: root.deviceArtwork
                            ? root.deviceArtwork.crop : Qt.rect(0, 0, 0, 0)
                        source: root.deviceIconSource
                        fillMode: Image.PreserveAspectFit
                        mipmap: true
                        visible: status === Image.Ready
                        Accessible.ignored: true
                    }

                    Label {
                        objectName: "dashboardDeviceFallback"
                        anchors.centerIn: parent
                        text: "TRYX"
                        color: "#aab3bb"
                        font.pixelSize: 23
                        font.letterSpacing: 3
                        visible: deviceImage.status !== Image.Ready
                        Accessible.ignored: true
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        objectName: "dashboardDeviceModel"
                        Layout.fillWidth: true
                        text: root.deviceModel || qsTr("TRYX device")
                        color: "#f4f6f7"
                        font.pixelSize: 25
                        font.bold: true
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        spacing: 8

                        Rectangle {
                            objectName: "dashboardSessionIndicator"
                            Layout.preferredWidth: 9
                            Layout.preferredHeight: 9
                            radius: 5
                            color: (root.runtime.displaySessionActive ||
                                    root.runtime.legacyConnected)
                                   ? "#66d18f" : "#efb85f"
                        }

                        Label {
                            objectName: "dashboardConnectionStatus"
                            text: root.runtime.connectionStatus
                            color: (root.runtime.displaySessionActive ||
                                    root.runtime.legacyConnected)
                                   ? "#bceccc" : "#efcf94"
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        objectName: "dashboardPlaybackSummary"
                        // Translate the labels without altering protocol values.
                        readonly property string layoutLabel: {
                            switch (root.runtime.currentScreenMode) {
                            case "Full Screen": return qsTranslate("PanoramaPage", "Full screen")
                            case "Screen Splitting": return qsTranslate("PanoramaPage", "Split screen")
                            default: return root.runtime.currentScreenMode || qsTr("Unknown")
                            }
                        }
                        readonly property string playbackLabel: {
                            switch (root.runtime.currentPlayMode) {
                            case "Single": return qsTranslate("PanoramaPage", "Single")
                            case "Loop": return qsTranslate("PanoramaPage", "Loop")
                            case "Shuffle": return qsTranslate("PanoramaPage", "Shuffle")
                            default: return root.runtime.currentPlayMode || qsTr("Unknown")
                            }
                        }
                        text: qsTr("Layout: %1 · Playback: %2")
                              .arg(layoutLabel).arg(playbackLabel)
                        color: "#9ca4ac"
                        elide: Text.ElideRight
                    }

                    Label {
                        objectName: "dashboardDeviceVersions"
                        Layout.fillWidth: true
                        readonly property string firmwareText:
                            ("firmwareVersion" in root.runtime)
                            ? String(root.runtime.firmwareVersion || "")
                            : ""
                        readonly property string appText:
                            ("deviceAppVersion" in root.runtime)
                            ? String(root.runtime.deviceAppVersion || "")
                            : ""
                        visible: firmwareText.length > 0 || appText.length > 0
                        text: qsTr("Firmware %1 · App %2")
                              .arg(firmwareText.length > 0 ? firmwareText : qsTr("Unknown"))
                              .arg(appText.length > 0 ? appText : qsTr("Unknown"))
                        color: "#9ca4ac"
                        elide: Text.ElideRight
                    }

                    Label {
                        Layout.fillWidth: true
                        text: root.runtime.displayedMedia.length > 0
                              ? root.runtime.displayedMedia.join(", ")
                              : qsTr("No media is currently selected")
                        color: "#9ca4ac"
                        elide: Text.ElideMiddle
                    }
                }

                ColumnLayout {
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 10

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: root.runtime.displayStateValid
                              ? qsTr("%1% brightness")
                                .arg(root.runtime.brightness)
                              : qsTr("Display state unavailable")
                        color: "#d7dce0"
                    }

                    PrimaryButton {
                        text: qsTr("Manage display")
                        onClicked: root.openDisplayRequested()
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true

            Label {
                text: qsTr("This PC")
                color: "#f4f6f7"
                font.pixelSize: 20
                font.bold: true
            }

            Item { Layout.fillWidth: true }

            Label {
                text: root.systemMetrics.sampled
                      ? qsTr("Updated automatically")
                      : qsTr("Reading sensors…")
                color: "#7f8991"
                font.pixelSize: 12
            }
        }

        GridLayout {
            id: metricsGrid

            objectName: "systemMetricsGrid"
            Layout.fillWidth: true
            columns: width >= 1040 ? 4 : 2
            columnSpacing: 14
            rowSpacing: 14

            MetricCard {
                objectName: "cpuMetricCard"
                Layout.fillWidth: true
                title: qsTr("CPU")
                subtitle: root.systemMetrics.cpuName ||
                          qsTr("Processor")
                valueText: root.percent(
                    root.systemMetrics.cpuUsageAvailable,
                    root.systemMetrics.cpuUsage)
                percentage:
                    root.systemMetrics.cpuUsageAvailable
                    ? root.systemMetrics.cpuUsage : -1
                details: root.temperature(
                    root.systemMetrics.cpuTemperatureAvailable,
                    root.systemMetrics.cpuTemperature) +
                    " · " + root.frequency(
                        root.systemMetrics.cpuFrequencyAvailable,
                        root.systemMetrics.cpuFrequencyMHz)
            }

            MetricCard {
                objectName: "gpuMetricCard"
                Layout.fillWidth: true
                title: qsTr("GPU")
                subtitle: root.systemMetrics.gpuName ||
                          qsTr("Graphics processor")
                valueText: root.percent(
                    root.systemMetrics.gpuUsageAvailable,
                    root.systemMetrics.gpuUsage)
                percentage:
                    root.systemMetrics.gpuUsageAvailable
                    ? root.systemMetrics.gpuUsage : -1
                details: root.temperature(
                    root.systemMetrics.gpuTemperatureAvailable,
                    root.systemMetrics.gpuTemperature) +
                    " · " + root.frequency(
                        root.systemMetrics.gpuFrequencyAvailable,
                        root.systemMetrics.gpuFrequencyMHz)
                secondaryDetails: root.power(
                    root.systemMetrics.gpuPowerAvailable,
                    root.systemMetrics.gpuPowerWatts) +
                    " · " + root.vram(
                        root.systemMetrics.gpuVramAvailable,
                        root.systemMetrics.gpuVramUsedMB,
                        root.systemMetrics.gpuVramTotalMB)
            }

            MetricCard {
                objectName: "memoryMetricCard"
                Layout.fillWidth: true
                title: qsTr("Memory")
                subtitle: qsTr("System RAM")
                valueText: root.percent(
                    root.systemMetrics.ramUsageAvailable,
                    root.systemMetrics.ramUsage)
                percentage:
                    root.systemMetrics.ramUsageAvailable
                    ? root.systemMetrics.ramUsage : -1
                details: root.memory(
                    root.systemMetrics.ramUsageAvailable,
                    root.systemMetrics.ramUsedMB,
                    root.systemMetrics.ramTotalMB)
            }

            MetricCard {
                objectName: "storageMetricCard"
                Layout.fillWidth: true
                title: qsTr("Storage")
                subtitle: qsTr("System disk")
                valueText: root.percent(
                    root.systemMetrics.diskUsageAvailable,
                    root.systemMetrics.diskUsage)
                percentage:
                    root.systemMetrics.diskUsageAvailable
                    ? root.systemMetrics.diskUsage : -1
                details: root.storage(
                    root.systemMetrics.diskUsageAvailable,
                    root.systemMetrics.diskUsedGB,
                    root.systemMetrics.diskTotalGB)
            }
        }

        Frame {
            Layout.fillWidth: true
            Layout.preferredHeight: 116
            padding: 18

            background: Rectangle {
                radius: 12
                color: "#23282d"
                border.width: 1
                border.color: "#343b42"
            }

            contentItem: RowLayout {
                spacing: 20

                ColumnLayout {
                    Layout.fillWidth: true
                    Label {
                        text: qsTr("Network")
                        color: "#f4f6f7"
                        font.pixelSize: 15
                        font.bold: true
                    }
                    Label {
                        text: root.systemMetrics.networkAvailable
                              ? qsTr("Current transfer rate")
                              : qsTr("Waiting for the next sample")
                        color: "#9ca4ac"
                        font.pixelSize: 12
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    color: "#343b42"
                }

                ColumnLayout {
                    Layout.preferredWidth: 190
                    Label {
                        text: qsTr("Download")
                        color: "#9ca4ac"
                        font.pixelSize: 11
                    }
                    Label {
                        text: root.rate(
                            root.systemMetrics.networkAvailable,
                            root.systemMetrics.rxSpeedKBs)
                        color: "#def750"
                        font.pixelSize: 23
                        font.bold: true
                    }
                }

                ColumnLayout {
                    Layout.preferredWidth: 190
                    Label {
                        text: qsTr("Upload")
                        color: "#9ca4ac"
                        font.pixelSize: 11
                    }
                    Label {
                        text: root.rate(
                            root.systemMetrics.networkAvailable,
                            root.systemMetrics.txSpeedKBs)
                        color: "#d7dce0"
                        font.pixelSize: 23
                        font.bold: true
                    }
                }
            }
        }

        Item {
            Layout.fillHeight: true
            Layout.minimumHeight: 20
        }
    }
}
