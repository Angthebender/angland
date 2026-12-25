# Plugins

A plugin adds a reading or a button of your own to Angland: beside the time, in Glance, or with the tools. It is a folder with a
`plugin.json` and, usually, a script in any language. The island never loads your code: it starts your program and shows what it prints.

## Your first one
```bash
mkdir -p ~/.config/angland/plugins/uptime && cd ~/.config/angland/plugins/uptime
cat > plugin.json << 'END'
{
	"name": "Uptime",
	"description": "How long this computer has been on",
	"icon": "stopwatch",
	"run": ["sh", "-c", "awk '{printf \"%d h\\n\", $1 / 3600}' /proc/uptime"],
	"every": 60
}
END
```
Open **Settings > Plugins** and switch it on where you want it. After changing a plugin, run `angland plugins` to read it again.
Two are included: **Free space** (runs once a minute) and **Network speed** (keeps running). They are good to copy from.

## plugin.json
| Key | Meaning |
| --- | --- |
| `name` | What Settings calls it |
| `description` | One line about it |
| `icon` | One of Angland's icons by its name, as in `resource/glyph-icons` (`pulse`, `disk`, `bolt`...), or a PNG in the folder of the plugin, white on transparent, 64 x 64 |
| `run` | The program and its arguments. It starts in the plugin's folder, so `["./my-script.sh"]` works |
| `every` | Seconds between two runs. Leave it out for a program that keeps running and prints a line whenever something changes |
| `click` | A program for a click. Without `run` the plugin is only a button |

The folder's name is its id: lower case letters, digits, `-` and `_`. A folder of yours wins over an included one of the same name.

## What it prints
Each line replaces the one before. Plain text is shown as it is, up to 40 characters, and an empty line hides the plugin. For more, print JSON:
```json
{"text": "82 °C", "level": "warning"}
```
`level` is `normal`, `warning` (orange) or `error` (red). `"hide": true` takes it away, and an empty `text` leaves only the icon.

A program that keeps running has to write each line at once: `print(..., flush=True)` in Python, `stdbuf -oL` in front of many tools.

## What Angland does with it
- Nothing runs before you switch it on, and it ends when you switch it off or quit the island.
- A run with `every` may take 10 seconds. A program that fails starts again after 2, 4, 8... seconds and is left alone after six failures.
- It is read four times a second at most, however much it prints. While the island is hidden, no new run starts.
- Its errors are not shown. Start it in a terminal to see them.

**A plugin can do whatever you can.** It is not locked in. Read one before you switch it on, as you would with any script.
Prefer a program that waits for a change to one with a short `every`: that is what keeps the island light.
