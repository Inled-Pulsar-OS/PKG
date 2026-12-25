import QtQuick

// layer.effect for a Label: fills the glyphs with Liquid Glass (blurred, refracted backdrop, frosted, lit rim).
// Because it is applied to the label's own layer texture it can never drift from the text.
ShaderEffect {
    id: fx
    property Item label: null          // the Label this effect is attached to
    property variant src: null         // shared ShaderEffectSource of the backdrop
    property Item backdrop: null
    // Every length is relative to the label's own height, so the lettering looks the same at any size / DPI.
    readonly property real unit: Math.max(height, 1) / 130.0
    property real blur: 2.5 * unit
    property real frost: 0.20
    property real refract: 1.0
    property real bevel: Math.max(1.2, 5.0 * unit)
    property vector2d size: Qt.vector2d(width, height)
    property vector2d srcSize: backdrop ? Qt.vector2d(backdrop.width, backdrop.height) : Qt.vector2d(1, 1)
    property vector2d srcOrigin: Qt.vector2d(0, 0)

    function refreshOrigin() {
        if (!label || !backdrop) return
        var p = label.mapToItem(backdrop, 0, 0)
        if (Math.abs(p.x - srcOrigin.x) > 0.01 || Math.abs(p.y - srcOrigin.y) > 0.01)
            srcOrigin = Qt.vector2d(p.x, p.y)
    }
    FrameAnimation {
        running: fx.label !== null && fx.backdrop !== null
        onTriggered: fx.refreshOrigin()
    }
    Component.onCompleted: refreshOrigin()

    fragmentShader: "../shaders/glasstext.frag.qsb"
}
