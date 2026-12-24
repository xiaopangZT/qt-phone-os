import QtQuick 2.15

// 单色图标：SVG 是白色线条，用着色器换成 color（宿主机没有 QtGraphicalEffects）
Item {
    id: root
    property string name: ""
    property color color: "black"
    property int size: 48
    width: size
    height: size

    Image {
        id: image
        anchors.fill: parent
        visible: false
        source: root.name === "" ? "" : "qrc:/icons/" + root.name + ".svg"
        sourceSize: Qt.size(root.size, root.size)
    }
    ShaderEffect {
        anchors.fill: parent
        property var source: image
        property color tint: root.color
        fragmentShader: "
            varying highp vec2 qt_TexCoord0;
            uniform sampler2D source;
            uniform lowp vec4 tint;
            uniform lowp float qt_Opacity;
            void main() {
                gl_FragColor = tint * texture2D(source, qt_TexCoord0).a * qt_Opacity;
            }"
    }
}
