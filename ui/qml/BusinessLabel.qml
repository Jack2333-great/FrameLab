import QtQuick
import QtQuick.Controls.Basic

Text {
    id: root
    property var bridge: null
    property string controlName: ""
    property string fallback: ""
    property bool honorVisibility: false
    property string textOverride: ""
    readonly property var state: bridge && bridge.data[controlName] ? bridge.data[controlName] : ({})
    readonly property string details: state.tooltip || ""
    objectName: "quick_" + controlName
    text: textOverride.length > 0 ? textOverride : state.text || fallback
    visible: !honorVisibility || !!state.shown
    color: state.error ? Theme.ink("#a54f66") : Theme.ink("#86759a"); font.family: "Microsoft YaHei UI"; font.pixelSize: 13
    wrapMode: Text.Wrap; textFormat: Text.PlainText
    HoverHandler { id: hover }
    // 正式主卡片与开发页共用悬停详情；键盘可打开可选中、可复制的完整诊断。
    // 不抢占ScrollView的鼠标手势，保持页面滚动与悬停行为独立。
    activeFocusOnTab: controlName === "captureHintLabel" || controlName === "overlayMonitoringStatus"
    Keys.onReturnPressed: if (details.length > 0) detailPopup.open()
    Keys.onSpacePressed: if (details.length > 0) detailPopup.open()
    ToolTip {
        objectName: "quickDiagnosticHint_" + root.objectName
        visible: hover.hovered && root.details.length > 0 && !detailPopup.visible
        delay: 300; timeout: -1
        x: 0; y: -height - 8
        width: Math.min(560, Overlay.overlay ? Overlay.overlay.width - 48 : 560)
        contentItem: Text {
            text: root.details; wrapMode: Text.Wrap; textFormat: Text.PlainText
            color: Theme.ink("#503969"); font.family: "Microsoft YaHei UI"; font.pixelSize: 13
        }
        background: Rectangle { radius: 10; color: Theme.c("#fcfaff"); border.color: Theme.c("#d6c6ea") }
    }
    Popup {
        id: detailPopup
        objectName: "quickDiagnosticDetails_" + root.objectName
        anchors.centerIn: Overlay.overlay
        width: Math.min(680, Overlay.overlay ? Overlay.overlay.width - 48 : 680)
        height: Math.min(420, Overlay.overlay ? Overlay.overlay.height - 48 : 420)
        padding: 20; modal: true; focus: true
        background: Rectangle { radius: 16; color: Theme.c("#fcfaff"); border.color: Theme.c("#d6c6ea"); antialiasing: true }
        contentItem: Column {
            spacing: 12
            Text { text: "完整诊断详情"; font.pixelSize: 20; font.bold: true; color: Theme.ink("#503969") }
            ScrollView {
                width: parent.width; height: parent.height - 86; clip: true
                TextArea {
                    text: root.details; readOnly: true; selectByMouse: true
                    wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                    color: Theme.ink("#695279"); font.pixelSize: 13; background: null
                }
            }
            ActionButton { text: "关闭"; onClicked: detailPopup.close() }
        }
    }
}
