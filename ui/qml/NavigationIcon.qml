import QtQuick
import QtQuick.Shapes

// 24×24矢量路径按几何重绘，不依赖英文字母或平台字体图标。
Item {
    id: root
    property string kind: "home"
    property color ink: Theme.ink("#83768e")
    width: 24; height: 24
    Loader {
        id: vectorLoader
        anchors.fill: parent
        sourceComponent: vectorComponent
        Connections {
            target: Theme
            function onGraphicsGenerationChanged() { vectorLoader.active=false; vectorLoader.active=true }
        }
    }
    Component {
        id: vectorComponent
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"; strokeColor: root.ink; strokeWidth: 1.8
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathSvg {
                path: root.kind === "home" ? "M3 10.5 L12 3 L21 10.5 M5.5 9 V21 H10 V15 H14 V21 H18.5 V9"
                    : root.kind === "sidebar" ? "M7 4 H17 Q21 4 21 8 V16 Q21 20 17 20 H7 Q3 20 3 16 V8 Q3 4 7 4 Z M9 5 V19"
                    : root.kind === "settings" ? "M9 3 H15 L16 6 L19 7 L21 12 L19 17 L16 18 L15 21 H9 L8 18 L5 17 L3 12 L5 7 L8 6 Z M16 12 A4 4 0 1 1 8 12 A4 4 0 1 1 16 12"
                    : root.kind === "test" ? "M5 5 H19 Q21 5 21 7 V17 Q21 19 19 19 H5 Q3 19 3 17 V7 Q3 5 5 5 M6 12 H9 L11 8 L14 16 L16 12 H18 M9 22 H15"
                    : root.kind === "monitor" ? "M2 12 Q12 0 22 12 Q12 24 2 12 Z M16 12 A4 4 0 1 1 8 12 A4 4 0 1 1 16 12"
                    : root.kind === "history" ? "M5 3 H17 Q20 3 20 6 V18 Q20 21 17 21 H5 Q3 21 3 18 V6 Q3 3 5 3 Z M7 7 H16 M7 11 H11 M7 15 H10 M13 15 L15 17 L18 13"
                    : root.kind === "rtss" ? "M4.6 18 A9 9 0 1 1 19.4 18 M7.2 18 H16.8 M12 13.5 L16.5 8.6 M12 6.5 V8 M6.6 9.6 L7.7 10.6"
                    : root.kind === "gamepad" ? "M7.5 7 H16.5 Q20 7 21 11 L22 16 Q22.4 19.8 19 19 L16 16 H8 L5 19 Q1.6 19.8 2 16 L3 11 Q4 7 7.5 7 Z M6 11.5 H10 M8 9.5 V13.5 M15.5 10.5 H16 M18 13 H18.5"
                    : "M3 21 H21 M4 20 V11 H9 V20 M9 20 V4 H15 V20 M15 20 V14 H20 V20"
            }
        }
    }
    }

}
