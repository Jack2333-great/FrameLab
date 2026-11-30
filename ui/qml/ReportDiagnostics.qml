pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

BusinessCard {
    id: root
    property var diagnostics: ({})
    objectName: "reportDiagnostics"
    title: "性能检查与异常提示"
    Text {
        width: parent.width
        text: root.diagnostics.summary || "暂无可分析的数据"
        textFormat: Text.PlainText; wrapMode: Text.Wrap
        color: Number(root.diagnostics.warnings || 0)>0 ? Theme.ink("#ac5366") : Theme.ink("#79559c")
        font.pixelSize: 16; font.bold: true
    }
    Repeater {
        model: root.diagnostics.alerts || []
        Rectangle {
            id: alert
            required property var modelData
            readonly property bool warning: modelData.level==="warning"
            readonly property bool attention: modelData.level==="attention"
            width: parent.width; height: alertContents.implicitHeight+28; radius: 12
            color: warning ? Theme.c("#fff1f4") : attention ? Theme.c("#fff8ed") : Theme.c("#f5f0fb")
            border.color: warning ? Theme.c("#efd1da") : attention ? Theme.c("#efdfc4") : Theme.c("#e6dbf2")
            ColumnLayout {
                id: alertContents; x: 14; y: 14; width: parent.width-28; spacing: 7
                RowLayout {
                    Layout.fillWidth: true; spacing: 8
                    Rectangle {
                        implicitWidth: badge.implicitWidth+16; implicitHeight: 24; radius: 8
                        color: alert.warning ? Theme.c("#f5dce4") : alert.attention ? Theme.c("#f7e7ca") : Theme.c("#e9def5")
                        Text { id: badge; anchors.centerIn: parent; text: alert.warning ? "重点关注" : alert.attention ? "建议留意" : "采样观察"; color: alert.warning ? Theme.ink("#a44860") : alert.attention ? Theme.ink("#9c6b2e") : Theme.ink("#8862ab"); font.pixelSize: 12 }
                    }
                    Text { text: alert.modelData.title; textFormat: Text.PlainText; color: Theme.ink("#604270"); font.pixelSize: 14; font.bold: true; Layout.fillWidth: true; wrapMode: Text.Wrap }
                }
                Text { visible: text.length>0; text: alert.modelData.device || ""; textFormat: Text.PlainText; color: Theme.ink("#705b82"); font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.Wrap }
                Text { text: alert.modelData.evidence || ""; textFormat: Text.PlainText; color: Theme.ink("#79647f"); font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.Wrap }
                Text { text: alert.modelData.suggestion || ""; textFormat: Text.PlainText; color: Theme.ink("#705b82"); font.pixelSize: 13; Layout.fillWidth: true; wrapMode: Text.Wrap }
            }
        }
    }
    Text { width: parent.width; text: root.diagnostics.note || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: Theme.ink("#705b82"); font.pixelSize: 12 }
    // 详细读数按需展开，避免多个传感器挤占报告摘要。
    ActionButton { id: details; compact: true; property bool expanded: false; text: expanded ? "收起硬件读数" : "查看硬件读数"; onClicked: expanded=!expanded; visible: (root.diagnostics.sensors || []).length>0 }
    Column {
        width: parent.width; visible: details.expanded; spacing: 8
        Repeater {
            model: root.diagnostics.sensors || []
            Text {
                required property var modelData
                width: parent.width; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: Theme.ink("#705b82"); font.pixelSize: 13
                text: modelData.device+" · "+modelData.label+"\n平均 "+Number(modelData.average).toFixed(1)+" / 峰值 "+Number(modelData.peak).toFixed(1)+" "+modelData.unit+" · "+modelData.samples+" 个有效样本"
            }
        }
    }
}
