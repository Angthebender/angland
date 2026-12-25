# The settings app links this too: it checks a link with the same code that the island loads it with.
add_library(angland_calendar STATIC
        accounts.cpp
        feed.cpp
        ics.cpp
        own.cpp
        private_file.cpp
        recurrence.cpp
        status.cpp
        zones.cpp
)

target_link_libraries(angland_calendar
        PUBLIC angland_utils LyricsMpris::LyricsMpris
        PRIVATE angland_config angland_platform lyricsmpris_glaze
)

target_compile_options(angland_calendar PRIVATE -Wall -Wextra -Wpedantic -Werror)
