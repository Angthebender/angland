import QtQuick
import AnglandSettings

SettingsPage {
    id: page

    readonly property bool isLive: visible && Window.active
    readonly property bool isEditable: CalendarStore.file_problem.length === 0
    // The calendar that is being changed.
    property string editing
    property string service: "google"

    readonly property var guides: ({
        google: {
            steps: [
                "Open the settings of Google Calendar in a browser on your computer.",
                "On the left, under “Settings for my calendars”, choose your calendar.",
                "Scroll to “Integrate calendar”.",
                "Copy the “Secret address in iCal format” and paste it above."
            ],
            button: "Open Google Calendar",
            address: "https://calendar.google.com/calendar/r/settings",
            note: "Work and school accounts may not show a secret address. Their administrator decides that."
        },
        icloud: {
            steps: [
                "Open Calendar on your iPhone or Mac, or on icloud.com.",
                "Open the sharing options of the calendar.",
                "Turn on “Public Calendar”.",
                "Copy the link and paste it above. It starts with webcal://."
            ],
            button: "",
            address: "",
            note: "Everyone who has this link can see the calendar, so don’t pass it on."
        },
        outlook: {
            steps: [
                "Open Outlook in a browser, then Settings, Calendar and “Shared calendars”.",
                "Under “Publish a calendar”, choose your calendar and “Can view all details”.",
                "Click Publish.",
                "Copy the ICS link, not the HTML one, and paste it above."
            ],
            button: "",
            address: "",
            note: "Work and school accounts may not allow this. Their administrator decides that."
        }
    })
    readonly property var guide: guides[service]

    title: "Calendars"
    onIsLiveChanged: CalendarStore.set_live(isLive)

    SettingsGroup {
        visible: !page.isEditable

        SettingRow {
            title: "Your calendars can’t be used"
            description: CalendarStore.file_problem

            Glyph {
                name: "warning"
                color: Theme.warning
            }
        }
    }

    SettingsGroup {
        visible: page.isEditable && CalendarStore.rows.length > 0

        Repeater {
            model: CalendarStore.rows.length

            CalendarRow {
                required property int index

                entry: CalendarStore.rows[index] ?? ({id: "", name: "", status: "", problem: "", color: "transparent", is_enabled: false})
                isOpen: entry.id === page.editing
                onToggled: page.editing = isOpen ? "" : entry.id
            }
        }
    }

    SettingsGroup {
        enabled: page.isEditable
        opacity: enabled ? 1 : 0.4
        footer: CalendarStore.is_full ? ""
            : "Whoever has the link can read your calendar. Angland keeps it on this computer, in a file only you can open, and "
              + "doesn’t show it again. It only reads your calendar and never changes it."

        SettingRow {
            visible: CalendarStore.is_full
            title: "Add Calendar"
            description: "You have ten calendars, which is as many as Angland shows. Remove one to add another."
        }

        SettingRow {
            visible: !CalendarStore.is_full && CalendarStore.step !== CalendarStore.Found
            title: "Add Calendar"
            description: CalendarStore.step === CalendarStore.Checking ? "Checking the link…" : "Paste its iCal link"
            warning: CalendarStore.add_problem

            Row {
                spacing: 8

                LineField {
                    id: linkField

                    width: Math.max(160, Math.min(300, page.columnWidth - 260))
                    placeholderText: "https:// or webcal://"
                    readOnly: CalendarStore.step === CalendarStore.Checking
                    hasProblem: CalendarStore.add_problem.length > 0
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
                    Accessible.name: "Calendar link"
                    onAccepted: CalendarStore.check(text)
                }

                PushButton {
                    width: 72
                    text: CalendarStore.step === CalendarStore.Checking ? "Cancel" : "Continue"
                    enabled: linkField.text.trim().length > 0
                    opacity: enabled ? 1 : 0.4
                    onClicked: CalendarStore.step === CalendarStore.Checking ? CalendarStore.cancel() : CalendarStore.check(linkField.text)
                }
            }
        }

        SettingRow {
            id: found

            visible: !CalendarStore.is_full && CalendarStore.step === CalendarStore.Found
            title: "Calendar found"
            description: CalendarStore.found_events === 0 ? "It has no events yet"
                : CalendarStore.found_events === 1 ? "1 event" : CalendarStore.found_events.toLocaleString(Qt.locale(), "f", 0) + " events"
            onVisibleChanged: {
                if (!visible)
                    return
                linkField.clear()
                foundName.text = CalendarStore.found_name
                foundName.forceActiveFocus()
                foundName.selectAll()
            }

            Row {
                spacing: 8

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 12
                    height: 12
                    radius: 6
                    color: CalendarStore.found_color
                    border.width: 1
                    border.color: Theme.outline
                }

                LineField {
                    id: foundName

                    width: 160
                    placeholderText: "Name"
                    maximumLength: 60
                    Accessible.name: "Name"
                    onAccepted: CalendarStore.add(text)
                }

                PushButton {
                    text: "Cancel"
                    onClicked: CalendarStore.cancel()
                }

                PushButton {
                    text: "Add"
                    isPrimary: true
                    onClicked: CalendarStore.add(foundName.text)
                }
            }
        }
    }

    SettingsGroup {
        visible: !CalendarStore.is_full
        footer: page.guide.note

        SettingRow {
            title: "Where to find the link"

            Segmented {
                name: "Service"
                options: [
                    {label: "Google", value: "google"},
                    {label: "iCloud", value: "icloud"},
                    {label: "Outlook", value: "outlook"}
                ]
                current: page.service
                onPicked: value => page.service = value
            }
        }

        Item {
            width: parent.width
            height: steps.height + 16

            Rectangle {
                x: 12
                width: parent.width - 24
                height: 1
                color: Theme.separator
            }

            Column {
                id: steps

                x: 12
                y: 10
                width: parent.width - 24
                spacing: 6

                Repeater {
                    model: page.guide.steps

                    Row {
                        id: step

                        required property int index
                        required property string modelData

                        width: parent.width
                        spacing: 8

                        TextLabel {
                            width: 12
                            text: step.index + 1
                            color: Theme.secondary
                            font.weight: Font.Medium
                            horizontalAlignment: Text.AlignRight
                        }

                        TextLabel {
                            width: parent.width - 20
                            text: step.modelData
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                Item {
                    visible: page.guide.button.length > 0
                    width: parent.width
                    height: openButton.height + 8

                    PushButton {
                        id: openButton

                        x: 20
                        y: 4
                        text: page.guide.button
                        onClicked: Qt.openUrlExternally(page.guide.address)
                    }
                }
            }
        }
    }
}
