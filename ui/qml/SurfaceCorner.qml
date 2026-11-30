import QtQuick
import QtQuick.Shapes

// 只覆盖圆角外面的微小区域，不把整张主页栅格化成离屏图片。
Item {
    id: corner
    property real cornerRadius: 24
    width: cornerRadius
    height: cornerRadius
    property color floorColor: Theme.c("#f8eff3")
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
        objectName: "surfaceCornerCurve"
        anchors.fill: parent
        // 曲线渲染器按像素覆盖率处理弧边，无需把整页转成纹理或开启全屏 MSAA。
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: corner.floorColor
            strokeWidth: 0
            startX: 0; startY: corner.cornerRadius
            PathLine { x: 0; y: 0 }
            PathLine { x: corner.cornerRadius; y: 0 }
            PathArc { x: 0; y: corner.cornerRadius; radiusX: corner.cornerRadius; radiusY: corner.cornerRadius; direction: PathArc.Counterclockwise }
        }
    }
    }

}
