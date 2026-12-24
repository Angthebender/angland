import QtQuick
import AnglandSettings

SettingsPage {
    id: page

    readonly property int weatherItem: 5 // Config::CustomItem::Weather
    readonly property bool hasCity: ConfigStore.weather_city.length > 0

    title: "Weather"

    SettingsGroup {
        footer: "The weather and the city search come from Open-Meteo.com. It is sent what you type here and, every half hour, "
            + "roughly where your city is."

        SettingRow {
            title: "City"
            description: page.hasCity ? ConfigStore.weather_city : "Choose one to see its weather"
            note: WeatherStore.is_searching ? "Searching…" : ""
            warning: WeatherStore.problem

            Row {
                spacing: 8

                LineField {
                    id: cityField

                    width: Math.max(140, Math.min(220, page.columnWidth - 300))
                    placeholderText: "Name of a city"
                    hasProblem: WeatherStore.problem.length > 0
                    Accessible.name: "City"
                    onAccepted: WeatherStore.search(text)
                }

                PushButton {
                    width: 72
                    text: "Search"
                    enabled: cityField.text.trim().length > 0 && !WeatherStore.is_searching
                    opacity: enabled ? 1 : 0.4
                    onClicked: WeatherStore.search(cityField.text)
                }

                PushButton {
                    width: 72
                    visible: page.hasCity
                    text: "Remove"
                    onClicked: ConfigStore.set_weather_place("", 0, 0)
                }
            }
        }

        Repeater {
            model: WeatherStore.cities.length

            SettingRow {
                required property int index
                readonly property var city: WeatherStore.cities[index] ?? ({name: "", region: "", latitude: 0, longitude: 0})

                title: city.name
                description: city.region
                inset: 12

                PushButton {
                    width: 72
                    text: "Choose"
                    Accessible.name: "Choose " + parent.parent.title
                    onClicked: {
                        ConfigStore.set_weather_place(city.name, city.latitude, city.longitude)
                        cityField.clear()
                        WeatherStore.cancel()
                    }
                }
            }
        }
    }

    SettingsGroup {
        SettingRow {
            title: "Temperature"

            Segmented {
                name: "Temperature"
                options: [{label: "°C", value: false}, {label: "°F", value: true}]
                current: ConfigStore.weather_fahrenheit
                onPicked: value => ConfigStore.weather_fahrenheit = value
            }
        }

        SettingRow {
            title: "Show in Glance"
            enabled: page.hasCity
            opacity: enabled ? 1 : 0.4
            description: ConfigStore.rests_on_glance ? "The picture and the temperature. Music takes its place while it plays."
                : "The picture and the temperature. The pill shows the time now; swipe it to the left for Glance, or let it rest there."

            ToggleSwitch {
                checked: page.hasCity && ConfigStore.custom_items.includes(page.weatherItem)
                Accessible.name: "Show in Glance"
                onToggled: ConfigStore.custom_items = checked ? [page.weatherItem].concat(ConfigStore.custom_items)
                    : ConfigStore.custom_items.filter(item => item !== page.weatherItem)
            }
        }
    }
}
