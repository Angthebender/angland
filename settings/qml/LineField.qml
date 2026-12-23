import QtQuick
import QtQuick.Controls.Basic

// One line of text. `edited` comes when editing ends with something new.
TextField {
    id: control

    property string value
    property bool hasProblem
    signal edited(string text)

    function finish() {
        const wanted = text.trim()
        if (wanted !== "" && wanted !== value)
            edited(wanted)
        else
            text = value
    }

    opacity: enabled ? 1 : 0.4
    implicitWidth: 200
    implicitHeight: Theme.controlHeight
    leftPadding: 8
    rightPadding: 8
    topPadding: 0
    bottomPadding: 0
    text: value
    color: Theme.text
    placeholderTextColor: Theme.secondary
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    font.family: Theme.family
    font.pixelSize: Theme.textBody
    verticalAlignment: TextInput.AlignVCenter

    onValueChanged: {
        if (!activeFocus)
            text = value
    }

    background: Rectangle {
        radius: Theme.radiusControl
        color: Theme.field
        border.width: 1
        border.color: control.hasProblem ? Theme.error : Theme.fieldOutline

        FocusRing {
            shown: control.activeFocus
            border.color: control.hasProblem ? Qt.alpha(Theme.error, 0.5) : Theme.focus
        }
    }
}
