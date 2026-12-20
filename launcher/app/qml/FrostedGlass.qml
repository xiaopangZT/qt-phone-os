import QtQuick 2.15
import "."

// 毛玻璃：把 backdrop 在本控件下方的那一块缩小采样、模糊、叠一层白色，再裁成圆角。
// backdrop 必须和本控件的父级在同一坐标系里（这里都铺满 screen）。
Item {
    id: root
    property Item backdrop
    property real radius: Theme.dockRadius
    property color tint: Theme.dockTint

    ShaderEffectSource {
        id: snapshot
        sourceItem: root.backdrop
        hideSource: false
        visible: false
        smooth: true
        sourceRect: Qt.rect(root.x, root.y, root.width, root.height)
        textureSize: Qt.size(Math.max(1, Math.round(root.width / Theme.glassDownsample)),
                             Math.max(1, Math.round(root.height / Theme.glassDownsample)))
    }

    ShaderEffect {
        anchors.fill: parent
        property variant source: snapshot
        readonly property size size: Qt.size(width, height)
        property real radius: root.radius
        property color tint: root.tint
        readonly property point texel: Qt.point(1.2 / snapshot.textureSize.width, 1.2 / snapshot.textureSize.height)

        fragmentShader: "
            varying highp vec2 qt_TexCoord0;
            uniform sampler2D source;
            uniform lowp float qt_Opacity;
            uniform highp vec2 size;
            uniform highp float radius;
            uniform lowp vec4 tint;
            uniform highp vec2 texel;
            void main() {
                lowp vec4 c = vec4(0.0);
                for (int i = -1; i <= 1; ++i)
                    for (int j = -1; j <= 1; ++j)
                        c += texture2D(source, qt_TexCoord0 + vec2(float(i), float(j)) * texel);
                c = c / 9.0;
                // Qt 5 传给着色器的颜色是预乘 alpha 的，先还原
                c.rgb = mix(c.rgb, tint.rgb / max(tint.a, 0.001), tint.a);
                c.a = 1.0;
                highp vec2 p = qt_TexCoord0 * size;
                highp vec2 q = abs(p - size * 0.5) - (size * 0.5 - vec2(radius));
                highp float d = length(max(q, 0.0)) - radius;
                lowp float a = clamp(0.5 - d, 0.0, 1.0);
                gl_FragColor = c * (a * qt_Opacity);
            }"
    }

    // 细描边，让玻璃边缘更清楚
    Rectangle {
        anchors.fill: parent
        radius: root.radius
        color: "transparent"
        border.color: "#40ffffff"
        border.width: 1
    }
}
