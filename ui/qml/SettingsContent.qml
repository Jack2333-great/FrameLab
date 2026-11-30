pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ScrollView {
    id: root
    objectName: "workspaceSettingsContent"
    property var bridge: null
    property var preferences: null
    onVisibleChanged:if(!visible && preferences)preferences.cancelRecordingBinding()
    clip: true; padding: 28; contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: ViewportScrollBar { viewport: root }
    Column {
        width: root.availableWidth; spacing: 20
        WorkspaceHeading { text: "设置" }
        Text { width: parent.width; text: "按你的习惯使用 Frame Lab，设置会自动保存。"; color: Theme.ink("#705b82"); font.pixelSize: 13; wrapMode: Text.Wrap }
        BusinessCard {
            width: parent.width; title: "常规"
            StyledCheckBox { objectName: "quickCloseToTray"; width: parent.width; text: "关闭主窗口后隐藏到系统托盘"; checked: root.preferences ? root.preferences.closeToTray : false; onClicked: if(root.preferences) root.preferences.closeToTray=checked }
            Text { width: parent.width; text: "隐藏后继续监测；在托盘菜单或“文件 → 退出”中结束程序。"; color: Theme.ink("#705b82"); font.pixelSize: 13; wrapMode: Text.Wrap }
            StyledCheckBox { objectName: "quickAutoStart"; width: parent.width; text: "登录 Windows 时启动 Frame Lab"; enabled: !!root.preferences && root.preferences.autoStartAvailable; checked: root.preferences ? root.preferences.autoStart : false; onClicked: if(root.preferences) root.preferences.autoStart=checked }
            Text { width: parent.width; text: root.preferences && root.preferences.autoStartAvailable ? "通过已授权入口启动，无需重复右键以管理员运行。" : "正式安装版支持开机自启动。"; color: Theme.ink("#705b82"); font.pixelSize: 13; wrapMode: Text.Wrap }
        }
        BusinessCard {
            width: parent.width; title: "外观"
            StyledCheckBox { objectName: "quickDarkMode"; text: "深色主题"; checked: root.preferences ? root.preferences.darkMode : false; onClicked: if(root.preferences) root.preferences.darkMode=checked }
            Text { text: "主题颜色"; color: Theme.ink("#705486"); font.pixelSize: 13 }
            Flow { width: parent.width; spacing: 12
                Repeater { model: ["#916acb","#4c89d8","#2aa695","#cf788c","#c68b3e"]
                    AbstractButton {
                        id: swatch
                        required property string modelData
                        required property int index
                        objectName: "quickThemeColor_"+index
                        width: 50; height: 44
                        Accessible.name: ["鸢尾紫","晴空蓝","薄荷绿","玫瑰粉","琥珀金"][index]
                        ToolTip.visible: hovered; ToolTip.text: Accessible.name
                        background: Rectangle { radius: 12; color: swatch.modelData; border.width: swatch.activeFocus ? 3 : 0; border.color: Theme.c("#3d275c") }
                        contentItem: Text { text: root.preferences && Math.abs(root.preferences.accentColor.hslHue-swatch.modelDataHue)<0.025 ? "✓" : ""; color: Theme.ink("white"); horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.pixelSize: 20 }
                        readonly property color swatchColor: modelData
                        readonly property real modelDataHue: swatchColor.hslHue
                        onClicked: if(root.preferences) root.preferences.accentColor=modelData
                    }
                }
            }
        }
        BusinessCard {
            width: parent.width; title: "显示通道"
            BusinessField { width: parent.width; bridge: root.bridge; controlName: "overlayOutputModeCombo"; caption: "悬浮窗显示方式"; kind: "combo" }
            Text { width: parent.width; text: "游戏内显示优先使用 RTSS，总显示自动开启。自绘用于桌面兼容；游戏信任与安全设置保持原状。"; color: Theme.ink("#705b82"); font.pixelSize: 13; wrapMode: Text.Wrap }
        }
        BusinessCard {
            objectName: "quickOverlayTargetCard"
            width: parent.width; title: "目标游戏与显示状态"
            GridLayout {
                width: parent.width; columns: 2; columnSpacing: 18
                Repeater { model: ["overlayForegroundCheck","overlayUnavailableCheck"]
                    BusinessField { required property string modelData; bridge: root.bridge; controlName: modelData; kind: "check"; Layout.fillWidth: true }
                }
            }
            BusinessField { width: parent.width; bridge: root.bridge; controlName: "overlayTargetProcessEdit"; caption: "目标进程" }
            RowLayout { width: parent.width
                BusinessField { bridge: root.bridge; controlName: "overlayRunningWindowsCombo"; kind: "combo"; caption: "可见窗口"; Layout.fillWidth: true }
                BusinessButton { bridge: root.bridge; controlName: "overlayScanWindowsButton" }
            }
            BusinessLabel { width: parent.width; bridge: root.bridge; controlName: "overlayTargetStatus" }
            BusinessLabel { width: parent.width; bridge: root.bridge; controlName: "overlaySensorStatus" }
        }
        BusinessCard {
            objectName: "quickOverlayCompatibilityCard"
            width: parent.width; title: "全屏兼容与快捷键"
            Repeater {
                model: [["游戏识别","overlayAutoDetectCheck","check"],["配置作用域","overlayPerGameProfilesCheck","check"],["RTSS","overlayLaunchRtssCheck","check"],["显示 / 隐藏","overlayToggleShortcutEdit","key"],["位置编辑","overlayEditShortcutEdit","key"]]
                BusinessField { required property var modelData; width: parent.width; bridge: root.bridge; caption: modelData[0]; controlName: modelData[1]; kind: modelData[2] }
            }
            RowLayout { BusinessButton { bridge: root.bridge; controlName: "overlayLaunchRtssButton" }
                BusinessButton { bridge: root.bridge; controlName: "overlayRemoveProfileButton" }
            }
            BusinessLabel { width: parent.width; bridge: root.bridge; controlName: "overlayRtssStatus" }
            BusinessLabel { width: parent.width; bridge: root.bridge; controlName: "overlayProfileStatus" }
        }
        BusinessCard {
            objectName:"quickRecordingSettings"; width:parent.width; title:"游戏内录制"
            Text { width:parent.width; text:"快捷键开始或结束测试；倒计时和等待第一帧期间再次按下可取消。悬浮窗开启时显示录制状态与时长。"; wrapMode:Text.Wrap; color:Theme.ink("#705b82"); font.pixelSize:13 }
            RowLayout {
                width:parent.width
                Text { text:"录制快捷键"; color:Theme.ink("#705b82"); Layout.preferredWidth:130 }
                ActionButton {
                    id:keyCapture; objectName:"quickRecordingShortcut"; Layout.fillWidth:true
                    text:root.preferences && root.preferences.recordingBinding?(root.preferences.shortcutDraft || "按下组合键…"):(root.preferences?root.preferences.recordingShortcut:"")
                    primary:!!root.preferences && root.preferences.recordingBinding
                    onClicked:{if(root.preferences){root.preferences.beginRecordingBinding();forceActiveFocus()}}
                    Keys.priority:Keys.BeforeItem
                    Keys.onPressed:event=>{if(root.preferences && root.preferences.recordingBinding && !event.isAutoRepeat){root.preferences.captureRecordingKey(event.key,event.modifiers);event.accepted=true}}
                }
                ActionButton { objectName:"quickApplyRecordingBinding"; text:"确认绑定"; visible:!!root.preferences && root.preferences.recordingBinding; enabled:!!root.preferences && root.preferences.shortcutDraftValid; onClicked:root.preferences.applyRecordingBinding() }
                ActionButton { objectName:"quickCancelRecordingBinding"; text:"取消"; visible:!!root.preferences && root.preferences.recordingBinding; onClicked:root.preferences.cancelRecordingBinding() }
            }
            Text { objectName:"quickRecordingBindingFeedback"; width:parent.width; visible:!!root.preferences && root.preferences.recordingBinding
                text:root.preferences?root.preferences.shortcutDraftStatus:""; wrapMode:Text.Wrap; font.pixelSize:13
                color:root.preferences && root.preferences.shortcutDraftValid?"#218272":"#b64c66" }
            Text { width:parent.width; text:"点击组合键后直接按键录入。检测Windows保留组合及当前已注册占用；无法枚举游戏或其他软件内部未注册的快捷键。"; wrapMode:Text.Wrap; color:Theme.ink("#9583a7"); font.pixelSize:12 }
            RowLayout {
                Text { text:"开始倒计时"; color:Theme.ink("#705b82"); Layout.preferredWidth:130 }
                StyledComboBox { objectName:"quickRecordingCountdown"; model:["立即开始","3秒","5秒","10秒"]; currentIndex:root.preferences?[0,3,5,10].indexOf(root.preferences.recordingCountdown):1; onActivated:if(root.preferences)root.preferences.recordingCountdown=[0,3,5,10][currentIndex] }
            }
            StyledCheckBox { objectName:"quickRecordingSounds"; text:"倒计时、开始和结束时播放提示音"; checked:root.preferences?root.preferences.recordingSounds:true; onClicked:if(root.preferences)root.preferences.recordingSounds=checked }
            Text { width:parent.width; text:root.preferences?root.preferences.recordingShortcutStatus:""; wrapMode:Text.Wrap; color:Theme.ink("#9583a7"); font.pixelSize:12 }
        }

    }
}
