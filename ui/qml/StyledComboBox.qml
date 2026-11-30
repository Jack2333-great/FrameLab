pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// 通用白紫设备菜单：沿用 ComboBox 的键盘、焦点与业务信号，只替换视觉层。
ComboBox {
    id: root
    property string hintText: "暂无可选项目"
    implicitHeight: 40
    implicitWidth: 210
    font.family: "Microsoft YaHei UI"
    font.pixelSize: 13
    hoverEnabled: true
    leftPadding: 13
    rightPadding: indicator.visible ? 36 : 13
    palette.highlight: Theme.c("#eee5fb")
    palette.highlightedText: "#64418c"
    background: Rectangle {
        radius: 10
        border.width: root.visualFocus ? 2 : 1
        border.color: root.visualFocus || root.popup.visible ? Theme.c("#a180d2") : root.hovered && root.enabled ? Theme.c("#c2abdf") : Theme.c("#e4daef")
        Behavior on border.color { ColorAnimation { duration: 130 } }
        gradient: Gradient {
            GradientStop { position: 0; color: root.enabled ? Theme.c("#ffffff") : Theme.c("#faf8fc") }
            GradientStop { position: 1; color: root.down ? Theme.c("#eee4fa") : Theme.c("#f7f3fc") }
        }
    }
    contentItem: Text {
        text: root.count ? root.displayText : root.hintText
        font: root.font
        color: root.count ? Theme.ink("#66517c") : Theme.ink("#705b82")
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: Item {
        visible: root.count > 1
        x: root.width - 29; y: (root.height - height) / 2
        width: 14; height: 12
        Rectangle { x: 2; y: 5; width: 7; height: 1.6; radius: 1; rotation: root.popup.visible ? -40 : 40; color: Theme.c("#9c7cbd")
            Behavior on rotation { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
        }
        Rectangle { x: 7; y: 5; width: 7; height: 1.6; radius: 1; rotation: root.popup.visible ? 40 : -40; color: Theme.c("#9c7cbd")
            Behavior on rotation { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
        }
    }
    delegate: ItemDelegate {
        id: option
        required property int index
        text: root.textAt(index)
        width: root.width - 12; height: 42
        highlighted: root.highlightedIndex === index
        hoverEnabled: true
        background: Rectangle { radius: 8; color: option.highlighted ? Theme.c("#eee5fb") : option.hovered ? Theme.c("#f8f3fc") : Theme.c("#00f8f3fc")
            Behavior on color { ColorAnimation { duration: 100 } }
        }
        contentItem: Text {
            text: option.text
            font: root.font; color: Theme.ink("#624a7a")
            rightPadding: 24; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
        }
        Text { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: "✓"; color: Theme.ink("#9267c8"); visible: root.currentIndex === option.index }
        ToolTip.visible: hovered && contentItem.truncated
        ToolTip.text: root.textAt(index)
        ToolTip.delay: 600
    }
    popup: Popup {
        y: root.height + 6; width: root.width; padding: 6; margins: 12
        implicitHeight: Math.min(300, options.contentHeight + 12)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        background: Rectangle { radius: 12; color: Theme.c("#ffffff"); border.color: Theme.c("#d9caeb"); antialiasing: true }
        contentItem: ListView {
            id: options
            clip: true; implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator { }
        }
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 140; easing.type: Easing.OutCubic } }
        exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 110; easing.type: Easing.InCubic } }
    }
    ToolTip.visible: hovered && count > 0 && contentItem.truncated
    ToolTip.text: displayText
    ToolTip.delay: 700
}
