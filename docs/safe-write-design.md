# Safe write design — power profile and RGB LED (opt-in)

This document defines the safety contract for the only two hardware writes this
project can perform: the EC power profile (`SET 0x0300`) and an RGB LED command
(`SET 0xFB00 / 0x0100`). Read-only telemetry (`GET 0x0200`, and the optional
`GET 0x0205` / `GET 0x0300`) is unchanged and remains the default behaviour.

> **Status:** the driver compiles against the 7.4 kernel headers with no
> warnings. It has **not** been loaded and **no** WMI/EC command (read or write)
> has been sent from this work. The failure scenarios below are written before
> the first real attempt; real-hardware verification is still pending and must
> be done by the user at the machine.

## Principles

1. **Gates with explicit defaults (user decision 2027-01-01).** Optional
   reads (`read_config`) default to `0`; the power-profile write
   (`power_write`) defaults to `0` (opt-in); the RGB write (`rgb_write`)
   defaults to `2` (session — RGB lighting works out of the box, still behind
   validation and the runtime kill switch).
2. **Probe performs no writes.** `excalibur_probe()` never calls a SET; optional
   reads require `read_config >= 1` and are GET-only.
3. **Three gates, independent and runtime-writable (kill switch):**

   | Parameter | Attribute | Meaning |
   |---|---|---|
   | `read_config` | `device/board_id`, `device/power_mode` read | `0` off (default), `1` once at load, `2` periodic (30 s cache). `echo 0` stops new WMI reads immediately; cached values stay readable. |
   | `power_write` | `device/power_mode` write | `0` off (default), `1` **single-shot**, `2` session. `echo 0` is the kill switch. |
   | `rgb_write` | `device/rgb_commit` write | `0` off, `1` **single-shot**, `2` session (**default**). `echo 0` is the kill switch. |

   Paths: `/sys/module/excalibur_wmi/parameters/<name>`.

4. **Single-shot (`1`).** The first *valid* write request consumes the gate
   before the WMI call and sets the parameter back to `0` — whether the WMI call
   succeeds or fails. An invalid input (`-EINVAL`) does **not** consume the gate
   and never reaches WMI. A second command requires re-arming.
5. **Session (`2`).** Writes remain allowed until root writes `0` (kill switch).
   Intended only after a single-shot attempt has been verified on the machine.
6. **Gate check before any WMI access.** Both the store handlers (kernel) and
   `HwmonClient` (GUI) refuse when the gate is `0`; the GUI never opens the write
   attribute when `power_gate` / `rgb_gate` is `0` or missing.
7. **No automatic retries and no automatic rollback writes.** A failed command
   is reported and the driver stops; restoring a previous state is an explicit
   action (see rollback per command). This avoids a second unintended EC command
   after an unclear failure.
8. **Honest state.** Power mode is verified by reading it back after the write; a
   mismatch or a read failure makes the value "unknown" instead of showing a
   guess. RGB has no verified read-back, so neither the driver nor the GUI claims
   the LED's current state; the GUI shows only a command preview and the last
   command sent in this session.

## Activation (manual, user at the machine)

Arming must be done by root (the gate parameters are 0644 and can be written at
runtime; the store handler checks the gate on every write). The write
attributes themselves are created with a constant permission (power_mode 0644,
rgb_commit 0200) — a world-writable 0666 mode is rejected by the 7.4 sysfs with
a WARN, so the security decision is the store-side gate only.

```sh
# 1) Optional read-only config (board id, current power mode) - GET only
sudo modprobe excalibur_wmi read_config=2

# 2) Arm ONE power-mode change (single-shot; reload or re-arm for another)
sudo modprobe -r excalibur_wmi
sudo modprobe excalibur_wmi read_config=2 power_write=1

# 3) RGB is enabled by default (session). Optional single-shot:
sudo modprobe -r excalibur_wmi
sudo modprobe excalibur_wmi rgb_write=1

# Kill switch — stops all writes immediately, no unload needed
echo 0 | sudo tee /sys/module/excalibur_wmi/parameters/power_write
echo 0 | sudo tee /sys/module/excalibur_wmi/parameters/rgb_write
echo 0 | sudo tee /sys/module/excalibur_wmi/parameters/read_config
```

After a single-shot write, the gate parameter reads `0` again; re-arm with
`echo 1 | sudo tee /sys/module/excalibur_wmi/parameters/power_write` (root can
always write the 0644 attribute; no module reload needed) or reload the module
with the gate parameter set.

**GUI write access (optional).** A normal desktop user cannot write the 0644
root-owned attributes. After arming a gate, the GUI can write only if an
administrator grants group access to `power_mode` / `rgb_commit`. The repository
ships an optional udev helper rule (`driver/70-excalibur-wmi.rules`)
that sets `users` group write permission on those two files; a closed gate (0)
still returns `-EPERM`, so the rule never enables a write by itself. If your
kernel refuses chmod on sysfs files, use the runbook commands as root instead.

## Sysfs interface (`/sys/class/hwmon/hwmonN/device/`)

| Attribute | Mode | Direction |
|---|---|---|
| `board_id` | 0444 | read: `GET 0x0205` (needs `read_config`) |
| `power_mode` | 0644 (gate checked in store) | read `GET 0x0300`; write `0`/`1`/`2` → `SET 0x0300` |
| `rgb_commit` | 0200 (write-only; gate checked in store) | write `"zone mode brightness r g b"` → `SET 0xFB00/0x0100` |
| `power_gate` | 0444 | read: current `power_write` value (0/1/2) |
| `rgb_gate` | 0444 | read: current `rgb_write` value (0/1/2) |
| `cfg_errors` | 0444 | read: failed optional GET counter (diagnostics) |

`rgb_commit` whitelist: zone ∈ `{0 All, 3 Zone C, 4 Zone B, 5 Zone A,
6 Keyboard, 7 Trunk, 8 Logo}`; mode ∈ `{0 Off, 1 Static, 3 Breathing,
6 Colorful cycle, 7 Ambilight}`; brightness `0..2`; RGB `0..255`. Anything else
is rejected with `-EINVAL` before the gate is consumed.

Why brightness is 0..2: this machine's DSDT `SET 0x0100` branch maps the
brightness nibble through a `Switch` with only three cases (0→LKBL=2, 1→LKBL=0,
2→LKBL=1); any nibble 3..15 leaves `LKBL` unwritten (stale). The vendor app also
only sends 0/1/2. See `docs/vendor-protocol-audit.md`.

## Per-command failure scenarios and rollback

### `power_mode` write → `SET 0x0300`

What it sends: `a0=0xFB00`, `a1=0x0300`, `a2=mode` → DSDT branch `ECWT(APMD)` +
NPCF power tables (`ATPP 720/240/160`) + `Notify(NPCF, IETM)`. It does **not**
touch any fan register (the fan-duty `SET 0x0205` branch is empty on this BIOS).

| Scenario | Driver response | State / rollback |
|---|---|---|
| Gate `0` (default) or kill switch | `-EPERM`, no WMI call | Nothing changed. Arm the gate first. |
| Value outside `0..2` / parse error | `-EINVAL`, gate **not** consumed, no WMI call | Nothing changed. |
| Single-shot gate consumed by this request | Gate becomes `0` before the call | A second write returns `-EPERM`; re-arm explicitly. |
| `wmidev_set_block` returns error | Error returned; log line; gate consumed | EC state most likely unchanged; verify with `read_config=2` and `cat power_mode`. |
| `query_block` fails after SET | `-EIO`; cached mode marked unknown | State unknown. Re-arm and write the desired/old mode, or restore from Windows/power-cycle. |
| Firmware error flag `GWSS=0x10` (`DAT0=0x1000`) | `-EIO`; old cached mode stays if previously read, otherwise unknown | Firmware refused; nothing was applied. Retry only after re-arming or restore explicitly. |
| Read-back differs from requested value | `-EIO`; cache shows the firmware's value if in 0..2, else unknown | Do not assume success. To return to an earlier profile, re-arm and write the earlier value. |
| Mutex contention | Serialized by `d->lock`; no overlap with telemetry GETs | — |

Rollback / restore: read the previous mode first (`read_config=2`,
`cat power_mode`). To set it back, arm the gate (`echo 1 > .../power_write` or
reload with `power_write=1`) and write the previous value to `power_mode`, or
in the GUI open **PC mode** and choose the previous profile after arming. The
firmware re-applies its stored `APMD` at boot; the Windows vendor tool can also
set the profile again. No automatic rollback write is issued by this driver.

### `rgb_commit` write → `SET 0xFB00 / 0x0100`

What it sends: `a0=0xFB00`, `a1=0x0100`, `a2=zone`, `a3=LEDData32`
(`mode<<28 | brightness<<24 | R<<16 | G<<8 | B`), followed by the same WMI data
block query the vendor tool performs. The protocol comes from the decompiled
vendor application and the DSDT: the branch writes EC registers
(LKBA/LKBB/LKBG/LKBR/LKBL/LKBM) and then performs two `LKCC`/`LKBS` handshakes,
each waiting in `While (ECRD(LKBE) != One) { Sleep(1) }`. LKBA 4-bit zone,
LKBG green, LKBR red, LKBB blue, LKBL brightness level, LKBM mode. There is
**no LED read-back** command in this BIOS (`GET 0x0100` has no branch; the
vendor's `get_led()` is dead code).

| Scenario | Driver response | State / rollback |
|---|---|---|
| Gate `0` (default) or kill switch | `-EPERM`, no WMI call | Nothing sent. |
| Parse error / zone / effect / brightness / colour outside whitelist | `-EINVAL`, gate **not** consumed, no WMI call | Nothing sent. |
| Single-shot gate consumed by this request | Gate becomes `0` before the call | Second command returns `-EPERM`; re-arm explicitly. |
| `wmidev_set_block` fails | Error returned; log line; gate consumed | LED state unknown/unchanged; re-arm to send Off or restore. |
| `query_block` fails after SET | Error returned; state unknown | Command may have applied. Re-arm and send effect **Off** (`mode 0, brightness 0`) or restore from Windows/power-cycle. |
| `LKBE` handshake never completes | ACPI `WSAA` loops forever (`While (ECRD(LKBE) != One) { Sleep(1) }`); the sysfs write blocks in kernel with `d->lock` held. The runtime kill switch cannot interrupt an in-flight ACPI call. | Wait 10–30 s / check dmesg; if unresponsive, hard power cycle. First-test procedure and hang protocol: `docs/write-test-runbook.md`. |
| Suspend / resume | No LED class device and no suspend hooks are registered, so the kernel cannot trigger an automatic LED write on resume | — |

Rollback / restore: arm the gate and send the **Off** effect to all zones:
`echo "0 0 0 0 0 0" | sudo tee .../device/rgb_commit` (zone All, mode Off),
or pick **Off** in the GUI Lighting page after arming. If the controller is in
an unexpected state, restore from the vendor Windows application or power-cycle.
No automatic rollback write is issued.

## Out of scope / not implemented

- Fan duty / fan control (`SET 0x0205` is empty on the verified DSDT; `GET/SET
  0x0206` has no branch and is not exposed).
- LED class devices (`led-class-multicolor`) from the closed PR #12: they
  allow kernel-side writes and suspend/resume callbacks; this implementation
  uses one explicit, validated command attribute instead.
- Any write from `probe`, timers, resume, or page construction.

## Verification performed for this change

- Driver compiled against the installed 7.4 kernel headers (`make` in a
  temporary copy; no module load, no install): clean, no warnings.
- `ctest` (headless, synthetic sysfs + offscreen GUI): lighting validation,
  `HwmonClient` gate enforcement and error mapping, `TelemetryModel` refresh
  after writes, offscreen rendering of all pages with gates closed and armed.
- First live hardware run (2027-01-01, user at the machine): `SET 0x0300`
  0→2→0 verified (read-back + dmesg); `SET 0xFB00/0x0100` zone 6 Static level 1
  green + vendor Off frame verified (instant return, LED visibly changed) —
  see the session report `ek-D-ilk-yazma-testleri.md`.
- Still not verified: other zones/effects, brightness levels 0/2 on hardware,
  actual power/thermal deltas, suspend behaviour.
- Vendor/DSDT protocol audit: `docs/vendor-protocol-audit.md`.
- Step-by-step first live test (user at machine): `docs/write-test-runbook.md`.
