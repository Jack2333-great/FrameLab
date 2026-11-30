pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import QtQuick.Window

// 主页的内容组件直接属于工作面：没有独立窗口、旧标题栏或矩形容器。
// 历史、硬件、真实图标和原有中文注释保留；外壳只提供数据与操作接口。
Item {
    id: root
    property bool embeddedMode: true
    property var homeSnapshot: null
    property var homeActions: null
    signal gameHistoryRequested(string game)
    readonly property real contentWidth: width
    readonly property real leftWidth: Math.max(440, Math.round(contentWidth * 0.49))
    readonly property string uiFont: "Microsoft YaHei UI"
    // 一张横跨整页的背景，渐变停靠点与当前 HomePage::paintHomeBackground 一致。
    Rectangle {
        id: pageBackground
        x: 0
        width: root.width - x
        height: root.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.00; color: Theme.c("#ffffff") }
            GradientStop { position: 0.42; color: Theme.c("#ffffff") }
            GradientStop { position: 0.48; color: Theme.c("#e9e3f5") }
            GradientStop { position: 0.52; color: Theme.c("#aea0d3") }
            GradientStop { position: 0.56; color: Theme.c("#66598d") }
            GradientStop { position: 0.60; color: Theme.c("#282247") }
            GradientStop { position: 0.69; color: Theme.c("#211b3e") }
            GradientStop { position: 1.00; color: Theme.c("#14142f") }
        }
    }

    Item {
        id: leftColumn
        x: 0
        width: root.leftWidth
        height: root.height

        WorkspaceHeading {
            x: 30; y: 26
            text: "概览"
        }
        Text {
            x: 30; y: 65
            text: "你的电脑与游戏测试，一目了然。"
            color: Theme.ink("#817895")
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
            border.color: activeFocus ? Theme.c("#2f1b72") : Theme.c("#6848be")
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.c("#9879e9") }
                GradientStop { position: 1; color: Theme.c("#7253cb") }
            }
            Text {
                anchors.centerIn: parent
                text: "开始性能测试"
                color: Theme.ink("white")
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
            x: 32; y: 108
            width: leftColumn.width - 52; height: 80
            radius: 12
            color: Theme.c("#205f4c8c")
        }
        Rectangle {
            id: counters
            x: 30; y: 104
            width: leftColumn.width - 50; height: 80
            radius: 12
            border.color: Theme.c("#ded7ef")
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.c("#ffffff") }
                GradientStop { position: 1; color: Theme.c("#f7f4ff") }
            }
            Repeater {
                model: ["本机测试", "测试游戏"]
                delegate: Item {
                    id: counterItem
                    required property int index
                    required property string modelData
                    x: 13 + index * ((counters.width - 26) / 3)
                    y: 11
                    width: (counters.width - 26) / 3
                    height: 59
                    Text {
                        x: 9; y: 1
                        text: counterItem.modelData
                        color: Theme.ink("#837796")
                        font.family: root.uiFont
                        font.pixelSize: 13
                    }
                    Text {
                        x: 9; y: 24
                        text: !root.homeSnapshot ? "—"
                              : counterItem.index === 0 ? root.homeSnapshot.testCount
                              : root.homeSnapshot.gameCount
                        color: Theme.ink("#493471")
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
            color: Theme.c("#205f4c8c")
        }
        Rectangle {
            id: hardwareCard
            objectName: "homeHardwareCard"
            x: 30; y: 203
            width: leftColumn.width - 50
            height: leftColumn.height - 263
            radius: 14
            border.color: Theme.c("#ded7ef")
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Theme.c("#ffffff") }
                GradientStop { position: 1; color: Theme.c("#f7f4ff") }
            }
            Text {
                x: 19; y: 17
                text: "这台电脑"
                color: Theme.ink("#3b2f5c")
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
                color: activeFocus ? Theme.ink("#2f1b72") : Theme.ink("#7252b7")
                font.family: root.uiFont
                font.pixelSize: 13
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
                        color: Theme.c("#eee9f6")
                    }
                    Rectangle {
                        x: 0; y: 16; width: 28; height: 28
                        radius: 7
                        border.color: Theme.c("#d9cbf5")
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Theme.c("#e8dfff") }
                            GradientStop { position: 1; color: Theme.c("#fbf9ff") }
                        }
                        Text {
                            anchors.centerIn: parent
                            text: hardwareRow.modelData.glyph
                            color: Theme.ink("#7252b7")
                            font.family: "Segoe UI"
                            font.pixelSize: 12
                            font.bold: true
                        }
                    }
                    Text {
                        x: 39; y: 9
                        width: parent.width - 39
                        text: hardwareRow.modelData.title
                        color: Theme.ink("#7965a8")
                        font.family: root.uiFont
                        font.pixelSize: 12
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Text {
                        x: 39; y: 31
                        width: parent.width - 39
                        id: hardwareValue
                        text: hardwareRow.modelData.value
                        color: Theme.ink("#3a324e")
                        font.family: root.uiFont
                        font.pixelSize: 13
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
                color: Theme.c("#eee9f6")
                visible: hardwareViewport.contentHeight > hardwareViewport.height
                Rectangle {
                    id: hardwareScrollThumb
                    width: parent.width
                    height: Math.min(parent.height, Math.max(24,
                        parent.height * hardwareViewport.height / hardwareViewport.contentHeight))
                    y: (parent.height - height) * hardwareViewport.contentY
                        / Math.max(1, hardwareViewport.contentHeight - hardwareViewport.height)
                    radius: 3
                    color: hardwareScrollMouse.pressed ? Theme.c("#8062bc") : Theme.c("#c5b6df")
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
            color: activeFocus ? Theme.ink("#2f1b72") : Theme.ink("#554478")
            font.family: root.uiFont
            font.pixelSize: 13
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
        x: 0 + root.leftWidth
        width: root.width - x
        height: root.height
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
                color: Theme.c("#ddcdff")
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
                    color: Theme.c("#9f6df1")
                    opacity: 0.025 + index * 0.003
                }
            }
            Rectangle {
                x: -157; y: -133
                width: 314; height: 266
                radius: 133
                color: "transparent"
                border.width: 1
                border.color: Theme.c("#32d2bbff")
            }
            Rectangle {
                x: -77; y: -77
                width: 154; height: 154
                radius: 77
                gradient: Gradient {
                    GradientStop { position: 0; color: Theme.c("#b6a0ef") }
                    GradientStop { position: 0.46; color: Theme.c("#6450a1") }
                    GradientStop { position: 1; color: Theme.c("#1a1835") }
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
                MouseArea { anchors.fill:parent; cursorShape:Qt.PointingHandCursor; onClicked:root.gameHistoryRequested(gameItem.modelData.name) }
                Rectangle {
                    x: 43; y: 5; width: 64; height: 96
                    radius: 9
                    border.color: Theme.c("#b5a3de")
                    gradient: Gradient {
                        GradientStop { position: 0; color: Theme.c("#9272cd") }
                        GradientStop { position: 1; color: Theme.c("#382755") }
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
                        color: Theme.c("white")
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
                        border.color: Theme.c("#b5a3de")
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: coverImage.status !== Image.Ready
                        text: "✦"
                        color: Theme.ink("#f5edff")
                        font.pixelSize: 31
                    }
                }
                Text {
                    x: 0; y: 108; width: parent.width
                    text: gameItem.modelData.name
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    color: Theme.ink("#f8f4ff")
                    font.family: root.uiFont
                    font.pixelSize: 12
                }
            }
        }

        Text {
            x: 26; y: 27
            text: "最近测试的游戏"
            color: Theme.ink("#f8f4ff")
            font.family: root.uiFont
            font.pixelSize: 23
            font.bold: true
        }
        Text {
            x: 27; y: 65
            text: "每颗星球代表一款曾测试的游戏"
            color: Theme.ink("#c8bbe1")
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
            color: Theme.c("#304f3a7d")
            border.color: activeFocus ? Theme.c("#ffffff") : Theme.c("#756392")
            Text {
                anchors.centerIn: parent
                text: "全部历史 ↗"
                color: Theme.ink("#f5efff")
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
            color: Theme.ink("#e9dfff")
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
            color: Theme.ink("#c8bbe1")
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
            border.color: activeFocus ? Theme.c("#ffffff") : Theme.c("#b79ae9")
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.c("#7758bd") }
                GradientStop { position: 1; color: Theme.c("#523889") }
            }
            Text {
                anchors.centerIn: parent
                text: "开始第一次测试  ↗"
                color: Theme.ink("#f9f5ff")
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
            color: Theme.c("#b24f3a7d")
            border.color: Theme.c("#55d8c4ff")
            Text {
                x: 17; y: 12; width: parent.width - 31
                text: root.homeSnapshot && root.homeSnapshot.gameRows.length > 0
                      ? root.homeSnapshot.gameRows[0].name : ""
                elide: Text.ElideRight
                color: Theme.ink("white")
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
                color: Theme.ink("#d9cdeb")
                font.family: root.uiFont
                font.pixelSize: 12
            }
        }
    }
}
