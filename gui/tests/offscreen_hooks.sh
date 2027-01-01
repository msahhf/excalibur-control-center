#!/usr/bin/env bash
# Headless GUI/QA test against a synthetic hwmon tree. Runs the dev-only hooks
# of the built application under QT_QPA_PLATFORM=offscreen: no display, no
# hardware, no root, no writes outside the temporary directory.
#
#   bash gui/tests/offscreen_hooks.sh <path-to-excalibur-control-center>
set -euo pipefail

BIN="${1:?usage: offscreen_hooks.sh <binary>}"
BIN="$(readlink -f "$BIN")"
[ -x "$BIN" ] || { echo "not executable: $BIN" >&2; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

export QT_QPA_PLATFORM=offscreen
export EXCALIBUR_NO_UPDATE_CHECK=1
export LC_ALL=C
export LANG=C
export XDG_CONFIG_HOME="$WORK/config"
export XDG_RUNTIME_DIR="$WORK/runtime"
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
export EXCALIBUR_HWMON_ROOT="$WORK/hwmon"
mkdir -p "$EXCALIBUR_HWMON_ROOT/hwmon0"
printf 'excalibur_g870\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/name"
printf '52000\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/temp1_input"
printf '61000\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/temp2_input"
printf '1500\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/fan1_input"
printf '1800\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/fan2_input"
mkdir -p "$EXCALIBUR_HWMON_ROOT/hwmon0/device"
printf '1\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/device/board_id"
printf '2\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/device/power_mode"
printf '0\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/device/power_gate"
printf '0\n' > "$EXCALIBUR_HWMON_ROOT/hwmon0/device/rgb_gate"
export EXCALIBUR_TEST_SECRET="offscreen-secret-must-not-leak"

run_hook() {
  local label="$1"; shift
  local out="$WORK/$label.out"
  if ! timeout 45 "$BIN" "$@" >"$out" 2>"$WORK/$label.err"; then
    echo "hook failed: $label" >&2
    cat "$out" >&2 || true
    cat "$WORK/$label.err" >&2 || true
    exit 1
  fi
  cat "$out"
}

expect_grep() {
  local pattern="$1" file="$2" what="$3"
  if ! grep -qE "$pattern" "$file"; then
    echo "expected $what ($pattern) in $file" >&2
    cat "$file" >&2 || true
    exit 1
  fi
}

# 1) One-shot probe prints the telemetry values from the synthetic device.
OUT="$(run_hook once --once)"
printf '%s\n' "$OUT" > "$WORK/once.txt"
expect_grep '^state=CONNECTED$' "$WORK/once.txt" "CONNECTED state"
expect_grep '^cpu_temp_c=52\.0$' "$WORK/once.txt" "CPU temperature"
expect_grep '^gpu_temp_c=61\.0$' "$WORK/once.txt" "GPU temperature"
expect_grep '^cpu_fan_rpm=1500$' "$WORK/once.txt" "CPU fan"
expect_grep '^gpu_fan_rpm=1800$' "$WORK/once.txt" "GPU fan"

# 2) Diagnostics export is real JSON and never leaks unrelated env vars.
run_hook export --export-diagnostics "$WORK/diagnostics.json" >/dev/null
[ -s "$WORK/diagnostics.json" ] || { echo "diagnostics export missing/empty" >&2; exit 1; }
expect_grep '"product_name"' "$WORK/diagnostics.json" "product_name field"
expect_grep '"cpu_temperature_c": 52(\.0)?' "$WORK/diagnostics.json" "CPU temperature field"
expect_grep '"gpu_fan_rpm": 1800' "$WORK/diagnostics.json" "GPU fan field"
if grep -q 'offscreen-secret-must-not-leak' "$WORK/diagnostics.json"; then
  echo "diagnostics export leaked an unrelated environment variable" >&2
  exit 1
fi

# 3) Runtime settings exercise (theme/unit/refresh live update) + a frame grab.
run_hook runtime --exercise-runtime --screenshot "$WORK/runtime.png" > "$WORK/runtime.txt"
expect_grep 'runtime-exercise ok' "$WORK/runtime.txt" "runtime exercise result"
[ -s "$WORK/runtime.png" ] || { echo "runtime screenshot missing/empty" >&2; exit 1; }

# 4) Hide/show + navigation stress keeps exactly one model, timer set, tray and
#    six pages; repeated cycles must not duplicate runtime owners.
OUT="$(run_hook traystress --tray-stress --cycles 3)"
printf '%s\n' "$OUT" > "$WORK/traystress.txt"
expect_grep 'models=1 ' "$WORK/traystress.txt" "single telemetry model"
expect_grep 'pages=8 ' "$WORK/traystress.txt" "eight pages"
expect_grep 'timers=1 ' "$WORK/traystress.txt" "single telemetry timer"

# 5) Short mixed runtime stress (theme rebuilds, navigation, hide/show).
OUT="$(run_hook stress --stress --seconds 1)"
printf '%s\n' "$OUT" > "$WORK/stress.txt"
expect_grep 'models=1 ' "$WORK/stress.txt" "single telemetry model after stress"
expect_grep 'pages=8 ' "$WORK/stress.txt" "eight pages after stress"

# 6) Settings round-trip through QSettings.
run_hook set --reset-settings --set-theme dark --set-unit fahrenheit --set-refresh 2000 --set-language tr
OUT="$(run_hook dump --dump-settings)"
printf '%s\n' "$OUT" > "$WORK/dump.txt"
expect_grep '^theme=dark$' "$WORK/dump.txt" "persisted theme"
expect_grep '^unit=fahrenheit$' "$WORK/dump.txt" "persisted unit"
expect_grep '^refresh_ms=2000$' "$WORK/dump.txt" "persisted refresh"
expect_grep '^language=tr$' "$WORK/dump.txt" "persisted language"

# 7) Every page renders offscreen to a non-trivial PNG (no crash, real paint).
for page in 0 1 2 3 4 5 6 7; do
  run_hook "page$page" --screenshot "$WORK/page$page.png" --page "$page" --size 1100x700 >/dev/null
  [ -s "$WORK/page$page.png" ] || { echo "page $page screenshot missing/empty" >&2; exit 1; }
  bytes=$(wc -c < "$WORK/page$page.png")
  if [ "$bytes" -lt 5000 ]; then
    echo "page $page screenshot suspiciously small ($bytes bytes)" >&2
    exit 1
  fi
done

# 8) Gated pages render with the gates armed too (rendering never writes).
ARMED="$WORK/hwmon-armed"
mkdir -p "$ARMED/hwmon0/device"
for f in name temp1_input temp2_input fan1_input fan2_input; do
  cp "$EXCALIBUR_HWMON_ROOT/hwmon0/$f" "$ARMED/hwmon0/$f"
done
printf '1\n' > "$ARMED/hwmon0/device/board_id"
printf '1\n' > "$ARMED/hwmon0/device/power_mode"
printf '1\n' > "$ARMED/hwmon0/device/power_gate"
printf '2\n' > "$ARMED/hwmon0/device/rgb_gate"
printf 'not-writable-by-test\n' > "$ARMED/hwmon0/device/power_mode" 2>/dev/null || true
for page in 2 3; do
  if ! QT_QPA_PLATFORM=offscreen EXCALIBUR_HWMON_ROOT="$ARMED" \
       timeout 45 "$BIN" --screenshot "$WORK/armed-page$page.png" --page "$page" --size 1100x700 >/dev/null 2>&1; then
    echo "armed page $page render failed" >&2
    exit 1
  fi
  [ -s "$WORK/armed-page$page.png" ] || { echo "armed page $page screenshot empty" >&2; exit 1; }
done

echo "all offscreen hook checks passed"
