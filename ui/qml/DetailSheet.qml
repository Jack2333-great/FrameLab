pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 详情与主页面共用场景图：没有另一个文本位图或原生子窗口。
WorkspaceSheet {
    id: sheet
    objectName: "quickDetailSheet"
    property string heading: "这台电脑"
    property string subtitle: "硬件详情 · 只读探测快照"
    property var sections: []
    property bool sectionNavigation: true
    property int activeSection: 0
    anchors.centerIn: Overlay.overlay
    width: Math.min(980, Overlay.overlay ? Overlay.overlay.width - 64 : 980)
    height: Math.min(780, Overlay.overlay ? Overlay.overlay.height - 80 : 780)
    onOpened: { activeSection = 0; detailScroll.contentItem.contentY = 0 }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150 } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 100 } }
    contentItem: ColumnLayout {
        spacing: 18
        RowLayout {
            spacing: 14
            Image { source: "qrc:/ui/icons/frame-lab-app-48.png"; Layout.preferredWidth: 40; Layout.preferredHeight: 40 }
            ColumnLayout {
                spacing: 4; Layout.fillWidth: true
                WorkspaceHeading { text: sheet.heading; font.pixelSize: 24 }
                Text { text: sheet.subtitle; font.family: "Microsoft YaHei UI"; font.pixelSize: 13; color: Theme.ink("#705b82"); Layout.fillWidth: true; wrapMode: Text.Wrap }
            }
            Button {
                objectName: "detailSheetClose"; text: "×"; implicitWidth: 36; implicitHeight: 36
                Accessible.name: "关闭详情"
                background: Rectangle { radius: 10; color: parent.hovered ? Theme.c("#eae2f4") : Theme.c("#f0eaf7") }
                contentItem: Text { text: "×"; color: Theme.ink("#7c6390"); font.pixelSize: 23; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                onClicked: sheet.close()
            }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.c("#e9e0f2") }
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 18
            ScrollView {
                id: sectionScroll
                visible: sheet.sectionNavigation
                Layout.preferredWidth: 172; Layout.fillHeight: true
                clip: true; contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: ViewportScrollBar { viewport: sectionScroll }
                Column {
                    width: parent.width; spacing: 5
                    Repeater {
                        model: sheet.sections
                        Button {
                            required property var modelData
                            required property int index
                            width: 166; height: 42
                            background: Rectangle { radius: 9; color: sheet.activeSection === parent.index ? Theme.c("#eae0fa") : parent.hovered ? Theme.c("#f0eaf7") : "transparent" }
                            contentItem: Text { text: parent.modelData.title; color: sheet.activeSection === parent.index ? Theme.ink("#7951b4") : Theme.ink("#8c789c"); font.family: "Microsoft YaHei UI"; font.pixelSize: 13; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; leftPadding: 10 }
                            onClicked: {
                                sheet.activeSection = index
                                const item = cards.itemAt(index)
                                if (item) detailScroll.contentItem.contentY = Math.min(item.y, Math.max(0, detailScroll.contentItem.contentHeight - detailScroll.height))
                            }
                        }
                    }
                }
            }
            ScrollView {
                id: detailScroll
                objectName: "hardwareDetailsScroll"
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true; contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: ViewportScrollBar { viewport: detailScroll }
                Column {
                    width: detailScroll.availableWidth; spacing: 14
                    Repeater {
                        id: cards
                        model: sheet.sections
                        Rectangle {
                            required property var modelData
                            required property int index
                            width: detailScroll.availableWidth - 12; height: cardBody.implicitHeight + 36
                            radius: 13; color: Theme.c("white"); border.color: Theme.c("#e7def1"); antialiasing: true
                            ColumnLayout {
                                id: cardBody; x: 18; y: 18; width: parent.width - 36; spacing: 12
                                RowLayout {
                                    Rectangle { width: 4; height: 17; radius: 2; color: Theme.c("#a080d8") }
                                    Text { text: cardBody.parent.modelData.title; color: Theme.ink("#725190"); font.family: "Microsoft YaHei UI"; font.pixelSize: 13; font.bold: true; Layout.fillWidth: true; wrapMode: Text.Wrap }
                                    Text { text: String(cardBody.parent.index + 1).padStart(2, "0"); color: Theme.ink("#cec0df"); font.pixelSize: 12 }
                                }
                                TextEdit {
                                    objectName: "hardwareSectionValue"
                                    text: cardBody.parent.modelData.value || "信息暂不可用"
                                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
                                    color: Theme.c("#4d3b60"); selectedTextColor: Theme.c("#4d3b60"); selectionColor: Theme.c("#e6d9fa")
                                    font.family: "Microsoft YaHei UI"; font.pixelSize: 14
                                    Layout.fillWidth: true; textFormat: TextEdit.PlainText
                                }
                            }
                        }
                    }
                }
            }
        }
        Text { text: "本机只读信息 · 不更改测试环境或历史记录"; color: Theme.ink("#705b82"); font.family: "Microsoft YaHei UI"; font.pixelSize: 12 }
    }
}
