pragma ComponentBehavior: Bound
import QtQuick

// 主页面和真实全屏设置共用相同指标与样式；无读数显示--而不是示例数字。
Rectangle {
    id: root
    property var bridge: null
    readonly property var settings: bridge && bridge.data.overlayPreviewStyle ? bridge.data.overlayPreviewStyle : ({})
    readonly property var items: bridge && bridge.data.overlayPreviewItems ? bridge.data.overlayPreviewItems : []
    readonly property real factor: (settings.scale || 100) / 100
    readonly property int inset: (settings.padding || 0) * factor
    readonly property int gap: (settings.spacing || 0) * factor
    readonly property color backgroundColor: settings.background || "#171522"
    readonly property int columns: settings.layout === 1 ? Math.max(1,items.length) : settings.layout === 2 ? Math.max(1,Math.min(settings.columns || 2,items.length)) : 1
    // 与外部OSD的QFont点字号和等宽单元格一致，不用缩略图字号冒充真实尺寸。
    FontMetrics {
        id: metrics
        font.family: root.settings.fontFamily || "Microsoft YaHei UI"
        font.pointSize: Math.round((root.settings.fontSize || 14) * root.factor)
        font.bold: !!root.settings.bold
    }
    readonly property int cellWidth: Math.ceil(items.reduce((w,item) => Math.max(w,metrics.advanceWidth(item.label + "  " + item.value + (item.unit ? " " + item.unit : ""))),0))
    width: grid.implicitWidth + inset * 2; height: grid.implicitHeight + inset * 2
    radius: settings.radius || 8; antialiasing: true
    color: {
        const c = root.backgroundColor
        return Qt.rgba(c.r,c.g,c.b,(settings.opacity || 0)/100)
    }
    Grid {
        id: grid; x: root.inset; y: root.inset; columns: root.columns; spacing: root.gap
        Repeater {
            model: root.items
            Item {
                required property var modelData
                id: cell
                width: root.cellWidth; height: Math.ceil(metrics.height)
                Text {
                    // 缩略预览会整体缩放，保留距离场；真实 OSD 的字号和设置不受影响。
                    renderType: Text.QtRendering
                    id: label; anchors.verticalCenter: parent.verticalCenter
                    text: cell.modelData.label + "  "; color: root.settings.accent || "#d5c3ff"
                    font: metrics.font
                    style: root.settings.outline ? Text.Outline : Text.Normal; styleColor: "#b9000000"
                }
                Text {
                    renderType: Text.QtRendering
                    x: metrics.advanceWidth(label.text); anchors.verticalCenter: parent.verticalCenter
                    text: cell.modelData.value + (cell.modelData.unit ? " " + cell.modelData.unit : "")
                    color: cell.modelData.available ? cell.modelData.color : "#7d8ca0"; font: metrics.font
                    style: root.settings.outline ? Text.Outline : Text.Normal; styleColor: "#b9000000"
                }
            }
        }
        Text { visible: root.items.length === 0; text: "暂无可用读数 · 进入游戏后自动更新"; color: "#d5c3ff"; font.pixelSize: 14 }
    }
}
