import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects
import AnglandSettings

// The custom page as the island shows it, over a shelf with every item it can have.
// Drag between the two, or click an item in the shelf. Every change saves ConfigStore.custom_items.
Column {
    id: editor

    // itemId matches Config::CustomItem.
    readonly property var allDefinitions: [
        {itemId: 0, name: "CPU", icon: "custom-icons/cpu.png", sample: "24%"},
        {itemId: 1, name: "Memory", icon: "custom-icons/ram.png", sample: "41%"},
        {itemId: 2, name: "Battery", icon: "charging-icons/static/battery.png", sample: "80%"},
        // Window counts of workspaces 1 to 5, and the active workspace.
        {itemId: 3, name: "Workspaces", icon: "", sample: "", glyph: "workspaces", bars: [2, 1, 3, 0, 1], active: 3},
        {itemId: 4, name: "Window", icon: "custom-icons/window.png", sample: "Ghostty"},
        {itemId: 5, name: "Weather", icon: "weather-icons/partly-day.png", sample: "21°"},
        {itemId: 6, name: "Date and time", icon: "", glyph: "clock", sample: ConfigStore.twenty_four_h ? "Thu Dec 24  9:41" : "Thu Dec 24  9:41 am"},
        {itemId: 7, name: "Volume", icon: "custom-icons/volume-3.png", sample: "68%"},
        {itemId: 8, name: "Music", icon: "", glyph: "bars", sample: ""}
    ]
    readonly property int workspacesId: 3
    readonly property int windowId: 4
    readonly property int weatherId: 5
    readonly property int musicId: 8
    // What the island can show on this compositor; an item without support is not offered.
    readonly property bool hasWorkspaces: ConfigStore.workspace_support !== 0
    readonly property bool hasWindowCounts: ConfigStore.workspace_support === 2
    readonly property bool hasWeather: ConfigStore.weather_city.length > 0
    readonly property bool hasFocusedWindow: ConfigStore.focused_window_support
    readonly property var definitions: allDefinitions.filter(d => (d.itemId !== workspacesId || hasWorkspaces)
        && (d.itemId !== windowId || hasFocusedWindow)
        && (d.itemId !== weatherId || hasWeather))

    // Same gap as the island leaves between items.
    readonly property real gap: ConfigStore.custom_gap
    // Mirrors `selected` as a plain array so bindings that read it update.
    property var ids: []
    // Configured items this compositor cannot show; kept on save so the config still works elsewhere.
    property var hiddenIds: []

    property bool dragActive: false
    property int dragItemId: -1
    property bool dragFromIsland: false
    property int dragIndex: -1
    property bool overIsland: false
    property int dropIndex: -1

    width: parent ? parent.width : 0
    spacing: 16

    ListModel {
        id: selected
    }

    Component.onCompleted: load()
    onHasWeatherChanged: load()

    Connections {
        target: ConfigStore
        function onChanged() {
            // The file may have been edited by hand.
            if (!editor.dragActive && ConfigStore.custom_items.join() !== editor.ids.concat(editor.hiddenIds).join())
                editor.load()
        }
    }

    function definition(itemId) {
        return definitions.find(d => d.itemId === itemId) ?? null
    }

    function isSelected(itemId) {
        return ids.indexOf(itemId) !== -1
    }

    function sync() {
        const next = []
        for (let i = 0; i < selected.count; i++)
            next.push(selected.get(i).itemId)
        ids = next
    }

    function load() {
        selected.clear()
        sync()
        const items = ConfigStore.custom_items
        hiddenIds = items.filter(id => !definition(id) && allDefinitions.some(d => d.itemId === id))
        for (let i = 0; i < items.length; i++) {
            if (definition(items[i]) && !isSelected(items[i])) {
                selected.append({itemId: items[i]})
                sync()
            }
        }
    }

    function save() {
        sync()
        ConfigStore.custom_items = ids.concat(hiddenIds)
    }

    function insert(index, itemId) {
        selected.insert(index, {itemId: itemId})
        save()
    }

    function remove(index) {
        selected.remove(index, 1)
        save()
    }

    function moveItem(from, to) {
        if (to === from || to < 0 || to >= selected.count)
            return
        selected.move(from, to, 1)
        save()
    }

    function toggle(itemId) {
        const index = ids.indexOf(itemId)
        if (index === -1)
            insert(selected.count, itemId)
        else
            remove(index)
    }

    // The whole preview takes a drop, because the pill narrows while one of its items is held.
    function contains(target, point) {
        const p = overlay.mapToItem(target, point.x, point.y)
        return p.x >= 0 && p.x <= target.width && p.y >= 0 && p.y <= target.height
    }

    // Index the dragged item would take, judged against the centers of the other items.
    function indexAt(point) {
        const local = overlay.mapToItem(itemRow, point.x, point.y).x
        let index = 0
        for (let i = 0; i < slots.count; i++) {
            if (dragFromIsland && i === dragIndex)
                continue
            const slot = slots.itemAt(i)
            if (local < slot.x + slot.width / 2)
                return index
            index++
        }
        return index
    }

    // x of the insertion marker inside the pill; slots carry half a gap on each side.
    function markerX(index) {
        let seen = 0
        for (let i = 0; i < slots.count; i++) {
            if (dragFromIsland && i === dragIndex)
                continue
            if (seen === index)
                return itemRow.x + slots.itemAt(i).x
            seen++
        }
        return seen === 0 ? stage.pill.width / 2 : itemRow.x + itemRow.width
    }

    function beginDrag(itemId, fromIsland, index) {
        dragItemId = itemId
        dragFromIsland = fromIsland
        dragIndex = index
        dragActive = true
    }

    // `point` is in the overlay's coordinates.
    function updateDrag(point) {
        ghost.x = point.x - ghost.width / 2
        // Below the pointer, so it does not cover the insertion marker.
        ghost.y = point.y + 12
        overIsland = contains(stage, point)
        dropIndex = overIsland ? indexAt(point) : -1
    }

    function finishDrag(point) {
        const isOver = contains(stage, point)
        const to = isOver ? indexAt(point) : -1
        const itemId = dragItemId
        const from = dragFromIsland ? dragIndex : -1
        const isRemoved = from >= 0 && contains(shelf, point)
        cancelDrag()
        if (isOver && from >= 0)
            moveItem(from, to)
        else if (isOver && !isSelected(itemId))
            insert(to, itemId)
        else if (isRemoved)
            remove(from)
    }

    function cancelDrag() {
        dragActive = false
        dragItemId = -1
        dragFromIsland = false
        dragIndex = -1
        overIsland = false
        dropIndex = -1
    }

    IslandPreview {
        id: stage

        z: 1
        implicitHeight: 96
        gap: (height - pillHeight) / 2
        showClock: false
        // The same padding and least width as the island's page.
        pillWidth: Math.max(220, itemRow.width - editor.gap + 38)

        TextLabel {
            anchors.centerIn: parent
            visible: selected.count === 0 && !editor.overIsland
            text: "Drag items here"
            color: "#A6FFFFFF"
        }

        Row {
            id: itemRow

            anchors.centerIn: parent
            height: parent.height

            Repeater {
                id: slots
                model: selected

                Item {
                    id: slot

                    required property int index
                    required property int itemId
                    readonly property bool isHeld: editor.dragActive && editor.dragFromIsland
                        && editor.dragIndex === index

                    // Closes while its item is being dragged, so the others move together.
                    width: isHeld ? 0 : reading.width + editor.gap
                    height: parent.height
                    opacity: isHeld ? 0 : 1

                    Behavior on width {
                        NumberAnimation {
                            duration: Theme.durationNormal
                            easing.type: Easing.OutCubic
                        }
                    }

                    Control {
                        id: reading

                        x: editor.gap / 2
                        anchors.verticalCenter: parent.verticalCenter
                        height: 28
                        padding: 0
                        focusPolicy: Qt.TabFocus
                        Accessible.role: Accessible.ListItem
                        Accessible.name: editor.definition(slot.itemId)?.name ?? ""
                        Keys.onLeftPressed: editor.moveItem(slot.index, slot.index - 1)
                        Keys.onRightPressed: editor.moveItem(slot.index, slot.index + 1)
                        Keys.onDeletePressed: removeAndFocusShelf()
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_Backspace) {
                                event.accepted = true
                                removeAndFocusShelf()
                            }
                        }

                        function removeAndFocusShelf() {
                            const shelfIndex = editor.definitions.findIndex(d => d.itemId === slot.itemId)
                            shelfItems.itemAt(shelfIndex).forceActiveFocus(Qt.TabFocusReason)
                            editor.remove(slot.index)
                        }

                        background: Item {
                            FocusRing {
                                shown: reading.visualFocus
                                border.color: Theme.accent
                                border.width: 2
                            }
                        }

                        contentItem: Reading {
                            itemId: slot.itemId
                        }
                    }

                    DragArea {
                        itemId: slot.itemId
                        fromIsland: true
                        index: slot.index
                    }
                }
            }
        }

        Rectangle {
            visible: editor.overIsland && editor.dropIndex >= 0
            x: visible ? editor.markerX(editor.dropIndex) - width / 2 : 0
            anchors.verticalCenter: parent.verticalCenter
            width: 2
            height: 22
            radius: 1
            color: "#FFFFFF"
        }
    }

    SettingsGroup {
        id: shelf

        footer: "Click an item or drag it into the island. Drag inside the island to reorder."

        Flow {
            id: shelfFlow

            x: 12
            topPadding: 12
            bottomPadding: 12
            width: parent.width - 24
            spacing: 8

            Repeater {
                id: shelfItems
                model: editor.definitions

                Token {
                    id: token

                    required property var modelData

                    itemId: modelData.itemId
                    isUsed: editor.isSelected(itemId)
                    isHovered: dragArea.containsMouse
                    isPressed: dragArea.pressed
                    focusPolicy: Qt.TabFocus
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: modelData.name
                    Accessible.checked: isUsed
                    Accessible.onPressAction: editor.toggle(itemId)
                    Keys.onSpacePressed: editor.toggle(itemId)
                    Keys.onReturnPressed: editor.toggle(itemId)

                    DragArea {
                        id: dragArea
                        itemId: token.itemId
                        canDrag: !token.isUsed
                        onTapped: editor.toggle(token.itemId)
                    }
                }
            }
        }
    }

    // Coordinates of a drag, and the item under the pointer. Takes no room in the column.
    Item {
        id: overlay
        parent: stage

        Token {
            id: ghost
            visible: editor.dragActive
            itemId: editor.dragItemId
            isGhost: true
        }
    }

    component DragArea: MouseArea {
        id: area

        property int itemId
        property bool fromIsland: false
        property int index: -1
        property bool canDrag: true
        signal tapped

        property point pressedAt
        property bool isDragging: false

        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: isDragging ? Qt.ClosedHandCursor : (fromIsland ? Qt.OpenHandCursor : Qt.ArrowCursor)

        onPressed: mouse => {
            pressedAt = Qt.point(mouse.x, mouse.y)
            isDragging = false
        }
        onPositionChanged: mouse => {
            if (!pressed || !canDrag)
                return
            if (!isDragging && Math.hypot(mouse.x - pressedAt.x, mouse.y - pressedAt.y) >= 4) {
                isDragging = true
                editor.beginDrag(itemId, fromIsland, index)
            }
            if (isDragging)
                editor.updateDrag(mapToItem(overlay, mouse.x, mouse.y))
        }
        onReleased: mouse => {
            const wasDragging = isDragging
            isDragging = false
            if (wasDragging)
                editor.finishDrag(mapToItem(overlay, mouse.x, mouse.y))
            else if (containsMouse)
                tapped()
        }
        onCanceled: {
            isDragging = false
            editor.cancelDrag()
        }
    }

    // One item as the island draws it: an icon and its value, or the workspaces.
    component Reading: Row {
        id: reading

        property int itemId: -1
        readonly property var def: editor.definition(itemId)
        readonly property bool isBattery: itemId === 2

        spacing: 5

        Image {
            anchors.verticalCenter: parent.verticalCenter
            visible: (reading.def?.icon ?? "") !== ""
            source: visible ? "file://" + ConfigStore.resource_dir + "/" + reading.def.icon : ""
            width: reading.isBattery ? 28 : 22
            height: width
            mipmap: true
        }

        TextLabel {
            anchors.verticalCenter: parent.verticalCenter
            visible: text !== ""
            text: reading.def?.sample ?? ""
            color: "#FFFFFF"
            font.pixelSize: 14
            font.weight: Font.Medium
        }

        Workspaces {
            anchors.verticalCenter: parent.verticalCenter
            visible: reading.def?.bars !== undefined
            limit: ConfigStore.custom_workspaces
        }

        MusicSample {
            anchors.verticalCenter: parent.verticalCenter
            visible: reading.itemId === editor.musicId
        }
    }

    // A cover and the visualizer, in the sizes of the island.
    component MusicSample: Row {
        spacing: 8

        Rectangle {
            width: 26
            height: 26
            radius: 9
            gradient: Gradient {
                GradientStop { position: 0; color: "#FF9F6B" }
                GradientStop { position: 1; color: "#B03A78" }
            }
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Repeater {
                model: [8, 14, 18, 12, 6]

                Rectangle {
                    required property int modelData
                    anchors.verticalCenter: parent.verticalCenter
                    width: 4
                    height: modelData
                    radius: 2
                    color: "#30D158"
                }
            }
        }
    }

    // Sample workspaces: a column of squares per workspace, one square per window up to three, or a row of dots on
    // compositors without window counts.
    component Workspaces: Row {
        id: workspaces

        property int limit: 5
        readonly property var def: editor.allDefinitions[editor.workspacesId]
        // The ones the island would show under the limit, centered on the active one.
        readonly property var shown: {
            const count = Math.min(def.bars.length, limit)
            const first = Math.max(0, Math.min(def.active - 1 - Math.floor(count / 2), def.bars.length - count))
            return def.bars.slice(first, first + count).map((windows, i) => ({windows, isActive: first + i + 1 === def.active}))
        }

        spacing: editor.hasWindowCounts ? 7 : 5

        Repeater {
            model: workspaces.shown

            Item {
                id: bar

                required property var modelData

                width: editor.hasWindowCounts ? 5 : (modelData.isActive ? 20 : 6)
                height: editor.hasWindowCounts ? 16 : 6
                opacity: modelData.isActive ? 1 : (!editor.hasWindowCounts ? 0.4 : (modelData.windows > 0 ? 0.55 : 0.2))

                Rectangle {
                    visible: !editor.hasWindowCounts
                    anchors.fill: parent
                    radius: 3
                    color: "#FFFFFF"
                }

                Column {
                    visible: editor.hasWindowCounts
                    anchors.bottom: parent.bottom
                    spacing: 2

                    Repeater {
                        model: Math.max(1, Math.min(bar.modelData.windows, 3))

                        Rectangle {
                            width: 5
                            height: 4
                            radius: 1.5
                            color: "#FFFFFF"
                        }
                    }
                }
            }
        }
    }

    // One item in the shelf, or under the pointer.
    component Token: Control {
        id: token

        property int itemId: -1
        property bool isUsed: false
        property bool isGhost: false
        property bool isHovered: false
        property bool isPressed: false
        readonly property var def: editor.definition(itemId)

        padding: 0
        leftPadding: 10
        rightPadding: isGhost ? 12 : 8
        implicitHeight: 32
        opacity: enabled ? 1 : 0.4

        background: Rectangle {
            radius: 8
            color: token.isGhost ? Theme.card
                : (token.isPressed ? Theme.fillPressed : (token.isHovered ? Theme.fillHover : Theme.fill))
            border.width: token.isGhost ? 1 : 0
            border.color: Theme.fieldOutline

            FocusRing {
                shown: token.visualFocus
                parentRadius: parent.radius
            }
        }

        contentItem: Row {
            spacing: 6

            // The island's icons are white; this gives them the text color.
            Image {
                anchors.verticalCenter: parent.verticalCenter
                visible: (token.def?.icon ?? "") !== ""
                source: visible ? "file://" + ConfigStore.resource_dir + "/" + token.def.icon : ""
                width: 18
                height: 18
                mipmap: true
                layer.enabled: true
                layer.effect: MultiEffect {
                    colorization: 1
                    colorizationColor: Theme.text
                }
            }

            Glyph {
                anchors.verticalCenter: parent.verticalCenter
                visible: token.def?.glyph !== undefined
                width: 18
                height: 18
                strokeWidth: token.def?.glyph === "clock" ? 1.8 : 2.8
                name: token.def?.glyph ?? ""
            }

            TextLabel {
                anchors.verticalCenter: parent.verticalCenter
                text: token.def?.name ?? ""
            }

            Glyph {
                anchors.verticalCenter: parent.verticalCenter
                visible: !token.isGhost
                width: 14
                height: 14
                strokeWidth: 2.2
                name: token.isUsed ? "check" : "plus"
                color: token.isUsed ? Theme.accent : Theme.secondary
            }
        }
    }
}
