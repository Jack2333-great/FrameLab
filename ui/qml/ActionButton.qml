import QtQuick
import QtQuick.Controls.Basic

// 所有直接调用业务动作的按钮共用材质；不使用位图或缩放文字来制造立体感。
Button {
    id: root
    property bool primary: false
    property bool compact: false
    property bool quiet: false
    property bool danger: false
    font.family: "Microsoft YaHei UI"
    font.pixelSize: compact ? 12 : 13
    hoverEnabled: true
    padding: compact ? 8 : 12
    horizontalPadding: compact ? 10 : 18
    implicitHeight: compact ? 34 : 42
    implicitWidth: Math.max(compact ? 34 : 108, contentItem.implicitWidth + horizontalPadding * 2)
    // 只移动材质与文字一个像素，不改变布局、命中区域或文字清晰度。
    property real pressOffset: enabled && down ? 1 : 0
    Behavior on pressOffset { NumberAnimation { duration: 90; easing.type: Easing.OutCubic } }
    background: Item {
        transform: Translate { y: root.pressOffset }
        Rectangle {
            x: 0; y: 3; width: parent.width; height: parent.height - 2; radius: 11
            color: root.primary ? Theme.c("#ded2ef") : Theme.c("#eae4ef")
            opacity: root.enabled && !root.quiet && !root.down ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 100 } }
        }
        Rectangle {
            objectName: "actionButtonSurface"
            anchors.fill: parent; radius: 11; antialiasing: true
            border.width: root.activeFocus ? 2 : 1
            border.color: !root.enabled ? Theme.c("#e9e3ee")
                : root.danger ? (Theme.dark ? "#9a4c60" : "#e8a5b3")
                : root.primary ? Theme.c("#7951bd") : root.activeFocus ? Theme.c("#9470cf") : Theme.c("#dcd0eb")
            Behavior on border.color { ColorAnimation { duration: 130 } }
            // 深色表面用实色，避免渐变缓存仍显示切换前的亮色而降低文字对比度。
            color: !root.enabled ? Theme.c("#f2eef6")
                : root.danger ? (Theme.dark ? (root.hovered || root.down ? "#582937" : "#40212b")
                                            : (root.hovered || root.down ? "#fbd8e0" : "#fff0f3"))
                : root.primary ? Theme.c("#7750c1") : root.down || root.checked ? Theme.c("#e0d0f5") : root.hovered ? Theme.c("#eee4fa") : Theme.c("#f6f1fb")
            gradient: Theme.dark || root.danger ? null : lightGradient
            property Gradient lightGradient: Gradient {
                GradientStop { position: 0; color: !root.enabled ? Theme.c("#faf8fc") : root.primary ? (root.down ? Theme.c("#7650b7") : root.hovered ? Theme.c("#ad8be8") : Theme.c("#a07ce0")) : root.down || root.checked ? Theme.c("#e9ddfa") : root.hovered ? Theme.c("#faf5ff") : Theme.c("#ffffff")
                    Behavior on color { ColorAnimation { duration: 120 } }
                }
                GradientStop { position: 1; color: !root.enabled ? Theme.c("#f2eef6") : root.primary ? (root.down ? Theme.c("#6941ac") : root.hovered ? Theme.c("#855dcf") : Theme.c("#7750c1")) : root.down || root.checked ? Theme.c("#e0d0f5") : root.hovered ? Theme.c("#eee4fa") : Theme.c("#f6f1fb")
                    Behavior on color { ColorAnimation { duration: 120 } }
                }
            }
        }
    }
    contentItem: Text {
        transform: Translate { y: root.pressOffset }
        text: root.text; font: root.font
        color: !root.enabled ? Theme.ink("#b3a5c1") : root.danger ? (Theme.dark ? "#ffadc0" : "#a92748")
            : root.primary ? Theme.ink("#ffffff") : Theme.ink("#644489")
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
