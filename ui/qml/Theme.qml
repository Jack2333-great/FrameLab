pragma Singleton
import QtQuick
QtObject {
    property var controller: typeof workspaceSettings !== "undefined" ? workspaceSettings : null
    property int graphicsGeneration: 0
    readonly property bool dark: controller ? controller.darkMode : false
    readonly property color accent: controller ? controller.accentColor : "#916acb"
    function c(value) { return controller ? controller.themeColor(value, false, dark, accent) : value }
    function ink(value) { return controller ? controller.themeColor(value, true, dark, accent) : value }
}
