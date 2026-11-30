pragma ComponentBehavior: Bound
import QtQuick

Row {
    id: root
    property var labels: []
    property int currentIndex: 0
    property string controlPrefix: ""
    signal activated(int index)
    spacing: 8

    Repeater {
        model: root.labels
        ActionButton {
            required property string modelData
            required property int index
            objectName: root.controlPrefix + index
            text: modelData
            compact: true
            checked: root.currentIndex === index
            onClicked: root.activated(index)
        }
    }
}
