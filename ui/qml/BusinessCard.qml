import QtQuick

Item {
    id: root
    property string title: ""
    property int padding: 18
    readonly property real availableContentHeight: Math.max(0, height - body.y - padding)
    default property alias contents: body.data
    implicitHeight: body.implicitHeight + padding * 2 + (title.length ? 34 : 0)
    Rectangle { anchors.fill: parent; anchors.topMargin: 3; anchors.bottomMargin: -3; radius: 14; color: Theme.c("#ebe5f3") }
    Rectangle { anchors.fill: parent; radius: 14; color: Theme.c("#fefcff"); border.color: Theme.c("#e4dbf0") }
    Text { x: root.padding; y: root.padding; text: root.title; color: Theme.ink("#4f356e"); font.family: "Microsoft YaHei UI"; font.pixelSize: 15; font.bold: true }
    Column { id: body; x: root.padding; y: root.padding + (root.title.length ? 34 : 0); width: root.width - root.padding * 2; spacing: 12 }
}
