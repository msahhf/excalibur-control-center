# Write-test runbook (user at the machine, single-shot)

First live verification of the opt-in write paths. **Run this only with the
user physically at the machine.** No step here is automated; every write is
armed by the user, single-shot, and followed by a verification check.

- Contract, failure matrix and rollback: `docs/safe-write-design.md`
- Vendor/DSDT evidence behind the parameters: `docs/vendor-protocol-audit.md`

> **Do not run these tests from CI, scripts, or unattended sessions.** They are
> manual procedures for the real laptop.

## 0. Pre-flight (no writes)

1. Plug in AC, let the machine idle for a few minutes, note room conditions.
2. Confirm the running kernel exposes the WMI API (7.2+; this machine 7.4.x)
   and that the tree you build is `main` with the safe-write commit.
3. Build the dev binary (contains `--once` / `--screenshot`; the normal GUI
   needs no dev hooks):

   ```bash
   cmake -S gui -B gui/build -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build gui/build -j4
   ```

4. Unload any old module and load **read-only config only** (GET, no SET):

   ```bash
   sudo modprobe -r excalibur_wmi || true
   sudo modprobe excalibur_wmi read_config=1
   dmesg | grep -i excalibur | tail -5
   cat /sys/class/hwmon/hwmon*/name                 # excalibur_g870
   HWMON=$(dirname "$(grep -l excalibur_g870 /sys/class/hwmon/hwmon*/name)")
   cat "$HWMON/device/board_id"                      # expected 1 (NLXB)
   cat "$HWMON/device/power_mode"                    # current EC mode 0/1/2
   cat "$HWMON/device/power_gate"                    # 0
   cat "$HWMON/device/rgb_gate"                      # 0
   cat "$HWMON/device/cfg_errors"                    # 0 expected
   ```

   > **Note (2027-01-01):** the first live run loaded the module with
> `power_write=0` and then tried `echo 1 > .../parameters/power_write`; that
> failed because the old driver tied the write attribute's mode to a load-time
> gate (0444). Fixed in the driver: `power_mode` is always 0644 and
> `rgb_commit` 0200, the gate is checked in the store, so `echo 1` at runtime
> works for root and no reload is needed. Loading with `power_write=1` /
> `rgb_write=1` still works as before (and is the single-shot arm).

`read_config=1` is one GET only (board id + power mode, both DSDT-verified
   read-only; `GET 0x0205` writes only the constant `DAT2=1` and never touches
   the EC; `GET 0x0300` does `ECRD(APMD)`). If `board_id` is not `1` or `cfg_errors`
   grows, stop and report before arming any write gate.

5. Record the **baseline** (read-only): keep the GUI open on Dashboard/Cooling,
   note CPU/GPU temperature and fan RPM, and the current power profile. Write it
   in the evidence table below.

6. Optional: keep a second terminal open to tail the kernel log:

   ```bash
   dmesg -w
   ```

## 1. Stage A — power mode, single-shot (lower risk, no EC handshake loop)

DSDT evidence: `SET 0x0300` = `ECWT(APMD)` + NPCF tables + `Notify`; no fan
register and no `While` loop.

1. Read the current mode (`cat "$HWMON/device/power_mode"`), call it `M0`.
   Typical: `0` High performance, `1` Gaming, `2` Office.
2. Choose the test target: **`2` (Office)** — it lowers platform power/thermal
   limits, so it is the thermally conservative direction. If `M0` is already 2,
   test `0` instead and be ready to roll back.
3. Arm one write:

   ```bash
   echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/power_write
   cat "$HWMON/device/power_gate"          # 1 armed
   ```

4. Send one write, bounded by a watchdog (a blocked sysfs write is the only
   failure mode here; it should return immediately):

   ```bash
   timeout 10 bash -c 'echo 2 > '"$HWMON"'/device/power_mode' ; echo "rc=$?"
   ```

5. Immediately verify:
   - `rc=0` expected;
   - `cat "$HWMON/device/power_mode"` → `2` (driver verified read-back);
   - `cat "$HWMON/device/power_gate"` → `0` (single-shot consumed);
   - `dmesg | tail -5` → `power mode M0 -> 2 (SET 0x0300, verified)`;
   - `timeout 10 bash -c 'echo 0 > '"$HWMON"'/device/power_mode'` must now fail
     with `Permission denied` (gate closed, no WMI call) — proves the gate.
6. Observe for 2–3 minutes: CPU/GPU temperature, fan RPM, system responsiveness.
   Record values.
7. **Rollback** to `M0` (or whatever mode you want): re-arm
   (`echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/power_write`) and
   write `M0` with the same `timeout 10` command; verify read-back = `M0`.
8. Kill switch final: `echo 0 | sudo tee /sys/module/excalibur_wmi/parameters/power_write`
   and confirm `power_gate` is 0.

Abort signals: write blocks > 10 s, dmesg shows `SET 0x0300 failed`, read-back
mismatch, or temperature climbs rapidly (> 90 °C). On any abort: stop, do not
retry automatically, report with the evidence.

## 2. Stage B — RGB LED, single-shot (has EC handshake loops)

DSDT evidence: `SET 0x0100` writes `LKBA/LKBB/LKBG/LKBR/LKBL/LKBM` then waits on
`ECRD(LKBE)` in **two `While` loops**. If the EC never acknowledges, the ACPI
call blocks. Treat this stage with the hang protocol below.

**Before arming:** confirm the gui/binary has the brightness range fix (0..2)
and write only verified levels. First test vector is zone 6 (all keyboard),
Static, brightness 1, green: `6 1 1 0 255 0`.

1. Arm one RGB command:

   ```bash
   echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/rgb_write
   cat "$HWMON/device/rgb_gate"            # 1 armed
   ```

2. Send ONE command with a watchdog. Keep the terminal where you can see it:

   ```bash
   timeout 10 bash -c 'echo "6 1 1 0 255 0" > '"$HWMON"'/device/rgb_commit' ; echo "rc=$?"
   ```

3. Immediately verify:
   - `rc=0`; `rgb_gate` reads `0` (single-shot consumed);
   - visual: keyboard backlight turns static green (or changes visibly); if the
     keyboard was already green/off, note exactly what changed;
   - `dmesg | tail -5`: no `set_block(RGB ...) failed` / `query_block ... failed`;
   - a second write returns `Permission denied` (gate closed).
4. **Rollback** to the previous lighting: re-arm
   (`echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/rgb_write`) and send
   the vendor-equivalent off frame for the same zone:

   ```bash
   timeout 10 bash -c 'echo "6 0 0 0 255 0" > '"$HWMON"'/device/rgb_commit' ; echo "rc=$?"
   ```

   (`mode 0` = Off, `brightness 0`; RGB is kept as vendor's off frame does. If
   the lighting is not back to the original state, restore it from Windows or
   power-cycle.)
5. Only if test 1 succeeds without errors: repeat once with a single zone
   (`5 1 2 255 0 0`, LED1 zone, Static, brightness 2, red — vendor HighPerf
   vector) and then turn it off (`5 0 0 255 0 0`). Do not loop commands.
6. Kill switch: `echo 0 | sudo tee /sys/module/excalibur_wmi/parameters/rgb_write`.

### Hang protocol (if the RGB write does not return)

The runtime kill switch **cannot interrupt an ACPI method that is already
inside `WSAA`**. If `timeout` does not return within ~10 seconds:

1. Do **not** press random keys or start more commands. Note the time and last
   command.
2. Check whether the desktop/terminal still responds (move the mouse, open a
   terminal). Check `dmesg` from another terminal if available.
3. Wait up to 30 seconds for the handshake to complete; if it returns, capture
   `dmesg` and report the exact elapsed time.
4. If the system is unresponsive or the call never returns: keep AC connected
   and perform a **hard power cycle** (hold the power button ~10 s, then boot).
   On boot, check `dmesg | grep -i excalibur`, `cat .../device/power_mode`, and
   visually confirm lighting state before anything else. Do **not** rearm the
   gate in the same session; report first.

## 3. Evidence table (fill during the test)

| Step | Command / value | Before | After | rc | Notes |
|---|---|---|---|---|---|
| 0 | `read_config=1` `board_id`, `power_mode` | — | — | — | |
| 0 | baseline CPU/GPU °C, fan RPM | — | — | — | |
| A | `power_write=1`, write `2` (Office) | M0 = | — | 0 | |
| A | `cat power_mode`, `power_gate`, dmesg | — | — | — | |
| A | temps/fans 2–3 min after | — | — | — | |
| A | rollback write `M0` | — | — | 0 | |
| B | `rgb_write=1`, `6 1 1 0 255 0` | — | — | 0 | |
| B | visual change, dmesg, `rgb_gate` | — | — | — | |
| B | rollback `6 0 0 0 255 0` | — | — | 0 | |
| B | (optional) `5 1 2 255 0 0` | — | — | 0 | |
| — | final kill switches (`echo 0`) | — | — | — | |

## 4. What "pass" means

- Power mode: write returns `0`, read-back equals the written mode, gate closes,
  second write is refused, no kernel error, temperature/fan stay safe, rollback
  restores `M0`.
- RGB: write returns `0`, gate closes, a visible LED change is observed (not
  required that it matches the exact zone/effect hypothesis — record what
  actually changed), `dmesg` clean, rollback/off works or Windows restores.

Anything that does not meet this is reported as a finding — no retries, no
second writes without the user's explicit decision.

## 5. Release/version note

The first single-shot live run (2027-01-01) passed for `SET 0x0300` (0→2→0,
verified read-back) and `SET 0xFB00/0x0100` (zone 6 Static level 1 green + Off
frame). The release that ships this is **v0.6.0**. Note: in the final v0.6.0
build `read_config`, `power_write` and `rgb_write` all default to `2` (session,
enabled); the steps below still describe the conservative single-shot sequence
(use `echo 1` to arm one change, `echo 0` as kill switch).
