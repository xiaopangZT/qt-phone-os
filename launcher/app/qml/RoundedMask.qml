import QtQuick 2.15

// 把 source（任意纹理提供者，如 Image 或 ShaderEffectSource）按圆角矩形裁剪。
// 不依赖 QtGraphicalEffects（宿主机没有）。
ShaderEffect {
    property variant source
    property real radius: 0
    readonly property size size: Qt.size(width, height)

    fragmentShader: "
        varying highp vec2 qt_TexCoord0;
        uniform sampler2D source;
        uniform lowp float qt_Opacity;
        uniform highp vec2 size;
        uniform highp float radius;
        void main() {
            highp vec2 p = qt_TexCoord0 * size;
            highp vec2 q = abs(p - size * 0.5) - (size * 0.5 - vec2(radius));
            highp float d = length(max(q, 0.0)) - radius;
            lowp float a = clamp(0.5 - d, 0.0, 1.0);
            gl_FragColor = texture2D(source, qt_TexCoord0) * (a * qt_Opacity);
        }"
}
