pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: root
    objectName: "workspaceRtssLimitContent"
    property var controller: null
    property var status: ({available: false, running: false})
    property var games: []
    property string selectedProcess: ""
    property bool editing: false
    property string draft: ""
    property int draftMode: -1
    property string globalDraft: ""
    property string message: ""
    property bool messageOk: false
    property string globalMessage: ""
    property bool globalMessageOk: false
    property string listMessage: ""
    property bool listMessageOk: false
    property int launchChecks: 0
    readonly property bool canApply: status.available && selectedProcess !== "" && validFps(draft)
    // 顺序与 RTSS SDK 的 SyncLimiter 值一致。
    readonly property var limiterModes: [
        { english: "Async", chinese: "异步", detail: "RTSS 的常规限帧方式，适合日常使用。" },
        { english: "Front Edge Sync", chinese: "前沿同步", detail: "提交画面前等待，使帧的提交间隔更均匀。" },
        { english: "Back Edge Sync", chinese: "后沿同步", detail: "提交画面后等待，使渲染起点更均匀，侧重降低延迟。" },
        { english: "NVIDIA Reflex", chinese: "", detail: "使用 NVIDIA 限帧器，主要用于 DLSS 帧生成。需 NVIDIA 显卡与 DX11/12，其他情况回退异步。" }
    ]
    readonly property var limiterModeOptions: limiterModes.map(mode => mode.chinese
        ? mode.chinese + "（" + mode.english + "）" : mode.english)

    function validFps(value) {
        return /^[0-9]+(\.[0-9]{1,3})?$/.test(value)
    }

    function refresh() {
        if (!controller) return
        status = controller.readRtssFrameLimit("")
        globalDraft = status.available ? status.fps : ""
        refreshGames()
    }

    function refreshGames() {
        if (controller) games = Array.from(controller.rtssFrameLimitProfiles())
    }

    function beginGame(name) {
        const saved = games.find(game => game.name.toLowerCase() === name.toLowerCase())
        selectedProcess = saved ? saved.name : name
        editing = !!saved
        draft = saved && saved.available ? saved.fps : ""
        draftMode = (saved || controller.readRtssFrameLimit(name)).mode ?? -1
        message = ""
        listMessage = ""
        gameFps.forceActiveFocus()
    }

    function removeGame(name) {
        const result = controller.removeRtssFrameLimit(name)
        if (result.ok) {
            if (selectedProcess === name) clearGame()
            refreshGames()
        }
        listMessageOk = result.ok
        listMessage = result.ok ? "已删除 " + name + " 的独立限帧，改用全局上限。" : result.message
    }

    function clearGame() {
        selectedProcess = ""
        editing = false
        draft = ""
        draftMode = -1
        message = ""
    }

    function applyLimit() {
        if (!canApply) return
        const name = selectedProcess
        const updating = editing
        const result = controller.saveRtssFrameLimit(name, draft, draftMode)
        if (result.ok) {
            refreshGames()
            clearGame()
        }
        messageOk = result.ok
        message = result.ok ? (updating ? "已更新 " : "已添加 ") + name : result.message
        if (result.ok && !status.running) message += "。启动 RTSS 后生效。"
    }

    function applyGlobal() {
        if (!status.available || !validFps(globalDraft) || globalDraft === status.fps) return
        const result = controller.saveRtssFrameLimit("", globalDraft)
        globalMessage = result.message
        globalMessageOk = result.ok
        if (result.ok) refresh()
    }

    onVisibleChanged: {
        if (visible) refresh()
        else {
            launchPoll.stop()
            launchChecks = 0
        }
    }
    onControllerChanged: if (visible) refresh()

    component FpsField: StyledTextField {
        Accessible.name: "帧率上限"
        maximumLength: 14
        placeholderText: "输入帧率"
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        validator: RegularExpressionValidator { regularExpression: /[0-9]+(\.[0-9]{0,3})?/ }
    }

    Timer {
        id: launchPoll
        interval: 350
        repeat: true
        onTriggered: {
            const current = root.controller.readRtssFrameLimit("")
            root.launchChecks -= 1
            if (current.running || root.launchChecks <= 0) {
                stop()
                root.launchChecks = 0
                root.status = current
                root.messageOk = current.running
                root.message = current.running ? "RTSS 已启动。" : "暂未检测到 RTSS 运行，请稍后重试。"
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 28
        spacing: 20

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Rectangle {
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                radius: 13
                color: Theme.c("#eee7fa")
                border.color: Theme.c("#e0d1f2")
                NavigationIcon { anchors.centerIn: parent; kind: "rtss"; ink: Theme.ink("#8054b5") }
            }
            WorkspaceHeading {
                text: "RTSS"
                Layout.fillWidth: true
            }
            Text {
                objectName: "quickRtssLimitStatus"
                text: root.launchChecks > 0 ? "正在启动 RTSS…" : root.status.running ? "RTSS 运行中" : root.status.available ? "RTSS 未运行" : "RTSS 配置不可用"
                font.family: "Microsoft YaHei UI"; font.pixelSize: 13
                color: root.status.running ? (Theme.dark ? "#8bd7bd" : "#267960") : Theme.ink("#705b82")
            }
            ActionButton {
                text: "启动 RTSS"
                visible: root.status.available && !root.status.running
                enabled: root.launchChecks === 0
                onClicked: {
                    const error = root.controller.startRtssForFrameLimit()
                    root.message = error
                    root.messageOk = false
                    if (!error) {
                        root.launchChecks = 12
                        launchPoll.start()
                    }
                }
            }
        }

        Item {
            id: panels
            Layout.fillWidth: true
            Layout.fillHeight: true

            ScrollView {
                id: editorScroll
                objectName: "quickRtssAddPanel"
                anchors.left: panels.left
                anchors.top: panels.top
                anchors.bottom: panels.bottom
                width: Math.min(410, panels.width * 0.40)
                clip: true
                contentWidth: availableWidth
                rightPadding: 12
                bottomPadding: 3
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: ViewportScrollBar { viewport: editorScroll }

                Column {
                    width: editorScroll.availableWidth
                    spacing: 18

                    BusinessCard {
                        width: parent.width
                        title: root.editing ? "修改游戏上限" : "添加游戏"
                        ActionButton {
                            width: parent.width
                            text: "选择游戏程序"
                            enabled: root.status.available
                            onClicked: {
                                const name = root.controller.chooseRtssGameProgram()
                                if (name) {
                                    root.refreshGames()
                                    root.beginGame(name)
                                }
                            }
                        }
                        Text {
                            width: parent.width
                            text: root.selectedProcess || "尚未选择游戏程序"
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: Theme.ink(root.selectedProcess ? "#4f356e" : "#705b82")
                            font.family: "Microsoft YaHei UI"; font.pixelSize: 13
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 10
                            Text { text: "帧率上限"; color: Theme.ink("#705b82"); font.pixelSize: 13 }
                            FpsField {
                                id: gameFps
                                objectName: "quickRtssLimitInput"
                                Layout.fillWidth: true
                                text: root.draft
                                enabled: root.status.available && root.selectedProcess !== ""
                                onTextEdited: { root.draft = text; root.message = "" }
                                onAccepted: root.applyLimit()
                            }
                            Text { text: "FPS"; color: Theme.ink("#705b82"); font.pixelSize: 13 }
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 10
                            Text { text: "限帧模式"; color: Theme.ink("#705b82"); font.pixelSize: 13 }
                            StyledComboBox {
                                objectName: "quickRtssLimiterMode"
                                Accessible.name: "限帧模式"
                                Layout.fillWidth: true
                                enabled: !!root.status.modeSupported && root.selectedProcess !== ""
                                model: root.limiterModeOptions
                                currentIndex: root.selectedProcess ? root.draftMode : (root.status.mode ?? -1)
                                displayText: currentIndex >= 0 ? currentText
                                    : root.status.modeSupported ? "沿用 RTSS 设置" : "当前 RTSS 不支持选择模式"
                                onActivated: function(index) { root.draftMode = index }
                            }
                        }
                        Text {
                            width: parent.width
                            text: root.status.available ? "0 表示不限帧" : root.status.error || ""
                            color: Theme.ink("#705b82"); font.pixelSize: 13
                            textFormat: Text.PlainText; wrapMode: Text.Wrap
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 10
                            ActionButton {
                                objectName: "quickRtssApplyLimit"
                                text: root.editing ? "保存修改" : "添加"
                                primary: true
                                enabled: root.canApply
                                Layout.fillWidth: true
                                onClicked: root.applyLimit()
                            }
                            ActionButton {
                                text: "取消修改"
                                visible: root.editing
                                onClicked: root.clearGame()
                            }
                        }
                        Text {
                            objectName: "quickRtssLimitMessage"
                            width: parent.width
                            visible: root.message.length > 0
                            text: root.message
                            color: root.messageOk ? (Theme.dark ? "#8bd7bd" : "#267960") : (Theme.dark ? "#f6abb9" : "#a44058")
                            font.pixelSize: 13; textFormat: Text.PlainText; wrapMode: Text.Wrap
                        }
                    }

                    BusinessCard {
                        objectName: "quickRtssGlobalLimit"
                        width: parent.width
                        title: "全局默认"
                        Text {
                            width: parent.width
                            text: "适用于没有单独设置帧率上限的游戏。"
                            color: Theme.ink("#705b82"); font.pixelSize: 13; wrapMode: Text.Wrap
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 10
                            FpsField {
                                Accessible.name: "全局帧率上限"
                                Layout.fillWidth: true
                                text: root.globalDraft
                                enabled: root.status.available
                                onTextEdited: { root.globalDraft = text; root.globalMessage = "" }
                                onAccepted: root.applyGlobal()
                            }
                            Text { text: "FPS"; color: Theme.ink("#705b82"); font.pixelSize: 13 }
                            ActionButton {
                                text: "应用"
                                enabled: root.status.available && root.validFps(root.globalDraft) && root.globalDraft !== root.status.fps
                                onClicked: root.applyGlobal()
                            }
                        }
                        Text {
                            width: parent.width
                            visible: root.globalMessage.length > 0
                            text: root.globalMessage
                            color: root.globalMessageOk ? (Theme.dark ? "#8bd7bd" : "#267960") : (Theme.dark ? "#f6abb9" : "#a44058")
                            font.pixelSize: 13; textFormat: Text.PlainText; wrapMode: Text.Wrap
                        }
                    }

                    BusinessCard {
                        objectName: "quickRtssLimiterGuide"
                        width: parent.width
                        padding: 15
                        title: "限帧模式说明"
                        Column {
                            width: parent.width
                            spacing: 8
                            Repeater {
                                model: root.limiterModes
                                Column {
                                    id: modeEntry
                                    required property var modelData
                                    width: parent.width
                                    spacing: 2
                                    Text {
                                        width: parent.width
                                        text: modeEntry.modelData.english + (modeEntry.modelData.chinese
                                            ? "（" + modeEntry.modelData.chinese + "）" : "")
                                        color: Theme.ink("#4f356e")
                                        font.family: "Microsoft YaHei UI"; font.pixelSize: 13; font.weight: Font.DemiBold
                                        wrapMode: Text.Wrap
                                    }
                                    Text {
                                        width: parent.width
                                        text: modeEntry.modelData.detail
                                        color: Theme.ink("#705b82")
                                        font.family: "Microsoft YaHei UI"; font.pixelSize: 13
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }
                    }
                }
            }

            BusinessCard {
                id: gameList
                objectName: "quickRtssGameList"
                title: "已添加的游戏"
                readonly property int rowLeftInset: 12
                readonly property int rowRightInset: 8
                readonly property int columnGap: 10
                readonly property int modeWidth: 116
                readonly property int fpsWidth: 76
                readonly property int actionWidth: 56
                anchors.left: editorScroll.right
                anchors.leftMargin: 20
                anchors.right: panels.right
                anchors.top: panels.top
                anchors.bottom: panels.bottom
                ColumnLayout {
                    width: parent.width
                    height: gameList.availableContentHeight
                    spacing: 12

                    RowLayout {
                        objectName: "quickRtssGameListHeader"
                        Layout.fillWidth: true
                        Layout.leftMargin: gameList.rowLeftInset
                        Layout.rightMargin: gameScroll.rightPadding + gameList.rowRightInset
                        visible: root.games.length > 0
                        spacing: gameList.columnGap
                        Text { text: "游戏程序"; color: Theme.ink("#705b82"); font.pixelSize: 13; Layout.fillWidth: true }
                        Text {
                            objectName: "quickRtssGameModeHeader"
                            text: "锁帧模式"
                            color: Theme.ink("#705b82"); font.pixelSize: 13
                            Layout.preferredWidth: gameList.modeWidth
                        }
                        Text {
                            objectName: "quickRtssGameFpsHeader"
                            text: "帧率上限"
                            color: Theme.ink("#705b82"); font.pixelSize: 13
                            horizontalAlignment: Text.AlignRight
                            Layout.preferredWidth: gameList.fpsWidth
                        }
                        Item { Layout.preferredWidth: gameList.actionWidth * 2 + gameList.columnGap }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: root.games.length === 0
                        text: root.status.available ? "还没有添加游戏。" : "暂时无法读取游戏配置。"
                        color: Theme.ink("#705b82"); font.pixelSize: 13; wrapMode: Text.Wrap
                    }
                    // 表头和反馈位于视口外，只有游戏行随滚轮移动。
                    ScrollView {
                        id: gameScroll
                        objectName: "quickRtssGameListScroll"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 0
                        clip: true
                        rightPadding: 14
                        contentWidth: availableWidth
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        ScrollBar.vertical: ViewportScrollBar { objectName: "quickRtssGameListScrollBar"; viewport: gameScroll }

                        Column {
                            width: gameScroll.availableWidth
                            spacing: 12

                            Repeater {
                                model: root.games
                                Rectangle {
                                    id: gameRow
                                    required property var modelData
                                    objectName: "quickRtssGame_" + modelData.name
                                    width: parent.width
                                    implicitHeight: 52
                                    radius: 11
                                    color: root.selectedProcess === modelData.name ? Theme.c("#eee6fb") : Theme.c("#f9f5fc")
                                    border.color: Theme.c("#e7ddef")
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: gameList.rowLeftInset; anchors.rightMargin: gameList.rowRightInset
                                        spacing: gameList.columnGap
                                        Rectangle {
                                            Layout.preferredWidth: 34
                                            Layout.preferredHeight: 34
                                            radius: 9
                                            color: Theme.c("#eee7fa")
                                            border.color: Theme.c("#e0d1f2")
                                            Image {
                                                id: gameIcon
                                                objectName: "quickRtssGameIcon"
                                                anchors.fill: parent
                                                anchors.margins: 3
                                                source: gameRow.modelData.iconUrl || ""
                                                fillMode: Image.PreserveAspectFit
                                                asynchronous: true
                                            }
                                            NavigationIcon {
                                                anchors.centerIn: parent
                                                kind: "gamepad"
                                                visible: gameIcon.status !== Image.Ready
                                                // 使用独立纹理，让软件渲染也按滚动视口裁剪矢量占位图标。
                                                layer.enabled: visible
                                            }
                                        }
                                        Text {
                                            text: gameRow.modelData.name
                                            textFormat: Text.PlainText; elide: Text.ElideMiddle
                                            color: Theme.ink("#4f356e")
                                            font.family: "Microsoft YaHei UI"; font.pixelSize: 14
                                            Layout.fillWidth: true
                                        }
                                        Text {
                                            objectName: "quickRtssGameMode"
                                            text: gameRow.modelData.available
                                                ? (root.limiterModes[gameRow.modelData.mode]?.english ?? "—") : "—"
                                            color: Theme.ink("#705b82")
                                            font.family: "Microsoft YaHei UI"; font.pixelSize: 13
                                            elide: Text.ElideRight
                                            Layout.preferredWidth: gameList.modeWidth
                                        }
                                        Text {
                                            objectName: "quickRtssGameFps"
                                            text: !gameRow.modelData.available ? "无法读取" : gameRow.modelData.unlimited ? "不限帧" : gameRow.modelData.fps + " FPS"
                                            color: Theme.ink("#6b489a")
                                            font.family: "Microsoft YaHei UI"; font.pixelSize: 13; font.weight: Font.DemiBold
                                            horizontalAlignment: Text.AlignRight
                                            Layout.preferredWidth: gameList.fpsWidth
                                        }
                                        ActionButton {
                                            text: "修改"
                                            compact: true
                                            quiet: true
                                            Layout.preferredWidth: gameList.actionWidth
                                            enabled: gameRow.modelData.available
                                            onClicked: root.beginGame(gameRow.modelData.name)
                                        }
                                        ActionButton {
                                            objectName: "quickRtssDeleteGame"
                                            text: "删除"
                                            Accessible.name: "删除 " + gameRow.modelData.name + " 的独立限帧"
                                            compact: true
                                            quiet: true
                                            danger: true
                                            Layout.preferredWidth: gameList.actionWidth
                                            onClicked: root.removeGame(gameRow.modelData.name)
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Text {
                        objectName: "quickRtssGameListMessage"
                        Layout.fillWidth: true
                        visible: root.listMessage.length > 0
                        text: root.listMessage
                        color: root.listMessageOk ? (Theme.dark ? "#8bd7bd" : "#267960") : (Theme.dark ? "#f6abb9" : "#a44058")
                        font.pixelSize: 13; textFormat: Text.PlainText; wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
}
