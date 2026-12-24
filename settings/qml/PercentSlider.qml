import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Slider from 0 to 100 % with its value next to it.
RowLayout {
    id: root

    property int value
    property string name
    // Report a drag once, when it ends.
    property bool settles: false
    signal moved(int value)

    spacing: 8
    opacity: enabled ? 1 : 0.4

    Slider {
        id: slider

        Layout.preferredWidth: 184
        implicitHeight: 24
        padding: 0
        from: 0
        to: 100
        stepSize: 1
        snapMode: Slider.SnapAlways
        value: root.value
        Accessible.name: root.name
        onMoved: if (!root.settles || !pressed)
            root.moved(Math.round(value))
        onPressedChanged: if (root.settles && !pressed)
            root.moved(Math.round(value))

        background: Rectangle {
            y: (slider.height - height) / 2
            width: slider.width
            height: 4
            radius: 2
            color: Theme.track

            Rectangle {
                width: handle.x + handle.width / 2
                height: parent.height
                radius: 2
                color: Theme.accent
            }
        }

        handle: Item {
            id: handle

            x: slider.visualPosition * (slider.width - width)
            y: (slider.height - height) / 2
            width: 20
            height: 20

            // Soft edge below the knob, in place of a blurred shadow.
            Rectangle {
                x: 0
                y: 1
                width: parent.width
                height: parent.height
                radius: width / 2
                color: "#26000000"
            }

            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: slider.pressed ? "#F0F0F2" : Theme.knob
                border.width: 1
                border.color: "#26000000"

                FocusRing {
                    shown: slider.visualFocus
                    parentRadius: parent.radius
                }
            }
        }
    }

    TextLabel {
        Layout.preferredWidth: 36
        horizontalAlignment: Text.AlignRight
        text: (root.settles ? Math.round(slider.value) : root.value) + "%"
        color: Theme.secondary
    }
}
