import QtQuick
import QtQuick.Controls.Basic

// Color as #RRGGBB. A complete value applies while typing; anything else is dropped when editing ends.
TextField {
    id: control

    property string value
    signal picked(string color)

    // Returns #RRGGBB, or an empty string while the text is not a color.
    function parsed() {
        const match = /^#?([0-9a-f]{6}|[0-9a-f]{3})$/i.exec(text.trim())
        if (!match)
            return ""
        const digits = match[1].length === 3 ? match[1].replace(/./g, "$&$&") : match[1]
        return "#" + digits.toUpperCase()
    }

    readonly property bool isInvalid: activeFocus && parsed() === ""

    function finish() {
        const color = parsed()
        if (color !== "" && color !== value)
            picked(color)
        text = value
    }

    opacity: enabled ? 1 : 0.4
    implicitWidth: 104
    implicitHeight: Theme.controlHeight
    leftPadding: 30
    rightPadding: 8
    topPadding: 0
    bottomPadding: 0
    text: value
    maximumLength: 9
    color: Theme.text
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    font.family: Theme.family
    font.pixelSize: Theme.textBody
    verticalAlignment: TextInput.AlignVCenter
    Accessible.name: "Custom tint, as a hex color"

    onValueChanged: {
        if (!activeFocus)
            text = value
    }
    onTextEdited: {
        // Three digits may still become six, so they wait for the end.
        if (text.replace("#", "").length === 6 && parsed() !== "")
            picked(parsed())
    }
    onActiveFocusChanged: {
        if (activeFocus)
            selectAll()
        else
            finish()
    }
    onAccepted: {
        finish()
        selectAll()
    }

    background: Rectangle {
        radius: Theme.radiusControl
        color: Theme.field
        border.width: 1
        border.color: control.isInvalid ? Theme.error : Theme.fieldOutline

        Rectangle {
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 14
            height: 14
            radius: 7
            color: control.value
            border.width: 1
            border.color: Theme.isDark ? "#4DFFFFFF" : "#26000000"
        }

        FocusRing {
            shown: control.activeFocus
            border.color: control.isInvalid ? Qt.alpha(Theme.error, 0.5) : Theme.focus
        }
    }
}
