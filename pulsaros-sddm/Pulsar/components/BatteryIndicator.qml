import QtQuick
import QtQuick.Shapes

// Battery percentage for the greeter's top bar (macOS-menu-bar style: icon + percentage).
// Invisible on machines without a battery (desktops), so nothing is shown there.
//
// The greeter is a QML-only theme and cannot call C++ helpers, so it reads the kernel's power-supply files
// (world-readable /sys/class/power_supply/<BAT>/{capacity,status}) through XMLHttpRequest. Qt blocks file://
// reads from XMLHttpRequest unless QML_XHR_ALLOW_FILE_READ=1 is in the greeter environment
// (etc/sddm.conf.d/20-pulsar-greeter.conf). Without it the indicator simply stays hidden.
Item {
    id: root

    // Percentage 0..100, or -1 while no battery has been found.
    property int percent: -1
    property bool charging: false
    // Candidate power_supply names; the first one that answers wins (QML cannot list a directory).
    property var candidates: ["BAT0", "BAT1", "BAT2", "BATT", "CMB0", "macsmc-battery"]
    property string batteryName: ""
    property int probeIndex: 0
    property string basePath: "file:///sys/class/power_supply/"

    readonly property bool hasBattery: percent >= 0
    readonly property bool low: percent <= 20 && !charging

    visible: hasBattery
    implicitHeight: 22
    implicitWidth: row.implicitWidth

    FontLoader {
        id: fontRunde
        source: "../fonts/OpenRunde-Semibold.otf"
    }

    // Read a small sysfs/text file. cb(text) gets the trimmed content, or null if it cannot be read.
    function readFile(name, file, cb) {
        var xhr = new XMLHttpRequest()
        xhr.onreadystatechange = function() {
            if (xhr.readyState !== XMLHttpRequest.DONE)
                return
            var t = xhr.responseText
            cb((t !== undefined && t !== null && t.length > 0) ? t.trim() : null)
        }
        try {
            xhr.open("GET", basePath + name + "/" + file)
            xhr.send()
        } catch (e) {
            cb(null)
        }
    }

    function applyStatus(text) {
        root.charging = (text === "Charging" || text === "Full")
    }

    function poll() {
        if (batteryName === "") {
            probeNext()
            return
        }
        readFile(batteryName, "capacity", function(t) {
            var v = t === null ? NaN : parseInt(t, 10)
            if (isNaN(v) || v < 0 || v > 100) {
                root.percent = -1
                root.batteryName = ""
                return
            }
            root.percent = v
        })
        readFile(batteryName, "status", function(t) { applyStatus(t) })
    }

    function probeNext() {
        if (probeIndex >= candidates.length) {
            probeIndex = 0
            return
        }
        var name = candidates[probeIndex]
        probeIndex++
        readFile(name, "capacity", function(t) {
            var v = t === null ? NaN : parseInt(t, 10)
            if (!isNaN(v) && v >= 0 && v <= 100) {
                root.batteryName = name
                root.poll()
            } else {
                root.probeNext()
            }
        })
    }

    Timer {
        interval: root.batteryName === "" ? 60000 : 20000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: root.poll()
    }

    Row {
        id: row
        spacing: 6
        anchors.verticalCenter: parent.verticalCenter

        Text {
            id: label
            anchors.verticalCenter: parent.verticalCenter
            text: root.percent + "%"
            color: "#E8EEF6"
            opacity: 0.92
            font.pixelSize: 14
            font.weight: Font.DemiBold
            font.family: fontRunde.name !== "" ? fontRunde.name : "Inter"
            style: Text.Outline
            styleColor: "#40000000"
        }

        // Battery glyph: rounded outline + proportional fill + terminal nub (+ bolt while charging).
        Item {
            id: glyph
            anchors.verticalCenter: parent.verticalCenter
            width: 27
            height: 13

            Rectangle {
                id: body
                width: 24
                height: parent.height
                radius: 4
                color: "transparent"
                border.width: 1
                border.color: "#E8EEF6"
                opacity: 0.6
            }

            Rectangle {
                id: fill
                x: 2
                y: 2
                height: body.height - 4
                width: Math.max(root.percent > 0 ? 2 : 0, (body.width - 4) * Math.max(0, Math.min(100, root.percent)) / 100)
                radius: 2.5
                color: root.low ? "#FF453A" : (root.charging ? "#30D158" : "#E8EEF6")
            }

            Rectangle {
                x: 25
                anchors.verticalCenter: body.verticalCenter
                width: 2
                height: 5
                radius: 1
                color: "#E8EEF6"
                opacity: 0.6
            }

            Shape {
                id: bolt
                visible: root.charging
                anchors.centerIn: body
                width: 8
                height: 11
                ShapePath {
                    fillColor: "#1C1C1E"
                    strokeColor: "#F5F5F7"
                    strokeWidth: 0.8
                    startX: 5; startY: 0
                    PathLine { x: 0; y: 6.2 }
                    PathLine { x: 3.3; y: 6.2 }
                    PathLine { x: 2.4; y: 11 }
                    PathLine { x: 8; y: 4.3 }
                    PathLine { x: 4.5; y: 4.3 }
                    PathLine { x: 5; y: 0 }
                }
            }
        }
    }
}
