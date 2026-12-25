#!/bin/sh
# Prints what is free where the home folder is, and warns when that gets low.
df -Pk "$HOME" | awk 'NR == 2 {
	gb = $4 / 1048576
	text = gb < 10 ? sprintf("%.1f GB", gb) : sprintf("%.0f GB", gb)
	level = gb < 2 ? "error" : gb < 10 ? "warning" : "normal"
	printf "{\"text\": \"%s\", \"level\": \"%s\"}\n", text, level
}'
