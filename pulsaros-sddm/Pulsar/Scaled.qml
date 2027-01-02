import QtQuick
import QtQuick.Window
import "components"

// Entry point of the theme (metadata.desktop MainScript). Hosts Main.qml inside an item scaled by the factor
// inherited from the GNOME session for this screen (see components/DisplayScale.qml). At scale 1 this is a
// transparent pass-through, so behaviour is unchanged when no GNOME display configuration is available.
Item {
    id: host

    DisplayScale {
        id: displayScale
        screenName: Screen.name
    }

    Item {
        id: scaler
        width: host.width / displayScale.scale
        height: host.height / displayScale.scale
        scale: displayScale.scale
        transformOrigin: Item.TopLeft

        Loader {
            anchors.fill: parent
            source: "Main.qml"
        }
    }
}
