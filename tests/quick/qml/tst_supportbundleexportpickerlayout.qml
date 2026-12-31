pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest

import "../../../qml/components" as Components

TestCase {
    id: testCase
    name: "SupportBundleExportPickerLayout"
    when: host.visible

    ApplicationWindow {
        id: host
        width: 900
        height: 700
        visible: true

        Button {
            id: launcher
            text: "Open"
        }

        QtObject {
            id: controllerMock
            property bool busy: false
            property int exportCount: 0
            property url exportedFolder
            function exportToFolder(folder) {
                ++exportCount
                exportedFolder = folder
            }
        }

        QtObject {
            id: chooser
            property bool busy: false
            signal selected(url folder)
            signal cancelled()
            signal failed(string message)
            function open(title, folder) { busy = true }
            function cancel() { busy = false; cancelled() }
        }

        Components.SupportBundleExportPicker {
            id: picker
            controller: controllerMock
            // A committed folder with exactly one empty subfolder, so the
            // listing does not depend on what else is in the source tree.
            homeFolder: Qt.resolvedUrl("../fixtures/supportbundle-picker")
            focusReturnItem: launcher
        }
    }

    function init() {
        chooser.cancel()
        picker.portalChooser = null
        host.requestActivate()
        tryVerify(() => host.active)
        controllerMock.busy = false
        controllerMock.exportCount = 0
        controllerMock.exportedFolder = ""
        picker.close()
        picker.currentFolder = picker.homeFolder
        wait(0)
    }

    function test_portalExportDefersAndPreservesSelectedFolder() {
        picker.portalChooser = chooser
        picker.openForExport()
        verify(chooser.busy)
        const selectedFolder = Qt.resolvedUrl(".")
        chooser.busy = false
        chooser.selected(selectedFolder)
        compare(controllerMock.exportCount, 0)
        picker.currentFolder = picker.homeFolder
        tryCompare(controllerMock, "exportCount", 1)
        compare(controllerMock.exportedFolder, selectedFolder)
    }

    function test_folderOnlyExportAndAccessibility() {
        launcher.forceActiveFocus()
        tryVerify(() => launcher.activeFocus)
        picker.openForExport()
        tryVerify(() => picker.opened)

        const path = findChild(picker, "supportBundleFolderPath")
        const list = findChild(picker, "supportBundleFolderList")
        const closeButton = findChild(
            picker, "supportBundleFolderCloseButton")
        const saveButton = findChild(
            picker, "supportBundleFolderSaveButton")
        const dialogContent = findChild(
            picker, "supportBundleDialogContent")
        verify(path !== null)
        verify(list !== null)
        verify(closeButton !== null)
        verify(saveButton !== null)
        verify(dialogContent !== null)
        verify(findChild(picker, "supportBundleFileName") === null)
        verify(String(path.text).length > 0)
        tryVerify(() => saveButton.enabled)
        verify(saveButton.activeFocusOnTab)
        verify(saveButton.Accessible.name.length > 0)
        verify(saveButton.Accessible.description.length > 0)
        compare(dialogContent.Accessible.role, Accessible.Dialog)

        tryVerify(() => list.count === 1 && list.itemAtIndex(0) !== null)
        const folderDelegate = list.itemAtIndex(0)
        compare(folderDelegate.fileName, "reports")
        // Navigation destroys the delegate, so keep its URL.
        const subfolder = String(folderDelegate.fileUrl)
        folderDelegate.forceActiveFocus()
        tryVerify(() => folderDelegate.activeFocus)
        keyClick(Qt.Key_Return)
        compare(String(picker.currentFolder), subfolder)
        // Save turns on only once the new folder is the listed one.
        tryVerify(() => saveButton.enabled)
        compare(list.count, 0)

        saveButton.forceActiveFocus()
        tryVerify(() => saveButton.activeFocus)
        keyClick(Qt.Key_Space)
        tryCompare(controllerMock, "exportCount", 1)
        compare(String(controllerMock.exportedFolder),
                String(picker.currentFolder))
        tryVerify(() => launcher.activeFocus)
    }

    function navigateAndExpectSaveToWait(saveButton, folder) {
        // FolderListModel keeps the previous folder's status until its
        // worker thread posts Loading for the new one. Nothing below runs
        // the event loop before tryVerify, so these checks see the state a
        // click right after navigation would hit.
        picker.navigate(folder)
        verify(!picker.currentFolderReady,
               "Ready reported for the previous folder must not count")
        verify(!saveButton.enabled)
        picker.saveHere()
        verify(picker.opened)
        tryVerify(() => saveButton.enabled)
        verify(picker.currentFolderReady)
        compare(controllerMock.exportCount, 0)
    }

    function test_saveWaitsForTheNewFolderListing() {
        launcher.forceActiveFocus()
        tryVerify(() => launcher.activeFocus)
        picker.openForExport()
        tryVerify(() => picker.opened)
        const list = findChild(picker, "supportBundleFolderList")
        const saveButton = findChild(
            picker, "supportBundleFolderSaveButton")
        verify(list !== null)
        verify(saveButton !== null)
        tryVerify(() => saveButton.enabled && list.count === 1 &&
                        list.itemAtIndex(0) !== null)
        const subfolder = list.itemAtIndex(0).fileUrl

        // The subfolder has no folders: an empty list is its listing.
        navigateAndExpectSaveToWait(saveButton, subfolder)
        compare(list.count, 0)
        // Qt 6.11 can report Null for the first navigation after the model
        // is created; going back always starts from a settled Ready.
        navigateAndExpectSaveToWait(saveButton, picker.homeFolder)
        compare(list.count, 1)

        saveButton.forceActiveFocus()
        tryVerify(() => saveButton.activeFocus)
        keyClick(Qt.Key_Space)
        tryCompare(controllerMock, "exportCount", 1)
        compare(String(controllerMock.exportedFolder),
                String(picker.homeFolder))
        tryVerify(() => launcher.activeFocus)
    }

    function test_busyDisablesSaveAndEscapeRestoresFocus() {
        launcher.forceActiveFocus()
        tryVerify(() => launcher.activeFocus)
        picker.openForExport()
        tryVerify(() => picker.opened)
        const saveButton = findChild(
            picker, "supportBundleFolderSaveButton")
        verify(saveButton !== null)

        picker.navigate(Qt.resolvedUrl("missing-support-folder"))
        tryVerify(() => !saveButton.enabled)
        saveButton.forceActiveFocus()
        keyClick(Qt.Key_Space)
        compare(controllerMock.exportCount, 0)

        picker.navigate(picker.homeFolder)
        tryVerify(() => saveButton.enabled)
        controllerMock.busy = true
        tryVerify(() => !saveButton.enabled)
        verify(!saveButton.enabled)
        keyClick(Qt.Key_Escape)
        tryVerify(() => !picker.opened)
        tryVerify(() => launcher.activeFocus)
        compare(controllerMock.exportCount, 0)
    }
}
