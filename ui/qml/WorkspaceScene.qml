pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

// 地板、顶栏、侧栏、圆角和主页直接属于这一棵场景树，尺寸立即绑定窗口。
Rectangle {
    id: root
    color: Theme.c("#f8eff3")
    // 地板立即跟随窗口扩展，只有静态浅色渐变，不给整个页面加缩放/离屏层。
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: Theme.c("#f8eff3") }
        GradientStop { position: 0.5; color: Theme.c("#faf9fb") }
        GradientStop { position: 1; color: Theme.c("#f8eff3") }
    }
    function floorAt(position) {
        const edge = Math.abs(2 * Math.max(0, Math.min(1, position)) - 1)
        const a=Theme.c("#faf9fb"), b=Theme.c("#f8eff3")
        return Qt.rgba(a.r+(b.r-a.r)*edge,a.g+(b.g-a.g)*edge,a.b+(b.b-a.b)*edge,1)
    }
    width: 1280; height: 840
    property var windowController: null
    property var homeSnapshot: null
    property var homeActions: null
    property var businessBridge: null
    property var playerExperience: null
    function recoverGraphics() { Theme.graphicsGeneration++ }
    function openPlayerHistory(game) { if(root.playerExperience)root.playerExperience.openHistory(game || "");if(root.windowController)root.windowController.navigate(5) }
    PlayerSheet { id:playerSheet; objectName: "quickPlayerSheet"; experience:root.playerExperience }
    Connections { target:root.playerExperience; function onMessage(text){root.showToast(text)} }
    property bool sidebarVisible: true
    // 只对用户展开/收起的进度做动画，拖动窗口大小仍由原有几何绑定立即响应。
    // 侧栏和工作面共用同一进度，反向连点时从当前值继续，不重置到起点。
    property real sidebarProgress: sidebarVisible ? 1 : 0
    Behavior on sidebarProgress {
        enabled: root.navigationReady
        NumberAnimation { duration: 240; easing.type: Easing.OutCubic }
    }
    property string toastText: ""
    property bool navigationReady: false
    // 仅供回归测试主动产生连续帧；正式静止页面不忙转占用 GPU。
    property bool cadenceProbe: false
    property real probePhase: 0
    readonly property string uiFont: "Microsoft YaHei UI"
    readonly property int currentPage: windowController ? windowController.currentPage : 0
    function showToast(message) { toastText = message; toastTimer.restart() }
    function openDiagnostics(sections) {
        detailSheet.sectionNavigation = false
        detailSheet.heading = "显示与呈现"
        detailSheet.subtitle = "当前显示器与场景图状态 · 只读诊断"
        detailSheet.sections = sections
        detailSheet.open()
    }
    Connections {
        target: root.homeActions
        function onHardwareDetailsRequested() {
            detailSheet.sectionNavigation = true
            detailSheet.heading = "这台电脑 · 硬件详情"
            detailSheet.subtitle = "完整设备清单 · 支持选择复制 · 数据来自后台只读探测"
            detailSheet.sections = Qt.binding(() => root.homeSnapshot ? root.homeSnapshot.hardwareSections : [])
            detailSheet.open()
        }
    }
    DetailSheet { id: detailSheet }
    Timer { id: toastTimer; interval: 3500; onTriggered: root.toastText = "" }
    // 单个淡紫遮罩渐隐，内容始终不透明；不离屏合成整页，也不缩放文字。
    // 使用实际页值变化而非通知顺序，快速连点时取消旧动画，只显示最后目标。
    onCurrentPageChanged: {
        if (navigationReady) pageEntry.restart()
        navigationReady = true
    }
    Component.onCompleted: navigationReady = true
    NumberAnimation { id: pageEntry; target: pageVeil; property: "opacity"; from: 0.62; to: 0; duration: 280; easing.type: Easing.OutCubic }
    NumberAnimation on probePhase { from: 0; to: 1; duration: 1000; loops: Animation.Infinite; running: root.cadenceProbe }
    Rectangle { x: 1; y: 1; width: 1; height: 1; opacity: root.probePhase; color: root.color }

    component HoverHint: Item {
        id: hint
        required property string text
        required property bool hovered
        property bool below: false
        readonly property bool canShow: hovered && enabled && root.Window.active
        property bool revealed: false

        // 提示只跟随悬停。导航按钮仍保留键盘焦点和读屏名称。
        onCanShowChanged: if (!canShow) revealed = false
        Timer {
            interval: 250
            running: hint.canShow
            onTriggered: hint.revealed = true
        }

        x: below ? 0 : parent.width + 10
        y: below ? parent.height + 8 : Math.round((parent.height - height) / 2)
        width: Math.ceil(caption.implicitWidth) + 24
        height: 32
        z: 1
        visible: opacity > 0
        opacity: revealed ? 1 : 0
        Behavior on opacity {
            NumberAnimation { duration: hint.revealed ? 155 : 115; easing.type: Easing.OutCubic }
        }
        transform: Translate {
            x: hint.below ? 0 : -5 * (1 - hint.opacity)
            y: hint.below ? -4 * (1 - hint.opacity) : 0
        }

        Rectangle {
            y: 2; width: hint.width; height: hint.height
            radius: 11; antialiasing: true; color: "#300f0a18"
        }
        Rectangle {
            anchors.fill: parent
            radius: 11; antialiasing: true
            color: Theme.dark ? "#3a2e49" : "#342647"
            border.color: Qt.tint(color, Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.46))
        }
        Text {
            id: caption
            anchors.centerIn: parent
            text: hint.text; color: "#fcf9ff"
            font.family: root.uiFont; font.pixelSize: 13; font.weight: Font.Medium
        }
    }

    component Button: Rectangle {
        id: button
        property string label: ""
        property bool available: true
        readonly property bool hovered: pointer.containsMouse
        signal triggered()
        activeFocusOnTab: available
        Accessible.role: Accessible.Button
        Accessible.name: label
        Keys.onReturnPressed: if (available) triggered()
        Keys.onSpacePressed: if (available) triggered()
        width: 36; height: 32; radius: 11; antialiasing: true
        color: pointer.pressed && available ? Theme.c("#dfd5ea") : hovered && available ? Theme.c("#e9e4ee") : "transparent"
        border.width: activeFocus ? 1 : 0
        border.color: Theme.c("#bba4d6")
        Text {
            anchors.centerIn: parent; text: button.label
            color: button.available ? Theme.ink("#6b6377") : Theme.ink("#bab3c3")
            font.family: root.uiFont; font.pixelSize: 17
        }
        MouseArea {
            id: pointer; anchors.fill: parent; hoverEnabled: true
            enabled: button.available
            cursorShape: Qt.PointingHandCursor
            onClicked: button.triggered()
        }
    }
    Row {
        id: topToolbar
        objectName: "quickTitleToolbar"
        x: 12; y: 6; spacing: 4; z: 5
        Button {
            id: sidebarToggle
            objectName: "quickSidebarToggle"
            Accessible.name: root.sidebarVisible ? "收起侧边栏" : "展开侧边栏"
            NavigationIcon { anchors.centerIn: parent; kind: "sidebar"; ink: Theme.ink("#756580") }
            HoverHint {
                objectName: "quickSidebarToggleHint"
                below: true
                hovered: sidebarToggle.hovered
                text: root.sidebarVisible ? "收起侧边栏" : "展开侧边栏"
            }
            onTriggered: {
                forceActiveFocus()
                root.sidebarVisible = !root.sidebarVisible
            }
        }
        Button {
            objectName: "quickTitleHelp"
            width:50;label:"帮助"
            onTriggered:if(root.windowController)root.windowController.showDiagnostics()
        }
    }
    Text {
        x: titleIcon.x + titleIcon.width + 6; anchors.verticalCenter: titleIcon.verticalCenter
        text: "Frame Lab · 游戏性能分析"; color: Theme.ink("#8b8299")
        font.family: root.uiFont; font.pixelSize: 13
        visible: root.width > 1120
    }
    Image { id: titleIcon; x: topToolbar.x + topToolbar.width + 20; y: 14; width: 16; height: 16; source: "qrc:/ui/icons/frame-lab-app-32.png"; visible: root.width > 1120 }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 8; y: 5
        Button { width: 46; height: 34; label: "−"; onTriggered: if (root.windowController) root.windowController.showMinimized() }
        Button { width: 46; height: 34; label: "□"; onTriggered: if (root.windowController) root.windowController.toggleMaximized() }
        Button { width: 46; height: 34; label: "×"; onTriggered: if (root.windowController) root.windowController.close() }
    }
    Item {
        id: sidebar
        objectName: "quickIconRail"
        z: 4
        x: 8 - 76 * (1 - root.sidebarProgress); y: 52
        width: 64; height: root.height - y - 16
        opacity: root.sidebarProgress
        // 收起时先完成过渡再隐藏，同时立即退出导航的鼠标/键盘交互。
        visible: root.sidebarProgress > 0
        enabled: root.sidebarVisible
        Image { x: 17; y: 22; width: 30; height: 30; source: "qrc:/ui/icons/frame-lab-app-48.png" }
        Rectangle { x: 17; y: 83; width: 30; height: 1; color: Theme.c("#e6dce5") }
        Column {
            x: 8; y: 112; spacing: 12
            Repeater {
                model: [{page:0,label:"主页",icon:"home"},{page:1,label:"性能测试",icon:"test"},{page:2,label:"游戏监测",icon:"monitor"},{page:5,label:"测试历史",icon:"history"},{page:6,label:"RTSS",icon:"rtss"}]
                ToolButton {
                    id: navButton
                    required property int index
                    required property var modelData
                    objectName: "quickNav_" + modelData.page
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.label
                    Keys.onReturnPressed: if (root.windowController) root.windowController.navigate(modelData.page)
                    Keys.onSpacePressed: if (root.windowController) root.windowController.navigate(modelData.page)
                    width: 48; height: 48; padding: 12; hoverEnabled: true
                    background: Rectangle {
                        radius: 14; antialiasing: true
                        color: root.currentPage === navButton.modelData.page ? Theme.c("#ebe1fa") : navButton.hovered ? Theme.c("#efe5ed") : "transparent"
                        border.width: root.currentPage === navButton.modelData.page || navButton.activeFocus ? 1 : 0
                        border.color: Theme.c("#d8c8ee")
                    }
                    contentItem: NavigationIcon { kind: navButton.modelData.icon; ink: root.currentPage === navButton.modelData.page ? Theme.ink("#7750b5") : Theme.ink("#8b7d90") }
                    HoverHint {
                        objectName: "quickNavHint_" + navButton.modelData.page
                        hovered: navButton.hovered
                        text: navButton.modelData.label
                    }
                    onClicked: { if (root.windowController) root.windowController.navigate(modelData.page) }
                }
            }
        }
        ToolButton {
            id: settingsNav
            objectName: "quickNav_4"
            x: 8; y: parent.height-height-18; width: 48; height: 48; padding: 12
            Accessible.name: "设置"; activeFocusOnTab: true; hoverEnabled: true
            background: Rectangle { radius: 14; color: root.currentPage===4 ? Theme.c("#ebe1fa") : settingsNav.hovered ? Theme.c("#efe5ed") : "transparent"; border.width: root.currentPage===4 || settingsNav.activeFocus ? 1 : 0; border.color: Theme.c("#d8c8ee") }
            contentItem: NavigationIcon { kind: "settings"; ink: root.currentPage===4 ? Theme.ink("#7750b5") : Theme.ink("#8b7d90") }
            HoverHint {
                objectName: "quickNavHint_4"
                hovered: settingsNav.hovered
                text: "设置"
            }
            onClicked: { if(root.windowController) root.windowController.navigate(4) }
        }
    }
    Rectangle {
        id: surface
        objectName: "quickWorkspaceSurface"
        x: 12 + 76 * root.sidebarProgress; y: 52
        width: root.width - x - 16; height: root.height - y - 16
        radius: 24; color: Theme.c("white")
        // 四页都直接属于上层工作面，不再嵌套原生业务子窗口。
        HomeContent {
            id: home
            objectName: "workspaceHomeContent"
            onGameHistoryRequested: (game) => root.openPlayerHistory(game)
            anchors.fill: parent
            visible: root.currentPage === 0
            homeSnapshot: root.homeSnapshot
            homeActions: root.homeActions
            opacity: 1
        }
        GameTestContent { anchors.fill: parent; visible: root.currentPage === 1; bridge: root.businessBridge; experience:root.playerExperience; onChooseGame:playerSheet.openPicker(); onOpenHistory:root.openPlayerHistory("") }
        HistoryContent { anchors.fill:parent;visible:root.currentPage===5;experience:root.playerExperience;windowController:root.windowController }
        OverlayContent { anchors.fill: parent; visible: root.currentPage === 2; bridge: root.businessBridge; experience:root.playerExperience }
        SettingsContent { anchors.fill: parent; visible: root.currentPage === 4; bridge: root.businessBridge; preferences: Theme.controller }
        RtssLimitContent { anchors.fill: parent; visible: root.currentPage === 6; controller: root.windowController }
        Rectangle {
            id: pageVeil; objectName: "quickPageTransitionVeil"
            anchors.fill: parent; radius: surface.radius; antialiasing: true
            color: Theme.c("#f7f4fc"); opacity: 0; visible: opacity > 0
            // 没有 MouseArea，连续导航和页面操作不被动画阻挡。
        }
        SurfaceCorner { cornerRadius: surface.radius; x: 0; y: 0; floorColor: root.floorAt(surface.x / root.width) }
        SurfaceCorner { cornerRadius: surface.radius; x: surface.width - width; y: 0; rotation: 90; floorColor: root.floorAt((surface.x + surface.width) / root.width) }
        SurfaceCorner { cornerRadius: surface.radius; x: surface.width - width; y: surface.height - height; rotation: 180; floorColor: root.floorAt((surface.x + surface.width) / root.width) }
        SurfaceCorner { cornerRadius: surface.radius; x: 0; y: surface.height - height; rotation: 270; floorColor: root.floorAt(surface.x / root.width) }
    }
    Rectangle {
        visible: root.toastText.length > 0
        anchors.horizontalCenter: surface.horizontalCenter; y: surface.y + 14
        width: Math.min(surface.width - 40, toastLabel.implicitWidth + 30); height: toastLabel.height + 20
        radius: 10; color: Theme.c("#f5f0fe"); border.color: Theme.c("#ded4ef"); z: 30
        Text { id: toastLabel; x: 15; y: 10; width: Math.min(implicitWidth, surface.width - 70); text: root.toastText; wrapMode: Text.Wrap; color: Theme.ink("#634486"); font.family: root.uiFont; font.pixelSize: 13 }
    }
}
