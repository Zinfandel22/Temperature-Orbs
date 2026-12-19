# Temperature Orbs

This project is the remote display for the companion Temperature Nodes
system. Battery-powered nodes report to a Wi-Fi-connected Hub over ESP-NOW;
the Hub publishes to Blynk; the Orbs fetch the Hub's saved Blynk values over
the internet. See [System Architecture](SYSTEM_ARCHITECTURE.md) for the
complete system, data flows, datastreams, and status limitations.

An ESP32 starter project for five 240x240 GC9A01 displays, LVGL 8 and
Blynk. Orb 1 displays the hub sensor; Orbs 2-5 display Nodes 1-4.
Normal screens appear during startup. The main loop
services buttons and networking between LVGL updates, which are scheduled at
least 5 ms apart. It also yields one RTOS tick approximately every 10 ms so
lower-priority system tasks can run.
Temperatures arrive in Fahrenheit and are displayed without conversion. The segmented
scale fills clockwise and clamps at either end; the numeric
reading still shows the actual temperature outside that range. Readings start
as placeholders. The middle button cycles all five scales through 30-110,
50-90, 40-80, and 30-70 F; the selected endpoints and midpoint appear on each screen.
The scale resets to 30-110 F after a restart. Orb 1's status line shows this device's Wi-Fi/Blynk
connection state; `Online` means the Orbs are connected to Blynk. The most
recent readings remain visible when disconnected and may be stale.
Orb 1 also shows the Hub's Blynk connection status. It starts Unknown and
remains Unknown while no valid Hub token is available. Blynk's `true`
response shows Online and `false` shows
Offline immediately. Failed Hub-status checks retain the current status for
the first two failures, show Stale after three, and show Unknown after
twelve. Either valid response resets the failure count. Checks blocked by
missing Wi-Fi or unsynchronized time leave the status and count unchanged
until checks can resume. Changing or invalidating the Hub token resets the
count and status. An Online Hub may still have stopped publishing fresh readings.
Each received Node dataset is logged to the serial monitor with the Node
number, connection state, temperature, and virtual pin. The Orbs read the Hub device's saved datastream values over
HTTPS, starting when Wi-Fi and internet time are available and repeating
10 seconds after each polling cycle. Each cycle requests the Hub's saved data
and Blynk connection status, so check the request rate against your Blynk
plan. A short right-button click (GPIO 14) wakes the Hub polling task to
request both. A poll already in progress finishes first; a valid Hub token,
Wi-Fi, and synchronized time are required.
The normal 10-second poll cycle resumes afterward. The Orb also mirrors received Hub values to
the same-numbered datastreams on its own Blynk device: V0-V14, V20-V23, and
V30-V33. Values are written only when they change, at most four per second;
pending changes wait for a Blynk connection. Missing or invalid values are not
written, and a failed poll leaves the last mirrored values. Writes are not
acknowledged individually by Blynk, and the change cache resets on restart.

On boot, the Orb prints `BLYNK_FIRMWARE_VERSION` from `BlynkSettings.h` to
the serial monitor and sends it once to the Orb device's V15 String datastream on its first Blynk
connection. If the connection drops during the write, it retries on reconnect.
Blynk does not acknowledge individual writes.

Orb 1 shows the local receipt time of the latest successful Hub data request
in Los Angeles time (PST/PDT). It is not necessarily the time the source
originally reported. Failed requests leave the last readings visible and show
`Hub data stale`; missing or invalid values show `Hub data incomplete`.
The time remains `--:--` until data is received and internet time is
synchronized. V14 is not displayed on Orb 1.

| Screen | Source | Temperature (F, double) | Humidity (%, double) | Node contact (string) | Battery (%) |
| --- | --- | --- | --- | --- | --- |
| Orb 1 | Hub | V8 | V9 | - | - |
| Orb 2 | Node 1 | V0 | V4 | V10 | V30 |
| Orb 3 | Node 2 | V1 | V5 | V11 | V31 |
| Orb 4 | Node 3 | V2 | V6 | V12 | V32 |
| Orb 5 | Node 4 | V3 | V7 | V13 | V33 |

Each screen shows a rolling 24-hour temperature Avg and Min/Max in Fahrenheit.
History starts with the first eligible sample after reboot and is cleared on
reboot. Each Orb samples independently at most once every 10 minutes; missed
samples are not filled in, and samples older than 24 hours expire. A sample
requires a successful data poll in the last 60 seconds, a confirmed online Hub,
and a valid finite temperature other than the `-999` unavailable sentinel.
Node samples also require a present, online contact less than 30 minutes old.
Missing or stale readings are skipped. The Hub API does not provide measurement
timestamps, so even a recently polled value from an online Hub is not proof of
a recent sensor measurement; the contact-time limitations below also apply.

The five fixed histories use 5,760 bytes for 720 floats and their 32-bit
uptime timestamps, plus about 80 bytes of ring bookkeeping on ESP32. Fixed
display text buffers add 480 bytes. Statistics are drawn by the existing
screen callback rather than ten additional LVGL label objects. The small font
adds flash usage. No history is persisted, and statistics add no network
requests or per-sample heap allocations.

Hub polling and mirroring reserve 25 bytes for each formatted numeric value
and 64 for each contact string. Compared with 64 bytes for every value, this
saves 1,404 static bytes in the two mirror copies and 700 bytes per poll result
on ESP32 after alignment (including the queue item); the task's reserved stack
size is unchanged.
The startup animation and embedded 32,844-byte image are no longer used.
The image occupied flash, and its temporary LVGL objects were already deleted,
so removing it does not guarantee a corresponding steady-state heap gain.

V10-V13 provide node status and contact time. Node screens show `Age HH:MM`,
the elapsed time since the last report, recalculated on each Hub poll and
capped at `99:59`. Age continues increasing when the Hub or Node is stale.
If a stale value has no contact time, the last known time is retained;
without a known time, age shows `--:--`. Offline or unrecognized Node
contact values clear the stored age. The Hub supplies contact times only to
the minute, so the age can be up to one minute early. The Orb accepts
unprefixed or `ONLINE` 12-hour clock times, as well as legacy elapsed `HH:MM`
values. `STALE`
with a contact time or `--:--` (or `STALE` alone) shows `Stale`; `OFFLINE`
indicates an offline node. Missing, `--:--`, `ONLINE --:--`, and unrecognized
values show `Unknown`. Unrecognized contact values are logged to the serial monitor.
Because clock times do not contain a date, an old saved online value can be
mistaken for a recent contact after an Orb restart; the age is otherwise
tracked across polls without wrapping at midnight.
When the Hub is Stale or Offline, known Node statuses show `Stale` while
their known ages continue to increase; Unknown Node statuses remain Unknown. Once the Hub is
Online or Unknown, Node statuses follow the received contact values. If a
Hub data request fails while the Hub is Stale or Offline, the override applies
to the previously known Node statuses; otherwise Node statuses show Unknown.
A successful request can still return old values if the Hub stops updating
Blynk; the HTTPS response contains no source timestamps.
`Online` is green, `Offline` and `Stale` orange, and `Unknown` red;
other connection messages are white. Node screens show battery percentage in
red below 10%, and white at 10% or above. Battery voltage is mirrored to
V20-V23 but is not displayed.

## Hardware

The five displays share SPI data, clock, DC and reset, but have separate
chip-select lines. All displays must use the same controller and orientation.

| Display connection | ESP32 GPIO |
| --- | --- |
| SDA / MOSI | 17 |
| SCLK | 23 |
| DC | 19 |
| RST | 18 |
| Display 1 CS | 13 |
| Display 2 CS | 33 |
| Display 3 CS | 32 |
| Display 4 CS | 25 |
| Display 5 CS | 21 |

Connect grounds together and supply each display according to its module's
specifications; do not assume every GC9A01 module accepts 5 V. Connect
backlights as required by the module. The GPIO signals are 3.3 V.

The Blynk.Edgent reset button uses the left button on GPIO 26; the middle
button is GPIO 27 and the right button is GPIO 14. All three debounced button
presses are logged to the serial monitor; the middle button changes the
temperature scale. **Do not connect ESP32 GPIO inputs directly to
5 V.** The configured internal pulldown expects buttons to connect to 3.3 V.
The existing diagram illustrates the signal connections but uses ILI9341
displays and shows 5 V buttons; it is not a GC9A01 simulation or a safe
button-voltage reference.

## Blynk setup

This uses Blynk 1.4.0 and the separate Blynk.Edgent library with Blynk's
ESP32 example interaction files. Provisioning uses Bluetooth, rather than
the Wi-Fi hotspot used by the earlier Edgent example. It does not use a
pre-created token for the Orbs device; the separate Hub token is configured
in the Orb device's V101 datastream for HTTPS polling.

1. In Blynk.Console, create an ESP32/Wi-Fi template and add the datastreams
   listed above with their indicated types. Battery percentages use integer
   datastreams.
2. Copy `firmware/config/BlynkSettings.example.h` to `firmware/config/BlynkSettings.h` and
   set `BLYNK_TEMPLATE_ID`, `BLYNK_TEMPLATE_NAME`, and `BLYNK_FIRMWARE_VERSION` there. The local file
   takes precedence. If upgrading from the earlier
   manual setup, remove `BLYNK_AUTH_TOKEN` from `BlynkSettings.h`; the app supplies
   it automatically.
   Do not put a Wi-Fi password or device token in the example file. Check your
   local Git ignore rules before adding any private information to `BlynkSettings.h`.
3. Hub polling defaults to `blynk.cloud`. If a request returns HTTP 308,
   set `HUB_BLYNK_SERVER` in the PlatformIO build flags to the Hub's regional
   hostname (shown at the bottom right of Blynk.Console), for example
   `-D HUB_BLYNK_SERVER=\"ny3.blynk.cloud\"`. The API requires HTTPS;
   verify that your Blynk plan permits the request rate.
4. Build and upload with PlatformIO:

   ```text
   pio run -e TempOrbs
   pio run -e TempOrbs -t upload
   pio device monitor -b 115200
   ```

   The build also creates `.pio/build/TempOrbs/firmware_merged.bin`, containing
   the bootloader, partition table, boot data, and application. Flash this
   merged file at address `0x0` on a 4 MB ESP32 DOIT DevKit V1. It overwrites
   the NVS provisioning area; the device must be provisioned again. The
   merged file does not include a filesystem or core-dump image.
   The default `partitions.csv` table reserves two 1.875 MiB OTA application
   slots (`app0` and `app1`), OTA selection data, NVS, and a 64 KiB core-dump
   partition. OTA updates replace the inactive application slot; each
   application image must fit in 1.875 MiB. Use the merged image for initial
   installation or when changing the partition layout; a normal OTA update
   does not replace the partition table or erase provisioning data.

5. On first startup, Orb 1 shows `Add in Blynk app`; the node statuses show
   `Unknown` until their contact values are received. Enable Bluetooth
   and any permissions requested by the Blynk app on your phone. Sign into the
   account that owns the template, choose **Add New Device → Find Devices
   Nearby**, and follow the prompts to connect it to your 2.4 GHz Wi-Fi.
   The device name and connection progress are printed to the serial monitor.
6. Add a **String** datastream on V101 to the Orb device's template and a
   dashboard input for it. In the **Orb device's** dashboard, enter the
   32-character auth token of the Hub device (not the Orb device). V101 must
   accept the full token. The Orb syncs V101 on each Blynk connection and
   also accepts changes while connected; it does not write V101. Orb 1
   shows `Set Hub token` until a valid value arrives. The token is stored
   in Blynk and transmitted to the Orb over its Blynk connection; anyone with
   access to this datastream can read it. Restrict dashboard access, never
   share the token, and rotate it if exposed. The Orb keeps the token in
   memory, not in its own application storage or firmware configuration.
7. Add a **String** datastream on V15 to display the Orb firmware version.
8. The Hub must update its own datastreams listed above. The Orbs read those
   Hub values directly and write them to the equivalent Orb datastreams; no
   cross-device forwarding automation is required. Configure matching types
   and ranges on both devices, including V14 (String) and V20-V23 (Double).
   To mirror the Hub's `-999` unavailable sentinel, the Orb's numeric
   datastream ranges must accept `-999`, including battery datastreams.
   An absent or invalid Hub datastream leaves its last reading in place.

Provisioning stores Wi-Fi credentials and the device token in ESP32 NVS, so
they persist across restarts. To provision again, hold the **left button**
(GPIO 26, active high) for more than 10 but less than 20 seconds, then release
it. This erases the stored Blynk configuration; it does not delete
the device from Blynk. If provisioning times out after 10 minutes, restart the
device to try again. Edgent attempts to migrate valid credentials from the
previous Edgent version; if it does not reconnect, reset and provision again.
The stock example's GPIO 2 status LED is disabled because this project
reserves that pin as `BUSY_PIN`; connection status is shown on the displays.

The cloud connection uses TLS. Edgent OTA firmware updates are supported by
the two application slots in the default `partitions.csv` table. The separate
`partitions-debug.csv` table has only one application slot and is not OTA
capable; it is not selected by the default PlatformIO environment. If the
template ID is missing or still a placeholder, Orb 1 shows
`Set template ID` and provisioning does not start. Edgent may print
credentials during migration, so do not share unredacted serial logs.
Hub polling uses a separate certificate-verified TLS 1.2 connection with a
shared send/receive buffer to reduce memory usage alongside Blynk's connection.
The polling task loads its trust anchors once and retains them for later polls;
the serial monitor logs a successful load or a failure that will be retried.
Every Hub request logs internal free heap and the largest contiguous block just
before HTTPS, and again after the TCP receive buffer is allocated, immediately
before TLS setup. At boot it logs the sizes of the history, mirror and poll
result; display initialization and Blynk state changes also log heap sizes.
If the Hub HTTPS connection fails, serial output includes the attempt duration,
transport bytes received, and internal heap sizes before the attempt and after
cleanup, along with whether TCP connected. It also logs the polling task's
stack low-water mark.
To compare on hardware, use the same device, credentials, Wi-Fi and Hub for
main, the earlier PR firmware and this version; restart each, wait for Blynk
Online, and capture the `RUNNING`, `after displays`, pre-HTTPS and pre-TLS
free/largest-block logs plus both HTTPS results across several poll cycles.
Repeat after running long enough to populate the history. Compare the minimum
and largest blocks and task stack low-water marks, not only total free heap.
TLS also needs contiguous allocations for its shared 8,192/512-byte buffers,
certificate processing, and other networking state; exact peak demand and
fragmentation must be measured on the device. These changes do not guarantee
a successful handshake on every heap layout.
The Hub TCP receive buffer is allocated before the TLS handshake to reduce
failures caused by heap fragmentation during the handshake.
Automatic Edgent core-dump upload is disabled because its additional TLS
client can exhaust memory and cause a reboot loop. A crash dump remains on
the device for inspection via the Edgent console. This also disables Edgent's
startup metadata and firmware-update event reporting; it does not disable OTA
firmware installation. The Orb still sends its firmware version on V15. The
project wraps Arduino-ESP32's DNS cache clearing with the lwIP core lock to
prevent an assertion while SNTP is active.

The pin defaults and SPI clock are in `firmware/config/config.system.h`.
LVGL settings are in `platformio.ini`. Display initialization, the LVGL UI,
and Blynk handlers are in `firmware/src/main.cpp`.

## Browser firmware installer

The GitHub Pages installer uses ESP Web Tools and Web Serial. In repository
settings, configure Pages to use **GitHub Actions**, then run the
**Publish firmware installer** workflow manually from the desired committed
branch. The workflow builds that commit and publishes the installer and merged
firmware together. Local uncommitted settings are not included.

The published binary is public wherever the Pages site is public. Review
`firmware/config/BlynkSettings.h` and other build settings before publishing;
never embed credentials or tokens. The published firmware must contain the
intended Blynk template settings.

Open the deployed HTTPS Pages URL in Chrome or Edge on a computer, connect the
ESP32 by USB, and select **Connect and install**. Installation overwrites saved
Wi-Fi and Blynk credentials; provision the device again using the Blynk app.
The installer loads ESP Web Tools from unpkg; an internet connection is
required.
