pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// 同场景中文调色板，不再调用缺少Qt翻译文件的原生颜色窗口。
WorkspaceSheet {
    id: root
    objectName: "quickOverlayColorSheet"
    property var bridge: null
    property string controlName: ""
    property color draft: "#8655c9"
    property int alphaPercent: 100
    readonly property bool backgroundColor: controlName === "overlayBackgroundColorButton"
    anchors.centerIn: Overlay.overlay
    width: Math.min(490, Overlay.overlay ? Overlay.overlay.width - 48 : 490)
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic } }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120; easing.type: Easing.InCubic } }
    function choose(name, color) {
        controlName = name; draft = color || "#8655c9"
        alphaPercent = backgroundColor && bridge ? bridge.data.overlayOpacitySpin.value : Math.round(draft.a * 100)
        open()
    }
    function apply() {
        const c = Qt.rgba(draft.r, draft.g, draft.b, alphaPercent / 100)
        if (bridge && bridge.setOverlayColor(controlName, c.toString())) close()
    }
    contentItem: ColumnLayout {
        spacing: 16
        WorkspaceHeading { text: root.backgroundColor ? "背景颜色与透明度" : "文字颜色"; font.pixelSize: 24 }
        Rectangle { Layout.fillWidth: true; height: 56; radius: 11; color: Qt.rgba(root.draft.r, root.draft.g, root.draft.b, root.alphaPercent/100); border.color: Theme.c("#d5c6e6")
            Text { anchors.centerIn: parent; text: root.alphaPercent === 0 ? "完全透明" : "颜色预览"; color: root.draft.hslLightness < .5 && root.alphaPercent > 50 ? Theme.ink("white") : Theme.ink("#5b3b78") }
        }
        RowLayout { spacing: 12
            Repeater { model: ["#171522","#403053","#8655c9","#d5c3ff","#ffffff","#5ce0c3"]
                Button { id: swatch; required property string modelData; Layout.preferredWidth: 40; implicitHeight: 40; Accessible.name: "选择颜色 " + modelData
                    objectName: "overlayColorSwatch_" + modelData.slice(1)
                    hoverEnabled: true; checked: Qt.colorEqual(root.draft, modelData)
                    background: Rectangle { radius: 10; color: swatch.modelData; border.color: Theme.c("#cdbbdc")
                        Rectangle { anchors.fill: parent; anchors.margins: -3; radius: 13; color: "transparent"
                            border.width: swatch.checked || swatch.visualFocus ? 2 : 1
                            border.color: swatch.checked || swatch.visualFocus ? Theme.c("#8655c9") : Theme.c("#cdbbdc")
                            opacity: swatch.checked || swatch.visualFocus || swatch.hovered ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: 120 } }
                        }
                    }
                    contentItem: Text { text: "✓"; opacity: swatch.checked ? 1 : 0; color: swatch.modelData === "#171522" || swatch.modelData === "#403053" || swatch.modelData === "#8655c9" ? "white" : "#4d306c"; font.pixelSize: 18; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                        Behavior on opacity { NumberAnimation { duration: 100 } }
                    }
                    onClicked: root.draft = modelData
                }
            }
        }
        StyledTextField {
            id: hex; Layout.fillWidth: true; text: root.draft.toString(); selectByMouse: true
            placeholderText: "输入颜色值，例如 #8655c9"; color: Theme.ink("#644679")
            onEditingFinished: if (/^#[0-9a-f]{6}$/i.test(text)) root.draft = text; else text = root.draft.toString()
        }
        Repeater {
            model: ["红色","绿色","蓝色"]
            RowLayout {
                required property string modelData; required property int index
                Layout.fillWidth: true
                Text { text: modelData; color: Theme.ink("#886c9d"); Layout.preferredWidth: 40 }
                StyledSlider {
                    Layout.fillWidth: true; from: 0; to: 255; stepSize: 1
                    value: Math.round((parent.index === 0 ? root.draft.r : parent.index === 1 ? root.draft.g : root.draft.b)*255)
                    onMoved: root.draft = Qt.rgba(parent.index === 0 ? value/255 : root.draft.r, parent.index === 1 ? value/255 : root.draft.g, parent.index === 2 ? value/255 : root.draft.b, 1)
                }
            }
        }
        Text { text: "不透明度 " + root.alphaPercent + "%"; color: Theme.ink("#886c9d") }
        StyledSlider { objectName: "overlayColorAlpha"; Layout.fillWidth: true; from: 0; to: 100; stepSize: 1; value: root.alphaPercent; onMoved: root.alphaPercent = value }
        StyledCheckBox { visible: root.backgroundColor; text: "透明背景 · 仅保留文字"; checked: root.alphaPercent === 0; onClicked: root.alphaPercent = checked ? 0 : 72; palette.windowText: Theme.ink("#76538f") }
        RowLayout { Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ActionButton { text: "取消"; onClicked: root.close() }
            ActionButton { objectName: "overlayColorApply"; text: "应用颜色"; primary: true; onClicked: root.apply() }
        }
    }
}
