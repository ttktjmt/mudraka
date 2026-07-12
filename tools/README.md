# tools/ — host-side capture tooling

Python utilities for recording Mudra Link sessions into mudraka test fixtures.
**Not** part of the mudraka C++ core or its build; these run on a host with the
physical band. Fixture format: [`../docs/CAPTURE_FIXTURE_FORMAT.md`](../docs/CAPTURE_FIXTURE_FORMAT.md).

## Setup (once)
```sh
cd /Users/tatsuki/projects/mudraka
python3 -m venv .venv
. .venv/bin/activate              # Windows: .venv\Scripts\activate
pip install -r tools/requirements.txt
```

---

## `capture_session.py` — record a session

Records **all characteristics, both directions** (device→host notifications *and*
host→device command writes), so the capture emulates production. Run it on the
**actual target OS** — the negotiated MTU and IMU routing are platform-specific.

### Step by step

1. **Put the band on** and power it up (charged, not on the charger).
2. **Activate the venv** (`. .venv/bin/activate`).
3. **Run a capture**, choosing the sample width, the condition you'll perform, and a
   duration. Example — 24-bit, 60 s, strong contraction on the right hand:
   ```sh
   python tools/capture_session.py \
       --bits 24 \
       --condition strong_contraction \
       --hand right \
       --duration 60 \
       --out fixtures/sessions/24bit_strong_contraction
   ```
4. **Perform the condition** while it records (e.g. clench hard for the full 60 s).
   The band must already be streaming — the tool enables SNC for you.
5. **Wait for it to finish** (or press **Ctrl-C** to stop early — the files are still
   written cleanly).
6. **Verify immediately**:
   ```sh
   python tools/inspect_capture.py fixtures/sessions/24bit_strong_contraction
   ```

### What you'll see on the console
```
Scanning for 'mudra' (timeout 10.0s)...
Found Mudra L ... (XXXXXXXX-XXXX-...)        # CoreBluetooth UUID on macOS
Connecting to ...
Connected. MTU=247 fw=1.2.3
Subscribed to 7/7 characteristics.
sample_type=24bit  enabled=['snc']
Recording for 60s (Ctrl-C to stop early)...
Done. 1043 frames (1001 SNC) over 60.0s -> fixtures/sessions/24bit_strong_contraction/
```

### Output (in `--out`)
| File | Contents |
|------|----------|
| `capture.bin` | exact wire bytes — all characteristics, both directions, in order |
| `index.json`  | per-event `{i, offset, len, uuid, dir, t_mono_ns, t_wall}` |
| `meta.json`   | conditions + negotiated MTU, fw, serial, per-uuid counts |

### Options
| Flag | Default | Meaning |
|------|---------|---------|
| `--out DIR` | *(required)* | output fixture directory |
| `--bits {16,24}` | `24` | SNC sample width (sends `22 00` / `22 01`) |
| `--duration SEC` | until Ctrl-C | record length |
| `--condition NAME` | – | `rest` \| `strong_contraction` \| `nerve_ulnar` \| `nerve_median` \| `nerve_radial` \| `mixed` (metadata) |
| `--hand {left,right}` | – | which wrist (metadata) |
| `--enable STREAM` | `snc` | repeatable: `snc`, `imu_acc`, `imu_gyro`, `imu_quaternion`, `gestures`, `pressure`, `navigation` |
| `--address ADDR` | – | connect directly, skip scan (see macOS note) |
| `--name-filter STR` | `mudra` | device-name substring used when scanning |
| `--scan-timeout SEC` | `10` | scan timeout |
| `--post-connect-delay SEC` | `2` | settle time after connect before enabling streams |
| `--note TEXT` | – | free-text note saved to `meta.json` |

### The coverage matrix to capture
Capture each cell (closes the decode false-positive risk — see
`../docs/CAPTURE_FIXTURE_FORMAT.md`):

`{16bit, 24bit} × {rest, strong_contraction, nerve_ulnar, nerve_median, nerve_radial}`

Ready-to-run (24-bit row; repeat with `--bits 16`):
```sh
for c in rest strong_contraction nerve_ulnar nerve_median nerve_radial; do
  python tools/capture_session.py --bits 24 --condition "$c" --hand right \
      --duration 30 --out "fixtures/sessions/24bit_$c"
  echo "captured $c — reposition / rest, then press Enter"; read
done
```

### Capturing IMU (6-DoF) — for the IMU decoder (issue #2)

Same tool, different `--enable`. The IMU decoder's layout is currently confirmed only
against the spec's byte examples, **not against real device output** — these captures
are the oracle that closes that gap (mirrors how SNC was confirmed).

1. Same setup (band on, venv active).
2. Enable **both** accel and gyro, on the **actual target OS** (routing differs — see
   the platform note below):
   ```sh
   python tools/capture_session.py --enable imu_acc --enable imu_gyro \
       --condition rest --hand right --duration 30 \
       --out fixtures/sessions/imu_rest
   ```
3. **Perform the condition** while recording (see the matrix below).
4. **Verify**: `python tools/inspect_capture.py fixtures/sessions/imu_rest` — expect
   frames on `0xfff5` (or on COMMAND `0xfff1` tag `0x70` on macOS; see below).

#### The IMU coverage matrix to capture
Isolate sign and each axis so a wrong axis order / endianness / sample width cannot
coincidentally match (same rationale as the SNC nerve-separation matrix):

| condition | what to do | isolates |
|-----------|-----------|----------|
| `rest` | band flat and still on a table | gravity sign (accel Z ≈ +1 g, gyro ≈ 0) |
| `rotate_x` / `rotate_y` / `rotate_z` | slow full rotation about each axis in turn | each gyro channel |
| `translate` | firm linear shakes along each axis in turn | each accel channel |
| `mixed` | free hand motion | cross-axis, realistic |

```sh
for c in rest rotate_x rotate_y rotate_z translate mixed; do
  python tools/capture_session.py --enable imu_acc --enable imu_gyro \
      --condition "$c" --hand right --duration 20 --out "fixtures/sessions/imu_$c"
  echo "captured $c — reposition, then press Enter"; read
done
```

> **Platform routing (critical for IMU).** On Android-class hosts (MTU 247) IMU arrives
> on `0xfff5` as **int16×6**. On macOS it routes via COMMAND `0xfff1` **tag `0x70`** as
> **int32×6** (`../docs/MUDRA_LINK_SIGNAL_SPEC.md` §5.3). These are different wire
> layouts for the same signal, so **capture on every OS mudra-lsl will run on** — one
> `imu_*` set per target platform (note the OS via `--note`, and `meta.platform` records it).

### Capturing discrete events (gesture / pressure / navigation / button) — for issue #3

Also the same tool. These are sparse COMMAND-channel events, elicited by *doing* them:
```sh
python tools/capture_session.py --enable gestures --enable pressure --enable navigation \
    --condition gestures_all --hand right --duration 60 --out fixtures/sessions/events_gestures
```
Then, during the 60 s, perform each event type deliberately and **write down the order
you performed them** (in `--note` or a scratch file) — that hand-labeled sequence is the
ground truth the event decoder (#3) is checked against, since these events carry no
regular timing. Cover: every gesture ID at least once, a pressure sweep 0→100→0, all
navigation directions + a few deltas, and button press/release.

### Troubleshooting
- **"No Mudra Link found"** — power-cycle the band, bring it close, raise
  `--scan-timeout`. On macOS, grant Bluetooth permission to your terminal app
  (System Settings → Privacy & Security → Bluetooth).
- **macOS addresses** — CoreBluetooth hides the MAC and exposes a per-host UUID;
  prefer **name scanning** (the default). If you pass `--address`, use the UUID that
  the scan prints, not a MAC.
- **"WARNING: no SNC frames captured"** — the band wasn't streaming. Confirm it's
  worn and active; try a longer `--post-connect-delay`; re-run.
- **MTU < 247 (macOS)** — expected; capture anyway. The per-sample SNC layout is
  MTU-invariant; only samples-per-notification changes.
- **Tool crashes mid-run** — `capture.bin` is written incrementally so partial data
  survives, but `index.json`/`meta.json` are written on clean exit only. Paste the
  error and it'll be fixed.

---

## `inspect_capture.py` — sanity-check a capture
Stdlib only. Prints per-characteristic event counts and SNC byte-rate indicators
(notif/s, bytes/s, payload-size histogram) — the input to the raw-rate viability
question (`../docs/CLOCK_MODEL.md`).
```sh
python tools/inspect_capture.py fixtures/sessions/24bit_strong_contraction
```
