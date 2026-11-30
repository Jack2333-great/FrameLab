pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 独立历史页复用报告内容；切换页签只改变可见分组，不重新计算或丢失选区。
Column {
    id:root;spacing:14
    property var experience:null
    property int currentTab:0
    signal frameTrendRequested()
    signal curveOverlayRequested(string key,string title)
    property bool notesDirty:false
    property bool environmentExpanded:false
    property bool showDisplayedFps:true
    property string shownId:""
    readonly property var values:experience?experience.report:({})
    readonly property var selection:values.selection || ({})
    readonly property var displayedStatistics:values.displayedStatistics || ({})
    readonly property bool comparing:!!experience && experience.anyOverlay
    function fpsPlotColors(series) {
        return Theme.dark ? series.map(line=>Object.assign({},line,{color:Theme.ink(line.color)})) : series
    }
    function fpsSummary(stats) {
        if(!stats || !stats.available)return "无有效采样"
        return "最高 "+Number(stats.maximum).toFixed(2)+" · 最低 "+Number(stats.minimum).toFixed(2)+" · 平均 "+Number(stats.average).toFixed(2)+" FPS"
    }
    function updateInputs() {
        const id=experience?experience.currentReportId:""
        if(id!==shownId){shownId=id;notesDirty=false;environmentExpanded=false}
        if(!notesDirty){const context=values.context || ({});noteGroup.text=context.group || "";noteText.text=context.notes || ""}
    }
    Connections {
        target:root.experience
        function onChanged(){Qt.callLater(root.updateInputs)}
        function onContextUpdateFinished(ok){if(ok){root.notesDirty=false;Qt.callLater(root.updateInputs)}}
    }
                    Text { width:parent.width; text:parent.values.game || ""; color:Theme.ink("#4b3267"); font.bold:true; font.pixelSize:24 }
                    Text { visible:root.currentTab===3; width:parent.width; text:(parent.values.configuration || "")+"\n"+(parent.values.hardware || ""); wrapMode:Text.Wrap; color:Theme.ink("#705b82") }
                    BusinessCard {
                        objectName:"quickRunContext";width:parent.width;title:"备注与分组";visible:root.currentTab===3
                        StyledTextField { id:noteGroup;objectName:"quickReportGroup";width:parent.width;maximumLength:80;placeholderText:"分组，例如：CS2 · 驱动对照";onTextEdited:root.notesDirty=true }
                        StyledTextField { id:noteText;objectName:"quickReportNotes";width:parent.width;maximumLength:4000;placeholderText:"地图、场景、画质方案或测试目的";onTextEdited:root.notesDirty=true }
                        ActionButton { objectName:"quickSaveRunContext";compact:true;text:root.experience && root.experience.contextSaving?"保存中…":"保存备注与分组";enabled:!!root.experience && !root.experience.contextSaving && !root.experience.reportLoading;onClicked:root.experience.saveContext(noteGroup.text,noteText.text) }
                        Column {
                            width:parent.width;spacing:5;visible:!!root.experience && Number((root.experience.report.groupStatistics || {}).count)>0
                            readonly property var stats:root.experience?root.experience.report.groupStatistics || ({}):({})
                            Text { width:parent.width;wrapMode:Text.Wrap;text:"同游戏 · 同组 "+parent.stats.count+" 次 · 平均 "+Number(parent.stats.fps || 0).toFixed(2)+" FPS · 范围 "+Number(parent.stats.minimum || 0).toFixed(2)+"—"+Number(parent.stats.maximum || 0).toFixed(2);color:Theme.ink("#705b82") }
                            Text { width:parent.width;wrapMode:Text.Wrap;text:"标准差 "+Number(parent.stats.standardDeviation || 0).toFixed(2)+" FPS · 波动 "+Number(parent.stats.variation || 0).toFixed(1)+"% · 1% Low均值 "+Number(parent.stats.low || 0).toFixed(2);color:Theme.ink("#9583a7");font.pixelSize:12 }
                        }
                        Text { width:parent.width;wrapMode:Text.Wrap;text:"本地附件，可随时修改；原始测试数据随报告保留。同组统计含未删除的同游戏记录。";color:Theme.ink("#9583a7");font.pixelSize:12 }
                    }
                    Flow {
                        width:parent.width;spacing:12;visible:root.currentTab===0 && (root.values.overlays || []).length>0
                        Repeater {model:root.values.overlays || []
                            Text {required property var modelData;text:modelData.label;color:modelData.color;font.pixelSize:12}}
                        Text {width:parent.width;text:"按各次录制起点对齐；短记录结束后留空。参考报告仅增加曲线，摘要仍属于当前报告。";wrapMode:Text.Wrap;color:Theme.ink("#9583a7");font.pixelSize:11}
                    }
                    GridLayout {
                        width:parent.width; columns:width>=700?(root.currentTab!==0 || root.showDisplayedFps ? 4 : 3):2
                        columnSpacing:12; rowSpacing:12
                        Repeater {
                            model:[{title:"平均原始帧率",value:root.values.fps,unit:"FPS"},
                                {title:"平均显示帧率",value:root.displayedStatistics.available?root.displayedStatistics.average:null,unit:"FPS",displayed:true},
                                {title:"1% Low",value:root.values.low,unit:"FPS"},{title:"P99 帧时间",value:root.values.p99,unit:"ms"}]
                            BusinessCard {
                                id: reportMetric
                                required property var modelData
                                visible:!modelData.displayed || root.currentTab!==0 || root.showDisplayedFps
                                Layout.fillWidth:true; Layout.preferredWidth:1; title:modelData.title; padding:16
                                Row {
                                    spacing:6
                                    Text { text:reportMetric.modelData.value===null || reportMetric.modelData.value===undefined ? "—" : Number(reportMetric.modelData.value).toFixed(2); color:Theme.ink("#7852b4"); font.pixelSize:27; font.bold:true; font.family:"Microsoft YaHei UI" }
                                    Text { text:reportMetric.modelData.unit; color:Theme.ink("#705b82"); font.pixelSize: 12; anchors.bottom:parent.bottom; anchors.bottomMargin:4 }
                                }
                            }
                        }
                    }
                    ReportDiagnostics {
                        width:parent.width;visible:root.currentTab===3
                        diagnostics:root.experience ? root.experience.report.diagnostics || ({}) : ({})
                    }
                    BusinessCard {
                        width:parent.width;visible:root.currentTab===0
                        RowLayout {
                            width:parent.width
                            Text {Layout.fillWidth:true;text:"帧率趋势 · FPS";font.pixelSize:15;font.bold:true;color:Theme.ink("#4f356e")}
                            StyledCheckBox {
                                objectName:"quickShowDisplayedFps"
                                text:"显示插帧后 FPS"
                                visible:!!root.displayedStatistics.available || !!root.values.referenceDisplayedFpsAvailable
                                checked:root.showDisplayedFps
                                onToggled:root.showDisplayedFps=checked
                            }
                            ActionButton {objectName:"quickToggleOverlay_fps";compact:true;text:"叠加"+(root.experience && (root.experience.overlayKinds.fps || []).length?"（"+root.experience.overlayKinds.fps.length+"）":"");enabled:!!root.experience && !!root.experience.currentReportId && !root.experience.reportLoading;onClicked:root.curveOverlayRequested("fps","帧率")}
                            ActionButton {objectName:"quickClearOverlay_fps";compact:true;text:"取消叠加";visible:!!root.experience && (root.experience.overlayKinds.fps || []).length>0;enabled:!!root.experience && !root.experience.reportLoading;onClicked:root.experience.clearCurveOverlay("fps")}
                        }
                        Flow {
                            width:parent.width;spacing:12
                            Text { visible:!selectablePlot.overlays.length; text:"原始 FPS"; color:selectablePlot.lineColor; font.pixelSize:12 }
                            Text { visible:!selectablePlot.overlays.length && selectablePlot.displayedSources.length>0; text:"显示 FPS"; color:selectablePlot.displayedLineColor; font.pixelSize:12 }
                            Repeater {
                                model:selectablePlot.overlays
                                Row {
                                    id:fpsLegend
                                    required property var modelData
                                    readonly property var displayed:selectablePlot.displayedOverlays.find(line=>line.sourceIndex===modelData.sourceIndex)
                                    spacing:6
                                    Text { text:fpsLegend.modelData.label; color:Theme.ink("#705b82"); font.pixelSize:12 }
                                    Text { text:"原始 FPS"; color:fpsLegend.modelData.color; font.pixelSize:12 }
                                    Text { visible:!!fpsLegend.displayed; text:"显示 FPS"; color:fpsLegend.displayed?.color || "transparent"; font.pixelSize:12 }
                                }
                            }
                            Text {
                                readonly property var stats: (root.values.displayedCurve || {}).statistics || ({})
                                visible: root.showDisplayedFps && !!stats.available && stats.generated > 0
                                text: "识别到 "+stats.generated+" 个生成帧"
                                color:Theme.ink("#9583a7"); font.pixelSize:12
                            }
                            Text { visible:root.showDisplayedFps && !selectablePlot.displayedSources.length; text:"此范围无显示帧采样"; color:Theme.ink("#9583a7"); font.pixelSize:12 }
                            Text { visible:root.showDisplayedFps && !!root.values.displaySamplesTruncated; text:"显示帧记录已达到容量上限"; color:Theme.ink("#9b652e"); font.pixelSize:12 }
                        }
                        Text { width:parent.width; text:"在曲线上横向拖动框选，或输入起止秒数。下方区间指标单独重算，上方指标和异常提示保持全场口径。"; wrapMode:Text.Wrap; font.pixelSize:12; color:Theme.ink("#705b82") }
                        QuickFramePlot {
                            id:selectablePlot;objectName:"quickReportSelectablePlot"; width:parent.width; selectionEnabled:!!root.experience && !root.experience.reportLoading
                            curve:root.experience ? root.experience.report.curve || ({points:[],left:0,right:1,upper:60,unit:"FPS",xUnit:"秒"}) : ({})
                            overlays:root.fpsPlotColors(root.values.overlays || [])
                            displayedCurve:root.showDisplayedFps ? root.values.displayedCurve || ({}) : ({})
                            showDisplayedReferences:true
                            displayedOverlays:root.showDisplayedFps ? root.fpsPlotColors(root.values.displayedOverlays || []) : []
                            events:root.experience?(root.experience.report.context || {}).events || []:[]
                            selectionFrom:root.selection.active?Number(root.selection.from):-1
                            selectionTo:root.selection.active?Number(root.selection.to):-1
                            onSelectionCanceled:if(root.experience)root.experience.cancelSelection()
                            onRangeSelected:(fromSeconds,toSeconds)=>{if(root.experience)root.experience.selectRange(fromSeconds,toSeconds)}
                        }
                        Text {
                            objectName:"quickDisplayedFpsSummary"
                            width:parent.width;visible:!selectablePlot.overlays.length && selectablePlot.hasDisplayedReferences
                            text:(root.selection.active?"选区显示 FPS":"全程显示 FPS")+" · "+root.fpsSummary(selectablePlot.displayedCurve.statistics)
                            color:selectablePlot.displayedLineColor;font.pixelSize:12;wrapMode:Text.Wrap
                        }
                        Repeater {
                            model:selectablePlot.overlays
                            Column {
                                id:comparisonRun
                                objectName:"quickFpsComparison_"+modelData.sourceIndex
                                required property var modelData
                                width:parent.width;spacing:3
                                readonly property var matched:(root.values.overlayRecords || []).find(row=>row.label===modelData.label) || ({})
                                readonly property var displayed:selectablePlot.displayedOverlays.find(line=>line.sourceIndex===modelData.sourceIndex)
                                Text {text:comparisonRun.modelData.label;color:Theme.ink("#705b82");font.bold:true;font.pixelSize:12}
                                Flow {
                                    width:parent.width;spacing:12
                                    Text {
                                        text:"原始 FPS · "+root.fpsSummary(comparisonRun.matched.originalStatistics)
                                        width:Math.min(implicitWidth,parent.width);wrapMode:Text.Wrap
                                        color:comparisonRun.modelData.color;font.pixelSize:12
                                    }
                                    Text {
                                        objectName:"quickCompareDisplayedFps_"+comparisonRun.modelData.sourceIndex
                                        visible:root.showDisplayedFps
                                        text:"显示 FPS · "+root.fpsSummary(comparisonRun.matched.displayedStatistics)
                                        width:Math.min(implicitWidth,parent.width);wrapMode:Text.Wrap
                                        color:comparisonRun.displayed?.color || Theme.ink("#705b82");font.pixelSize:12
                                    }
                                }
                            }
                        }
                        ReportRangeControls {
                            width:parent.width
                            reportKey:root.experience?root.experience.currentReportId:""
                            selection:root.selection
                            selecting:selectablePlot.selecting
                            ready:selectablePlot.selectionEnabled
                            onRangeSelected:(fromSeconds,toSeconds)=>root.experience.selectRange(fromSeconds,toSeconds)
                            onSelectionCanceled:{selectablePlot.selecting=false;root.experience.cancelSelection()}
                        }
                    }
                    ReportCurveOverlay {
                        width:parent.width;visible:root.currentTab===2
                        report:root.experience?root.experience.primaryReport:({})
                        loading:!!root.experience && root.experience.reportLoading
                        onRangeSelected:(fromSeconds,toSeconds)=>{if(root.experience)root.experience.selectRange(fromSeconds,toSeconds)}
                        onSelectionCanceled:if(root.experience)root.experience.cancelSelection()
                    }
                    BusinessCard {
                        objectName:"quickRangeAnalysis"; width:parent.width; visible:root.currentTab===0 && !!root.selection.active
                        title:"当前报告选区 · "+Number(root.selection.from || 0).toFixed(3)+"—"+Number(root.selection.to || 0).toFixed(3)+" 秒"
                        GridLayout {
                            width:parent.width; columns:width>=540?(root.showDisplayedFps?4:3):2; columnSpacing:16; rowSpacing:8
                            Repeater {
                                model:[{label:"区间原始 FPS",key:"fps"},{label:"区间显示 FPS",key:"displayedFps"},
                                    {label:"区间1% Low",key:"low"},{label:"区间0.1% Low",key:"zeroLow"}]
                                ColumnLayout {
                                    required property var modelData
                                    visible:modelData.key!=="displayedFps" || root.showDisplayedFps
                                    Layout.fillWidth:true
                                    Text { text:parent.modelData.label; color:Theme.ink("#705b82"); font.pixelSize:12 }
                                    Text {
                                        objectName:parent.modelData.key==="fps"?"quickRangeAverageFps":""
                                        readonly property var displayed: (root.values.displayedCurve || {}).statistics || ({})
                                        text: parent.modelData.key==="displayedFps" ? (displayed.available?Number(displayed.average).toFixed(2):"—")
                                            : root.selection.available?Number(root.selection[parent.modelData.key] || 0).toFixed(2):"—"
                                        color:Theme.ink("#8059b4"); font.pixelSize:24; font.bold:true
                                    }
                                }
                            }
                        }
                        Text { width:parent.width; text:root.selection.available?(root.selection.frames+" 帧 · 帧累计 "+Number(root.selection.frameDuration).toFixed(3)+" 秒 · P95 "+Number(root.selection.p95).toFixed(2)+" ms · P99 "+Number(root.selection.p99).toFixed(2)+" ms"):"选区内没有完整结束的有效帧，请扩大范围。"; wrapMode:Text.Wrap; font.pixelSize:13; color:Theme.ink("#705b82") }
                        Repeater {
                            model:root.selection.hardware || []
                            Column {
                                required property var modelData
                                width:parent.width; spacing:4
                                Text { width:parent.width; text:parent.modelData.device+" · "+parent.modelData.label; wrapMode:Text.Wrap; font.pixelSize:13; color:Theme.ink("#705b82"); textFormat:Text.PlainText }
                                Text { width:parent.width; text:parent.modelData.available?("平均 "+Number(parent.modelData.mean).toFixed(1)+" · 最低 "+Number(parent.modelData.minimum).toFixed(1)+" · 最高 "+Number(parent.modelData.maximum).toFixed(1)+" "+parent.modelData.unit+" · "+parent.modelData.count+" 样本 · 覆盖 "+Math.round(parent.modelData.coverage*100)+"%") : "未采集到有效样本"; wrapMode:Text.Wrap; font.pixelSize:13; color:Theme.ink("#795b91") }
                            }
                        }
                        Text { width:parent.width; text:root.selection.notice || ""; wrapMode:Text.Wrap; font.pixelSize:12; color:Theme.ink("#9583a7") }
                        Text { width:parent.width; text:root.selection.clockNote || ""; wrapMode:Text.Wrap; font.pixelSize:12; color:Theme.ink("#9583a7") }
                        ActionButton { objectName:"quickExportRange"; compact:true; text:"保存区间图片"; enabled:!!root.experience && !root.experience.reportLoading && !!root.selection.available; onClicked:root.experience.exportSelectionImage(root.showDisplayedFps) }
                    }
                    BusinessCard {
                        id:latencyCard; objectName:"quickLatencyReport"
                        width:parent.width; visible:root.currentTab===0 && !!(root.values.latencyStatistics || {}).available
                        title:(root.values.latencyLabel || "延迟")+"趋势 · ms"
                        readonly property var stats:(root.values.latencyCurve || {}).statistics || ({})
                        Text {
                            width:parent.width; wrapMode:Text.Wrap; color:Theme.ink("#705b82"); font.pixelSize:13
                            text:latencyCard.stats.available ? (root.selection.active?"选区平均 ":"平均 ")+Number(latencyCard.stats.average).toFixed(2)+" ms · 最低 "+Number(latencyCard.stats.minimum).toFixed(2)+" ms · 最高 "+Number(latencyCard.stats.maximum).toFixed(2)+" ms" : "选区内无有效延迟采样"
                        }
                        QuickFramePlot {
                            objectName:"quickReportLatencyPlot"
                            width:parent.width; curve:root.values.latencyCurve || ({points:[],left:0,right:1,upper:5,unit:"ms",xUnit:"秒"})
                            lineColor:Theme.ink("#946029"); emptyText:"暂无有效延迟采样"
                        }
                    }
                    Row { spacing:12;visible:root.currentTab===3
                        ActionButton { text:"保存完整报告图片"; primary:true; enabled:root.experience && !root.experience.reportLoading; onClicked:root.experience.exportImage(root.showDisplayedFps) }
                    }
                    BusinessCard {
                        objectName:"quickReportGameSettings"
                        width:parent.width; title:"本次游戏设置"
                        visible:root.currentTab===3 && !!root.experience && (root.experience.report.savedGameSettings || []).length>0
                        Repeater {
                            model:root.experience ? root.experience.report.savedGameSettings || [] : []
                            RowLayout {
                                required property var modelData
                                width:parent.width
                                Text { text:parent.modelData.label; color:Theme.ink("#705b82"); font.pixelSize: 13; Layout.preferredWidth:170; textFormat:Text.PlainText }
                                Text { text:parent.modelData.value; textFormat:Text.PlainText; color:Theme.ink("#795b91"); font.pixelSize: 13; Layout.fillWidth:true; wrapMode:Text.Wrap }
                            }
                        }
                        Text { width:parent.width; text:"测试开始时读取的已保存设置；游戏内未保存的调整可能不同。"; wrapMode:Text.Wrap; color:Theme.ink("#705b82"); font.pixelSize: 12 }
                    }
                    BusinessCard {
                        objectName:"quickReportEnvironmentSnapshot"
                        width:parent.width; title:"测试环境快照"
                        visible:root.currentTab===3 && !!root.experience && (root.experience.report.environmentSnapshot || []).length>0
                        Text { width:parent.width; text:root.experience ? root.experience.report.environmentSummary || "" : ""; wrapMode:Text.Wrap; color:Theme.ink("#795b91"); font.pixelSize:13 }
                        Text { width:parent.width; text:"记录开始时冻结的系统、硬件、显示与电源信息；未获取项保留未知。显示器输出尺寸与游戏渲染分辨率分别记录。"; wrapMode:Text.Wrap; color:Theme.ink("#705b82"); font.pixelSize:12 }
                        ActionButton { compact:true; text:root.environmentExpanded?"收起环境详情":"展开完整环境"; onClicked:root.environmentExpanded=!root.environmentExpanded }
                        Item {
                            width:parent.width; height:root.environmentExpanded?environmentDetails.implicitHeight:0; clip:true
                            Behavior on height { NumberAnimation { duration:180; easing.type:Easing.OutCubic } }
                            Column {
                                id:environmentDetails; width:parent.width; spacing:10
                                Repeater {
                                    model:root.experience ? root.experience.report.environmentSnapshot || [] : []
                                    RowLayout {
                                        required property var modelData
                                        width:parent.width; spacing:14
                                        Text { text:parent.modelData.label; color:Theme.ink("#705b82"); Layout.preferredWidth:170; font.pixelSize:13; wrapMode:Text.Wrap; textFormat:Text.PlainText }
                                        Text { text:parent.modelData.value; color:Theme.ink("#795b91"); Layout.fillWidth:true; font.pixelSize:13; wrapMode:Text.Wrap; textFormat:Text.PlainText }
                                    }
                                }
                            }
                        }
                        Text { width:parent.width; text:"帧生成仅记录已确认的保存配置，不证明运行时已生效；共享显存是系统报告的上限。"; wrapMode:Text.Wrap; color:Theme.ink("#9583a7"); font.pixelSize:12 }
                    }
                    BusinessCard {
                        objectName:"quickTestEventTimeline";width:parent.width;title:"测试事件时间轴";visible:root.currentTab===4
                        Text { width:parent.width;wrapMode:Text.Wrap;text:root.experience && ((root.experience.report.context || {}).events || []).length?"按录制经过时间记录；点击事件查看附近帧率。曲线标记使用该时刻已经累计的帧时间。":"此记录没有事件附件；旧记录不回填事件。";color:Theme.ink("#9583a7");font.pixelSize:12 }
                        ListView {
                            objectName:"quickEventList";width:parent.width;height:Math.min(280,count*42);clip:true;spacing:4;reuseItems:true
                            model:root.experience?(root.experience.report.context || {}).events || []:[]
                            ScrollBar.vertical:StyledScrollBar { }
                            delegate:ActionButton { required property var modelData;compact:true;width:ListView.view.width-12
                                text:Number(modelData.seconds).toFixed(3)+" 秒 · "+modelData.label
                                onClicked:root.experience.selectRange(Math.max(0,Number(modelData.frameSeconds)-2),Math.min(root.experience.report.duration,Number(modelData.frameSeconds)+2)) }
                        }
                    }
                    Text { visible:root.currentTab===4;text:"异常长帧"; color:Theme.ink("#4b3267"); font.bold:true; font.pixelSize:15 }
                    Text { visible:root.currentTab===4;text:"选择一个时间点，查看并分析前后 2 秒的帧率与硬件表现"; color:Theme.ink("#705b82"); font.pixelSize: 12 }
                    Flow { width:parent.width; spacing:8;visible:root.currentTab===4
                        Repeater { model:root.experience?root.experience.report.slow:[]
                            ActionButton {
                                compact:true;required property var modelData
                                text:Number(modelData.time).toFixed(2)+"秒 · "+Number(modelData.ms).toFixed(1)+"ms"
                                onClicked:{root.currentTab=0;root.experience.zoom(Math.max(0,modelData.time-2),modelData.time+2);root.frameTrendRequested()}
                            }
                        }
                    }
                    Text { visible:root.currentTab===1;text:"硬件趋势"; color:Theme.ink("#4b3267"); font.bold:true; font.pixelSize:20 }
                    Text { visible:root.currentTab===1;width:parent.width; text:"按录制经过时间采样；帧率横轴按呈现间隔累计，可能存在少量时间偏差。缺失读数不补零。"; wrapMode:Text.Wrap; color:Theme.ink("#705b82") }
                    Text { visible:root.currentTab===1 && !!parent.values.hardwareTruncated; text:"硬件采样达到容量上限，仅显示已保存的部分。"; color:Theme.ink("#ad652d") }
                    HardwareTrendPlots {
                        width:parent.width;visible:root.currentTab===1
                        overlayActions:true;overlayKinds:root.experience?root.experience.overlayKinds:({});overlayReady:!!root.experience && !!root.experience.currentReportId && !root.experience.reportLoading
                        onOverlayRequested:(key,title)=>root.curveOverlayRequested(key,title)
                        onOverlayCleared:key=>root.experience.clearCurveOverlay(key)
                        plots:root.experience ? root.experience.report.hardwarePlots || [] : []
                        events:root.experience?(root.experience.report.context || {}).events || []:[]
                        emptyText:"此记录未采集这项硬件数据"
                    }
                    Text { visible:root.currentTab===3 && Number(parent.values.comparisonCount || 0)>0; text:"同游戏历史平均 / 上一次（"+Number(parent.values.comparisonCount || 0)+"条基准）"; color:Theme.ink("#4b3267"); font.bold:true }
                    Repeater { model:root.currentTab===3 && root.experience && root.experience.report.comparisonCount>0?root.experience.report.comparisons:[]
                        Text { required property var modelData; width:parent.width; text:modelData.name+"    本次 "+Number(modelData.current).toFixed(2)+"    历史平均 "+Number(modelData.average).toFixed(2)+"    上次 "+Number(modelData.previous).toFixed(2); color:Theme.ink("#6f5685") }
                    }
                    Repeater { model:root.currentTab===3 && root.experience && root.experience.report.comparisonCount>0?root.experience.report.configurations:[]
                        Text { required property var modelData; width:parent.width; text:(modelData.changed?"配置变化 · ":"")+modelData.name+"："+modelData.previous+" → "+modelData.current; wrapMode:Text.Wrap; color:modelData.changed?Theme.ink("#ad652d"):Theme.ink("#9482a3"); font.bold:modelData.changed }
                    }
                    Text { visible:root.currentTab===3;width:parent.width; text:(parent.values.measurement || "")+"\n"+(parent.values.notice || ""); wrapMode:Text.Wrap; color:Theme.ink("#705b82") }

}
