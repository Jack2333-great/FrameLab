pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ScrollView {
    id: root
    property var bridge: null
    property var experience: null
    property int currentTab: 0
    readonly property bool monitoringEnabled: !!(bridge && bridge.data.overlayEnabledCheck && bridge.data.overlayEnabledCheck.checked)
    readonly property var selectedMetrics: bridge ? bridge.metrics.filter(entry => entry.checked) : []
    function openMetricSettings() { metricSheet.open() }
    function openFullPreview() { fullPreview.openPreview() }
    MetricSelectionSheet { id: metricSheet; bridge: root.bridge }
    OverlayFullPreview { id: fullPreview; bridge: root.bridge }
    onVisibleChanged: if (!visible) { metricSheet.close(); fullPreview.finish() }
    onMonitoringEnabledChanged: if (!monitoringEnabled) { metricSheet.close(); fullPreview.finish() }
    objectName: "workspaceOverlayContent"
    clip: true; padding: 28; contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: ViewportScrollBar { viewport: root }
    Column {
        width: root.availableWidth; spacing: 18
        WorkspaceHeading { text: "游戏监测" }
        WorkspaceTabs {
            controlPrefix: "quickMonitoringTab_"
            labels: ["监测概览", "悬浮窗设置"]
            currentIndex: root.currentTab
            onActivated: index => root.currentTab = index
        }
        Column { width: parent.width; spacing: 18; visible: root.currentTab===0
        BusinessCard {
            width: parent.width; title: "常驻监测"
            RowLayout {
                width: parent.width
                Text { Layout.fillWidth: true; text: root.monitoringEnabled ? "已开启 · 进入游戏自动监测，无需每次启动" : "已关闭 · 设置已保留，开启后恢复"; color: Theme.ink("#7954af"); wrapMode: Text.Wrap }
                ActionButton {
                    id: monitoringToggle
                    objectName: "quickResidentMonitoringButton"
                    text: root.monitoringEnabled ? "关闭游戏监测" : "开启游戏监测"
                    onClicked: if (root.bridge) root.bridge.edit("overlayEnabledCheck", !root.monitoringEnabled)
                    primary: !root.monitoringEnabled
                }
            }
            BusinessLabel { width: parent.width; bridge: root.bridge; controlName: "overlayMonitoringStatus" }
            Text {
                objectName: "quickMonitoringError"
                readonly property var output: root.bridge && root.bridge.data.overlayOutputStatus ? root.bridge.data.overlayOutputStatus : ({})
                width: parent.width; visible: root.monitoringEnabled && !!output.error
                text: (output.text || "").replace(/^显示状态[：:]\s*/, "")
                color: Theme.ink("#a54f66"); font.pixelSize: 13; wrapMode: Text.Wrap
            }
        }
            BusinessCard {
                width: parent.width; title: "自动跟随游戏"
                Text { width: parent.width; wrapMode: Text.Wrap; text: "开启监测后自动识别游戏并持续采样；切换上方“悬浮窗设置”可调整显示。"; color: Theme.ink("#705b82"); font.pixelSize: 13 }
                Text { width: parent.width; wrapMode: Text.Wrap; text: "识别、兼容与快捷键已移至左侧设置。"; color: Theme.ink("#705b82"); font.pixelSize: 13 }
            }
        }
        GridLayout {
            objectName: "quickMonitoringSettings"
            visible: root.currentTab===1
            width: parent.width; columns: root.availableWidth >= 900 ? 2 : 1
            columnSpacing: 20; rowSpacing: 20
            Column {
                objectName: "quickOverlayPreviewColumn"
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop
                spacing: 18
            BusinessCard {
                width: parent.width; title: "悬浮窗预览"
                Rectangle {
                    id: stage; width: parent.width; height: 250; radius: 14; clip: true; color: Theme.c("#282239")
                    gradient: Gradient { GradientStop { position: 0; color: Theme.c("#544860") } GradientStop { position: 1; color: Theme.c("#201c31") } }
                    Text { anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 14; text: "真实读数 · 无数据为 --"; color: Theme.ink("#c8b6de"); font.pixelSize: 12 }
                    OverlayPreviewItem {
                        id: miniPreview; objectName: "quickLiveOverlayPreview"; bridge: root.bridge
                        x: 18; y: 44; transformOrigin: Item.TopLeft
                        scale: Math.min(1,(stage.width-36)/Math.max(1,width),(stage.height-60)/Math.max(1,height))
                    }
                }
                RowLayout { width: parent.width
                    Text { Layout.fillWidth: true; text: "缩略预览 · 全屏按当前显示器实际大小设置"; wrapMode: Text.Wrap; color: Theme.ink("#705b82"); font.pixelSize: 13 }
                    ActionButton { objectName: "quickOverlayFullscreenButton"; text: "全屏设置预览 ↗"; primary: true; onClicked: root.openFullPreview() }
                }
            }
            BusinessCard {
                width: parent.width; title: "选择常用样式"
                GridLayout { width: parent.width; columns: 2; columnSpacing: 10; rowSpacing: 12
                    Repeater { model: ["横向简报","纵向经典","紧凑仪表","纯文字 · 透明"]
                        ActionButton { required property string modelData; required property int index
                            objectName: "quickOverlayStyle_" + index; text: modelData; Layout.fillWidth: true; implicitHeight: 50
                            onClicked: if (root.bridge) root.bridge.applyOverlayStyle(index)
                        }
                    }
                }
                Text { width: parent.width; text: "只改变外观，不增删已选指标。右侧调整会实时更新预览。"; color: Theme.ink("#705b82"); font.pixelSize: 13; wrapMode: Text.Wrap }
            }
        BusinessCard {
            objectName: "quickMetricSummary"
            width: parent.width; title: "显示项目"
            ColumnLayout {
                width: parent.width; spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 8
                    Text { text: "已选 " + root.selectedMetrics.length + " 项"; font.pixelSize: 18; font.bold: true; color: Theme.ink("#7350a6") }
                    Text { Layout.fillWidth: true; text: root.selectedMetrics.slice(0, 4).map(entry => entry.label || entry.text).join(" · ") + (root.selectedMetrics.length > 4 ? " …" : ""); font.pixelSize: 13; color: Theme.ink("#705b82"); elide: Text.ElideRight }
                    Text { text: "按硬件分类选择，也可调整顺序、名称与颜色"; font.pixelSize: 13; color: Theme.ink("#705b82") }
                }
                ActionButton { objectName: "quickConfigureMetrics"; text: "配置显示项目  ↗"; primary: true; onClicked: root.openMetricSettings() }
            }
        }
            }
            ScrollView {
                id: editor
                objectName: "quickOverlayEditor"
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.alignment: Qt.AlignTop
                Layout.preferredHeight: Math.max(500,root.availableHeight-115)
                clip: true; contentWidth: availableWidth; rightPadding: 12
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: ViewportScrollBar { viewport: editor }
                Column { width: editor.availableWidth; spacing: 16
                    Text { text: "详细调整"; color: Theme.ink("#4f356e"); font.pixelSize: 18; font.bold: true }
        Flow {
            objectName: "quickOverlayMetricPresets"
            width: parent.width; spacing: 12
            Repeater { model:["简洁 · 帧率","常用 · 负载温度","专业 · 全指标"]
                ActionButton { required property string modelData; required property int index; objectName: "quickOverlayPreset_" + index; text:modelData; enabled:!!root.experience; onClicked:root.experience.preset(index) }
            }
        }
        Text { objectName: "quickOverlayPresetHint"; width:parent.width; text:"指标组合只选择实际可用传感器；无数据项隐藏或显示 --。"; color:Theme.ink("#705b82"); font.pixelSize: 13; wrapMode:Text.Wrap }
        BusinessCard {
                objectName: "quickOverlayAppearanceCard"
                width: parent.width
                title: "排列与外观"
                GridLayout {
                width: parent.width; columns: editor.availableWidth > 620 ? 2 : 1; columnSpacing: 24; rowSpacing: 10
                Repeater {
                    model: [["排列方式","overlayLayoutCombo","combo"],["网格列数","overlayColumnsSpin","spin"],["附着位置","overlayAnchorCombo","combo"],["水平偏移","overlayOffsetXSpin","spin"],["垂直偏移","overlayOffsetYSpin","spin"],["刷新间隔","overlayRefreshSpin","spin"],["字体","overlayFontCombo","combo"],["字号","overlayFontSizeSpin","spin"],["显示比例","overlayScaleSpin","spin"],["内边距","overlayPaddingSpin","spin"],["项目间距","overlaySpacingSpin","spin"],["背景透明度","overlayOpacitySpin","spin"],["","overlayBoldCheck","check"],["","overlayOutlineCheck","check"],["背景颜色","overlayBackgroundColorButton","color"],["数值颜色","overlayTextColorButton","color"],["标签颜色","overlayAccentColorButton","color"]]
                    BusinessField { required property var modelData; Layout.fillWidth: true; Layout.preferredWidth: 1; bridge: root.bridge; caption: modelData[0]; controlName: modelData[1]; kind: modelData[2] }
                }
                }
        }
                }
            }
        }
    }
}
