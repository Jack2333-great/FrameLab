import QtQuick
import QtQuick.Controls.Basic

Slider {
    id: root
    implicitHeight: 32
    background: Rectangle {
        x: root.leftPadding; y: root.topPadding + (root.availableHeight - height) / 2
        implicitWidth: 160; implicitHeight: 6; width: root.availableWidth; height: 6
        radius: 3; color: Theme.c("#ece3f5")
        Rectangle { width: root.visualPosition * parent.width; height: parent.height; radius: 3; color: Theme.c("#ab88db") }
    }
    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + (root.availableHeight - height) / 2
        implicitWidth: 20; implicitHeight: 20; radius: 10
        color: root.pressed ? Theme.c("#f1e8fc") : Theme.c("#ffffff")
        border.width: root.visualFocus ? 3 : 2; border.color: Theme.c("#a47bd6")
    }
}
