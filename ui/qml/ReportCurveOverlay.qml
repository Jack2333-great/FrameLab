pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 同一份报告内共用时间轴，两种帧率共用 FPS 刻度，其他指标使用各自的单位与范围。
BusinessCard {
    id:root;objectName:"quickReportMetricOverlay"
    property var report: ({})
    property bool loading:false
    property bool expanded:false
    property var selectedIds:[]
    property string focusId:"fps"
    readonly property string reportKey:String(report.id || report.when || "")
    readonly property var selection:report.selection || ({})
    signal rangeSelected(real fromSeconds,real toSeconds)
    signal selectionCanceled()
    readonly property color originalColor:Theme.dark?"#bda1ff":"#865aca"
    readonly property var hardwareColors:Theme.dark?["#f18a9f","#e4be60","#94b9ee","#e1a476","#6cd19a","#ed91e4"]:["#c33d60","#986800","#477db3","#bb6229","#2c7953","#a24d8d"]
    readonly property var choices: {
        const displayed=report.displayedCurve || ({})
        let result=[{id:"fps",label:"原始 FPS",curve:report.curve || ({}),available:!!(report.curve && report.curve.statistics && report.curve.statistics.available)},
            {id:"displayedFps",label:"显示 FPS",curve:displayed,available:!!(displayed.statistics || {}).available}]
        for(const group of (report.hardwarePlots || []))for(const row of (group.series || []))
            result.push({id:group.group+":"+row.id,label:group.title+" · "+row.display,curve:row.curve,available:row.available})
        return result
    }
    readonly property var sources: {
        let hardwareIndex=0
        return choices.filter(c=>selectedIds.indexOf(c.id)>=0).map(c=>({
            id:c.id,label:c.label,curve:c.curve,
            color:c.id==="fps"?originalColor:c.id==="displayedFps"?plot.displayedLineColor:hardwareColors[hardwareIndex++]
        }))
    }
    readonly property var focused:sources.find(s=>s.id===focusId) || sources[0] || ({curve:{points:[],left:0,right:1,upper:100,unit:""}})
    readonly property var plotCurve: {
        let curve=Object.assign({},focused.curve)
        curve.left=Number(report.curve?report.curve.left:0)
        curve.right=Math.max(curve.left+.001,Number(report.curve?report.curve.right:1),...sources.map(s=>Number(s.curve.right || 0)))
        curve.xUnit="秒";return curve
    }
    onReportKeyChanged:Qt.callLater(resetSelection)
    Component.onCompleted:resetSelection()
    function resetSelection() {
        let initial=["fps"]
        if(choices.some(c=>c.id==="displayedFps" && c.available))initial.push("displayedFps")
        const hardware=choices.find(c=>c.id.indexOf("gpuLoad:")===0 && c.available) || choices.find(c=>c.id!=="fps" && c.id!=="displayedFps" && c.available)
        if(hardware)initial.push(hardware.id)
        selectedIds=initial;focusId="fps";expanded=false
    }
    function toggle(id,checked) {
        let next=selectedIds.filter(value=>value!==id)
        if(checked && next.length<6)next.push(id)
        selectedIds=next
        if(next.indexOf(focusId)<0)focusId=next[0] || ""
    }
    function format(value,unit) {
        const decimals=unit==="FPS"?2:unit==="MHz" || unit==="MiB"?0:1
        return Number(value).toLocaleString(Qt.locale(),'f',decimals)
    }
    // 游标只读最近的真实缩略采样点；超出范围、缺值或跨越失联间隔时保持未知，不外推/插值。
    function sampleAt(curve,seconds) {
        const points=curve.points || []
        if(!points.length || seconds<points[0].x || seconds>points[points.length-1].x)return null
        let low=0,high=points.length
        while(low<high){const middle=(low+high)>>1;if(points[middle].x<seconds)low=middle+1;else high=middle}
        const right=points[low],left=low>0?points[low-1]:null
        if(right && Math.abs(right.x-seconds)<1e-7)return right.y!==null && right.y!==undefined && isFinite(right.y)?right:null
        if(!left || !right || left.y===null || right.y===null || !isFinite(left.y) || !isFinite(right.y) || right.x-left.x>6)return null
        return seconds-left.x<=right.x-seconds?left:right
    }
    RowLayout {
        objectName:"quickReportMetricHeader"
        width:parent.width;spacing:10
        Text {Layout.fillWidth:true;text:"指标对照";font.pixelSize:15;font.bold:true;color:Theme.ink("#4f356e")}
        Text {text:"左侧刻度";color:Theme.ink("#705b82");font.pixelSize:12}
        StyledComboBox {
            objectName:"quickReportMetricAxis"
            Layout.preferredWidth:Math.min(270,root.width*.32)
            model:root.sources;textRole:"label";enabled:count>0
            currentIndex:Math.max(0,root.sources.findIndex(s=>s.id===root.focusId))
            hintText:"请先选择曲线"
            onActivated:if(root.sources[currentIndex])root.focusId=root.sources[currentIndex].id
        }
        ActionButton {
            objectName:"quickChooseReportMetrics"
            compact:true
            text:(root.expanded?"收起指标":"选择曲线")+"（"+root.sources.length+" / 6）"
            onClicked:root.expanded=!root.expanded
        }
    }
    Item {
        width:parent.width;height:root.expanded?options.implicitHeight:0;clip:true
        Behavior on height {NumberAnimation {duration:180;easing.type:Easing.OutCubic}}
        Flow {
            id:options;width:parent.width;spacing:10
            Repeater {
                model:root.choices
                StyledCheckBox {
                    required property var modelData
                    objectName:"quickReportMetricChoice_"+modelData.id
                    width:(options.width-10)/2
                    text:modelData.label+(!modelData.available?"（此范围无读数）":"")
                    checked:root.selectedIds.indexOf(modelData.id)>=0
                    enabled:checked || (modelData.available && root.selectedIds.length<6)
                    onToggled:root.toggle(modelData.id,checked)
                }
            }
        }
    }
    Flow {
        id:legend
        objectName:"quickReportMetricLegend"
        width:parent.width;spacing:12
        Repeater {
            model:root.sources
            Text {
                required property var modelData
                width:Math.min(implicitWidth,legend.width);wrapMode:Text.Wrap
                text:modelData.label;textFormat:Text.PlainText;color:modelData.color;font.pixelSize:12
            }
        }
    }
    Text {
        width:parent.width;wrapMode:Text.Wrap;font.pixelSize:12;color:Theme.ink("#705b82")
        text:"在曲线上横向拖动框选，或输入起止秒数。原始 FPS 和显示 FPS 共用刻度，硬件指标使用各自单位。"
    }
    QuickFramePlot {
        id:plot;objectName:"quickReportMetricPlot";width:parent.width
        independentAxes:true;sharedAxisUnit:"FPS";inspectionEnabled:true
        curve:root.plotCurve;overlays:root.sources;lineColor:root.focused.color || Theme.accent
        selectionEnabled:!root.loading && root.sources.length>0
        selectionFrom:root.selection.active?root.selection.from:-1
        selectionTo:root.selection.active?root.selection.to:-1
        emptyText:root.sources.length?"所选指标在此范围没有有效读数":"请选择要叠加的曲线"
        onRangeSelected:(fromSeconds,toSeconds)=>root.rangeSelected(fromSeconds,toSeconds)
        onSelectionCanceled:root.selectionCanceled()
    }
    Text {
        width:parent.width;visible:plot.inspectedSeconds>=0
        text:"游标 "+Number(plot.inspectedSeconds).toFixed(3)+" 秒 · 最近采样"
        font.pixelSize:12;color:Theme.ink("#705b82")
    }
    Flow {
        id:summary
        objectName:"quickReportMetricSummary"
        width:parent.width;spacing:12
        Repeater {
            model:root.sources
            Column {
                id:statsRow
                required property var modelData
                width:summary.width>=820?(summary.width-summary.spacing)/2:summary.width
                spacing:3
                readonly property var curve:modelData.curve
                readonly property var stats:curve.statistics || ({})
                readonly property string unit:curve.unit || "FPS"
                Text {
                    width:parent.width;wrapMode:Text.Wrap;font.pixelSize:12
                    color:statsRow.modelData.color;textFormat:Text.PlainText
                    text:statsRow.modelData.label+" · "+(statsRow.stats.available
                        ?"最高 "+root.format(statsRow.stats.maximum,statsRow.unit)+" · 最低 "+root.format(statsRow.stats.minimum,statsRow.unit)
                            +" · 平均 "+root.format(statsRow.stats.average,statsRow.unit)+" "+statsRow.unit
                        :"无有效采样")
                }
                Text {
                    readonly property var sample:plot.inspectedSeconds>=0?root.sampleAt(statsRow.curve,plot.inspectedSeconds):null
                    width:parent.width;wrapMode:Text.Wrap;font.pixelSize:11;color:Theme.ink("#705b82")
                    visible:statsRow.stats.available || plot.inspectedSeconds>=0
                    text:(statsRow.stats.available?"刻度 "+root.format(statsRow.curve.lower || 0,statsRow.unit)
                        +"—"+root.format(plot.independentUpperFor(statsRow.curve),statsRow.unit):"")
                        +(plot.inspectedSeconds>=0?(statsRow.stats.available?" · ":"")
                            +(sample?root.format(sample.y,statsRow.unit)+" "+statsRow.unit+" @ "+Number(sample.x).toFixed(3)+" 秒":"游标处无有效采样"):"")
                }
            }
        }
    }
    Text {width:parent.width;wrapMode:Text.Wrap;font.pixelSize:11;color:Theme.ink("#9583a7");text:"帧率按帧累计时间，硬件按录制时间绘制。移动游标可查看最近的采样点。"}
    ReportRangeControls {
        width:parent.width
        controlPrefix:"quickReportMetric"
        reportKey:root.reportKey
        selection:root.selection
        selecting:plot.selecting
        ready:!root.loading
        canAnalyze:root.sources.length>0
        onRangeSelected:(fromSeconds,toSeconds)=>root.rangeSelected(fromSeconds,toSeconds)
        onSelectionCanceled:{plot.selecting=false;root.selectionCanceled()}
    }
}
