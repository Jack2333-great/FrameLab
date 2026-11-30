pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

RowLayout {
    id: root
    spacing: 10
    property string controlPrefix: "quick"
    property string reportKey: ""
    property var selection: ({})
    property bool selecting: false
    property bool ready: true
    property bool canAnalyze: true
    readonly property string rangeKey: selection.active ? selection.from + ":" + selection.to : ""
    signal rangeSelected(real fromSeconds, real toSeconds)
    signal selectionCanceled()

    function syncInputs() {
        if (!rangeStart.activeFocus)
            rangeStart.text = selection.active ? Number(selection.from).toFixed(3) : ""
        if (!rangeEnd.activeFocus)
            rangeEnd.text = selection.active ? Number(selection.to).toFixed(3) : ""
    }
    onRangeKeyChanged: Qt.callLater(syncInputs)
    onReportKeyChanged: Qt.callLater(syncInputs)
    Component.onCompleted: syncInputs()

    StyledTextField {
        id: rangeStart
        objectName: root.controlPrefix + "RangeStart"
        placeholderText: "开始（秒）"
        Layout.fillWidth: true
        validator: DoubleValidator { bottom: 0; decimals: 3; locale: "C" }
    }
    Text { text: "—"; color: Theme.ink("#705b82") }
    StyledTextField {
        id: rangeEnd
        objectName: root.controlPrefix + "RangeEnd"
        placeholderText: "结束（秒）"
        Layout.fillWidth: true
        validator: DoubleValidator { bottom: 0; decimals: 3; locale: "C" }
    }
    ActionButton {
        objectName: root.controlPrefix + "ApplyRange"
        compact: true
        text: "分析选区"
        enabled: root.ready && root.canAnalyze && rangeStart.acceptableInput && rangeEnd.acceptableInput
        onClicked: root.rangeSelected(Number(rangeStart.text), Number(rangeEnd.text))
    }
    ActionButton {
        objectName: root.controlPrefix + "CancelRange"
        compact: true
        text: "取消选区"
        visible: !!root.selection.active || root.selecting
        enabled: root.ready
        onClicked: root.selectionCanceled()
    }
}
