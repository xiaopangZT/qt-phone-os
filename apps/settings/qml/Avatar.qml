import QtQuick 2.15

// 圆形头像：用着色器裁圆（宿主机没有 QtGraphicalEffects）
Item {
    id: root
    Image {
        id: image
        anchors.fill: parent
        source: "qrc:/avatar.png"
        fillMode: Image.PreserveAspectCrop
        sourceSize: Qt.size(root.width * 2, root.height * 2)
        mipmap: true
        visible: false
    }
    ShaderEffect {
        anchors.fill: parent
        property variant source: image
        property real radius: width / 2
        fragmentShader: "
            varying highp vec2 qt_TexCoord0;
            uniform sampler2D source;
            uniform lowp float qt_Opacity;
            uniform highp float radius;
            void main() {
                highp float d = length((qt_TexCoord0 - 0.5) * 2.0 * radius);
                lowp float a = clamp(radius - d, 0.0, 1.0);
                gl_FragColor = texture2D(source, qt_TexCoord0) * (a * qt_Opacity);
            }"
    }
}
