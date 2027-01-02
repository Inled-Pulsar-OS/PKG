import QtQuick

// UI scale of one screen, inherited from the GNOME session.
// Xsetup (pulsar-apply-display, root) writes /run/pulsar-sddm-display.conf with lines "scale <output> <factor>"
// after applying the GNOME monitor layout. Missing file or output -> scale 1 (previous behaviour).
// Needs QML_XHR_ALLOW_FILE_READ=1 in the greeter environment (etc/sddm.conf.d/20-pulsar-greeter.conf).
Item {
    id: root
    property string screenName: ""
    property real scale: 1.0
    property string path: "file:///run/pulsar-sddm-display.conf"

    function parse(text) {
        var lines = text.split("\n")
        for (var i = 0; i < lines.length; i++) {
            var f = lines[i].trim().split(/\s+/)
            if (f.length === 3 && f[0] === "scale" && f[1] === root.screenName) {
                var v = parseFloat(f[2])
                if (!isNaN(v) && v >= 0.5 && v <= 4)
                    root.scale = v
            }
        }
    }

    function load() {
        if (screenName === "")
            return
        var xhr = new XMLHttpRequest()
        xhr.onreadystatechange = function() {
            if (xhr.readyState === XMLHttpRequest.DONE && xhr.responseText)
                root.parse(xhr.responseText)
        }
        try { xhr.open("GET", path); xhr.send() } catch (e) {}
    }

    onScreenNameChanged: load()
    Component.onCompleted: load()
}
