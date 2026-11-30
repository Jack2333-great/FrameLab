pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id:root;objectName:"workspaceHistoryContent"
    property var experience:null
    property var windowController:null
    readonly property var primary:experience?experience.primaryReport:({})
    onVisibleChanged:if(visible && experience)experience.enterHistory()
    ColumnLayout {
        anchors.fill:parent;anchors.margins:28;spacing:16
        RowLayout {
            Layout.fillWidth:true;spacing:12
            WorkspaceHeading {text:"测试历史";Layout.fillWidth:true}
            ActionButton {
                id:reportChooser;objectName:"quickChooseCurrentReport"
                Layout.preferredWidth:Math.min(340,root.width*.34)
                text:root.primary.game?root.primary.game+" · "+root.primary.when+" ▾":"选择报告 ▾"
                onClicked:picker.openReports()
                ToolTip.visible:hovered;ToolTip.delay:500;ToolTip.text:text
            }
            ActionButton {objectName:"quickChooseReferenceReports";text:"对比";enabled:!!root.experience && !!root.primary.id && !root.experience.reportLoading;onClicked:picker.openReferences()}
        }
        RowLayout {
            Layout.fillWidth:true;spacing:8
            WorkspaceTabs {
                controlPrefix:"quickReportTab_"
                labels:["帧率趋势","硬件趋势","指标对照","测试详情","事件时间轴"]
                currentIndex:reportView.currentTab
                onActivated:index=>reportView.currentTab=index
            }
            Item {Layout.fillWidth:true}
            Text {visible:!!root.primary.id;text:"当前报告摘要";color:Theme.ink("#9583a7");font.pixelSize:12}
        }
        RowLayout {
            visible:!!root.experience && root.experience.reportLoading
            BusyIndicator {running:parent.visible;Layout.preferredWidth:26;Layout.preferredHeight:26}
            Text {text:"正在后台读取和分析报告…";color:Theme.ink("#705b82")}
        }
        ScrollView {
            id:historyScroll
            objectName:"playerReportScroll";Layout.fillWidth:true;Layout.fillHeight:true
            clip:true;contentWidth:availableWidth
            ScrollBar.horizontal.policy:ScrollBar.AlwaysOff
            ScrollBar.vertical:ViewportScrollBar { viewport:historyScroll }
            BenchmarkReportContent {
                id:reportView;objectName:"quickHistoryReportView";width:parent.width;experience:root.experience;visible:!!root.primary.id
                onCurveOverlayRequested:(key,title)=>picker.openCurve(key,title)
                onFrameTrendRequested:Qt.callLater(function(){if(historyScroll.contentItem)historyScroll.contentItem.contentY=0})
            }
        }
    }
    Column {
        anchors.centerIn:parent;spacing:16;visible:!!root.experience && !root.experience.reportLoading && !root.experience.historyLoading && !root.primary.id
        Text {anchors.horizontalCenter:parent.horizontalCenter;text:"暂无测试报告";font.pixelSize:22;color:Theme.ink("#705b82")}
        Text {text:"完成一次性能测试后，最新报告会自动显示在这里。";color:Theme.ink("#9583a7")}
        ActionButton {anchors.horizontalCenter:parent.horizontalCenter;text:"开始性能测试";onClicked:if(root.windowController)root.windowController.navigate(1)}
    }
    HistoryReportPicker {id:picker;experience:root.experience}
}
