# Nissan Micra K12 CAN IDs

Decoded body CAN of a 2009 Nissan Micra K12: 1.2 L CR12DE, 5-speed manual, ABS, no A/C, no Intelligent Key.

- 500 kbit/s, 11-bit IDs, OBD-II pins 6 and 14
- Bytes numbered 0–7, bit masks in hex, multi-byte values big endian
- Every signal was checked against the real switch, pedal, gauge or fuel receipt.
  Engine values were also traced in the ECU firmware, Hitachi MEC37 23710-BG14B, and compared with live RAM.

## Engine – ECM

| ID | Byte | Bits | Signal | Decode |
|---|---|---|---|---|
| `0x181` | 0–1 | | Engine speed | `raw / 8` rpm |
| `0x181` | 2 | | Indicated torque | `(b − 50) * 2` Nm, see [Torque](#torque) |
| `0x181` | 3 | | Accelerator pedal | `(b − 16) / 2.08` %, `0x10` released, `0xE0` floored |
| `0x181` | 4 | | Requested torque | `(b − 50) * 2` Nm |
| `0x181` | 6 | | Ignition timing | `110 − b` ° BTDC, same as OBD PID 0E |
| `0x1F9` | 0 | `0x20` | Engine running | |
| `0x1F9` | 0 | `0x40` | Radiator fan request | on from 95 °C |
| `0x1F9` | 1 | | Throttle position | `b / 2.55` %, same as OBD PID 11 |
| `0x1F9` | 2–3 | | Engine speed | copy of `0x181` |
| `0x1F9` | 4 | | Air mass | g/s, whole numbers |
| `0x511` | 0–6 | | Immobilizer | see [Immobilizer](#immobilizer) |
| `0x551` | 0 | | Coolant temperature | `b − 40` °C, copy in `0x60D` byte 5 |
| `0x551` | 1 | | Injection counter | 8-bit, 0.0919 ml per count, see [Fuel](#fuel) |
| `0x551` | 2 | | Front O2 sensor | `b / 100` V |
| `0x551` | 3 | `0x20` | Check engine lamp | |
| `0x551` | 4 | | Intake air temperature | `b − 50` °C |
| `0x551` | 5 | `0x03` | Engine state | 0 stopped, 1 stalled, 2 running, 3 cranking |

## ABS

| ID | Byte | Bits | Signal | Decode |
|---|---|---|---|---|
| `0x284` | 0–1, 2–3 | | Wheel speed front right, front left | `raw * 1.12 / 256` km/h |
| `0x285` | 0–1, 2–3 | | Wheel speed rear right, rear left | `raw * 1.12 / 256` km/h |
| `0x285` | 4 | | Vehicle speed | km/h, whole numbers |
| `0x354` | 0–1 | | Vehicle speed | `raw * 0.01` km/h |
| `0x354` | 2–3 | | Distance counter | 0.108 m per count, 9240 per km, wraps at 65536 |
| `0x354` | 4 | `0x0A` | ABS warning lamp | |
| `0x354` | 6 | `0x10` | Brake pedal | copy in `0x35D` byte 4 |
| `0x354` | 6 | `0x40` | ABS intervention | set for the whole intervention |

`0x284` and `0x285`: byte 6 is a message counter, byte 7 a checksum: `(b0 + … + b6 + (ID >> 8) + (ID & 0xFF)) & 0xFF`.

## Instrument cluster

| ID | Byte | Bits | Signal | Decode |
|---|---|---|---|---|
| `0x2DE` | 6–7 | | Fuel level sender | raw, non-linear, see [Fuel](#fuel) |
| `0x355` | 0–1 | | Displayed speed | `raw * 0.01` km/h, about 4.8 % above `0x354` |
| `0x5C5` | 0 | `0x04` | Handbrake | |
| `0x5C5` | 0 | `0x20` | Fuel below sender range | while `0x2DE` reads `0xFFFF` |
| `0x5C5` | 1–3 | | Odometer | km |

## Body control – BCM

| ID | Byte | Bits | Signal | Decode |
|---|---|---|---|---|
| `0x358` | 1 | `0x40` | Heater blower | |
| `0x358` | 3 | | Lock command | `0x14` lock, `0x0A` unlock, 1 s pulse, report only |
| `0x35D` | 0 | `0x80` | Ignition on | |
| `0x35D` | 0 | `0x40` | Key in START | |
| `0x35D` | 0 | `0x06` | Rear window heater switch | |
| `0x35D` | 1 | | Bus state | `0x03` awake, `0x00` bus sleeps 3 s later |
| `0x35D` | 2 | `0x40`, `0x80` | Front wiper, washer | |
| `0x35D` | 4 | `0x40` | Vehicle moving | set above 6–16 km/h, cleared below 3 km/h |
| `0x60D` | 0 | `0x06` | Light switch | `0x04` parking, `0x06` low beam |
| `0x60D` | 0 | `0x08` `0x10` `0x20` `0x40` | Door open FL, FR, RL, RR | |
| `0x60D` | 0 | `0x80` | Tailgate open | |
| `0x60D` | 1 | `0x20`, `0x40` | Indicator left, right | both = hazards |
| `0x60D` | 2 | `0x04` | Rear fog light | |
| `0x60D` | 2 | `0x10` | Central locking | set = locked |
| `0x60D` | 6 | `0x10` | Reverse gear | |

## Power distribution – IPDM

| ID | Byte | Bits | Signal | Decode |
|---|---|---|---|---|
| `0x215` | 1 | `0x03` | Starter engaged | |
| `0x215` | 1 | `0x40` | Reverse gear | |
| `0x625` | 0 | `0x01` | Rear window heater relay | |
| `0x625` | 0 | `0x04` | Wiper out of park position | one pulse per wipe |
| `0x625` | 0 | `0x30` | Starter relay | |
| `0x625` | 1 | | Headlamps | `0x00` off, `0x40` parking, `0x60` low, `0x50` or `0x10` high |
| `0x625` | 3 | `0x80` | Oil pressure lamp | |

## Power steering – EPS

| ID | Byte | Bits | Signal | Decode |
|---|---|---|---|---|
| `0x300` | 0 | | Steering assist | 0 straight ahead, up to 62 steering at standstill |
| `0x5E4` | 0 | `0x04` | EPS warning lamp | |

## Fuel

**Consumption:** sum the differences of `0x551` byte 1, which wraps at 256, and multiply by 0.0919 ml.
Measured full to full over four fuel receipts. Lost frames push the factor up, so treat it as an upper limit.
The counter stands still during overrun fuel cut. Warm idle: 0.75–0.8 L/h.

**Overrun fuel cut:** pedal released, `0x181` byte 2 ≤ 46 and the counter not moving.
Warm engine: starts above 1400 rpm, ends at 1000 rpm.

**Fuel level:** `0x2DE` bytes 6–7, non-linear, calibrate with several pairs of raw value and litres.

| Raw | Tank |
|---|---|
| 5760–5790 | full, 46 L |
| 699 | reserve lamp, about 10 L |
| `0xFFFF` | below the sender range, or fuel sloshing |

Updated every 30 s while driving. The reserve lamp itself is not on the bus.

## Speed and gears

Use the rear wheels `0x285` for speed and gear detection, they are not driven.
They read 2.2 % below GPS, the front wheels 0.8 % above the rear.

| Gear | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|
| rpm per km/h | 132.7 | 73.3 | 51.3 | 36.7 | 29.2 |

## Torque

Both torque bytes in `0x181` use `(b − 50) * 2` Nm.

- **Byte 4, requested torque:** what the ECU asks for. Matches its RAM value with a mean error of 0.02 counts.
  On tip-in the anti-jerk filter holds it back for 0.2–0.3 s. Idle about 52, overrun 46 or below.
- **Byte 2, indicated torque:** calculated from air mass, includes engine friction.
  Steady state above byte 4 by 0 Nm up to 2500 rpm, 4 Nm at 3500, 10 Nm at 4500–5500, 14 Nm at 6000.

Live power: `Nm = (min(b2, b4) − 50) * 2`, `kW = Nm * rpm / 9549`.
Full load on the 48 kW engine: 104 Nm at 2500–3000 rpm, 102 at 4000, 90 at 5000, 72 at 6000.
These are ECU figures, not a dyno.

## Immobilizer

`0x511` comes from the ECM. Byte 0 = `5`: once at key-on, bytes 1–6 carry a 48-bit rolling code for the NATS check,
different on every start. Byte 0 = `0`: counter or all zero. Do not replay or alter this frame.

## Bus behaviour

- **Sleep:** about 60 s after locking, `0x35D` byte 1 goes to `0x00`, 3 s later the bus is silent.
- **Wake-up:** `0x682`, one byte `00`. BCM, IPDM and cluster wake with the bus. ECM, ABS and EPS only with the ignition.
- **Locking over CAN does not work.** `0x358` only reports what the BCM did. Use the wired lock button input.
- **Idle speed:** ECM reads `0x625` and `0x358`. Lights, rear heater or blower raise idle from 650 to 800 rpm.
- **ECM receives:** `0x284`, `0x300`, `0x358`, `0x35D`, `0x500`, `0x625`. **ECM sends:** `0x181`, `0x1F9`, `0x511`, `0x551`.

## Diagnostics

- **OBD-II:** requests on `0x7DF`, the engine answers on `0x7E8`. Two testers on `0x7DF` at the same time cause bus-off.
- **ISO-TP, answer = request + `0x20`:** `0x740` ABS, `0x74D` IPDM, probably `0x742` EPS and `0x745` BCM. The cluster has no CAN diagnostic address.

## K-Line, ECU read and flash

The engine ECU, Hitachi MEC37-320 with an SH7054F, is reprogrammed over K-Line only: OBD pin 7, ECU pin 85.
OBD runs on ISO 9141-2, Nissan KWP2000 on ISO 14230 fast init with header `81 10 FC`. `1A 81` returns `1BG14B`.

**Cable:** KKL 409.1 with a genuine FTDI FT232RL. On Linux it shows up as `/dev/ttyUSB0` through `ftdi_sio`.
An ELM327 can read one byte per request and can never write.

### Speed

| Method | Speed |
|---|---|
| ELM327, KWP `A4` | 168 ms per byte, 12 h for 256 KB |
| KKL, KWP without kernel | about 6 ms per byte |
| KKL, KWP block read of 22 live RAM values | 41 ms per request, 10 lines per second |
| KKL with kernel, read ROM | 384 KB in 5 min, 1534 B/s |
| KKL with kernel, read EEPROM | 3938 B/s |
| KKL with kernel, write with `dumbopts 0x28` | 825 B/s |
| KKL with kernel, write with `dumbopts 0x68` | about 5 times faster, blocks 8 and 13 with verify in 4 min |

To get there:

1. **FTDI latency timer to 1 ms.** With the default 16 ms the kernel upload broke off in 3 of 5 runs.
   `echo 1 | sudo tee /sys/bus/usb-serial/devices/ttyUSB0/latency_timer`
2. **`dumbopts 0x68`** sends each frame in one piece. `0x28` sends byte by byte and waits for every echo.
3. **Kernel speed 62500 baud**, the npkern default. Nothing else may hold the serial port.

### nisprog session

```
set
interface dumb
port /dev/ttyUSB0
dumbopts 0x68
up
set
l1protocol ISO14230
l2protocol ISO14230
initmode FAST
speed 10400
testerid 0xfc
destaddr 0x10
addrtype phys
up
nc
setdev 7054
setkeys 0xFB518698 0x0BB956D3
runkernel npk_SH7054.bin
dumpmem rom.bin 0 393216
stopkernel
```

EEPROM: `npconf eepr 0x334E0`, then `dumpmem eeprom.bin 0 512 eep`.

The two `setkeys` values unlock reprogramming, KWP services 27 and 36. They are constants in the ECU program,
at 0x15AF6 and 0x15B00 in 1BG14B, and the same in the older AY301. Every ECU with this software uses them.
They have nothing to do with the immobilizer, which lives in the EEPROM of each car.

### Rules learned on the car

- `nc` clears the device type. Send `setdev 7054` after `nc`.
- Always end with `stopkernel`. The ECU is on permanent power: ignition off and on does not restart it,
  and the engine does not start while the kernel runs.
- Never start the kernel with the engine running.
- Every kernel session leaves P0605 pending. Ignition off for 15 s, on again, then clear with KWP `14 FF 00`,
  answer `54`. OBD mode 04 and mode 01 are refused inside a KWP session.
- If a write breaks off: keep the power on and run it again. The loader blocks are locked, so the kernel always gets back in.

### SH7054 flash driver

nisprog and npkern had no flash support for the SH7054. The folder [`sh7054-kernel`](sh7054-kernel) adds it.
In use on this car since 14.11.2026, blocks 7, 8 and 13 written and read back identical every time.

| File | Content |
|---|---|
| `pl_flash_7054.c` | Flash back-end after the SH7054F hardware manual, section 21: 14 blocks, one controller `FLMCR1`, tSEV 20 µs |
| `npkern.patch` | Build target for the 7054, CPU clock check in the ECU ID answer |
| `nisprog.patch` | `setdev 7054` with the block layout |

- Writes block 7 only. Built with `-DMEHRBLOCK` it also writes blocks 8 and 13.
- Blocks 0–2 hold the Nissan loader and are always refused, so a failed flash can be repeated.
- Before writing, the kernel measures the CPU clock with ATU1 and refuses outside 612–638 ticks.
  The ECU ID then ends in ` T0625`.
- Build: apply both patches to fenugrec's nisprog and npkern, add `pl_flash_7054.c`,
  build npkern with an `sh-elf` toolchain: `cmake -DCMAKE_C_FLAGS=-DMEHRBLOCK`.

## Not on the bus

Battery voltage, outside temperature, steering angle, fuel reserve lamp.
