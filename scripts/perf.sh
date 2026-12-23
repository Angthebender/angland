#!/usr/bin/env bash
# Measures the running island's CPU, memory and wakeups, and compares them with the budgets in docs/ARCHITECTURE.md.
# Usage: scripts/perf.sh <idle|hidden|music|expanded> [seconds] [pid]
# Put the island in that state first, then leave it alone. Exit: 0 in budget, 1 over budget, 2 could not measure.
set -euo pipefail
export LC_ALL=C

state=${1:-idle}; secs=${2:-30}; pid=${3:-}
case $state in
  idle)     cpu_max=0.10; mem_max=40 ;;
  hidden)   cpu_max=0.05; mem_max=40 ;;
  music)    cpu_max=2.00; mem_max=45 ;;
  expanded) cpu_max=0.30; mem_max=60 ;;
  *) echo "unknown state: $state (idle, hidden, music, expanded)" >&2; exit 2 ;;
esac
[[ $secs =~ ^[1-9][0-9]*$ ]] || { echo "seconds must be a whole number above 0" >&2; exit 2; }

if [[ -z $pid ]]; then
  # /proc/PID/comm is cut to 15 characters, so match the full command path instead.
  pid=$(pgrep -u "$(id -u)" -f '(^|/)tide-island-new(-vulkan)?( |$)' | head -n1 || true)
fi
[[ $pid =~ ^[0-9]+$ && -r /proc/$pid/smaps_rollup ]] || { echo "island is not running, or its memory is not readable" >&2; exit 2; }

tree() { echo "$1"; local c; for c in $(pgrep -P "$1" || true); do tree "$c"; done; }
# Fields 14 and 15 of stat, counted after the name because the name may contain spaces.
ticks() { local p t=0 s; for p in "$@"; do s=$(cat "/proc/$p/stat" 2>/dev/null) || continue
  s=${s##*) }; read -ra f <<<"$s"; t=$((t + f[11] + f[12])); done; echo "$t"; }
switches() { local p; for p in "$@"; do cat /proc/"$p"/task/*/status 2>/dev/null || true; done |
  awk '/^voluntary_ctxt_switches/ {n += $2} END {print n + 0}'; }

mapfile -t pids < <(tree "$pid")
hz=$(getconf CLK_TCK)
t0=$(ticks "${pids[@]}"); w0=$(switches "${pids[@]}"); n0=$(date +%s%N)
sleep "$secs"
[[ -d /proc/$pid ]] || { echo "island exited during the measurement" >&2; exit 2; }
t1=$(ticks "${pids[@]}"); w1=$(switches "${pids[@]}"); n1=$(date +%s%N)
pss=$(for p in "${pids[@]}"; do cat "/proc/$p/smaps_rollup" 2>/dev/null || true; done | awk '/^Pss:/ {k += $2} END {print k + 0}')

awk -v s="$state" -v dt=$((t1 - t0)) -v hz="$hz" -v ns=$((n1 - n0)) -v w=$((w1 - w0)) -v k="$pss" \
    -v cm="$cpu_max" -v mm="$mem_max" -v n="${#pids[@]}" 'BEGIN {
  sec = ns / 1e9; cpu = 100 * dt / hz / sec; mem = k / 1024
  printf "state      %s (%d process%s, %.0f s)\n", s, n, n == 1 ? "" : "es", sec
  printf "cpu        %.2f %% of one core   budget %.2f   %s\n", cpu, cm, cpu <= cm ? "ok" : "OVER"
  printf "memory     %.1f MB PSS          budget %d     %s\n", mem, mm, mem <= mm ? "ok" : "OVER"
  printf "wakeups    %.1f per second\n", w / sec
  if (100 / hz / sec > cm) printf "note       too short to resolve this CPU budget; use at least %d s\n", int(100 / hz / cm) + 1
  exit !(cpu <= cm && mem <= mm)
}'
