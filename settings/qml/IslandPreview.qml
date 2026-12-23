import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import AnglandSettings

// The top of a screen with the island on it, at its real size, drawn from the current settings.
// Children go into the pill; without `showClock: false` it shows the time.
Item {
    id: stage

    property real gap: ConfigStore.anchor_top
    property real pillWidth: 140
    property bool showClock: true
    // Adds a window that starts where the reserved space ends.
    property bool showWindow: false
    readonly property alias pill: pill
    default property alias pillContent: content.data

    readonly property real pillHeight: 38
    readonly property int reserved: ConfigStore.zone === ConfigStore.zone_auto ? 2 * gap + pillHeight : ConfigStore.zone
    readonly property bool isBlurred: ConfigStore.blur && ConfigStore.transparency > 0

    width: parent ? parent.width : 0
    implicitHeight: showWindow ? 160 : 136

    Item {
        id: screen

        anchors.fill: parent
        visible: false
        layer.enabled: true
        layer.smooth: true

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: "#2F6FD6" }
                GradientStop { position: 1; color: "#9AD4F2" }
            }
        }

        Shape {
            width: 640
            height: 160
            preferredRendererType: Shape.CurveRenderer
            transform: Scale {
                xScale: stage.width / 640
                yScale: stage.height / 160
            }

            Ribbon {
                from: "#FFF1D6"
                to: "#FFC98A"
                PathSvg { path: "M0 112C150 24 280 -24 450 30S600 66 640 38V160H0Z" }
            }
            Ribbon {
                from: "#FF9F6B"
                to: "#E8505B"
                PathSvg { path: "M0 142C170 66 300 4 455 62S600 100 640 78V160H0Z" }
            }
            Ribbon {
                from: "#B03A78"
                to: "#4A2470"
                PathSvg { path: "M0 158C190 116 330 58 480 104S610 132 640 122V160H0Z" }
            }
        }

        Rectangle {
            visible: stage.showWindow
            x: Math.round(stage.width * 0.12)
            y: stage.reserved
            width: stage.width - 2 * x
            height: stage.height
            radius: 10
            color: Theme.isDark ? "#2C2C2E" : "#FFFFFF"

            Behavior on y {
                NumberAnimation {
                    duration: Theme.durationNormal
                    easing.type: Easing.OutCubic
                }
            }

            Column {
                x: 16
                y: 16
                spacing: 8

                Repeater {
                    model: [0.34, 0.86, 0.78, 0.82, 0.5, 0.8, 0.7, 0.4]

                    Rectangle {
                        required property real modelData
                        width: (stage.width * 0.76 - 32) * modelData
                        height: 6
                        radius: 3
                        color: Theme.fillPressed
                    }
                }
            }
        }
    }

    Item {
        id: screenMask

        anchors.fill: parent
        visible: false
        layer.enabled: true

        Rectangle {
            anchors.fill: parent
            radius: Theme.radiusCard
        }
    }

    MultiEffect {
        anchors.fill: parent
        source: screen
        maskEnabled: true
        maskSource: screenMask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
    }

    Item {
        id: pillMask

        anchors.fill: parent
        visible: false
        layer.enabled: true

        Rectangle {
            x: pill.x + (pill.width - width) / 2
            y: pill.y
            width: pill.width * pill.scale
            height: pill.height * pill.scale
            radius: height / 2
        }
    }

    MultiEffect {
        anchors.fill: parent
        source: screen
        autoPaddingEnabled: false
        blurEnabled: true
        blur: 1
        blurMax: 32
        maskEnabled: true
        maskSource: pillMask
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
        visible: opacity > 0
        opacity: stage.isBlurred ? 1 : 0

        Behavior on opacity {
            NumberAnimation {
                duration: Theme.durationNormal
            }
        }
    }

    Rectangle {
        id: pill

        x: (stage.width - width) / 2
        y: stage.gap
        width: stage.pillWidth
        height: stage.pillHeight
        radius: height / 2
        color: Qt.alpha(ConfigStore.tint, 1 - ConfigStore.transparency / 100)
        // Content wider than the screen shown here shrinks instead of being cut.
        scale: Math.min(1, (stage.width - 24) / width)
        transformOrigin: Item.Top

        Behavior on y {
            NumberAnimation {
                duration: Theme.durationNormal
                easing.type: Easing.OutCubic
            }
        }
        Behavior on width {
            NumberAnimation {
                duration: Theme.durationNormal
                easing.type: Easing.OutCubic
            }
        }

        TextLabel {
            id: clock

            property date now: new Date()

            anchors.centerIn: parent
            visible: stage.showClock
            color: "#FFFFFF"
            font.pixelSize: 14
            font.weight: Font.Medium
            text: ConfigStore.twenty_four_h ? Qt.formatTime(now, "HH:mm")
                : (now.getHours() % 12 || 12) + Qt.formatTime(now, ":mm") + (now.getHours() < 12 ? " am" : " pm")
            Accessible.ignored: true

            // Fires once at the start of the next minute.
            Timer {
                running: clock.visible
                interval: 60000 - clock.now.getTime() % 60000 + 20
                onTriggered: {
                    clock.now = new Date()
                    restart()
                }
            }
            onVisibleChanged: now = new Date()
        }

        Item {
            id: content
            anchors.fill: parent
        }
    }

    component Ribbon: ShapePath {
        id: ribbon

        property color from
        property color to

        strokeWidth: -1
        fillGradient: LinearGradient {
            x1: 0
            y1: 0
            x2: 640
            y2: 160
            GradientStop { position: 0; color: ribbon.from }
            GradientStop { position: 1; color: ribbon.to }
        }
    }
}
