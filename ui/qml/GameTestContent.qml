pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ScrollView {
    id: root
    property var bridge: null
    property var experience: null
    readonly property var preferences: typeof workspaceSettings!=="undefined"?workspaceSettings:null
    readonly property bool preparing: !!preferences && preferences.recordingPreparing
    property int currentTab: 0
    readonly property var configuration: bridge && bridge.data.gameConfiguration ? bridge.data.gameConfiguration : ({})
    readonly property bool testing: !!experience && experience.busy
    readonly property bool showResult: !testing && !!(bridge && bridge.data.hasResult)
    readonly property bool wide: availableWidth >= 960
    signal chooseGame()
    signal openHistory()
    objectName: "workspaceGameTestContent"
    // 发布版只有内置采集组件；来源与路径仅给显式开发构建调试使用。
    readonly property bool developmentCapture: !!(bridge && bridge.data.sourceModeCombo
        && bridge.data.sourceModeCombo.options.length > 1)
    clip: true; padding: 28; contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: ViewportScrollBar { viewport: root }
    onCurrentTabChanged: Qt.callLater(function() { if(root.contentItem) root.contentItem.contentY=0 })
    Column {
        width: root.availableWidth; spacing: 16
        RowLayout {
            width: parent.width
            WorkspaceHeading { text: "性能测试"; Layout.fillWidth: true }
            ActionButton { objectName: "quickTestHistory"; text: "测试历史 ↗"; quiet: true; onClicked: root.openHistory() }
        }
        Text { objectName: "quickTestIntroduction"; width: parent.width; text: "选定游戏后开始记录，退出游戏自动保存并生成报告。"; color: Theme.ink("#705b82"); font.pixelSize: 13; wrapMode: Text.Wrap }
        Text { objectName:"quickRecordingHint"; width:parent.width; text:root.preferences?root.preferences.recordingHint:""; color:Theme.ink("#8059b4"); font.pixelSize:13; wrapMode:Text.Wrap }
        WorkspaceTabs {
            controlPrefix: "quickTestTab_"
            labels: ["测试概览", "硬件趋势", "游戏配置"]
            currentIndex: root.currentTab
            onActivated: index => root.currentTab = index
        }
        BusinessCard {
            objectName:"quickDraftRunContext";width:parent.width;title:"本次备注与分组";visible:root.currentTab===0
            RowLayout {
                width:parent.width
                StyledTextField { objectName:"quickDraftRunGroup";Layout.preferredWidth:220;maximumLength:80;placeholderText:"分组（可选）";enabled:!root.testing && !root.preparing;text:root.experience?root.experience.draftGroup:"";onTextEdited:if(root.experience)root.experience.draftGroup=text }
                StyledTextField { objectName:"quickDraftRunNotes";Layout.fillWidth:true;maximumLength:4000;placeholderText:"地图、场景或测试目的（可选）";enabled:!root.testing && !root.preparing;text:root.experience?root.experience.draftNotes:"";onTextEdited:if(root.experience)root.experience.draftNotes=text }
            }
        }
        // 三页共用同一组操作，切页不会重建采集器或更换测试目标。
        BusinessCard {
            objectName: "quickTestControlCard"
            width: parent.width
            RowLayout {
                width: parent.width; spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true; Layout.minimumWidth: 80; spacing: 5
                    Text { text: "本次测试"; color: Theme.ink("#705b82"); font.pixelSize: 12 }
                    Text {
                        objectName: "quickTestTarget"
                        text: root.experience && root.experience.target.length>0 ? root.experience.target : "尚未选择游戏"
                        color: Theme.ink("#4f356e"); font.family: "Microsoft YaHei UI"; font.pixelSize: 19; font.bold: true
                        Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText
                    }
                }
                ActionButton {
                    objectName: "quickChooseTestGame"; text: root.experience && root.experience.target.length>0 ? "更换游戏" : "选择游戏"
                    enabled: !!root.experience && !root.testing && !root.preparing; onClicked: root.chooseGame()
                }
                ActionButton {
                    objectName: "quickStartPerformanceTest"; primary: true; text: "开始性能测试"; visible: !root.testing && !root.preparing
                    enabled: !!root.experience && root.experience.target.length>0; onClicked: root.experience.start()
                }
                ActionButton { objectName:"quickCancelRecordingCountdown"; text:"取消倒计时"; visible:root.preparing; onClicked:if(root.preferences)root.preferences.cancelRecordingPreparation() }
                ActionButton {
                    objectName: "quickStopPerformanceTest"; text: "结束本次测试"; primary: true; visible: root.testing
                    onClicked: if(root.experience) root.experience.stop()
                }
            }
            BusinessLabel {
                width: parent.width; bridge: root.bridge; controlName: "captureHintLabel"
                objectName: "quickPerformanceTestStatus"
                textOverride: root.experience ? root.experience.state : ""
                visible: !!state.error || details.length>0 || (root.currentTab!==0 && (root.testing || root.showResult))
            }
        }
        GridLayout {
            objectName: "quickTestOverview"
            visible: root.currentTab===0
            width: parent.width; columns: root.wide ? 2 : 1
            columnSpacing: 20; rowSpacing: 18
            Column {
                objectName: "quickTestLiveColumn"
                Layout.fillWidth: true; Layout.preferredWidth: root.wide ? 1.6 : 1; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop
                spacing: 18
                RowLayout {
                    width: parent.width; spacing: 10
                    Repeater {
                        model: [
                            {live:"averageFpsValueLabel",result:"resultAverageFpsValue",title:"平均原始 FPS"},
                            {live:"onePercentLowValueLabel",result:"resultOnePercentLowValue",title:"1% Low FPS"},
                            {live:"frameTimeValueLabel",result:"resultAverageFrameTimeValue",title:"平均帧时间"}]
                        BusinessCard {
                            id: statisticCard
                            required property var modelData
                            Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0
                            title: modelData.live==="frameTimeValueLabel" && !root.showResult ? "当前帧时间" : modelData.title; padding: 14
                            BusinessLabel {
                                width: parent.width; bridge: root.bridge
                                controlName: root.showResult ? statisticCard.modelData.result : statisticCard.modelData.live
                                font.pixelSize: 25; font.bold: true; color: Theme.ink("#7350b0")
                            }
                        }
                    }
                }
                BusinessCard {
                    objectName: "quickTestFrameCard"
                    width: parent.width; title: "帧率趋势"
                    Flow {
                        width:parent.width;spacing:12
                        Text {text:"原始 FPS";color:liveFramePlot.lineColor;font.pixelSize:12}
                        Text {visible:liveFramePlot.displayedSources.length>0;text:"显示 FPS";color:liveFramePlot.displayedLineColor;font.pixelSize:12}
                    }
                    QuickFramePlot {
                        id: liveFramePlot
                        width: parent.width; height: 205
                        curve: root.bridge && root.bridge.data.curve ? root.bridge.data.curve : ({points:[],left:0,right:120,upper:60})
                        displayedCurve: root.bridge && root.bridge.data.displayedCurve ? root.bridge.data.displayedCurve : ({})
                        showDisplayedReferences: true
                        emptyText: "开始测试后显示游戏帧率"
                    }
                    Flow {
                        width:parent.width;spacing:12
                        Text {
                            readonly property var stats:(liveFramePlot.displayedCurve.statistics || ({}))
                            visible:!!stats.available
                            text:visible?"显示 FPS · 最高 "+Number(stats.maximum).toFixed(2)+" · 最低 "+Number(stats.minimum).toFixed(2)+" · 平均 "+Number(stats.average).toFixed(2):""
                            width:Math.min(implicitWidth,parent.width);wrapMode:Text.Wrap
                            color:liveFramePlot.displayedLineColor;font.pixelSize:12
                        }
                    }
                    Text { width: parent.width; text: "最近 120 个原始帧 · 完整曲线保存在测试报告中"; wrapMode: Text.Wrap; color: Theme.ink("#705b82"); font.pixelSize: 12 }
                }
            }
            BusinessCard {
                objectName: "quickTestSessionCard"
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop
                title: root.showResult ? "本次结果" : root.testing ? "记录进度" : "测试准备"
                BusinessLabel { width: parent.width; bridge: root.bridge; controlName: "benchmarkProgressLabel"; visible: root.testing }
                ProgressBar {
                    id: benchmarkProgress
                    readonly property var progress: root.bridge && root.bridge.data.benchmarkProgressBar ? root.bridge.data.benchmarkProgressBar : ({})
                    width: parent.width; from: 0; to: 100; value: progress.value || 0
                    visible: root.testing && !!progress.shown; implicitHeight: 8
                    background: Rectangle { implicitHeight: 8; radius: 4; color: Theme.c("#eee5f7") }
                    contentItem: Item { Rectangle { width: benchmarkProgress.visualPosition*parent.width; height: parent.height; radius: 4; color: Theme.c("#8860c5") } }
                }
                Text {
                    visible: !root.showResult; width: parent.width
                    text: root.testing ? "游戏退出时自动结束，也可随时点击上方按钮保存。" : "在“游戏配置”中确认画质与测试环境后，即可开始记录。"
                    wrapMode: Text.Wrap; color: Theme.ink("#705b82"); font.pixelSize: 13
                }
                Column {
                    width: parent.width; spacing: 14; visible: root.showResult
                    Repeater {
                        model: [["平均显示 FPS","resultDisplayedFpsValue"],["最低显示 FPS","resultDisplayedMinFpsValue"],
                            ["最高显示 FPS","resultDisplayedMaxFpsValue"],["测试时长","resultDurationValue"],
                            ["有效帧数","resultFrameCountValue"],["0.1% Low FPS","resultZeroPointOnePercentLowValue"]]
                        RowLayout {
                            id: summaryRow
                            required property var modelData
                            width: parent.width
                            Text { text: summaryRow.modelData[0]; color: Theme.ink("#705b82"); font.pixelSize: 13; Layout.fillWidth: true }
                            BusinessLabel {
                                bridge: root.bridge; controlName: summaryRow.modelData[1]
                                textOverride: state.text ? state.text.replace(/^.*?[·•]\s*/, "") : ""
                                color: Theme.ink("#59426f"); font.bold: true
                            }
                        }
                    }
                    ActionButton {
                        objectName: "quickCurrentTestReport"; width: parent.width; text: "查看完整报告 ↗"; primary: true
                        enabled: !!root.experience && !root.testing; onClicked: root.experience.showCurrentReport()
                    }
                    Flow {
                        width: parent.width; spacing: 8
                        BusinessButton { bridge: root.bridge; controlName: "exportCsvButton" }
                    }
                }
            }
        }
        Column {
            objectName: "quickTestHardwarePage"; width: parent.width; spacing: 14; visible: root.currentTab===1
            Text { width: parent.width; text: "最近 120 秒 · 切换设备查看不同传感器，缺失读数留空。"; wrapMode: Text.Wrap; color: Theme.ink("#705b82"); font.pixelSize: 13 }
            HardwareTrendPlots {
                objectName: "quickTestHardwarePlots"; width: parent.width
                plots: root.bridge && root.bridge.data.hardwarePlots && root.bridge.data.hardwarePlots.length ? root.bridge.data.hardwarePlots : [
                    {group:"cpuLoad",title:"CPU 占用率",unit:"%"},{group:"gpuLoad",title:"GPU 占用率",unit:"%"},
                    {group:"vram",title:"专用显存占用",unit:"MiB"},{group:"temperature",title:"温度",unit:"°C"},{group:"clock",title:"频率",unit:"MHz"},
                    {group:"power",title:"功耗",unit:"W"},{group:"voltage",title:"核心电压",unit:"V"}]
            }
        }
        GridLayout {
            objectName: "quickTestConfigurationPage"; visible: root.currentTab===2
            width: parent.width; columns: root.wide ? 2 : 1; columnSpacing: 20; rowSpacing: 18
            BusinessCard {
                objectName: "quickGameConfigurationCard"
                Layout.fillWidth: true; Layout.preferredWidth: root.wide ? 1.4 : 1; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop
                title: "游戏画面设置"
                RowLayout {
                    width: parent.width; spacing: 10
                    Rectangle {
                        implicitWidth: configurationState.implicitWidth+20; implicitHeight: 28; radius: 8
                        color: root.configuration.pending ? Theme.c("#eee4fc") : root.configuration.status==="已读取" ? Theme.c("#e7f2ed") : Theme.c("#f1edf5")
                        Text { id: configurationState; anchors.centerIn: parent; text: root.configuration.status || "等待选择"
                            color: root.configuration.status==="已读取" ? Theme.ink("#4b8069") : Theme.ink("#82629d"); font.pixelSize: 13 }
                    }
                    Item { Layout.fillWidth: true }
                    BusinessButton { compact: true; bridge: root.bridge; controlName: "detectGameConfigurationButton"; text: "重新识别" }
                }
                GridLayout {
                    width: parent.width; columns: 2; columnSpacing: 10; rowSpacing: 10
                    Repeater {
                        model: root.configuration.rows || []
                        Rectangle {
                            id: configurationValue
                            required property var modelData
                            objectName: "quickGameConfiguration_"+modelData.label
                            Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0; implicitHeight: root.configuration.detailed ? 80 : 84
                            radius: 10; color: Theme.c("#f7f2fc"); border.color: Theme.c("#eee5f6")
                            Text { x: 12; y: 10; width: parent.width-24; height: root.configuration.detailed ? 32 : 18; text: configurationValue.modelData.label; color: Theme.ink("#705b82"); font.pixelSize: 12; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight }
                            Text { x: 12; y: root.configuration.detailed ? 48 : 30; width: parent.width-24; text: configurationValue.modelData.value; textFormat: Text.PlainText
                                color: configurationValue.modelData.origin==="未获取" ? Theme.ink("#705b82") : Theme.ink("#63467e"); font.pixelSize: 15; font.bold: true; elide: Text.ElideRight }
                            Text { x: 12; y: 58; width: parent.width-24; visible: !root.configuration.detailed && configurationValue.modelData.origin!=="未获取"; text: configurationValue.modelData.origin; color: Theme.ink("#705b82"); font.pixelSize: 12; elide: Text.ElideRight }
                        }
                    }
                }
                Text { width: parent.width; text: root.configuration.notes || "选择游戏后自动读取，测试时保存本次配置。"; wrapMode: Text.Wrap; color: Theme.ink("#705b82"); font.pixelSize: 12 }
            }
            Column {
                Layout.fillWidth: true; Layout.preferredWidth: 1; Layout.minimumWidth: 0; Layout.alignment: Qt.AlignTop; spacing: 18
                BusinessCard {
                    objectName: "quickTestEnvironmentCard"; width: parent.width; title: "测试环境"
                    Repeater {
                        model: [["处理器","cpu"],["显卡","gpu"]]
                        Column {
                            id: environmentRow
                            required property var modelData
                            width: parent.width; spacing: 5
                            Text { text: environmentRow.modelData[0]; color: Theme.ink("#705b82"); font.pixelSize: 12 }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                text: root.bridge && root.bridge.data.testEnvironment ? root.bridge.data.testEnvironment[environmentRow.modelData[1]] || "未获取" : "未获取"
                                color: Theme.ink("#59426f"); font.pixelSize: 14
                            }
                        }
                    }
                    BusinessButton { bridge: root.bridge; controlName: "editEnvironmentButton"; text: "调整测试环境" }
                }
                BusinessCard {
                    objectName: "quickGameConfigurationDetails"; width: parent.width; title: root.configuration.detailed ? "驱动附加设置" : "更多画质设置"
                    visible: (root.configuration.details || []).length>0
                    Column {
                        width: parent.width; spacing: 12
                        Repeater {
                            model: root.configuration.details || []
                            Column {
                                id: settingRow
                                required property var modelData
                                width: parent.width; spacing: 4
                                Text { width: parent.width; text: settingRow.modelData.label; color: Theme.ink("#705b82"); font.pixelSize: 12; wrapMode: Text.Wrap }
                                Text { width: parent.width; text: settingRow.modelData.value; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: Theme.ink("#59426f"); font.pixelSize: 14 }
                            }
                        }
                    }
                }
            }
        }
        // 开发工具仅显式开发构建可见，正式玩家流程不暴露来源和组件路径。
        BusinessCard {
            visible: root.currentTab===0 && root.developmentCapture
            width: parent.width; title: "开发采集控制"
            RowLayout {
                width: parent.width
                BusinessField { bridge: root.bridge; controlName: "sourceModeCombo"; kind: "combo"; Layout.preferredWidth: 165 }
                BusinessField { bridge: root.bridge; controlName: "processNameEdit"; caption: "目标进程"; Layout.fillWidth: true }
                BusinessButton { bridge: root.bridge; controlName: "startCaptureButton" }
                BusinessButton { bridge: root.bridge; controlName: "stopCaptureButton" }
            }
            RowLayout {
                width: parent.width
                BusinessField { bridge: root.bridge; controlName: "presentMonPathEdit"; caption: "PresentMon"; Layout.fillWidth: true }
                BusinessButton { bridge: root.bridge; controlName: "browsePresentMonButton"; fallback: "浏览…" }
            }
            RowLayout {
                BusinessButton { bridge: root.bridge; controlName: "startBenchmarkButton" }
                BusinessButton { bridge: root.bridge; controlName: "stopBenchmarkButton" }
            }
            BusinessLabel { width: parent.width; bridge: root.bridge; controlName: "captureStateLabel" }
        }
    }
}
