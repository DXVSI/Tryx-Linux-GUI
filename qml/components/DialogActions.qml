pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

// Keep the platform button order, but use the application's translations
// so captions follow language changes even without Qt's own catalogs.
DialogButtonBox {
    id: actions

    property bool confirmWithYes: false

    Button {
        objectName: "confirmButton"
        text: actions.confirmWithYes ? qsTr("Yes") : qsTr("OK")
        DialogButtonBox.buttonRole: actions.confirmWithYes
                                    ? Dialog.YesRole
                                    : Dialog.AcceptRole
    }

    Button {
        objectName: "cancelButton"
        text: qsTr("Cancel")
        DialogButtonBox.buttonRole: Dialog.RejectRole
    }
}
