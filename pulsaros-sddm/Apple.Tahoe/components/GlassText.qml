import QtQuick

// Draws `target` (an Item with white text) as Liquid Glass lettering over the greeter backdrop.
// The target is hidden; its alpha is used as the glyph mask.
Item {
    id: glassText

    property Item target: null
    property Item source: null     // shared ShaderEffectSource of the backdrop
    property Item backdrop: null
    property vector2d origin: Qt.vector2d(0, 0)
    property real blurRadius: 14
    property real frost: 0.34

    function refreshOrigin() {
        if (!backdrop || !target) return
        var p = target.mapToItem(backdrop, 0, 0)
        if (Math.abs(p.x - origin.x) > 0.01 || Math.abs(p.y - origin.y) > 0.01)
            origin = Qt.vector2d(p.x, p.y)
    }

    FrameAnimation {
        running: glassText.visible && glassText.backdrop !== null
        onTriggered: glassText.refreshOrigin()
    }
    Component.onCompleted: refreshOrigin()

    ShaderEffectSource {
        id: maskSource
        sourceItem: glassText.target
        hideSource: glassText.visible
        live: true
        visible: false
        width: 1
        height: 1
    }

    ShaderEffect {
        x: glassText.target ? glassText.target.x : 0
        y: glassText.target ? glassText.target.y : 0
        width: glassText.target ? glassText.target.width : 0
        height: glassText.target ? glassText.target.height : 0
        visible: glassText.source !== null && glassText.target !== null && width > 1
        property variant mask: maskSource
        property variant src: glassText.source
        property vector2d size: Qt.vector2d(width, height)
        property vector2d srcOrigin: glassText.origin
        property vector2d srcSize: glassText.backdrop ? Qt.vector2d(glassText.backdrop.width, glassText.backdrop.height) : Qt.vector2d(1, 1)
        property real blur: glassText.blurRadius
        property real frost: glassText.frost
        fragmentShader: "../shaders/glasstext.frag.qsb"
    }
}
