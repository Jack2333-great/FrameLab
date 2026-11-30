pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

RowLayout {
    id: root
    property var bridge: null
    property string controlName: ""
    property string caption: ""
    property string kind: "text"
    readonly property var state: bridge && bridge.data[controlName] ? bridge.data[controlName] : ({})
    spacing: 12
    OverlayColorSheet { id: colorSheet; bridge: root.bridge }
    Text { visible: root.caption.length > 0; text: root.caption; Layout.preferredWidth: 98; color: Theme.ink("#8a769f"); font.family: "Microsoft YaHei UI"; font.pixelSize: 13; wrapMode: Text.Wrap }
    Loader {
        Layout.fillWidth: true
        sourceComponent: root.kind === "check" ? checkEditor : root.kind === "combo" ? comboEditor : root.kind === "spin" ? spinEditor : root.kind === "color" ? colorEditor : textEditor
    }
    Component {
        id: textEditor
        TextField {
            id: input
            objectName: "quick_" + root.controlName
            enabled: !!root.state.enabled
            placeholderText: root.state.placeholder || (root.kind === "key" ? "例如 Ctrl+Shift+F10" : "")
            maximumLength: root.state.maxLength || 160
            font.family: "Microsoft YaHei UI"; font.pixelSize: 13; color: Theme.ink("#503969"); selectByMouse: true
            implicitHeight: 38
            background: Rectangle { radius: 8; color: Theme.c("#ffffff"); border.color: input.activeFocus ? Theme.c("#9a7add") : Theme.c("#e0d7ed") }
            Component.onCompleted: text = root.state.text || ""
            // 采集值刷新不能覆盖正在输入的内容；失去焦点/回车才提交原业务槽。
            Connections { target: root; function onStateChanged() { if (!input.activeFocus) input.text = root.state.text || "" } }
            onEditingFinished: if (root.bridge && !root.bridge.edit(root.controlName, text)) text = root.state.text || ""
            onTextEdited: if (root.bridge && root.controlName === "overlayMetricSearchEdit") root.bridge.edit(root.controlName, text)
        }
    }
    Component {
        id: checkEditor
        CheckBox {
            id: checkbox
            objectName: "quick_" + root.controlName
            text: root.state.text || root.caption; checked: !!root.state.checked; enabled: !!root.state.enabled
            font.family: "Microsoft YaHei UI"; font.pixelSize: 13; palette.windowText: Theme.ink("#695279"); palette.highlight: Theme.c("#8560ce")
            implicitHeight: Math.max(30, contentItem.implicitHeight + 8)
            indicator: Rectangle { x: 0; anchors.verticalCenter: parent.verticalCenter; width: 18; height: 18; radius: 5; color: checkbox.checked ? Theme.c("#8b64ce") : Theme.c("white"); border.color: checkbox.checked ? Theme.c("#8b64ce") : Theme.c("#d4c6e4")
                Text { anchors.centerIn: parent; text: "✓"; visible: checkbox.checked; color: Theme.ink("white"); font.pixelSize: 13 }
            }
            contentItem: Text { text: checkbox.text; leftPadding: 26; verticalAlignment: Text.AlignVCenter; wrapMode: Text.Wrap; color: checkbox.enabled ? Theme.ink("#695279") : Theme.ink("#b9aec5"); font: checkbox.font }
            onClicked: if (root.bridge) root.bridge.edit(root.controlName, checked)
        }
    }
    Component {
        id: comboEditor
        ComboBox {
            id: combo
            objectName: "quick_" + root.controlName
            model: []
            currentIndex: root.state.index === undefined ? -1 : root.state.index
            // QVariantMap 通知并不代表选项变化；字体列表尤其不能每次采样重建。
            function syncOptions() {
                const options = root.state.options || []
                if (JSON.stringify(model) !== JSON.stringify(options)) model = options
            }
            Component.onCompleted: syncOptions()
            Connections { target: root; function onStateChanged() { combo.syncOptions() } }
            enabled: !!root.state.enabled; implicitHeight: 38
            font.family: "Microsoft YaHei UI"; font.pixelSize: 13
            palette.button: Theme.c("#faf7ff"); palette.buttonText: Theme.ink("#695279"); palette.highlight: Theme.c("#8560ce")
            background: Rectangle { radius: 8; color: Theme.c("#faf7ff"); border.color: combo.activeFocus ? Theme.c("#9a7add") : Theme.c("#e0d7ed") }
            indicator: Text { x: combo.width - 25; anchors.verticalCenter: parent.verticalCenter; text: "⌄"; color: Theme.ink("#916eb9"); font.pixelSize: 18 }
            leftPadding: 12; rightPadding: 34
            contentItem: RowLayout {
                spacing: 9
                Image { source: root.state.icons && combo.currentIndex >= 0 ? root.state.icons[combo.currentIndex] || "" : ""; visible: source.toString().length > 0; Layout.preferredWidth: 22; Layout.preferredHeight: 22; fillMode: Image.PreserveAspectFit }
                Text { text: combo.displayText; color: combo.enabled ? Theme.ink("#695279") : Theme.ink("#b9aec5"); font: combo.font; elide: Text.ElideRight; Layout.fillWidth: true; verticalAlignment: Text.AlignVCenter }
            }
            delegate: ItemDelegate {
                id: choice
                required property int index
                required property string modelData
                width: combo.width - 12; height: 44
                highlighted: combo.highlightedIndex === index
                background: Rectangle { radius: 8; color: choice.highlighted ? Theme.c("#eee5fc") : choice.hovered ? Theme.c("#f7f2fc") : "transparent" }
                contentItem: RowLayout {
                    spacing: 10
                    Rectangle {
                        visible: !!root.state.icons; Layout.preferredWidth: 28; Layout.preferredHeight: 28; radius: 7; color: Theme.c("#f5f0fb")
                        Image { anchors.fill: parent; anchors.margins: 3; source: root.state.icons ? root.state.icons[choice.index] || "" : ""; fillMode: Image.PreserveAspectFit }
                        Text { anchors.centerIn: parent; text: "▣"; color: Theme.ink("#b6a0d0"); visible: !root.state.icons || !root.state.icons[choice.index] }
                    }
                    Text { text: choice.modelData; font: combo.font; color: Theme.ink("#624b78"); elide: Text.ElideRight; Layout.fillWidth: true }
                    Text { text: "✓"; color: Theme.ink("#946bce"); visible: combo.currentIndex === choice.index }
                }
            }
            popup: Popup {
                y: combo.height + 5; width: combo.width; padding: 6
                implicitHeight: Math.min(332, list.contentHeight + 12)
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                background: Rectangle { radius: 12; color: Theme.c("white"); border.color: Theme.c("#d9caec"); antialiasing: true }
                contentItem: ListView {
                    id: list; clip: true; implicitHeight: contentHeight
                    model: combo.popup.visible ? combo.delegateModel : null
                    currentIndex: combo.highlightedIndex
                    ScrollIndicator.vertical: ScrollIndicator { }
                }
                enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 100 } }
            }
            onActivated: index => { if (root.bridge) root.bridge.edit(root.controlName, index) }
        }
    }
    Component {
        id: spinEditor
        SpinBox {
            id: spin
            objectName: "quick_" + root.controlName
            from: root.state.minimum || 0; to: root.state.maximum === undefined ? 100 : root.state.maximum
            value: root.state.value || 0; stepSize: root.state.step || 1
            editable: true; enabled: !!root.state.enabled; implicitHeight: 38
            font.family: "Microsoft YaHei UI"; font.pixelSize: 13; palette.buttonText: Theme.ink("#695279"); palette.highlight: Theme.c("#8560ce")
            background: Rectangle { radius: 8; color: Theme.c("#ffffff"); border.color: spin.activeFocus ? Theme.c("#9a7add") : Theme.c("#e0d7ed") }
            up.indicator: Rectangle { x: spin.width - width; width: 32; height: spin.height; radius: 7; color: spin.up.pressed ? Theme.c("#e6d9fa") : Theme.c("#f2ecfa"); Text { anchors.centerIn: parent; text: "+"; color: Theme.ink("#8964b7"); font.pixelSize: 18 } }
            down.indicator: Rectangle { width: 32; height: spin.height; radius: 7; color: spin.down.pressed ? Theme.c("#e6d9fa") : Theme.c("#f2ecfa"); Text { anchors.centerIn: parent; text: "−"; color: Theme.ink("#8964b7"); font.pixelSize: 18 } }
            textFromValue: (value, locale) => Number(value).toLocaleString(locale, 'f', 0) + (root.state.suffix || "")
            valueFromText: (text, locale) => Number.fromLocaleString(locale, text.replace(root.state.suffix || "", ""))
            onValueModified: if (root.bridge) root.bridge.edit(root.controlName, value)
        }
    }
    Component {
        id: colorEditor
        ActionButton { enabled: !!root.state.enabled
            objectName: "quick_" + root.controlName
            onClicked: colorSheet.choose(root.controlName, root.state.color)
            background: Rectangle { radius: 8; color: root.state.color || Theme.c("#eee7ff"); border.color: Theme.c("#c5b5de") }
            contentItem: Text { text: root.state.text || "颜色"; color: root.state.colorText || Theme.ink("#49305f"); horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.family: "Microsoft YaHei UI"; font.pixelSize: 13 }
        }
    }
}
