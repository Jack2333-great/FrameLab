pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 游戏选择仍用轻量弹层；历史和报告已迁到独立测试历史页。
WorkspaceSheet {
    id:root;property var experience:null
    property string candidateProcess:""
    anchors.centerIn:Overlay.overlay
    width:Math.min(760,Overlay.overlay?Overlay.overlay.width-48:760);height:Math.min(650,Overlay.overlay?Overlay.overlay.height-48:650)
    function openPicker(){candidateProcess="";gameName.text="";if(experience)experience.scan();open()}
    contentItem:ColumnLayout {
        spacing:12
        RowLayout {
            Layout.fillWidth:true
            WorkspaceHeading {text:"选择游戏";font.pixelSize:24;Layout.fillWidth:true}
            ActionButton {text:"关闭";compact:true;onClicked:root.close()}
        }
        Text {text:"选择正在运行的游戏，并确认游戏名称。";color:Theme.ink("#705b82")}
        RowLayout {
            Layout.fillWidth:true
            StyledTextField {id:gameName;placeholderText:"确认游戏名称";Layout.fillWidth:true}
            ActionButton {text:root.experience && root.experience.scanning?"扫描中…":"重新扫描";enabled:!!root.experience && !root.experience.scanning;onClicked:root.experience.scan()}
            ActionButton {text:"使用此游戏";primary:true;enabled:gameName.text.trim().length>0 && root.candidateProcess.length>0;onClicked:{root.experience.choose(root.candidateProcess,gameName.text);root.close()}}
        }
        ListView {
            id:gameList
            Layout.fillWidth:true;Layout.fillHeight:true;clip:true;spacing:8
            model:root.experience?root.experience.windows:[]
            ScrollBar.vertical:StyledScrollBar {}
            delegate:Rectangle {
                id:row;required property var modelData
                width:gameList.width-12;height:76;radius:12;color:Theme.c("#ffffff");border.color:root.candidateProcess===modelData.process?Theme.c("#8a60cf"):Theme.c("#e6dff0")
                RowLayout {
                    anchors.fill:parent;anchors.margins:12;spacing:10
                    Image {source:row.modelData.icon || "qrc:/ui/icons/frame-lab-app-32.png";Layout.preferredWidth:32;Layout.preferredHeight:32;fillMode:Image.PreserveAspectFit}
                    ColumnLayout {
                        Layout.fillWidth:true
                        Text {text:row.modelData.title;color:Theme.ink("#4e3869");font.bold:true;font.pixelSize:13;Layout.fillWidth:true;elide:Text.ElideRight;textFormat:Text.PlainText}
                        Text {text:row.modelData.process;color:Theme.ink("#9583a7");font.pixelSize:12;Layout.fillWidth:true;elide:Text.ElideRight;textFormat:Text.PlainText}
                    }
                    ActionButton {text:"选择";compact:true;onClicked:{root.candidateProcess=row.modelData.process;gameName.text=row.modelData.title}}
                }
            }
        }
    }
}
