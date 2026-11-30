import QtQuick
import QtQuick.Controls.Basic

CheckBox {
    id: root
    implicitHeight: 32
    font.family: "Microsoft YaHei UI"; font.pixelSize: 13
    spacing: 9; padding: 2; hoverEnabled: true
    indicator: Rectangle {
        x: root.leftPadding; y: (root.height - height) / 2
        width: 20; height: 20; radius: 6
        color: root.checkState !== Qt.Unchecked ? Theme.c("#916acb") : root.hovered ? Theme.c("#f4edfc") : Theme.c("white")
        border.width: root.visualFocus ? 2 : 1
        border.color: root.visualFocus ? Theme.c("#7240b3") : root.checkState !== Qt.Unchecked ? Theme.c("#916acb") : Theme.c("#d3c3e5")
        opacity: root.enabled ? 1 : 0.5
        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }
        Behavior on opacity { NumberAnimation { duration: 120 } }
        Text { anchors.centerIn: parent; text: root.checkState === Qt.PartiallyChecked ? "−" : "✓"; opacity: root.checkState !== Qt.Unchecked ? 1 : 0; color: Theme.ink("white"); font.pixelSize: 14
            Behavior on opacity { NumberAnimation { duration: 100 } }
        }
    }
    contentItem: Text {
        text: root.text; font: root.font
        leftPadding: root.indicator.width + root.spacing
        verticalAlignment: Text.AlignVCenter; wrapMode: Text.Wrap
        color: root.enabled ? Theme.ink("#705486") : Theme.ink("#b0a1bd")
    }
}
