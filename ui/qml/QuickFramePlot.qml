pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes

Item {
    id: root
    property var curve: ({ points: [], left: 0, right: 120, upper: 60 })
    property color lineColor: Theme.dark ? "#bda1ff" : "#865aca"
    property string emptyText: "暂无曲线数据"
    property var overlays: []
    property var displayedCurve: ({})
    property var displayedOverlays: []
    property bool showDisplayedReferences: false
    readonly property color displayedLineColor: Theme.dark ? "#53cbd3" : "#087d89"
    property bool distinguishOverlays:false
    // 同报告异单位对照可以让指定单位共用纵轴，其余曲线保留自身范围。
    property bool independentAxes: false
    property string sharedAxisUnit: ""
    property bool inspectionEnabled: false
    readonly property real inspectedSeconds:inspectionEnabled && rangeMouse.containsMouse?timeAt(rangeMouse.mouseX):-1
    property var events: []
    property string eventClock: "frameSeconds"
    property real selectionFrom: -1
    property real selectionTo: -1
    signal selectionCanceled()
    property bool selectionEnabled: false
    signal rangeSelected(real fromSeconds,real toSeconds)
    property bool selecting: false
    property real dragStart: 0
    property real dragEnd: 0
    function timeAt(x) { return curve.left + Math.max(0,Math.min(plotWidth,x))/plotWidth*(curve.right-curve.left) }
    objectName: "quickFramePlot"
    implicitHeight: 265
    readonly property real leftEdge: 98
    readonly property real plotWidth: Math.max(1, width - leftEdge - 25)
    readonly property real plotHeight: Math.max(1, height - 62)
    readonly property real lower: Number(curve.lower || 0)
    // 绘图刻度取易读的整步长；原始采样和统计值保持不变。
    function upperFor(source) {
        const base=Number(source.lower || 0)
        if(source.unit === "%" && base === 0)return 100
        const raw = Math.max(0.001, Number(source.upper || 60)-base) / 4
        const power = Math.pow(10, Math.floor(Math.log10(raw)))
        for(const step of [1,1.25,1.5,2,2.5,3,4,5,7.5,10])if(step*power >= raw)return base+4*step*power
        return Number(source.upper || 60)
    }
    readonly property var displayedSources: displayedOverlays.length ? displayedOverlays
        : (displayedCurve.statistics || {}).available ? [{curve:displayedCurve,color:displayedLineColor}] : []
    readonly property real sharedAxisUpper: Math.max(0,...overlays.filter(source=>source.curve.unit===sharedAxisUnit)
        .map(source=>upperFor(source.curve)))
    function independentUpperFor(source) {
        return sharedAxisUnit && source.unit===sharedAxisUnit ? Math.max(upperFor(source),sharedAxisUpper) : upperFor(source)
    }
    readonly property real axisUpper: independentAxes ? independentUpperFor(curve)
        : Math.max(upperFor(curve), ...displayedSources.map(source=>upperFor(source.curve)))
    function tick(value) {
        if(Math.abs(value)>=10000)return (value/1000).toFixed(Math.abs(value)%1000 ? 1 : 0)+"k"
        const precision = curve.unit === "V" ? 3 : curve.unit === "°C" || axisUpper-lower < 4 ? 1 : 0
        return Number(value).toLocaleString(Qt.locale(), 'f', precision)
    }
    function timeTick(value) {
        const step=Math.abs(curve.right-curve.left)/4
        const decimals=step<.1?3:step<1?2:Math.abs(step-Math.round(step))>.001?1:0
        return Number(value).toFixed(decimals)
    }
    readonly property var segments: {
        let result=[]
        const originals=overlays.length?overlays:[{curve:curve,color:lineColor}]
        const sources=originals.concat(displayedSources)
        for(const source of sources) {
            const sourceLower=independentAxes?Number(source.curve.lower || 0):lower
            const sourceUpper=independentAxes?independentUpperFor(source.curve):axisUpper
            let segment=[]
            for(const point of (source.curve.points || [])) {
                if(point.y===null || point.y===undefined || !isFinite(point.y)) {
                    if(segment.length)result.push({points:segment,color:source.color,sourceIndex:source.sourceIndex || 0})
                    segment=[];continue
                }
                segment.push(Qt.point(leftEdge+(point.x-curve.left)/Math.max(.001,curve.right-curve.left)*plotWidth,
                    26+plotHeight*(1-(point.y-sourceLower)/Math.max(.001,sourceUpper-sourceLower))))
            }
            if(segment.length)result.push({points:segment,color:source.color,sourceIndex:source.sourceIndex || 0})
        }
        return result
    }
    function distance(a,b) { return Math.sqrt((a.r-b.r)**2+(a.g-b.g)**2+(a.b-b.b)**2) }
    function luminance(color) {
        const linear=v=>v<=.04045?v/12.92:Math.pow((v+.055)/1.055,2.4)
        return .2126*linear(color.r)+.7152*linear(color.g)+.0722*linear(color.b)
    }
    readonly property bool hasDisplayedReferences: showDisplayedReferences && !!(displayedCurve.statistics || {}).available
    readonly property var referenceColors: {
        let used=[Theme.accent,lineColor],chosen=[]
        const background=luminance(Qt.tint(Theme.c("#fefcff"),"transparent"))
        for(const source of overlays.concat(displayedSources))used.push(Qt.tint(source.color,"transparent"))
        // 六指标叠加时从多组亮度中挑选最远颜色，避免固定备用色撞上已有曲线。
        for(let i=0;i<(hasDisplayedReferences?6:3);i++) {
            let best=Qt.rgba(1,0,0,1),score=-1
            for(let h=0;h<24;h++)for(const light of (Theme.dark?[.55,.70,.85]:[.22,.38,.52])) {
                const candidate=Qt.hsla(h/24,.8,light,1)
                const ink=luminance(candidate)
                if((Math.max(ink,background)+.05)/(Math.min(ink,background)+.05)<4.5)continue
                const separation=Math.min(...used.concat(chosen).map(c=>distance(candidate,c)))
                if(separation>score){score=separation;best=candidate}
            }
            chosen.push(best)
        }
        return chosen
    }
    readonly property var referenceBands: {
        let rows=[]
        function addRows(stats,keyPrefix,labelPrefix,colorOffset) {
            if(!stats.available)return
            const metrics=[{key:"maximum",label:"最高"},{key:"minimum",label:"最低"},{key:"average",label:"平均"}]
            for(let i=0;i<metrics.length;i++) {
                const value=Number(stats[metrics[i].key])
                const lineY=26+plotHeight*(1-(value-lower)/Math.max(.001,axisUpper-lower))
                const color=referenceColors[colorOffset+i] || displayedLineColor
                rows.push({key:keyPrefix+metrics[i].key,name:labelPrefix+metrics[i].label,
                    color:color,value:value,lineY:lineY,labelY:lineY-8})
            }
        }
        addRows(curve.statistics || ({}),"",hasDisplayedReferences?"原始":"",0)
        if(hasDisplayedReferences)addRows(displayedCurve.statistics,"displayed_","显示",3)
        if(!rows.length)return rows
        const ordered=rows.slice().sort((a,b)=>a.labelY-b.labelY)
        // 六组数值相近时从两端排开，保持标签在图内。
        const offset=Math.min(18,Math.max(0,plotHeight-18)/Math.max(1,ordered.length-1))
        for(let i=0;i<ordered.length;i++)ordered[i].labelY=Math.max(26,ordered[i].labelY,i?ordered[i-1].labelY+offset:26)
        const last=ordered.length-1
        ordered[last].labelY=Math.min(ordered[last].labelY,Math.max(26,26+plotHeight-18))
        for(let i=last-1;i>=0;i--)ordered[i].labelY=Math.min(ordered[i].labelY,ordered[i+1].labelY-offset)
        return rows
    }
    readonly property bool hasSelection:selecting || (selectionFrom>=0 && selectionTo>selectionFrom)
    readonly property real selectionLeft:selecting?Math.min(dragStart,dragEnd):Math.max(0,(selectionFrom-curve.left)/Math.max(.001,curve.right-curve.left)*plotWidth)
    readonly property real selectionRight:selecting?Math.max(dragStart,dragEnd):Math.min(plotWidth,(selectionTo-curve.left)/Math.max(.001,curve.right-curve.left)*plotWidth)
    Rectangle {
        x:root.leftEdge; y:26; width:root.plotWidth; height:root.plotHeight; radius:7
        gradient: Gradient { GradientStop { position:0; color:Theme.c("#f8f5fc") } GradientStop { position:1; color:Theme.c("#fefcff") } }
    }
    Text { x:root.leftEdge; y:2; text:root.curve.unit || "FPS"; color:Theme.ink("#705b82"); font.pixelSize: 12; font.family:"Microsoft YaHei UI" }
    Text { anchors.right:parent.right; y:root.height-19; text:root.curve.xUnit || "帧序号"; color:Theme.ink("#806a99"); font.pixelSize: 12 }
    // 折线和坐标轴都是场景图元素，拉伸时重新计算几何而非放大旧截图。
    Repeater {
        model: 5
        Item {
            required property int index
            x: 0; y: 26 + root.plotHeight * index / 4; width: root.width
            Rectangle { x: root.leftEdge; width: root.plotWidth; height: 1; color: Theme.c("#ebe4f3") }
            Text { visible:root.referenceBands.length===0; x: 0; y: -8; width: 88; horizontalAlignment: Text.AlignRight; text: root.tick(root.lower+(root.axisUpper-root.lower) * (1 - parent.index / 4)); color: Theme.ink("#705b82"); font.pixelSize: 12 }
        }
    }
    Repeater {
        model: 5
        Item {
            required property int index
            x: root.leftEdge + root.plotWidth * index / 4; y: 26
            Rectangle { width: 1; height: root.plotHeight; color: Theme.c("#f0ebf6") }
            Text { x: -26; y: root.plotHeight + 8; width: 52; horizontalAlignment: Text.AlignHCenter; text:root.timeTick(root.curve.left + (root.curve.right - root.curve.left) * parent.index / 4); color: Theme.ink("#705b82"); font.pixelSize: 12 }
        }
    }
    Repeater {
        model:root.segments
        Loader {
            id:segmentLoader
            required property var modelData
            width:root.width; height:root.height
            Connections { target:Theme; function onGraphicsGenerationChanged(){segmentLoader.active=false; segmentLoader.active=true} }
            sourceComponent: Component {
            Shape {
            id:segmentShape
            property var modelData: segmentLoader.modelData.points
            // 折线不依赖CurveRenderer的主题重建缓存，避免切换深色后只剩参考线。
            width:root.width; height:root.height; preferredRendererType: Shape.GeometryRenderer
            ShapePath {
                strokeColor:segmentLoader.modelData.color; strokeWidth:1.2; fillColor:"transparent"
                strokeStyle:root.distinguishOverlays && segmentLoader.modelData.sourceIndex>0?ShapePath.DashLine:ShapePath.SolidLine
                dashPattern:segmentLoader.modelData.sourceIndex%2===1?[8,5]:[2,5]
                dashOffset:segmentLoader.modelData.sourceIndex*2
                capStyle:ShapePath.RoundCap; joinStyle:ShapePath.RoundJoin
                startX:segmentShape.modelData[0].x; startY:segmentShape.modelData[0].y
                PathPolyline { path:segmentShape.modelData }
            }
            Rectangle {
                visible:segmentShape.modelData.length===1
                x:segmentShape.modelData[0].x-3; y:segmentShape.modelData[0].y-3
                width:6; height:6; radius:3; color:segmentLoader.modelData.color
            }
        }
            }
        }
    }
    Repeater {
        model:root.referenceBands
        Item {
            required property var modelData
            required property int index
            id:referenceBand; objectName:"plotReference_"+modelData.key; width:root.width; height:root.height
            Item {
                id:referencePath
                objectName:"plotReferencePath_"+referenceBand.modelData.key
                x:root.leftEdge;y:referenceBand.modelData.lineY;width:root.plotWidth;height:1.3
                readonly property int stride:root.hasDisplayedReferences?18:12
                // 水平细线直接用场景图短线，避免CurveRenderer丢弃零高度路径；重合值错开虚线相位。
                Repeater {
                    model:Math.ceil(root.plotWidth/referencePath.stride)
                    Rectangle {
                        required property int index
                        x:index*referencePath.stride+referenceBand.index*(root.hasDisplayedReferences?3:4)
                        y:0;width:Math.max(0,Math.min(root.hasDisplayedReferences?2.7:3.5,root.plotWidth-x))
                        height:1.3;color:referenceBand.modelData.color
                    }
                }
            }
            Rectangle {
                x:0;y:referenceBand.modelData.labelY-2;width:92;height:18;radius:4;color:Theme.c("#fefcff")
                Text { anchors.fill:parent; horizontalAlignment:Text.AlignRight;rightPadding:5;text:referenceBand.modelData.name+" "+Number(referenceBand.modelData.value).toLocaleString(Qt.locale(),'f',1);font.pixelSize:11;color:referenceBand.modelData.color }
            }
        }
    }
    Repeater {
        model:root.events.filter(e=>Number(e[root.eventClock])>=root.curve.left && Number(e[root.eventClock])<=root.curve.right)
        Item {
            required property var modelData
            x:root.leftEdge+(Number(modelData[root.eventClock])-root.curve.left)/Math.max(.001,root.curve.right-root.curve.left)*root.plotWidth;y:26
            width:1;height:root.plotHeight
            Rectangle { anchors.fill:parent;color:Theme.ink("#a592b0");opacity:.5 }
            Rectangle { x:-3;y:-3;width:7;height:7;radius:3.5;color:Theme.ink("#a592b0") }
        }
    }
    Rectangle {
        anchors.centerIn:parent; anchors.horizontalCenterOffset:20
        visible:root.segments.length===0; width:Math.max(1,Math.min(root.plotWidth-16, emptyLabel.implicitWidth+36)); height:46; radius:12
        color:Theme.c("#f6f0fb"); border.color:Theme.c("#e9def3")
        Text { id:emptyLabel; anchors.fill:parent; anchors.margins:8; text:root.emptyText; color:Theme.ink("#705b82"); font.family:"Microsoft YaHei UI"; font.pixelSize: 12; horizontalAlignment:Text.AlignHCenter; verticalAlignment:Text.AlignVCenter; wrapMode:Text.Wrap }
    }
    Rectangle {
        visible:root.hasSelection; x:root.leftEdge+root.selectionLeft; y:26
        width:Math.max(0,root.selectionRight-root.selectionLeft); height:root.plotHeight
        color:"#25916acb"; border.color:Theme.c("#916acb"); radius:3
    }
    Repeater {
        model:root.hasSelection?2:0
        Rectangle {
            required property int index
            objectName:index===0?"plotSelectionStartLabel":"plotSelectionEndLabel"
            x:root.leftEdge+(index===0?root.selectionLeft:root.selectionRight-width)
            y:26+root.plotHeight-height-(index===1 && root.selectionRight-root.selectionLeft<width*2?height:0)
            width:Math.min(108,root.plotWidth);height:22;radius:5;color:Theme.c("#fefcff");border.color:Theme.c("#d5c8e8")
            Text { anchors.centerIn:parent;text:(parent.index===0?"开始 ":"结束 ")+Number(root.timeAt(parent.index===0?root.selectionLeft:root.selectionRight)).toFixed(3)+" 秒";font.pixelSize:11;color:Theme.ink("#634779") }
        }
    }
    Keys.onEscapePressed:event=>{if(root.hasSelection){root.selecting=false;root.selectionCanceled();event.accepted=true}}
    Rectangle {
        visible:root.inspectedSeconds>=0;x:root.leftEdge+rangeMouse.mouseX;y:26
        width:1;height:root.plotHeight;color:Theme.ink("#705b82");opacity:.65
    }
    MouseArea {
        id:rangeMouse
        objectName:"plotRangeSelector"
        enabled:(root.selectionEnabled || root.inspectionEnabled) && root.segments.length>0
        hoverEnabled:root.inspectionEnabled
        x:root.leftEdge; y:26; width:root.plotWidth; height:root.plotHeight
        acceptedButtons:root.selectionEnabled?Qt.LeftButton:Qt.NoButton; cursorShape:Qt.CrossCursor; preventStealing:true
        onPressed:mouse=>{root.forceActiveFocus();root.dragStart=Math.max(0,Math.min(width,mouse.x));root.dragEnd=root.dragStart;root.selecting=true}
        onPositionChanged:mouse=>{if(pressed)root.dragEnd=Math.max(0,Math.min(width,mouse.x))}
        onReleased:mouse=>{
            root.dragEnd=Math.max(0,Math.min(width,mouse.x))
            if(Math.abs(root.dragEnd-root.dragStart)>=5)root.rangeSelected(root.timeAt(Math.min(root.dragStart,root.dragEnd)),root.timeAt(Math.max(root.dragStart,root.dragEnd)))
            root.selecting=false
        }
        onCanceled:root.selecting=false
        Accessible.name:"拖动选择分析时间段"
    }
}
