import QtQuick
import QtQuick.Controls.Basic

ActionButton {
    id: root
    property var bridge: null
    property string controlName: ""
    property string fallback: ""
    readonly property var state: bridge && bridge.data[controlName] ? bridge.data[controlName] : ({})
    objectName: "quick_" + controlName
    text: state.text || fallback
    enabled: !!state.enabled
    onClicked: if (bridge) bridge.click(controlName)
}
