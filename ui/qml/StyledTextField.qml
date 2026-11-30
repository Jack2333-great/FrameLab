import QtQuick
import QtQuick.Controls.Basic

// 筛选、游戏名称和颜色输入共用焦点/禁用状态，保留标准输入行为。
TextField {
    id: root
    implicitHeight: 40
    font.family: "Microsoft YaHei UI"; font.pixelSize: 13
    color: Theme.ink("#59416f"); placeholderTextColor: Theme.c("#a392b1")
    selectionColor: Theme.c("#e6d7fa"); selectedTextColor: Theme.c("#4e326b")
    selectByMouse: true; leftPadding: 13; rightPadding: 13
    background: Rectangle {
        radius: 10; color: root.enabled ? Theme.c("#ffffff") : Theme.c("#f7f3fa")
        border.width: root.activeFocus ? 2 : 1
        border.color: root.activeFocus ? Theme.c("#a180d2") : root.hovered ? Theme.c("#c9b6df") : Theme.c("#e2d7ed")
    }
}
