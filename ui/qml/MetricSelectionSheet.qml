pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 在同一Quick场景中配置指标，不创建另一个原生窗口或复制业务设置。
WorkspaceSheet {
    id: sheet
    objectName: "quickMetricSelectionSheet"
    property var bridge: null
    property string category: "已选项目"
    property var entries: []
    property string subcategory: "全部"
    property string device: "全部设备"
    property bool showCores: false
    readonly property var subcategories: ["全部"].concat([...new Set(entries.filter(e => e.group === category).map(e => e.subcategory))])
    readonly property var devices: ["全部设备"].concat([...new Set(entries.filter(e => e.group === category && e.device).map(e => e.device))])
    readonly property var categories: ["已选项目","帧率与帧时间","CPU","GPU","内存","游戏进程","主板","存储","网络","其他"]
    readonly property int selectedCount: countFor("已选项目")
    anchors.centerIn: Overlay.overlay
    width: Math.min(1060, Overlay.overlay ? Overlay.overlay.width - 56 : 1060)
    height: Math.min(820, Overlay.overlay ? Overlay.overlay.height - 72 : 820)
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 140 } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 100 } }
    function countFor(group) {
        let count = 0
        for (const entry of entries) if (group === "已选项目" ? entry.checked : entry.group === group) ++count
        return count
    }
    function matchesCategory(entry) {
        if (!(category === "已选项目" ? entry.checked : entry.group === category)) return false
        if (subcategory !== "全部" && entry.subcategory !== subcategory) return false
        if (device !== "全部设备" && entry.device !== device) return false
        const query = search.text.trim().toLowerCase()
        return !query || (entry.text + " " + entry.category + " " + entry.unit).toLowerCase().includes(query)
    }
    function matches(entry) { return matchesCategory(entry) && (!entry.perCore || showCores) }
    function selectCategory(checked) {
        if (bridge) bridge.checkMetrics(entries.filter(e => matchesCategory(e) && (e.available || !checked)).map(e => e.id), checked)
    }
    function selectionState() {
        const list = entries.filter(e => matchesCategory(e) && e.available)
        const count = list.filter(e => e.checked).length
        return !count ? Qt.Unchecked : count === list.length ? Qt.Checked : Qt.PartiallyChecked
    }
    function visibleCount() {
        let count = 0
        for (const entry of entries) if (matches(entry)) ++count
        return count
    }
    function adjacent(row, direction) {
        for (let index = row + direction; index >= 0 && index < entries.length; index += direction)
            if (matches(entries[index])) return index
        return -1
    }
    function moveEntry(row, direction) {
        const next = adjacent(row, direction)
        if (bridge && next >= 0) bridge.moveMetric(row, next)
    }
    function syncEntries() {
        // 勾选/排序只更新同一份指标快照，保留当前位置，不让长CPU列表跳回顶部。
        const y = metrics.contentY
        entries = bridge ? bridge.metrics : []
        Qt.callLater(function() { metrics.contentY = Math.max(0, Math.min(y, metrics.contentHeight - metrics.height)) })
    }
    onBridgeChanged: syncEntries()
    onOpened: syncEntries()
    onCategoryChanged: { subcategory = "全部"; device = "全部设备"; showCores = false; metrics.contentY = 0 }
    Connections { target: sheet.bridge; function onMetricsChanged() { sheet.syncEntries() } }
    contentItem: ColumnLayout {
        spacing: 16
        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                Layout.fillWidth: true; spacing: 5
                WorkspaceHeading { Layout.fillWidth: true; text: "配置显示项目"; font.pixelSize: 24 }
                Text { Layout.fillWidth: true; text: "已选 " + sheet.selectedCount + " 项 · 修改即时保存 · 分类来自设备类型"; color: Theme.ink("#705b82"); font.pixelSize: 13 }
            }
            ActionButton { objectName: "metricSheetClose"; text: "完成"; primary: true; onClicked: sheet.close() }
        }
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 18
            ScrollView {
                id: categoryScroll
                Layout.preferredWidth: 152; Layout.fillHeight: true
                clip: true; contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: ViewportScrollBar { viewport: categoryScroll }
                Column {
                    width: 144; spacing: 7
                    Repeater {
                        model: sheet.categories
                        ActionButton {
                            required property string modelData
                            width: 140; compact: true; implicitHeight: 40
                            objectName: "metricCategory_" + modelData
                            text: modelData + "  " + sheet.countFor(modelData)
                            checked: sheet.category === modelData
                            onClicked: sheet.category = modelData
                        }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 12
                TextField {
                    id: search; objectName: "metricCategorySearch"
                    Layout.fillWidth: true; implicitHeight: 42
                    placeholderText: "搜索当前分类中的名称、设备或单位…"
                    color: Theme.ink("#644c7e"); font.family: "Microsoft YaHei UI"; font.pixelSize: 13
                    selectByMouse: true; leftPadding: 14
                    background: Rectangle { radius: 11; color: Theme.c("#ffffff"); border.color: search.activeFocus ? Theme.c("#aa87dc") : Theme.c("#dfd4ec") }
                    onTextChanged: metrics.contentY = 0
                }
                Flow {
                    Layout.fillWidth: true; spacing: 7
                    Repeater {
                        model: sheet.subcategories
                        ActionButton {
                            required property string modelData
                            text: modelData; compact: true; checked: sheet.subcategory === modelData
                            onClicked: { sheet.subcategory = modelData; sheet.showCores = false; metrics.contentY = 0 }
                        }
                    }
                }
                StyledComboBox {
                    visible: sheet.devices.length > 2; Layout.fillWidth: true
                    model: sheet.devices; currentIndex: sheet.devices.indexOf(sheet.device)
                    onActivated: index => { sheet.device = sheet.devices[index]; metrics.contentY = 0 }
                    palette.buttonText: "#785599"; palette.button: Theme.c("#faf6ff")
                }
                RowLayout {
                    Layout.fillWidth: true
                    StyledCheckBox {
                        objectName: "metricCategorySelectAll"
                        text: "全选当前筛选的可用项"; tristate: true; checkState: sheet.selectionState()
                        nextCheckState: function() { return sheet.selectionState() === Qt.Checked ? Qt.Unchecked : Qt.Checked }
                        palette.windowText: Theme.ink("#755394"); palette.highlight: Theme.c("#8b62c6")
                        onClicked: sheet.selectCategory(checkState === Qt.Checked)
                    }
                    Item { Layout.fillWidth: true }
                    ActionButton {
                        objectName: "metricCoreDisclosure"
                        visible: sheet.entries.some(e => sheet.matchesCategory(e) && e.perCore)
                        text: sheet.showCores ? "收起逐核心" : "展开逐核心"; compact: true
                        onClicked: sheet.showCores = !sheet.showCores
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: sheet.category; font.pixelSize: 16; font.bold: true; color: Theme.ink("#624386"); Layout.fillWidth: true }
                    Text { text: sheet.visibleCount() + " 项 · ↑ ↓ 调整显示顺序"; color: Theme.ink("#705b82"); font.pixelSize: 12 }
                }
                Rectangle {
                    Layout.fillWidth: true; Layout.fillHeight: true; radius: 13
                    color: Theme.c("white"); border.color: Theme.c("#e7dfef")
                    ListView {
                        id: metrics; objectName: "quickOverlayMetrics"
                        anchors.fill: parent; anchors.margins: 8; clip: true
                        // 先过滤数据再交给虚拟列表，避免大量零高度行使滚动范围估算跳变。
                        model: sheet.entries.filter(entry => sheet.matches(entry)); spacing: 0
                        ScrollBar.vertical: StyledScrollBar {}
                        delegate: Item {
                            id: entryRow
                            required property var modelData
                            width: metrics.width; height: 64
                            Rectangle { anchors.fill: parent; anchors.bottomMargin: 5; radius: 10; color: entryRow.modelData.selected ? Theme.c("#eee4fb") : entryRow.modelData.checked ? Theme.c("#f8f3ff") : Theme.c("#fcfafc") }
                            RowLayout {
                                anchors.fill: parent; anchors.margins: 7; spacing: 8
                                CheckBox {
                                    id: check; checked: !!entryRow.modelData.checked
                                    objectName: "metricCheck_" + entryRow.modelData.id
                                    Accessible.name: "显示 " + entryRow.modelData.label
                                    implicitWidth: 26; implicitHeight: 32
                                    onClicked: if (sheet.bridge) sheet.bridge.checkMetric(entryRow.modelData.row, checked)
                                    indicator: Rectangle { width: 20; height: 20; radius: 6; anchors.centerIn: parent; color: check.checked ? Theme.c("#8b62c6") : Theme.c("white"); border.color: check.checked ? Theme.c("#8b62c6") : Theme.c("#d9cae9"); Text { anchors.centerIn: parent; text: "✓"; visible: check.checked; color: Theme.ink("white"); font.pixelSize: 14 } }
                                }
                                Button {
                                    id: metricLabel; Layout.fillWidth: true; padding: 0
                                    implicitHeight: 46
                                    background: Item {}
                                    contentItem: Column {
                                        spacing: 4
                                        Text { width: parent.width; text: entryRow.modelData.text; color: Theme.ink("#57426e"); font.pixelSize: 13; elide: Text.ElideRight }
                                        Text { width: parent.width; text: entryRow.modelData.category + " · " + (entryRow.modelData.unit || "无单位") + (entryRow.modelData.available ? "" : " · 暂不可用"); color: Theme.ink("#705b82"); font.pixelSize: 12; elide: Text.ElideRight }
                                    }
                                    ToolTip.visible: hovered; ToolTip.text: entryRow.modelData.tooltip
                                    onClicked: if (sheet.bridge) sheet.bridge.selectMetric(entryRow.modelData.row)
                                }
                                ActionButton { text: "↑"; compact: true; enabled: sheet.adjacent(entryRow.modelData.row, -1) >= 0; onClicked: sheet.moveEntry(entryRow.modelData.row, -1); Accessible.name: "上移指标" }
                                ActionButton { text: "↓"; compact: true; enabled: sheet.adjacent(entryRow.modelData.row, 1) >= 0; onClicked: sheet.moveEntry(entryRow.modelData.row, 1); Accessible.name: "下移指标" }
                            }
                        }
                    }
                    Text { anchors.centerIn: parent; visible: sheet.visibleCount() === 0; text: sheet.category === "已选项目" ? "尚未选择项目，请从左侧分类添加" : "没有匹配项目；传感器扫描后可更新分类"; color: Theme.ink("#705b82"); font.pixelSize: 13 }
                }
                RowLayout {
                    Layout.fillWidth: true; spacing: 12
                    BusinessField { bridge: sheet.bridge; controlName: "overlayMetricAliasEdit"; caption: "显示名称"; Layout.fillWidth: true }
                    BusinessField { bridge: sheet.bridge; controlName: "overlayMetricPrecisionSpin"; caption: "小数位"; kind: "spin"; Layout.preferredWidth: 170 }
                    BusinessField { bridge: sheet.bridge; controlName: "overlayMetricColorButton"; caption: "颜色"; kind: "color"; Layout.preferredWidth: 135 }
                }
                Text { Layout.fillWidth: true; text: "点击某项编辑别名、精度或颜色。已选项目页按最终显示顺序排列；不可用项不会显示伪造的0。"; color: Theme.ink("#705b82"); font.pixelSize: 12; wrapMode: Text.Wrap }
            }
        }
    }
}
