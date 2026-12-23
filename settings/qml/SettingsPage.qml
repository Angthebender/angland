import QtQuick
import QtQuick.Controls.Basic

// Scrolling page with a title. Tab scrolls to the control that takes the focus.
Flickable {
    id: page

    property string title
    default property alias groups: body.data

    readonly property int margin: 24
    // Wide windows keep the rows readable instead of stretching them.
    readonly property int columnWidth: Math.min(width - 2 * margin, 640)

    function reveal(item) {
        let ancestor = item
        while (ancestor && ancestor !== contentItem)
            ancestor = ancestor.parent
        if (!ancestor)
            return
        const top = item.mapToItem(contentItem, 0, 0).y
        const bottom = top + item.height
        if (top < contentY + margin)
            contentY = Math.max(0, top - margin)
        else if (bottom > contentY + height - margin)
            contentY = Math.min(contentHeight - height, bottom - height + margin)
    }

    contentWidth: width
    contentHeight: column.height + 2 * margin
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    // The wheel and touch scroll; dragging with the mouse does not. Older Qt has no such switch.
    Component.onCompleted: {
        if ("acceptedButtons" in page)
            page.acceptedButtons = Qt.NoButton
    }

    Connections {
        target: page.visible ? page.Window.window : null
        function onActiveFocusItemChanged() {
            if (page.Window.activeFocusItem)
                page.reveal(page.Window.activeFocusItem)
        }
    }

    ScrollBar.vertical: ScrollBar {
        id: bar

        policy: page.contentHeight > page.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        padding: 3
        contentItem: Rectangle {
            implicitWidth: 6
            radius: 3
            color: bar.pressed || bar.hovered ? Theme.secondary : Theme.fillPressed
        }
    }

    // A click beside the controls ends editing, which saves the field.
    MouseArea {
        width: page.width
        height: Math.max(page.height, page.contentHeight)
        onPressed: page.forceActiveFocus(Qt.MouseFocusReason)
    }

    Column {
        id: column

        x: (page.width - width) / 2
        y: page.margin
        width: page.columnWidth
        spacing: 16

        TextLabel {
            text: page.title
            font.pixelSize: Theme.textTitle
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }

        Column {
            id: body
            width: parent.width
            spacing: 16
        }
    }
}
