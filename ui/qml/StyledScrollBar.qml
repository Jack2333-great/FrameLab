import QtQuick
import QtQuick.Controls.Basic

ScrollBar {
    id: root
    padding: 2
    contentItem: Rectangle {
        implicitWidth: 7; implicitHeight: 7; radius: 4
        color: root.pressed ? Theme.c("#a588ca") : root.hovered ? Theme.c("#bc9edd") : Theme.c("#d7c7e8")
        opacity: root.size < 1 ? 1 : 0
    }
    background: Item { }
}
