pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 录制页与历史报告共用单位、设备切换和缺值呈现，切换选择在采样刷新后保留。
Grid {
    id: root
    property var plots: []
    property var events: []
    property bool overlayActions:false
    property bool overlayReady:false
    property var overlayKinds: ({})
    signal overlayRequested(string key,string title)
    signal overlayCleared(string key)
    property string emptyText: "开始测试后采集这项硬件数据"
    property var selections: ({})
    property var menus: ({})
    columns: width >= 920 ? 2 : 1
    columnSpacing: 16
    rowSpacing: 16
    readonly property real cardWidth: Math.max(1,(width-(columns-1)*columnSpacing)/columns)
    // 采样只替换曲线值；设备菜单元数据没有变化时保留同一个模型与打开状态。
    onPlotsChanged: {
        let next={}
        for(const plot of plots)next[plot.group]=(plot.series || []).map(s=>({id:s.id,display:s.display}))
        if(JSON.stringify(next)!==JSON.stringify(menus))menus=next
    }
    Repeater {
        model: root.plots.length
        BusinessCard {
            id: hardwarePlot
            required property int index
            readonly property var modelData: root.plots[index] || ({})
            readonly property var rows: modelData.series || []
            readonly property string overlayKey:modelData.group+"|"+(selected.id || "")
            readonly property int overlayCount:(root.overlayKinds[overlayKey] || []).length
            readonly property color accent: unit === "°C" ? "#d18a54" : unit === "MHz" || unit === "RPM" ? "#608fc4" : unit === "MiB" || unit === "V" ? "#9870cb" : "#579e91"
            readonly property string unit: modelData.unit || "%"
            readonly property int precision: unit === "V" ? 3 : unit === "%" || unit === "°C" || unit === "W" ? 1 : 0
            readonly property var stats: (selected.curve || {}).statistics || ({})
            readonly property var lastPoint: selected.curve && selected.curve.points && selected.curve.points.length ? selected.curve.points[selected.curve.points.length-1] : ({})
            readonly property bool hasReading: lastPoint.y !== null && lastPoint.y !== undefined && isFinite(lastPoint.y)
            readonly property var selected: {
                const option=selector.model[selector.currentIndex]
                for(const row of rows)if(option && row.id===option.id)return row
                return ({})
            }
            function restoreSelection() {
                if(!selector)return
                const saved=root.selections[modelData.group]
                let fallback=0
                let preferred=-1
                for(let i=0;i<rows.length;++i) {
                    if(rows[i].id===saved){selector.currentIndex=i;return}
                    if(rows[i].id===modelData.preferredId && rows[i].available)preferred=i
                    if(!rows[fallback].available && rows[i].available)fallback=i
                }
                selector.currentIndex=preferred>=0?preferred:fallback
            }
            onRowsChanged: restoreSelection()
            objectName: "hardwareTrendCard_" + modelData.group
            width: root.cardWidth
            padding:16
            RowLayout {
                width: parent.width; height: 40; spacing:10
                Rectangle {
                    Layout.preferredWidth: 4; Layout.preferredHeight: 29; radius:2; color:hardwarePlot.accent
                }
                ColumnLayout {
                    Layout.fillWidth:true; spacing:3
                        Text { text: hardwarePlot.modelData.title || ""; font.family:"Microsoft YaHei UI"; font.pixelSize:15; font.bold:true; color:Theme.ink("#4f356e"); Layout.fillWidth:true; elide:Text.ElideRight }
                    Text { text:hardwarePlot.rows.length ? hardwarePlot.rows.length+" 项传感器 · "+hardwarePlot.unit : "等待硬件采样"; font.pixelSize: 12; color:Theme.ink("#9b87ac") }
                }
                ColumnLayout {
                    spacing:2; Layout.alignment:Qt.AlignRight
                    Text {
                        objectName:"hardwareTrendValue_"+hardwarePlot.modelData.group
                        text:hardwarePlot.hasReading ? Number(hardwarePlot.lastPoint.y).toLocaleString(Qt.locale(), 'f', hardwarePlot.precision)+" "+hardwarePlot.unit : "—"
                        color:hardwarePlot.hasReading ? hardwarePlot.accent : Theme.ink("#aa98ba"); font.family:"Microsoft YaHei UI"; font.pixelSize:21; font.bold:true
                        Accessible.name:hardwarePlot.modelData.title+"最新采样："+text
                    }
                    Text { Layout.alignment:Qt.AlignRight; text:hardwarePlot.hasReading ? "最新采样" : "暂无有效读数"; font.pixelSize: 12; color:Theme.ink("#a08cb0") }
                }
            }
            RowLayout {
                width:parent.width;spacing:8
                StyledComboBox {
                    id: selector; objectName: "hardwareCurveSelector_"+hardwarePlot.modelData.group
                    Layout.fillWidth:true
                    Layout.minimumWidth:0
                    Accessible.name:hardwarePlot.modelData.title+"设备"
                    hintText:"暂无可选设备"
                    model: root.menus[hardwarePlot.modelData.group] || []; textRole: "display"; enabled: count>1
                    onModelChanged: hardwarePlot.restoreSelection()
                    Component.onCompleted: hardwarePlot.restoreSelection()
                    onActivated: {
                        let next=Object.assign({},root.selections)
                        next[hardwarePlot.modelData.group]=hardwarePlot.selected.id
                        root.selections=next
                    }
                }
                ActionButton {
                    objectName:"quickToggleOverlay_"+hardwarePlot.modelData.group
                    visible:root.overlayActions;compact:true
                    text:"叠加"+(hardwarePlot.overlayCount?"（"+hardwarePlot.overlayCount+"）":"")
                    enabled:root.overlayReady && !!hardwarePlot.selected.id
                    onClicked:root.overlayRequested(hardwarePlot.overlayKey,hardwarePlot.selected.display || hardwarePlot.modelData.title)
                }
                ActionButton {
                    objectName:"quickClearOverlay_"+hardwarePlot.modelData.group
                    visible:root.overlayActions && hardwarePlot.overlayCount>0;compact:true;text:"取消叠加"
                    enabled:root.overlayReady
                    onClicked:root.overlayCleared(hardwarePlot.overlayKey)
                }
            }
            Flow {
                id:overlayLegend;width:parent.width;spacing:8;visible:(hardwarePlot.selected.overlays || []).length>0
                Repeater { model:hardwarePlot.selected.overlays || []
                    Text { required property var modelData;text:modelData.label;color:modelData.color;font.pixelSize:11 } }
            }
            Text {
                id:overlayNotice;objectName:"hardwareOverlayNotice_"+hardwarePlot.modelData.group
                width:parent.width;visible:text.length>0
                text:hardwarePlot.selected.overlayNotice || "";wrapMode:Text.Wrap;font.pixelSize:12;color:Theme.ink("#9b652e")
            }
            QuickFramePlot {
                objectName:root.overlayActions?"hardwareTrendPlot_"+hardwarePlot.modelData.group:"quickFramePlot"
                width: parent.width; height: 205
                curve: hardwarePlot.selected.curve || ({points:[],left:0,right:1,upper:100,xUnit:"秒",unit:hardwarePlot.unit})
                overlays:hardwarePlot.selected.overlays || []
                distinguishOverlays:true
                events:root.events;eventClock:"seconds"
                lineColor: hardwarePlot.accent
                emptyText: hardwarePlot.rows.length ? "此设备未采到有效读数" : root.emptyText
            }
            Text {
                objectName:"hardwareTrendSummary_"+hardwarePlot.modelData.group
                width:parent.width;height:Math.max(16,implicitHeight)
                wrapMode:Text.Wrap;font.pixelSize:12;color:Theme.ink("#705b82")
                readonly property var stats:hardwarePlot.stats
                readonly property int precision:hardwarePlot.precision
                text:stats.available ? "最高 "+Number(stats.maximum).toLocaleString(Qt.locale(),'f',precision)
                    +" · 最低 "+Number(stats.minimum).toLocaleString(Qt.locale(),'f',precision)
                    +" · 平均 "+Number(stats.average).toLocaleString(Qt.locale(),'f',precision)+" "+hardwarePlot.unit : ""
            }
        }
    }
}
