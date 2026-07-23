#!/bin/bash
# sample_stats.sh — sample CPU / GPU / process-CPU / RSS on OrangePi while html_ui runs.
# Output: CSV to $1 (default /tmp/html_ui_stats.csv)
# Columns: ts_ms,sys_cpu_pct,proc_cpu_pct,gpu_pct,rss_kb

OUT=${1:-/tmp/html_ui_stats.csv}
PID=$(pgrep -f html_ui_v | head -1)
[ -z "$PID" ] && { echo "no html_ui running" >&2; exit 1; }

echo "ts_ms,sys_cpu_pct,proc_cpu_pct,gpu_pct,rss_kb" > "$OUT"
echo "[$(date +%T)] sampling pid=$PID every 1s, output=$OUT" >&2

prev_idle=0; prev_total=0
prev_proc_jiff=0
HZ=$(getconf CLK_TCK)

while kill -0 "$PID" 2>/dev/null; do
    ts=$(date +%s%3N)

    # System-wide CPU% via /proc/stat delta
    read -r cpu_line < /proc/stat
    sys_cpu=0
    if [ -n "$cpu_line" ]; then
        vals=${cpu_line#cpu }
        set -- $vals
        u=$1; n=$2; s=$3; i1=$4; iow=$5; irq=$6; soft=$7; steal=$8
        total=$((u + n + s + i1 + iow + irq + soft + steal))
        idle_t=$((i1 + iow))
        if [ "$prev_total" != 0 ] && [ "$total" -gt "$prev_total" ]; then
            d_total=$((total - prev_total))
            d_idle=$((idle_t - prev_idle))
            sys_cpu=$(awk "BEGIN { printf \"%.1f\", 100.0 * ($d_total - $d_idle) / $d_total }")
        fi
        prev_total=$total; prev_idle=$idle_t
    fi

    # Process CPU% via /proc/$PID/stat delta
    proc_cpu=0
    if [ -r /proc/$PID/stat ]; then
        # field 14 = utime, 15 = stime (in jiffies)
        proc_line=$(awk '{print $14, $15}' /proc/$PID/stat 2>/dev/null)
        read -r utime stime <<< "$proc_line"
        proc_jiff=$((utime + stime))
        if [ "$prev_proc_jiff" != 0 ]; then
            d_proc=$((proc_jiff - prev_proc_jiff))
            # %CPU = d_proc / HZ / 1s * 100
            proc_cpu=$(awk "BEGIN { printf \"%.1f\", 100.0 * $d_proc / $HZ }")
        fi
        prev_proc_jiff=$proc_jiff
    fi

    # GPU via devfreq / debugfs (best-effort)
    gpu=""
    for p in \
        /sys/class/devfreq/sunxi-gpu/load \
        /sys/class/devfreq/1c40000.gpu/load \
        /sys/class/devfreq/mali0/load \
        /sys/kernel/debug/mali/utilization; do
        if [ -r "$p" ]; then
            gpu=$(awk '{print $1}' "$p" 2>/dev/null)
            [ -n "$gpu" ] && break
        fi
    done
    [ -z "$gpu" ] && gpu=NA

    rss=$(awk '/^VmRSS:/{print $2}' /proc/$PID/status 2>/dev/null)
    [ -z "$rss" ] && rss=0

    echo "$ts,$sys_cpu,$proc_cpu,$gpu,$rss" >> "$OUT"
    sleep 1
done

echo "[$(date +%T)] process $PID exited" >&2