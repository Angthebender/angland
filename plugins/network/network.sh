#!/bin/sh
# Keeps running and prints the download speed every two seconds, an empty line while there is none.
sum() {
	awk -F'[: ]+' 'NR > 2 && $2 != "lo" && $2 !~ /^(veth|docker|br-|virbr|tun|wg|tailscale)/ {total += $3} END {printf "%.0f\n", total}' /proc/net/dev
}
last=$(sum)
while sleep 2; do
	now=$(sum)
	echo "$(((now - last) / 2))" | awk '{
		if($1 < 1024) print ""
		else if($1 < 1048576) printf "%.0f KB/s\n", $1 / 1024
		else printf "%.1f MB/s\n", $1 / 1048576
	}'
	last=$now
done
