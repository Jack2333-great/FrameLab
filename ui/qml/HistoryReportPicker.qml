pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 报告选择和参考选择共用有界摘要分页，只有选中的报告才加载完整帧。
WorkspaceSheet {
    id:root;objectName:"quickHistoryReportPicker"
    property var experience:null
    property bool referenceMode:false
    property bool curveMode:false
    property string curveKey:""
    property string curveTitle:""
    property var draftIds:[]
    parent:Overlay.overlay
    width:Math.min(700,parent?parent.width-48:700);height:Math.min(620,parent?parent.height-72:620)
    x:parent?parent.width-width-24:0;y:parent?Math.min(90,parent.height-height-24):0
    function openReports(){filterTimer.stop();referenceMode=false;curveMode=false;search.text="";configuration.text="";dates.currentIndex=0;groups.currentIndex=0;if(experience)experience.browseReports();open()}
    function openReferences(){filterTimer.stop();referenceMode=true;curveMode=false;if(experience)experience.browseReferences();open()}
    function openCurve(key,title){filterTimer.stop();referenceMode=true;curveMode=true;curveKey=key;curveTitle=title;draftIds=experience?experience.curveReferences(key):[];if(experience)experience.browseReferences();open()}
    function toggleDraft(id){draftIds=draftIds.includes(id)?draftIds.filter(value=>value!==id):draftIds.concat([id])}
    onClosed:filterTimer.stop()
    function selected(id){return curveMode?draftIds.includes(id):!!experience && !!experience.overlayKinds && experience.reportFullyOverlaid(id)}
    Timer {id:filterTimer;interval:200;onTriggered:if(root.experience)root.experience.filter(search.text,configuration.text,dates.currentIndex===0?0:dates.currentIndex===1?7:30,groups.currentIndex>0?groups.currentText:"")}
    contentItem:ColumnLayout {
        spacing:12
        RowLayout {
            Layout.fillWidth:true
            WorkspaceHeading {text:root.curveMode?root.curveTitle+" · 选择叠加报告":root.referenceMode?"同游戏参考报告":"选择测试报告";font.pixelSize:24;Layout.fillWidth:true}
            ActionButton {objectName:"quickCloseReportPicker";text:root.curveMode?"取消":"完成";compact:true;onClicked:root.close()}
        }
        Text {Layout.fillWidth:true;wrapMode:Text.Wrap;text:root.curveMode?"勾选一份或多份报告，确认后仅更新当前指标；其他曲线保持原样。":root.referenceMode?"每份报告右侧的叠加会将各项曲线分别加入对应图表；取消叠加会从各图中移除该报告。":"按时间从新到旧排列，选择后直接显示报告。";font.pixelSize:12;color:Theme.ink("#9583a7")}
        RowLayout {
            visible:!root.referenceMode;Layout.fillWidth:true
            StyledTextField {id:search;Layout.fillWidth:true;placeholderText:"游戏名称";onTextEdited:filterTimer.restart()}
            StyledTextField {id:configuration;Layout.fillWidth:true;placeholderText:"配置 / 分辨率";onTextEdited:filterTimer.restart()}
            StyledComboBox {id:dates;Layout.preferredWidth:130;model:["全部日期","最近7天","最近30天"];onActivated:filterTimer.restart()}
        }
        RowLayout {
            visible:!root.referenceMode;Layout.fillWidth:true
            Text {text:"分组";color:Theme.ink("#705b82")}
            StyledComboBox {id:groups;objectName:"quickHistoryGroupFilter";Layout.fillWidth:true;model:["全部分组"].concat(root.experience?root.experience.groups:[]);onActivated:filterTimer.restart()}
        }
        RowLayout {
            visible:!!root.experience && root.experience.historyLoading
            BusyIndicator {running:parent.visible;Layout.preferredWidth:24;Layout.preferredHeight:24}
            Text {text:"正在读取报告目录…";color:Theme.ink("#705b82")}
        }
        ListView {
            id:reportList
            Layout.fillWidth:true;Layout.fillHeight:true;spacing:8;clip:true;reuseItems:true
            model:root.experience?root.experience.history:[]
            ScrollBar.vertical:StyledScrollBar {}
            delegate:Rectangle {
                id:row;required property var modelData
                width:reportList.width-12;height:76;radius:12;color:Theme.c("#ffffff");border.color:Theme.c("#e6dff0")
                readonly property bool current:!!root.experience && modelData.id===root.experience.currentReportId
                RowLayout {
                    anchors.fill:parent;anchors.margins:12;spacing:10
                    StyledCheckBox {
                        objectName:"quickReferenceCheck_"+row.modelData.id
                        visible:root.curveMode && !row.current;checked:root.selected(row.modelData.id)
                        enabled:!root.experience.reportLoading
                        onToggled:root.toggleDraft(row.modelData.id)
                    }
                    ActionButton {
                        objectName:(root.curveMode?"quickCurveReport_":root.referenceMode?"quickReferenceLabel_":"quickPickReport_")+row.modelData.id
                        quiet:true;Layout.fillWidth:true;Layout.fillHeight:true
                        enabled:!root.experience.reportLoading && (root.referenceMode?!row.current:!root.experience.trashMode)
                        contentItem:Column {
                            spacing:6
                            Text {width:parent.width;text:row.modelData.game+" · "+row.modelData.when+(row.current?"  当前报告":"");font.bold:true;font.pixelSize:13;elide:Text.ElideRight;color:Theme.ink("#4e3869");textFormat:Text.PlainText}
                            Text {width:parent.width;text:Number(row.modelData.fps).toFixed(2)+" FPS · "+row.modelData.configuration+" · "+((row.modelData.context || {}).group || "未分组");font.pixelSize:12;elide:Text.ElideRight;color:Theme.ink("#9583a7");textFormat:Text.PlainText}
                        }
                        onClicked:if(root.curveMode)root.toggleDraft(row.modelData.id);else if(!root.referenceMode){root.experience.showReport(row.modelData.id);root.close()}
                    }
                    ActionButton {
                        objectName:"quickReferenceReport_"+row.modelData.id
                        visible:root.referenceMode && !root.curveMode && !row.current;compact:true
                        text:root.selected(row.modelData.id)?"取消叠加":"叠加"
                        enabled:!!root.experience && !root.experience.reportLoading
                        onClicked:root.experience.setReferenceChecked(row.modelData.id,!root.selected(row.modelData.id))
                    }
                    ActionButton {
                        visible:!root.referenceMode;compact:true;text:root.experience && root.experience.trashMode?"恢复":"删除"
                        onClicked:if(root.experience.trashMode)root.experience.restore(row.modelData.id);else{deleteConfirm.recordId=row.modelData.id;deleteConfirm.open()}
                    }
                }
            }
            Text {anchors.centerIn:parent;visible:parent.count===0 && !!root.experience && !root.experience.historyLoading;text:"没有符合条件的报告";color:Theme.ink("#9583a7")}
        }
        RowLayout {
            Layout.fillWidth:true
            Text {visible:root.curveMode;text:"已选 "+root.draftIds.length+" 份参考报告";color:Theme.ink("#705b82")}
            ActionButton {compact:true;visible:!root.referenceMode;text:root.experience && root.experience.trashMode?"回到报告":"回收站";onClicked:root.experience.refresh(!root.experience.trashMode)}
            Item {Layout.fillWidth:true}
            ActionButton {compact:true;text:"上一页";enabled:!!root.experience && root.experience.page>0;onClicked:root.experience.turnPage(root.experience.page-1)}
            Text {text:root.experience?(root.experience.page+1)+" / "+Math.max(1,Math.ceil(root.experience.total/20)):"";color:Theme.ink("#9583a7")}
            ActionButton {compact:true;text:"下一页";enabled:!!root.experience && (root.experience.page+1)*20<root.experience.total;onClicked:root.experience.turnPage(root.experience.page+1)}
            ActionButton {objectName:"quickConfirmCurveOverlay";visible:root.curveMode;compact:true;primary:true;text:"确认叠加";enabled:!!root.experience && !root.experience.reportLoading;onClicked:if(root.experience.setCurveReferences(root.curveKey,root.draftIds))root.close()}
        }
    }
    Dialog {
        id:deleteConfirm;property string recordId:"";anchors.centerIn:Overlay.overlay;modal:true;padding:24
        title:"移到本地回收站？"
        background:Rectangle {radius:18;color:Theme.c("#fcfaff");border.color:Theme.c("#ded1ed")}
        Text {text:"记录可以恢复，不会删除服务器副本。";color:Theme.ink("#705b82")}
        header:Text {text:deleteConfirm.title;padding:24;bottomPadding:8;color:Theme.ink("#4f356e");font.pixelSize:20;font.bold:true}
        footer:DialogButtonBox {
            padding:16;spacing:10;background:Item {}
            ActionButton {text:"取消";DialogButtonBox.buttonRole:DialogButtonBox.RejectRole}
            ActionButton {text:"移到回收站";primary:true;DialogButtonBox.buttonRole:DialogButtonBox.AcceptRole}
        }
        onAccepted:root.experience.remove(recordId)
    }
}
