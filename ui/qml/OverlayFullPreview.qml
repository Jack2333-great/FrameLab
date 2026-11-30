pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 独立Quick顶层场景覆盖当前显示器，只有一次快照模糊，OSD不参与模糊。
Window {
    id: root
    objectName: "quickOverlayFullPreview"
    property var bridge: null
    property url snapshot: ""
    property bool positioning: false
    visible: false; color: Theme.c("#f5eff8")
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    function openPreview() {
        if (!bridge) return
        const result = bridge.beginOverlayPreview()
        if (!result.image) return
        screen = result.screen
        x = result.x; y = result.y; width = result.width; height = result.height; snapshot = result.image
        positioning = false; visible = true; requestActivate(); place()
    }
    function finish() { visible = false }
    onVisibleChanged: if (!visible && bridge) { bridge.endOverlayPreview(); snapshot = "" }
    onClosing: event => { event.accepted = false; finish() }
    function place() {
        if (positioning || !visible) return
        const s = preview.settings, col = (s.anchor || 0)%3, row = Math.floor((s.anchor || 0)/3)
        preview.x = Math.max(0,Math.min(width-preview.width,col===0?s.offsetX:col===1?(width-preview.width)/2+s.offsetX:width-preview.width-s.offsetX))
        preview.y = Math.max(0,Math.min(height-preview.height,row===0?s.offsetY:row===1?(height-preview.height)/2+s.offsetY:height-preview.height-s.offsetY))
    }
    Connections { target: root.bridge; function onDataChanged() { root.place() } }
    Image { anchors.fill: parent; source: root.snapshot; fillMode: Image.Stretch; smooth: true }
    Rectangle { anchors.fill: parent; color: Theme.c("#22f7f0fa") }
    Item {
        anchors.fill: parent; focus: true
        Keys.onEscapePressed: root.finish()
        OverlayPreviewItem {
            id: preview; objectName: "fullscreenOverlayItem"; bridge: root.bridge
            onWidthChanged: root.place(); onHeightChanged: root.place()
            MouseArea {
                anchors.fill: parent; cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                property point startPointer
                property point startPosition
                onPressed: mouse => {
                    startPointer = mapToItem(null,mouse.x,mouse.y); startPosition = Qt.point(preview.x,preview.y)
                    root.positioning = true
                }
                onPositionChanged: mouse => {
                    if (!pressed) return
                    const p = mapToItem(null,mouse.x,mouse.y)
                    preview.x = Math.max(0,Math.min(root.width-preview.width,startPosition.x+p.x-startPointer.x))
                    preview.y = Math.max(0,Math.min(root.height-preview.height,startPosition.y+p.y-startPointer.y))
                }
                onReleased: {
                    root.bridge.saveOverlayPosition(Math.round(preview.x),Math.round(preview.y),Math.round(preview.width),Math.round(preview.height),root.width,root.height)
                    root.positioning = false; root.place()
                }
                onCanceled: { root.positioning = false; root.place() }
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottomMargin: 28
            width: Math.min(parent.width-48,640); height: 92; radius: 18; color: Theme.c("#ebfcf9ff"); border.color: Theme.c("#d5c5e8"); antialiasing: true
            RowLayout {
                anchors.fill: parent; anchors.margins: 18; spacing: 18
                ColumnLayout { Layout.fillWidth: true
                    Text { text: "拖动悬浮窗调整位置"; font.pixelSize: 17; font.bold: true; color: Theme.ink("#55336e") }
                    Text { text: "当前显示器 · 实际字号与比例 · Esc 退出"; font.pixelSize: 13; color: Theme.ink("#937aa6") }
                }
                Grid {
                    columns: 3; spacing: 3
                    Repeater { model: 9
                        ActionButton { required property int index; compact: true; implicitWidth: 24; implicitHeight: 18
                            text: "·"; checked: preview.settings.anchor === index
                            onClicked: if (root.bridge) root.bridge.edit("overlayAnchorCombo",index)
                        }
                    }
                }
                ActionButton { objectName: "fullscreenPreviewDone"; text: "完成"; primary: true; onClicked: root.finish() }
            }
        }
    }
}
