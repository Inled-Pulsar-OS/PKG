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
            text: Qt.formatDateTime(clockRoot.currentTime, "dddd, MMMM d")
            color: "#ffffff"
            opacity: 0.92
            style: softwareRendering ? Text.Outline : Text.Normal
            styleColor: softwareRendering ? ColorScope.backgroundColor : "transparent"
            font.pointSize: 18
            font.weight: Font.Medium
            font.capitalization: Font.Capitalize
            Layout.alignment: Qt.AlignHCenter
            font.family: fontdisplay.name !== "" ? fontdisplay.name : (fontbold.name !== "" ? fontbold.name : "SF Pro Display")

            layer.enabled: true
            layer.effect: DropShadow {
                horizontalOffset: 0
                verticalOffset: 2
                radius: 10
                samples: 16
                color: "#60000000"
            }
        }

        Label {
            text: Qt.formatDateTime(clockRoot.currentTime, "H:mm")
            color: "#ffffff"
            style: softwareRendering ? Text.Outline : Text.Normal
            styleColor: softwareRendering ? ColorScope.backgroundColor : "transparent"
            font.pointSize: 108
            font.weight: Font.DemiBold
            Layout.alignment: Qt.AlignHCenter
            font.family: fontdisplay.name !== "" ? fontdisplay.name : (fontbold.name !== "" ? fontbold.name : "SF Pro Display")

            layer.enabled: true
            layer.effect: DropShadow {
                horizontalOffset: 0
                verticalOffset: 4
                radius: 24
                samples: 24
                color: "#75000000"
            }
        }
    }
}
