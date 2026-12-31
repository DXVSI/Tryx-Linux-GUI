pragma ComponentBehavior: Bound

import QtQuick
import QtTest

import "../../../qml/pages" as Pages

TestCase {
    id: testCase
    name: "HomePageLayout"
    when: windowShown
    visible: true
    width: 1250
    height: 850

    QtObject {
        id: runtimeMock

        property bool displaySessionActive: true
        property bool legacyConnected: false
        property string deviceModel: "PANORAMA SE"
        property string connectionStatus: "Ready"
        property string currentScreenMode: "Full Screen"
        property string currentPlayMode: "Single"
        property var displayedMedia: ["sample.mp4"]
        property bool displayStateValid: true
        property int brightness: 75
        property string diagnostic: ""

        function formatTemperature(available, rawCelsius) {
            return available
                   ? Math.round(rawCelsius * 9 / 5 + 32) + " °F"
                   : "—"
        }
    }

    QtObject {
        id: metricsMock

        property bool sampled: true
        property string cpuName: "Test CPU"
        property real cpuUsage: 25
        property bool cpuUsageAvailable: true
        property real cpuTemperature: 50
        property bool cpuTemperatureAvailable: true
        property real cpuFrequencyMHz: 4200
        property bool cpuFrequencyAvailable: true
        property string gpuName: "Test GPU"
        property real gpuUsage: 35
        property bool gpuUsageAvailable: true
        property real gpuTemperature: 60
        property bool gpuTemperatureAvailable: true
        property real gpuFrequencyMHz: 2300
        property bool gpuFrequencyAvailable: true
        property real gpuPowerWatts: 0
        property bool gpuPowerAvailable: true
        property int gpuVramUsedMB: 0
        property int gpuVramTotalMB: 8192
        property bool gpuVramAvailable: true
        property real ramUsage: 45
        property bool ramUsageAvailable: true
        property int ramUsedMB: 16384
        property int ramTotalMB: 32768
        property real diskUsage: 55
        property bool diskUsageAvailable: true
        property int diskUsedGB: 550
        property int diskTotalGB: 1000
        property bool networkAvailable: true
        property real rxSpeedKBs: 2048
        property real txSpeedKBs: 512
    }

    Component {
        id: homeComponent

        Pages.HomePage {
            runtime: runtimeMock
            systemMetrics: metricsMock
            deviceIconSource: ""
        }
    }

    Component {
        id: illustratedHomeComponent

        Pages.HomePage {
            runtime: runtimeMock
            systemMetrics: metricsMock
        }
    }

    function init() {
        runtimeMock.deviceModel = "PANORAMA SE"
        runtimeMock.displaySessionActive = true
        runtimeMock.legacyConnected = false
        runtimeMock.currentScreenMode = "Full Screen"
        runtimeMock.currentPlayMode = "Single"
    }

    function test_playbackSummaryUsesTranslatedLabels() {
        const page = createTemporaryObject(
            homeComponent, testCase, {"width": 900, "height": 800})
        verify(page !== null)
        const summary = findChild(page, "dashboardPlaybackSummary")
        verify(summary !== null)
        compare(summary.text, qsTranslate("HomePage", "Layout: %1 · Playback: %2")
            .arg(qsTranslate("PanoramaPage", "Full screen"))
            .arg(qsTranslate("PanoramaPage", "Single")))
        runtimeMock.currentScreenMode = "Screen Splitting"
        runtimeMock.currentPlayMode = "Shuffle"
        compare(summary.text, qsTranslate("HomePage", "Layout: %1 · Playback: %2")
            .arg(qsTranslate("PanoramaPage", "Split screen"))
            .arg(qsTranslate("PanoramaPage", "Shuffle")))
        runtimeMock.currentPlayMode = "Other"
        verify(summary.text.includes("Other"))
    }

    function test_sessionIndicatorFollowsLegacyConnection() {
        const page = createTemporaryObject(
            homeComponent, testCase,
            {"width": 900, "height": 800})
        verify(page !== null)
        const indicator = findChild(page, "dashboardSessionIndicator")
        const status = findChild(page, "dashboardConnectionStatus")
        verify(indicator !== null)
        verify(status !== null)

        const verifyIndicator = ready => {
            compare(indicator.color, ready ? "#66d18f" : "#efb85f")
            compare(status.color, ready ? "#bceccc" : "#efcf94")
        }

        verifyIndicator(true)
        runtimeMock.displaySessionActive = false
        verifyIndicator(false)
        runtimeMock.legacyConnected = true
        verifyIndicator(true)
        runtimeMock.legacyConnected = false
        verifyIndicator(false)
    }

    function test_deviceModelFollowsRuntime_data() {
        return [
            {tag: "panorama", model: "PANORAMA", title: "PANORAMA"},
            {tag: "panorama-se", model: "PANORAMA SE", title: "PANORAMA SE"},
            {tag: "turris", model: "TURRIS 620", title: "TURRIS 620"},
            {tag: "unknown", model: "", title: "TRYX device"}
        ]
    }

    function test_deviceModelFollowsRuntime(data) {
        runtimeMock.deviceModel = data.model
        const page = createTemporaryObject(
            homeComponent, testCase,
            {"width": 900, "height": 800})
        verify(page !== null)
        const title = findChild(page, "dashboardDeviceModel")
        verify(title !== null)
        compare(title.text, data.title)
    }

    function test_deviceModelChangesOnExistingPage() {
        const page = createTemporaryObject(
            homeComponent, testCase,
            {"width": 900, "height": 800})
        verify(page !== null)
        const title = findChild(page, "dashboardDeviceModel")
        verify(title !== null)
        compare(title.text, "PANORAMA SE")

        runtimeMock.deviceModel = "TURRIS 620"
        compare(title.text, "TURRIS 620")
        runtimeMock.deviceModel = ""
        compare(title.text, "TRYX device")
        runtimeMock.deviceModel = "PANORAMA"
        compare(title.text, "PANORAMA")
    }

    function test_deviceIllustrationFollowsFamily_data() {
        return [
            {tag: "panorama", model: "PANORAMA", asset: "panorama.png"},
            {tag: "panorama-se", model: "PANORAMA SE", asset: "panorama-se.png"},
            {tag: "turris", model: "TURRIS 620", asset: "turris-620.png"}
        ]
    }

    function test_deviceIllustrationFollowsFamily(data) {
        runtimeMock.deviceModel = data.model
        const page = createTemporaryObject(
            illustratedHomeComponent, testCase,
            {"width": 900, "height": 800})
        verify(page !== null)
        verify(String(page.deviceIconSource).endsWith(
                   "/resources/devices/" + data.asset))
        const picture = findChild(page, "dashboardDeviceImage")
        verify(picture !== null)
        tryCompare(picture, "status", Image.Ready)
        verify(picture.visible)
        verify(picture.paintedWidth > 0)
        verify(picture.paintedHeight > 0)
        const fallback = findChild(page, "dashboardDeviceFallback")
        verify(fallback !== null)
        verify(!fallback.visible)
    }

    function test_deviceIllustrationChangesAndClearsOnDisconnect() {
        const page = createTemporaryObject(
            illustratedHomeComponent, testCase,
            {"width": 900, "height": 800})
        verify(page !== null)
        const picture = findChild(page, "dashboardDeviceImage")
        const fallback = findChild(page, "dashboardDeviceFallback")
        verify(picture !== null)
        verify(fallback !== null)

        for (const entry of test_deviceIllustrationFollowsFamily_data()) {
            runtimeMock.deviceModel = entry.model
            verify(String(picture.source).endsWith("/" + entry.asset))
            tryCompare(picture, "status", Image.Ready)
        }

        runtimeMock.deviceModel = ""
        compare(String(picture.source), "")
        verify(!picture.visible)
        verify(fallback.visible)
        runtimeMock.deviceModel = "Unrecognized model"
        compare(String(picture.source), "")
        verify(fallback.visible)
    }

    function test_missingIllustrationUsesNeutralFallback() {
        const page = createTemporaryObject(
            homeComponent, testCase,
            {"width": 900, "height": 800})
        verify(page !== null)
        const picture = findChild(page, "dashboardDeviceImage")
        const fallback = findChild(page, "dashboardDeviceFallback")
        verify(picture !== null)
        verify(fallback !== null)
        verify(fallback.visible)
        ignoreWarning(/.*Cannot open.*missing-device\.png/)
        page.deviceIconSource = Qt.resolvedUrl("missing-device.png")
        tryCompare(picture, "status", Image.Error)
        verify(!picture.visible)
        verify(fallback.visible)
        compare(findChild(page, "dashboardDeviceModel").text,
                "PANORAMA SE")
    }

    function test_metricsGridUsesResponsiveColumns() {
        const wide = createTemporaryObject(
            homeComponent, testCase,
            {"width": 1200, "height": 800})
        verify(wide !== null)
        wait(0)
        const wideGrid =
            findChild(wide, "systemMetricsGrid")
        verify(wideGrid !== null)
        compare(wideGrid.columns, 4)

        const compact = createTemporaryObject(
            homeComponent, testCase,
            {"width": 900, "height": 800})
        verify(compact !== null)
        wait(0)
        const compactGrid =
            findChild(compact, "systemMetricsGrid")
        verify(compactGrid !== null)
        compare(compactGrid.columns, 2)

        const cpuCard =
            findChild(compact, "cpuMetricCard")
        const gpuCard =
            findChild(compact, "gpuMetricCard")
        const memoryCard =
            findChild(compact, "memoryMetricCard")
        verify(cpuCard !== null)
        verify(gpuCard !== null)
        verify(memoryCard !== null)
        compare(cpuCard.y, gpuCard.y)
        compare(cpuCard.height, gpuCard.height)
        metricsMock.cpuUsageAvailable = false
        metricsMock.ramUsageAvailable = false
        wait(0)
        compare(cpuCard.valueText, "—")
        compare(memoryCard.valueText, "—")
        compare(memoryCard.details,
                "Memory data unavailable")
    }

    function test_temperatureFormattingComesFromRuntime() {
        metricsMock.cpuTemperature = 50
        metricsMock.cpuTemperatureAvailable = true

        const page = createTemporaryObject(
            homeComponent, testCase,
            {"width": 900, "height": 800})
        verify(page !== null)
        wait(0)

        const cpuCard = findChild(page, "cpuMetricCard")
        verify(cpuCard !== null)
        verify(cpuCard.details.startsWith("122 °F · "))

        metricsMock.cpuTemperatureAvailable = false
        wait(0)
        verify(cpuCard.details.startsWith("— · "))
    }

    function test_gpuTelemetryShowsPowerAndVramAvailability() {
        metricsMock.gpuPowerWatts = 0
        metricsMock.gpuPowerAvailable = true
        metricsMock.gpuVramUsedMB = 0
        metricsMock.gpuVramTotalMB = 8192
        metricsMock.gpuVramAvailable = true

        const page = createTemporaryObject(
            homeComponent, testCase,
            {"width": 900, "height": 800})
        verify(page !== null)
        wait(0)

        const gpuCard = findChild(page, "gpuMetricCard")
        verify(gpuCard !== null)
        compare(gpuCard.secondaryDetails,
                "0.0 W · 0.0 / 8.0 GiB VRAM")

        metricsMock.gpuPowerAvailable = false
        metricsMock.gpuVramAvailable = false
        wait(0)
        compare(gpuCard.secondaryDetails,
                "Power unavailable · VRAM unavailable")
    }
}
