import QtQuick

// A Liquid Glass lens: the wallpaper behind it is blurred, refracted at the rim and lit along the edge.
// `source` is one shared ShaderEffectSource of the whole greeter background (see Main.qml, `glassSource`).
Item {
    id: glass

    property Item source: null           // ShaderEffectSource of the backdrop
    property Item backdrop: null         // the item that source captures (for coordinates)
    property real cornerRadius: Math.min(width, height) / 2
    property real bezel: Math.min(width, height) * 0.42
    property real strength: Math.min(width, height) * 0.45
    property real blurRadius: 10
    property color tint: Qt.rgba(1, 1, 1, 0.07)

    property vector2d origin: Qt.vector2d(0, 0)

    function refreshOrigin() {
        if (!backdrop) return
        var p = glass.mapToItem(backdrop, 0, 0)
        if (Math.abs(p.x - origin.x) > 0.01 || Math.abs(p.y - origin.y) > 0.01)
            origin = Qt.vector2d(p.x, p.y)
    }

    // The greeter animates cards (shake on a wrong password), so follow the item every frame while it shows.
    FrameAnimation {
        running: glass.visible && glass.backdrop !== null
        onTriggered: glass.refreshOrigin()
    }
    onVisibleChanged: refreshOrigin()
    onWidthChanged: refreshOrigin()
    onHeightChanged: refreshOrigin()
    Component.onCompleted: refreshOrigin()

    ShaderEffect {
        anchors.fill: parent
        visible: glass.source !== null && glass.backdrop !== null && glass.width > 1 && glass.height > 1
        property variant src: glass.source
        property vector2d size: Qt.vector2d(glass.width, glass.height)
        property vector2d srcOrigin: glass.origin
        property vector2d srcSize: glass.backdrop ? Qt.vector2d(glass.backdrop.width, glass.backdrop.height) : Qt.vector2d(1, 1)
        property real radius: glass.cornerRadius
        property real bezel: glass.bezel
        property real strength: glass.strength
        property real blur: glass.blurRadius
        property color tint: glass.tint
        fragmentShader: "../shaders/liquidglass.frag.qsb"
    }
}
