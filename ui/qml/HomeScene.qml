pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import QtQuick.Window

// 正式主页与独立缩放对照共用一份 GPU 场景，避免两套布局逐渐偏离。
Item {
    id: root
    width: 1280
    height: 840

    // 同一份场景既用于顶层 A/B 原型，也用于正式窗口内的主页区域。
    property bool embeddedMode: false
    property var homeActions: null
    readonly property real contentWidth: width - sidebar.width
    readonly property real leftWidth: Math.max(440, Math.round(contentWidth * 0.49))
    readonly property string uiFont: "Microsoft YaHei UI"
    property var windowController: null
    property var homeSnapshot: null

    // 与正式 WindowTitleBar 相同的 44px 轻色标题栏、按钮尺寸和左右间距。
    Rectangle {
        id: titleBar
        width: root.width
        height: root.embeddedMode ? 0 : 44
        visible: !root.embeddedMode
        color: "#ffffff"
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: "#e8e1f1" }
        Image {
            x: 18; anchors.verticalCenter: parent.verticalCenter
            width: 26; height: 26
            source: "qrc:/ui/icons/frame-lab-app-32.png"
            fillMode: Image.PreserveAspectFit
        }
        Text {
            x: 50; anchors.verticalCenter: parent.verticalCenter
            text: "Frame Lab · 游戏性能分析"
            color: "#665977"
            font.family: root.uiFont
            font.pixelSize: 12
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Repeater {
                model: ["minimize", "maximize", "close"]
                delegate: Rectangle {
                    id: captionButton
                    required property string modelData
                    width: 46; height: 36
                    radius: 5
                    color: hover.containsMouse
                           ? (modelData === "close" ? "#c6453f" : "#edf2ec")
                           : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: captionButton.modelData === "minimize" ? "─"
                              : captionButton.modelData === "maximize" ? "□" : "×"
                        color: hover.containsMouse && captionButton.modelData === "close"
                               ? "#ffffff" : "#45564a"
                        font.family: "Segoe UI"
                        font.pixelSize: 17
                    }
                    MouseArea {
                        id: hover
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            const window = root.Window.window
                            if (!window) return
                            if (captionButton.modelData === "minimize") window.showMinimized()
                            else if (captionButton.modelData === "close") window.close()
                            else root.windowController.toggleMaximized()
                        }
                    }
                }
            }
        }
    }

    Item {
        id: workspace
        y: titleBar.height
        width: root.width
        height: root.height - titleBar.height

    // 一张横跨整页的背景，渐变停靠点与当前 HomePage::paintHomeBackground 一致。
    Rectangle {
        id: pageBackground
        x: sidebar.width
        width: root.width - x
        height: workspace.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.00; color: "#ffffff" }
            GradientStop { position: 0.42; color: "#ffffff" }
            GradientStop { position: 0.48; color: "#e9e3f5" }
            GradientStop { position: 0.52; color: "#aea0d3" }
            GradientStop { position: 0.56; color: "#66598d" }
            GradientStop { position: 0.60; color: "#282247" }
            GradientStop { position: 0.69; color: "#211b3e" }
            GradientStop { position: 1.00; color: "#14142f" }
        }
    }

    Rectangle {
        id: sidebar
        width: root.embeddedMode ? 0 : 212
        visible: !root.embeddedMode
        height: workspace.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#ffffff" }
            GradientStop { position: 1; color: "#efebf9" }
        }
        Rectangle {
            anchors.right: parent.right
            width: 1
            height: parent.height
            color: "#dad4ee"
        }
        Text {
            x: 18; y: 25
            text: "Frame Lab"
            color: "#3c2c65"
            font.family: "Segoe UI"
            font.pixelSize: 22
            font.bold: true
        }
        Text {
            x: 18; y: 56
            text: "游戏性能工作台"
            color: "#8c81a9"
            font.family: root.uiFont
            font.pixelSize: 11
        }
        Repeater {
            model: ["主页", "游戏测试", "悬浮监控"]
            delegate: Rectangle {
                id: navItem
                required property int index
                required property string modelData
                x: 18
                y: 114 + index * 51
                width: 176
                height: 46
                radius: 7
                color: index === 0 ? "#f5f1ff" : "transparent"
                border.width: index === 0 ? 1 : 0
                border.color: "#d3c6f2"
                Text {
                    anchors.fill: parent
                    leftPadding: 14
                    verticalAlignment: Text.AlignVCenter
                    text: navItem.modelData
                    color: navItem.index === 0 ? "#6344b2" : "#665c7e"
                    font.family: root.uiFont
                    font.pixelSize: 14
                    font.bold: navItem.index === 0
                }
            }
        }
        Text {
            x: 18
            y: sidebar.height - height - 20
            text: root.homeSnapshot ? root.homeSnapshot.status : "本机工作台 · 只读对照"
            color: "#8c81a9"
            font.family: root.uiFont
            font.pixelSize: 11
        }
    }

    Item {
        id: leftColumn
        x: sidebar.width
        width: root.leftWidth
        height: workspace.height

        Text {
            x: 30; y: 26
            text: "概览"
            color: "#31254c"
            font.family: root.uiFont
            font.pixelSize: 26
            font.bold: true
        }
        Text {
            x: 30; y: 65
            text: "你的电脑与游戏测试，一目了然。"
            color: "#817895"
            font.family: root.uiFont
            font.pixelSize: 13
        }
        Rectangle {
            id: startButton
            objectName: "homeStartTestButton"
            activeFocusOnTab: root.embeddedMode
            Keys.onReturnPressed: if (root.homeActions) root.homeActions.startTest()
            Keys.onSpacePressed: if (root.homeActions) root.homeActions.startTest()
            width: 118; height: 36
            x: leftColumn.width - width - 20; y: 34
            radius: 8
            border.color: activeFocus ? "#2f1b72" : "#6848be"
            gradient: Gradient {
                GradientStop { position: 0; color: "#9879e9" }
                GradientStop { position: 1; color: "#7253cb" }
            }
            Text {
                anchors.centerIn: parent
                text: "开始游戏测试"
                color: "white"
                font.family: root.uiFont
                font.pixelSize: 12
                font.bold: true
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: if (root.homeActions) root.homeActions.startTest()
            }
        }

        Rectangle {
            x: 32; y: 108
            width: leftColumn.width - 52; height: 80
            radius: 12
            color: "#205f4c8c"
        }
        Rectangle {
            id: counters
            x: 30; y: 104
            width: leftColumn.width - 50; height: 80
            radius: 12
            border.color: "#ded7ef"
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#ffffff" }
                GradientStop { position: 1; color: "#f7f4ff" }
            }
            Repeater {
                model: ["本机测试", "测试游戏"]
                delegate: Item {
                    id: counterItem
                    required property int index
                    required property string modelData
                    x: 13 + index * ((counters.width - 26) / 2)
                    y: 11
                    width: (counters.width - 26) / 2
                    height: 59
                    Text {
                        x: 9; y: 1
                        text: counterItem.modelData
                        color: "#837796"
                        font.family: root.uiFont
                        font.pixelSize: 12
                    }
                    Text {
                        x: 9; y: 24
                        text: !root.homeSnapshot ? "—"
                              : counterItem.index === 0 ? root.homeSnapshot.testCount
                              : root.homeSnapshot.gameCount
                        color: "#493471"
                        font.family: "Segoe UI"
                        font.pixelSize: 24
                        font.bold: true
                    }
                }
            }
        }

        Rectangle {
            x: 33; y: 208
            width: leftColumn.width - 52
            height: leftColumn.height - 263
            radius: 14
            color: "#205f4c8c"
        }
        Rectangle {
            id: hardwareCard
            objectName: "homeHardwareCard"
            x: 30; y: 203
            width: leftColumn.width - 50
            height: leftColumn.height - 263
            radius: 14
            border.color: "#ded7ef"
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#ffffff" }
                GradientStop { position: 1; color: "#f7f4ff" }
            }
            Text {
                x: 19; y: 17
                text: "这台电脑"
                color: "#3b2f5c"
                font.family: root.uiFont
                font.pixelSize: 16
                font.bold: true
            }
            Text {
                x: hardwareCard.width - width - 19; y: 18
                objectName: "homeHardwareDetailsButton"
                activeFocusOnTab: root.embeddedMode
                Keys.onReturnPressed: if (root.homeActions) root.homeActions.showHardwareDetails()
                Keys.onSpacePressed: if (root.homeActions) root.homeActions.showHardwareDetails()
                text: "硬件详情 ↗"
                color: activeFocus ? "#2f1b72" : "#7252b7"
                font.family: root.uiFont
                font.pixelSize: 12
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: if (root.homeActions) root.homeActions.showHardwareDetails()
                }
            }
            Flickable {
                id: hardwareViewport
                objectName: "homeHardwareViewport"
                x: 19; y: 62
                width: hardwareCard.width - 38
                height: hardwareCard.height - 80
                clip: true
                contentWidth: width
                contentHeight: hardwareColumn.height
                boundsBehavior: Flickable.StopAtBounds
                // 窄窗口中文字换行后，提供明确的滚动入口，避免最后几项像被截断。
                acceptedButtons: Qt.NoButton
                WheelHandler {
                    target: null
                    onWheel: (event) => {
                        const delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y
                                                              : event.angleDelta.y / 120 * 48
                        hardwareViewport.contentY = Math.max(0, Math.min(
                            hardwareViewport.contentHeight - hardwareViewport.height,
                            hardwareViewport.contentY - delta))
                        event.accepted = true
                    }
                }
                Column {
                    id: hardwareColumn
                    width: parent.width
                    Repeater {
                        model: root.homeSnapshot ? root.homeSnapshot.hardwareRows : []
                        delegate: Item {
                            id: hardwareRow
                            required property int index
                            required property var modelData
                            objectName: "homeHardwareRow" + index
                            width: hardwareColumn.width
                            height: Math.max(62, hardwareValue.implicitHeight + 35)
                    Rectangle {
                        y: 0; width: parent.width; height: 1
                        color: "#eee9f6"
                    }
                    Rectangle {
                        x: 0; y: 16; width: 28; height: 28
                        radius: 7
                        border.color: "#d9cbf5"
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: "#e8dfff" }
                            GradientStop { position: 1; color: "#fbf9ff" }
                        }
                        Text {
                            anchors.centerIn: parent
                            text: hardwareRow.modelData.glyph
                            color: "#7252b7"
                            font.family: "Segoe UI"
                            font.pixelSize: 11
                            font.bold: true
                        }
                    }
                    Text {
                        x: 39; y: 9
                        width: parent.width - 39
                        text: hardwareRow.modelData.title
                        color: "#7965a8"
                        font.family: root.uiFont
                        font.pixelSize: 11
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Text {
                        x: 39; y: 31
                        width: parent.width - 39
                        id: hardwareValue
                        text: hardwareRow.modelData.value
                        color: "#3a324e"
                        font.family: root.uiFont
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }
                }
                    }
                }
            }
            // 使用已有 QtQuick 元素绘制细滚动条，保持当前发布包的模块依赖。
            Rectangle {
                id: hardwareScrollTrack
                objectName: "homeHardwareScrollBar"
                x: hardwareCard.width - 12; y: hardwareViewport.y
                width: 5; height: hardwareViewport.height
                radius: 3
                color: "#eee9f6"
                visible: hardwareViewport.contentHeight > hardwareViewport.height
                Rectangle {
                    id: hardwareScrollThumb
                    width: parent.width
                    height: Math.min(parent.height, Math.max(24,
                        parent.height * hardwareViewport.height / hardwareViewport.contentHeight))
                    y: (parent.height - height) * hardwareViewport.contentY
                        / Math.max(1, hardwareViewport.contentHeight - hardwareViewport.height)
                    radius: 3
                    color: hardwareScrollMouse.pressed ? "#8062bc" : "#c5b6df"
                }
                MouseArea {
                    id: hardwareScrollMouse
                    anchors.fill: parent
                    function scrollTo(y) {
                        const fraction = Math.max(0, Math.min(1,
                            (y - hardwareScrollThumb.height / 2)
                            / Math.max(1, height - hardwareScrollThumb.height)))
                        hardwareViewport.contentY = fraction * Math.max(0,
                            hardwareViewport.contentHeight - hardwareViewport.height)
                    }
                    onPressed: (mouse) => scrollTo(mouse.y)
                    onPositionChanged: (mouse) => { if (pressed) scrollTo(mouse.y) }
                }
            }
        }
        Text {
            x: 30
            y: leftColumn.height - height - 23
            activeFocusOnTab: root.embeddedMode
            Keys.onReturnPressed: if (root.homeActions) root.homeActions.refresh()
            Keys.onSpacePressed: if (root.homeActions) root.homeActions.refresh()
            text: "刷新历史概况"
            color: activeFocus ? "#2f1b72" : "#554478"
            font.family: root.uiFont
            font.pixelSize: 12
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (root.homeActions) root.homeActions.refresh()
                    else if (root.homeSnapshot) root.homeSnapshot.refreshHistory()
                }
            }
        }
    }

    Item {
        id: gameSpace
        // 一份线性相位驱动整组公转，封面和文字只平移、不跟着旋转或缩放。
        property real orbitPhase: 0
        readonly property int orbitCount: root.homeSnapshot ? root.homeSnapshot.gameRows.length : 0
        readonly property real orbitRadiusX: Math.max(0, Math.min(planet.x - 83, width - planet.x - 83))
        readonly property real orbitRadiusY: Math.max(0, Math.min(planet.y - 164, height - 178 - planet.y))
        readonly property bool orbitActive: root.visible && root.Window.window
                                            && root.Window.window.visible
                                            && root.Window.window.visibility !== Window.Minimized
        NumberAnimation on orbitPhase {
            objectName: "homeOrbitAnimation"
            from: 0; to: Math.PI * 2
            duration: 120000
            loops: Animation.Infinite
            running: true
            paused: running && (gameSpace.orbitCount === 0 || !gameSpace.orbitActive)
        }
        objectName: "homeGameSpace"
        x: sidebar.width + root.leftWidth
        width: root.width - x
        height: workspace.height
        clip: true

        // 星点固定在归一化位置，拖动时跟随尺寸变化而非复用旧像素。
        Repeater {
            model: 80
            delegate: Rectangle {
                required property int index
                x: gameSpace.width * (0.12 + 0.86 * ((index * 73) % 101) / 101)
                y: gameSpace.height * (0.08 + 0.84 * ((index * 47) % 97) / 97)
                width: index % 9 === 0 ? 3.6 : 1.6
                height: width
                radius: width / 2
                color: "#ddcdff"
                opacity: (45 + (index % 5) * 15) / 255
            }
        }

        Item {
            id: planet
            x: gameSpace.width * 0.51
            y: gameSpace.height * 0.45
            scale: Math.max(0.72, Math.min(1.4,
                       Math.min(gameSpace.width / 580, gameSpace.height / 700)))
            Repeater {
                model: 8
                delegate: Rectangle {
                    required property int index
                    readonly property real diameter: 440 - index * 42
                    x: -diameter / 2
                    y: -diameter / 2
                    width: diameter
                    height: diameter
                    radius: diameter / 2
                    color: "#9f6df1"
                    opacity: 0.025 + index * 0.003
                }
            }
            Rectangle {
                x: -157; y: -133
                width: 314; height: 266
                radius: 133
                color: "transparent"
                border.width: 1
                border.color: "#32d2bbff"
            }
            Rectangle {
                x: -77; y: -77
                width: 154; height: 154
                radius: 77
                gradient: Gradient {
                    GradientStop { position: 0; color: "#b6a0ef" }
                    GradientStop { position: 0.46; color: "#6450a1" }
                    GradientStop { position: 1; color: "#1a1835" }
                }
            }
        }

        // 历史存在时显示真实游戏名和官方高清封面；各游戏均匀分布，缓慢环绕中心球。
        Repeater {
            model: root.homeSnapshot ? root.homeSnapshot.gameRows : []
            delegate: Item {
                id: gameItem
                required property int index
                required property var modelData
                objectName: "homeOrbitGame" + index
                readonly property real orbitAngle: gameSpace.orbitPhase - Math.PI * 0.68
                                                  + index * Math.PI * 2 / Math.max(1, gameSpace.orbitCount)
                x: planet.x + gameSpace.orbitRadiusX * Math.cos(orbitAngle) - width / 2
                y: planet.y + gameSpace.orbitRadiusY * Math.sin(orbitAngle) - height / 2
                z: Math.sin(orbitAngle) > 0 ? 1 : -1
                width: 150; height: 132
                Rectangle {
                    x: 43; y: 5; width: 64; height: 96
                    radius: 9
                    border.color: "#b5a3de"
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#9272cd" }
                        GradientStop { position: 1; color: "#382755" }
                    }
                    Image {
                        id: coverImage
                        objectName: "homeGameCover" + gameItem.index
                        anchors.fill: parent
                        source: gameItem.modelData.iconUrl
                        fillMode: Image.PreserveAspectFit
                        sourceSize: Qt.size(300, 450)
                        smooth: true
                        mipmap: true
                        visible: false
                        asynchronous: true
                    }
                    Rectangle {
                        id: coverMask
                        anchors.fill: parent
                        radius: 9
                        color: "white"
                        layer.enabled: true
                        visible: false
                    }
                    MultiEffect {
                        anchors.fill: parent
                        source: coverImage
                        maskEnabled: true
                        maskSource: coverMask
                        visible: coverImage.status === Image.Ready
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: 9
                        color: "transparent"
                        border.color: "#b5a3de"
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: coverImage.status !== Image.Ready
                        text: "✦"
                        color: "#f5edff"
                        font.pixelSize: 31
                    }
                }
                Text {
                    x: 0; y: 108; width: parent.width
                    text: gameItem.modelData.name
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    color: "#f8f4ff"
                    font.family: root.uiFont
                    font.pixelSize: 12
                }
            }
        }

        Text {
            x: 26; y: 27
            text: "最近测试的游戏"
            color: "#f8f4ff"
            font.family: root.uiFont
            font.pixelSize: 23
            font.bold: true
        }
        Text {
            x: 27; y: 65
            text: "每颗星球代表一款曾测试的游戏"
            color: "#c8bbe1"
            font.family: root.uiFont
            font.pixelSize: 12
        }
        Rectangle {
            id: historyButton
            objectName: "homeBrowseHistoryButton"
            activeFocusOnTab: root.embeddedMode
            Keys.onReturnPressed: if (root.homeActions) root.homeActions.browseHistory()
            Keys.onSpacePressed: if (root.homeActions) root.homeActions.browseHistory()
            x: gameSpace.width - width - 25; y: 27
            width: 100; height: 31
            radius: 7
            color: "#304f3a7d"
            border.color: activeFocus ? "#ffffff" : "#756392"
            Text {
                anchors.centerIn: parent
                text: "全部历史 ↗"
                color: "#f5efff"
                font.family: root.uiFont
                font.pixelSize: 12
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: if (root.homeActions) root.homeActions.browseHistory()
            }
        }
        Text {
            x: 25
            y: Math.round(gameSpace.height * 0.66)
            width: gameSpace.width - 50
            visible: !root.homeSnapshot || root.homeSnapshot.gameRows.length === 0
            horizontalAlignment: Text.AlignHCenter
            text: "你的游戏星图，从第一场测试开始"
            color: "#e9dfff"
            font.family: root.uiFont
            font.pixelSize: 17
            font.bold: true
        }
        Text {
            x: 30
            y: Math.round(gameSpace.height * 0.66) + 31
            width: gameSpace.width - 60
            visible: !root.homeSnapshot || root.homeSnapshot.gameRows.length === 0
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: "完成测试后，这里会点亮真实游戏图标与表现摘要。"
            color: "#c8bbe1"
            font.family: root.uiFont
            font.pixelSize: 12
        }
        Rectangle {
            id: firstTest
            objectName: "homeFirstTestButton"
            activeFocusOnTab: root.embeddedMode && visible
            Keys.onReturnPressed: if (root.homeActions) root.homeActions.startTest()
            Keys.onSpacePressed: if (root.homeActions) root.homeActions.startTest()
            visible: !root.homeSnapshot || root.homeSnapshot.gameRows.length === 0
            x: (gameSpace.width - width) / 2
            y: Math.min(Math.max(gameSpace.height * 0.78,
                            gameSpace.height * 0.66 + 69),
                        gameSpace.height - height - 24)
            width: 188; height: 42
            radius: 9
            border.color: activeFocus ? "#ffffff" : "#b79ae9"
            gradient: Gradient {
                GradientStop { position: 0; color: "#7758bd" }
                GradientStop { position: 1; color: "#523889" }
            }
            Text {
                anchors.centerIn: parent
                text: "开始第一次测试  ↗"
                color: "#f9f5ff"
                font.family: root.uiFont
                font.pixelSize: 13
                font.bold: true
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: if (root.homeActions) root.homeActions.startTest()
            }
        }
        Rectangle {
            visible: root.homeSnapshot && root.homeSnapshot.gameRows.length > 0
            x: 24; y: gameSpace.height - 104
            width: gameSpace.width - 48; height: 73
            radius: 12
            color: "#b24f3a7d"
            border.color: "#55d8c4ff"
            Text {
                x: 17; y: 12; width: parent.width - 31
                text: root.homeSnapshot && root.homeSnapshot.gameRows.length > 0
                      ? root.homeSnapshot.gameRows[0].name : ""
                elide: Text.ElideRight
                color: "white"
                font.family: root.uiFont
                font.bold: true
                font.pixelSize: 13
            }
            Text {
                x: 17; y: 39; width: parent.width - 31
                text: root.homeSnapshot && root.homeSnapshot.gameRows.length > 0
                      ? "最近一次测试 · 平均 " + Number(root.homeSnapshot.gameRows[0].fps).toFixed(1)
                        + " FPS · " + root.homeSnapshot.gameRows[0].when : ""
                elide: Text.ElideRight
                color: "#d9cdeb"
                font.family: root.uiFont
                font.pixelSize: 12
            }
        }
    }
    }
}
