# The settings app links this too: it finds cities with the same code that the island loads their weather with.
add_library(angland_weather STATIC
        cache.cpp
        open_meteo.cpp
)

target_link_libraries(angland_weather
        PUBLIC angland_calendar
        PRIVATE lyricsmpris_glaze
)

target_compile_options(angland_weather PRIVATE -Wall -Wextra -Wpedantic -Werror)
