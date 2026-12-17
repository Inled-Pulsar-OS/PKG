import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Qt5Compat.GraphicalEffects

Item {
    id: clockRoot
    implicitWidth: clockLayout.implicitWidth
    implicitHeight: clockLayout.implicitHeight

    FontLoader {
        id: fontdisplay
        source: "../fonts/SF-Pro-Display-Regular.otf"
    }

    FontLoader {
        id: fontlight
        source: "../fonts/SF-Pro-Display-Light.otf"
    }

    FontLoader {
        id: fontbold
        source: "../fonts/SFUIText-Semibold.otf"
    }

    FontLoader {
        id: fontOpenRundeSemibold
        source: "../fonts/OpenRunde-Semibold.otf"
    }

    FontLoader {
        id: fontOpenRundeRegular
        source: "../fonts/OpenRunde-Regular.otf"
    }

    // Liquid Glass lettering (set by Main.qml while the Liquid Glass extension is active).
    property bool glass: false
    property Item glassSource: null
    property Item glassBackdrop: null

    readonly property bool softwareRendering: GraphicsInfo.api === GraphicsInfo.Software
    property date currentTime: new Date()

    Timer {
        interval: 1000
        running: true
        repeat: true
        onTriggered: {
            clockRoot.currentTime = new Date()
        }
    }

    ColumnLayout {
        id: clockLayout
        anchors.centerIn: parent
        spacing: 0

        Label {
            id: dateLabel
            text: Qt.formatDateTime(clockRoot.currentTime, "dddd, MMMM d")
            color: "#E8EEF6"
            opacity: clockRoot.glass ? 1.0 : 0.88
            style: softwareRendering ? Text.Outline : Text.Normal
            styleColor: softwareRendering ? ColorScope.backgroundColor : "transparent"
            font.pixelSize: 24
            font.weight: Font.DemiBold
            font.capitalization: Font.Capitalize
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: -10
            font.family: fontOpenRundeSemibold.name !== "" ? fontOpenRundeSemibold.name : (fontdisplay.name !== "" ? fontdisplay.name : "SF Pro Display")

            layer.enabled: true
            layer.effect: clockRoot.glass ? dateGlass : dateShadow
            Component { id: dateShadow; DropShadow { horizontalOffset: 0; verticalOffset: 1.5; radius: 10; samples: 16; color: "#55000000" } }
            Component { id: dateGlass; GlassTextEffect { label: dateLabel; bevel: 2.2; frost: 0.30; src: clockRoot.glassSource; backdrop: clockRoot.glassBackdrop } }
        }

        Label {
            id: timeLabel
            text: Qt.formatDateTime(clockRoot.currentTime, "H:mm")
            color: "#ffffff"
            opacity: clockRoot.glass ? 1.0 : 0.86
            style: softwareRendering ? Text.Outline : Text.Normal
            styleColor: softwareRendering ? ColorScope.backgroundColor : "transparent"
            font.pixelSize: 132
            font.weight: Font.Bold
            font.letterSpacing: -2.0
            Layout.alignment: Qt.AlignHCenter
            font.family: fontOpenRundeSemibold.name !== "" ? fontOpenRundeSemibold.name : (fontdisplay.name !== "" ? fontdisplay.name : "SF Pro Display")

            layer.enabled: true
            layer.effect: clockRoot.glass ? timeGlass : timeShadow
            Component { id: timeShadow; DropShadow { horizontalOffset: 0; verticalOffset: 3; radius: 20; samples: 24; color: "#60000000" } }
            Component { id: timeGlass; GlassTextEffect { label: timeLabel; src: clockRoot.glassSource; backdrop: clockRoot.glassBackdrop } }
        }
    }

}
