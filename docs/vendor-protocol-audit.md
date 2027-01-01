# Vendor protocol audit — Windows 11 EXCALIBUR Control Center vs `excalibur-wmi`

- **Date:** 2027-01-01 (pre-write-test preparation)
- **Sources (read-only static analysis; no hardware command sent, no module
  loaded):**
  - Decompiled vendor app: `analysis/decompiled/ControlCenter/ControlCenterSpace/`
    (`LEDCtrl.cs`, `MY_DATA_LED.cs`, `MY_DATA_LED_GROUP.cs`, `MyLedFunc.cs`,
    `SMI_STRUCT_S.cs`, `MyWmiBase.cs`, `MainWindow.xaml.cs`, `GMRegisty.cs`) and
    `analysis/decompiled/ControlCenterDaemon/ControlCenterDaemon/`.
  - This machine's DSDT disassembly: `~/Belgeler/Agents/15-12-2026/fan-kontrol-faz1/dsdt-wsaa-tam.dsl`
    (sha256 `fa597618…c54de`), method `WSAA` at lines 104964–105444.
  - Earlier reverse-engineering reports: `~/Belgeler/Agents/17-10-2026/excalibur-rgb-*`.
  - Our driver: `analysis/phase3/excalibur-wmi.c` (gated safe-write contract in
    `docs/safe-write-design.md`).

---

## 1. Wire format (vendor = our driver)

`SMI_STRUCT_S` is a 32-byte little-endian struct; `byte_swap()` is called with
`swap=false` everywhere, so the WMI `RW_GMWMI.BufferBytes` buffer is the native
layout:

| Offset | Field | Meaning in requests |
|---|---|---|
| 0 | `a0` u16 LE | `0xFA00` = GET, `0xFB00` = SET |
| 2 | `a1` u16 LE | sub-command code |
| 4 | `a2` u32 LE | arg0 |
| 8 | `a3` u32 LE | arg1 |
| 12/16/20 | `a4`/`a5`/`a6` u32 LE | arg2/3/4 (responses too) |
| 24/28 | `rev0`/`rev1` | reserved |

The vendor performs **write then read** of the same data block
(`WriteGMWMI` → `ReadGMWMI` inside `ACPIPerformSMI`), which is exactly the
`wmidev_set_block` + `wmidev_query_block` pair our driver uses.

DSDT `WSAA` field map (`dsdt.dsl:104909-104922`): `DAT0=a0`, `DAT1=a1`,
`DAT2=a2` (`GWD0`), `DAT3=a3` split into `DT3A`=byte 8, `DT3B`=byte 9,
`DT3C`=byte 10, `DT3D`=byte 11 with `D3DL`=low nibble (bits 24–27),
`D3DH`=high nibble (bits 28–31, `GWD1`).

---

## 2. RGB LED command (`SET 0xFB00 / a1=0x0100`)

### 2.1 Vendor request (`LEDCtrl.cs:30-79`)

```csharp
data.a0 = 64256;        // 0xFB00 SET
data.a1 = 256;          // 0x0100 LED
data.a2 = zone;         // 0 = all, 3/4/5 = LED1/2/3, 6 = all keyboard, 7 = trunk, 8 = logo
data.a3 = LEDData32;    // [mode:4][brightness:4][R:8][G:8][B:8]
```

`LEDData32` packing (`MY_DATA_LED.cs:30-134`):

| Bits | Field | Range |
|---|---|---|
| 28–31 | mode / effect | 0 Off, 1 Static, 3 Breathing, 6 Colorful cycle, 7 Ambilight |
| 24–27 | brightness nibble | vendor sends **0, 1, 2** (UI labels 5% / 50% / 100%) |
| 16–23 | red | 0–255 |
| 8–15 | green | 0–255 |
| 0–7 | blue | 0–255 |

Zone ids (`LEDCtrl.cs:5-14`): `ALL=0`, `LED3=3`, `LED2=4`, `LED1=5`,
`ALLKBLED=6`, `TRUNK=7`, `LOGO=8` (`UNKNOWN=1` is a UI sentinel, never sent).
`SetAllKBLEDDevice(module, data)` ignores the `module` argument and always sends
`a2=6`.

### 2.2 What this machine's DSDT actually executes (`dsdt.dsl:105101-105140`)

The DSDT branch is **not** a no-op — it performs an EC handshake:

```
ECWT(Zero, LKBC)              // selector/control bit
ECWT(GWD0, LKBA)              // LKBA (4-bit)  <- zone
ECWT(DT3A, LKBB)              // LKBB (8-bit)  <- Blue
ECWT(DT3B, LKBG)              // LKBG (8-bit)  <- Green
ECWT(DT3C, LKBR)              // LKBR (8-bit)  <- Red
Switch (D3DL) {               // brightness nibble (bits 24-27)
    Case (0): ECWT(2, LKBL)
    Case (1): ECWT(0, LKBL)
    Case (2): ECWT(1, LKBL)
}
ECWT(GWD1, LKBM)              // LKBM (4-bit)  <- mode / effect
ECWT(One, LKCC)               // start
While (ECRD(LKBE) != One) { Sleep(One) }
ECWT(Zero, LKBE)
ECWT(One, LKBS)               // commit
While (ECRD(LKBE) != One) { Sleep(One) }
BUFF = BUF0
```

Key consequences:

1. **Brightness nibble is only handled for 0, 1, 2.** Any nibble 3–15 matches
   no `Switch` case and leaves `LKBL` **unwritten** (stale value from the
   previous command). The vendor UI also only produces 0/1/2
   (`my_brightness` slider, clipped in `MonitorAlpha`: `a6==3 → 2`).
   → Our `Lighting::kBrightnessMax` and the driver whitelist were changed from
   15 to **2** to match the verified firmware behaviour.
2. **Byte order inside `LEDData32` is confirmed:** byte 8 = blue, byte 9 = green,
   byte 10 = red, byte 11 low nibble = brightness, high nibble = mode. Our
   32-bit packing matches.
3. **Two unbounded `While (ECRD(LKBE) != One) { Sleep(One) }` loops** exist
   inside the ACPI method (start and commit handshakes). If the EC never sets
   `LKBE`, the ACPI call does not return; a sysfs write would block in kernel
   with `d->lock` held, and the runtime kill switch cannot interrupt an
   in-flight call. See the risk register (§6) and the runbook's hang protocol.

### 2.3 Vendor quirks worth reproducing in tests

- **Brightness 0 forces a non-zero colour** in the vendor app:
  `MY_DATA_LED_GROUP.wmi_led_control`: `if (brightness == 0) { red=1; green=1; blue=1; }`
  (daemon variant uses `16`; `MY_DATA_LED_GROUP.cs:154-159`). Reason is not
  documented. Our driver does not rewrite the user's RGB; keep this in mind when
  choosing test vectors (prefer brightness 1 or 2 for the first tests).
- **Vendor "LED off"** (`Turn_LED_on_off_Unchecked`,
  `MainWindow.xaml.cs:3190-3225`) clears the upper byte (mode=0, brightness=0)
  while preserving RGB, and sends it to each zone individually. There is no
  `LEDMode_off_Click` handler in the decompiled code. So the vendor-equivalent
  "off" frame is `mode=0, brightness=0, keep RGB`.
- **Led state is never read back.** `MyLedFunc.get_led()` (`GET 0x0100`) is dead
  code in all three assemblies, and this DSDT has **no `GWF1 == 0x0100` GET
  branch** at all — the GET chain returns the request unchanged for unknown
  codes. LED state lives only in the Windows registry profiles.
- **Vendor restores LED state from registry** at page open (`LEDModuleControl`),
  not from the EC. LED profile changes follow a Windows "LED module" (Game /
  HighPerformance / PowerSaving / Custom) independent of the EC power mode.

### 2.4 Vendor default LED profiles (useful as safe test vectors)

Format `LOGO;TRUNK;LED1;LED2;LED3` of hex LEDData32 (`MainWindow.xaml.cs:101-109`):

| Profile | Value | Decoded |
|---|---|---|
| High performance | `12FF0000` | mode 1 (Static), brightness 2, RGB FF0000 (red) |
| Gaming | `61FF0080` | mode 6 (Colorful cycle), brightness 1, RGB FF0080 |
| Custom | `1100FFFF` | mode 1 (Static), brightness 1, RGB 00FFFF (cyan) |
| Audio/Office | `1000FFFF` / `10FF0000` / `1000FF00` / `100000FF` | mode 1, brightness 0, per-zone colors |

---

## 3. Power mode (`SET 0xFB00 / a1=0x0300`)

- Vendor `SetPowerMode(mode)` (`MainWindow.xaml.cs:2610-2625`,
  `ControlCenterDaemon.cs:1643-1660`) sends only:

  ```
  a0 = 0xFB00, a1 = 0x0300, a2 = mode
  ```

  with **no read-back and no error inspection** beyond the WMI call returning.
- Mode values: `0` = High performance, `1` = Gaming, `2` = Office/Audio
  (`refresh_power_plan`, daemon `1630-1645`). Our `ExcPowerMode` matches.
- The daemon only calls `SetPowerMode` when the firmware reports
  "new power mode" (`GET 0x0201`, `DAT0 >= 262`; our DSDT answers `0x010D=269`),
  and it **forces Office (2) when running on battery or a Type-C adapter**
  (`PowerLineStatusCheck`, `DetectAdapterStatus`), and switches back on AC.
  Consequence for tests: boot into Windows later (or let the vendor daemon run)
  and it may overwrite the mode according to AC/DC state.
- DSDT `SET 0x0300` (`dsdt.dsl:105222-105442`): `ECWT(APMD, mode)` plus NPCF
  platform tables (`ATPP`/`AMAT`/`AMIT`/`ACBT`) selected per mode and GPU mode,
  then `Notify(NPCF, 0xC0)` + `Notify(IETM, 0x88)`. No fan register is written.
- `GET 0x0300` (`dsdt.dsl:105094`) returns `DAT2 = ECRD(APMD)` — our driver's
  read-back verification after a write is therefore firmware-backed (the vendor
  does not do this). `APMD` is an 8-bit EC field at offset `0x95`.
- `APMD` is a stored EC value read at `GET`; DSDT does not reset it. After a
  Linux test it persists until something else writes it (Windows app, or
  possibly a full EC reset / power-cycle — not verified).

---

## 4. Other vendor commands seen in the DSDT (not exposed by us)

| a0/a1 | Purpose | Our driver |
|---|---|---|
| `GET 0x0200` | CPU/GPU temp, fan RPM, `a6` keyboard backlight level | exposed as hwmon telemetry (a6 not exposed) |
| `GET 0x0201` | firmware/SKU id; `DAT0=0x010D`, `DAT2=0x30/0x31` | not exposed |
| `SET 0x0200` | Win-key enable/disable | not exposed |
| `SET 0x0202/0203/0204` | touchpad / display / HSR | not exposed |
| `SET 0x0400` | clear WMI hotkey event | not exposed |
| `SET 0x0205` | fan duty | **empty branch** in this DSDT — not implemented |
| `SET/GET 0x0206` | fan control enable/status | branch absent in this DSDT — not implemented |

Optional read-only idea for later: `GET 0x0200` response `a6` is the keyboard
backlight level (`LKCL` mapped 0→1, 1→2, 2→0; the vendor's `MonitorAlpha`
clips `3 → 2`). This is a read-only field we already receive and currently
discard. Not part of this change.

---

## 5. Our implementation vs vendor — change list from this audit

| Item | Before | After | Reason |
|---|---|---|---|
| Brightness range | 0..15 accepted in GUI + driver | **0..2 only** (GUI spin, `Lighting::isValid`, driver whitelist) | DSDT Switch only maps 0/1/2; 3+ leaves LKBL stale |
| LED protocol bytes | match | unchanged (verified against DSDT) | byte-level match confirmed |
| Power protocol | match + read-back verify | unchanged | vendor has no read-back; ours is extra safety |
| LED read-back claims | none | none | GET 0x0100 branch absent; vendor dead code |
| Handshake-loop risk | mentioned generally | documented specifically + runbook hang protocol | DSDT `While` loops on `LKBE` |

No write command was sent and the module was not loaded for this audit.

---

## 6. Risk register for the first live tests

| Risk | Evidence | Severity | Mitigation in runbook |
|---|---|---|---|
| RGB `While (ECRD(LKBE) != One)` never exits | DSDT 105127 / 105134 | High (ACPI call blocks, lock held, kill switch cannot interrupt) | AC + idle + fresh boot; one zone/command; watchdog on second terminal; hang protocol (wait, dmesg, hard power cycle) |
| Brightness nibble 3–15 leaves LKBL stale | DSDT 105108–105124 | Medium | GUI + driver now reject >2 |
| Wrong power profile persists / performance drop | EC `APMD`, NPCF tables | Medium | Test Office mode first (lower limits), record baseline; rollback with another single-shot; Windows can restore |
| Windows daemon overwrites APMD on battery/AC | daemon `PowerLineStatusCheck` | Low (expected) | Test on AC; know that booting Windows may change mode |
| Zone → physical LED mapping unverified | hypothesis only | Low (visual only) | Use zone 6 (all keyboard) first, single zone after |
| Fan noise/temps change after power mode | expected via NPCF/EC, not a fan register write | Low | Observe temps/fans via read-only hwmon; stop if temps rise > 85 °C |

---

## 7. Test vectors derived from the vendor defaults

| Test | zone | mode | brightness | R G B | wire line |
|---|---|---|---|---|---|
| RGB-1 (keyboard, green static) | 6 (all KB) | 1 Static | 1 | 0 255 0 | `6 1 1 0 255 0` |
| RGB-2 (LED1 zone, vendor HighPerf red) | 5 | 1 Static | 2 | 255 0 0 | `5 1 2 255 0 0` |
| RGB-off (vendor off frame, same zone) | 6 | 0 Off | 0 | 0 255 0 | `6 0 0 0 255 0` |
| Power-1 (Office) | — | `SET 0x0300` a2=2 | — | — | write `2` to `power_mode` |
| Power-rollback | — | `SET 0x0300` a2=original | — | — | write original value |

See `docs/write-test-runbook.md` for the exact step-by-step procedure.
