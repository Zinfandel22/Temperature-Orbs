# System Architecture

## Overview

The system has three physical parts: up to four battery-powered temperature
nodes, a powered Hub, and a remote Orb controller with five displays. Blynk
Cloud stores the latest datastream values for each device and provides the
dashboards. The nodes do not need Wi-Fi network access or Blynk accounts.
The Hub and Orbs each need internet access, but they do not need to be on the
same network or within radio range of each other.

```mermaid
flowchart LR
    N["Nodes 1-4<br/>XIAO ESP32-S3 + SHT40<br/>battery powered"]
    H["Hub<br/>XIAO ESP32-S3<br/>optional SHT40"]
    BH["Blynk Cloud<br/>Hub device datastreams"]
    BO["Blynk Cloud<br/>Orb device datastreams"]
    D["Blynk dashboards"]
    O["Remote Orb controller<br/>ESP32 + five displays"]
    N -->|"ESP-NOW sensor reports"| H
    H -->|"Wi-Fi + Blynk connection<br/>sensor values and events"| BH
    D -->|"Hub controls"| BH
    BH -->|"Control commands"| H
    BH -->|"HTTPS getAll + isHardwareConnected with Hub token"| O
    D -->|"Orb V101: Hub token"| BO
    BO -->|"Blynk sync: V101"| O
    O -->|"Blynk write: mirrored readings"| BO
    BH --> D
    BO --> D
```

The Hub and Orb are separate Blynk devices with separate auth tokens. They
may use the same template, but a template shares datastream definitions,
not the values stored for each device. The Orb therefore queries the **Hub
device** using the Hub token and mirrors the received values to its own
datastreams.
No Blynk device-to-device forwarding automation is required.

## Components and communication

### Nodes to Hub

- Each Seeed Studio XIAO ESP32-S3 node reads an SHT40 sensor and battery
  voltage, sends its node ID and readings over ESP-NOW, and sleeps for
  approximately 10 minutes from the start of deep sleep.
- A node pairs with the Hub during an open pairing window and stores its
  Hub MAC address and Wi-Fi channel. ESP-NOW uses the radio but the nodes
  do not join the Hub's Wi-Fi network. Both ends must use the same channel.
  If the Hub's router channel changes, nodes may need to be re-paired.
- The Hub stores the latest pending packet per node in RAM; a newer packet
  replaces an older one while publication is pending. A radio acknowledgement
  is not confirmation that Blynk received the reading.
- ESP-NOW reports and pairing are currently **unencrypted and
  unauthenticated**. A pairing window does not protect against impersonation.

### Hub to Blynk

The powered Hub joins Wi-Fi using Blynk.Edgent provisioning, receives node
reports, optionally samples its own SHT40, and publishes to its own Blynk
device. Node reports are published when available and connected; the local
sensor is sampled approximately every 30 minutes. The Hub checks and
publishes contact status approximately once per minute while connected.

The Hub uses `Blynk.virtualWrite` on its Blynk connection. In the current
Temperature Nodes firmware, `beginGroup` / `endGroup` give grouped values a
shared timestamp; they **do not** combine the writes into a single HTTPS
batch request. Demo mode publishes simulated values every 30 seconds; they
are not real sensor readings or node status.

The Hub marks a node `STALE` after 30 minutes without a report and sends the
`node_offline` event once until that node reports again. Restored readings
are also marked `STALE` until a new report arrives. The Hub also emits
`low_battery` for reported voltages above 2.50 V and below 3.40 V.
Dashboard controls V40, V41, and V100 respectively request node pairing
reset, open a pairing window, and enable or disable demo mode.

### Blynk to Orbs

The Orb controller is an `esp32doit-devkit-v1` driving five GC9A01 displays
over shared SPI with separate chip-select pins. It uses its own provisioned
Blynk connection and a separate, certificate-verified HTTPS connection to
fetch the Hub's saved datastreams.

1. The user enters the Hub device's auth token in **V101 on the Orb
   device's dashboard**. The Orb syncs V101 on each Blynk connection and
   also accepts changes while connected. It retains this token only in
   memory; it is not compiled into the firmware or saved by the Orb
   application across restarts.
2. With a valid token, Wi-Fi, and synchronized internet time, the Orb sends
   HTTPS `getAll` and `isHardwareConnected` requests for the Hub's saved
   values and connection status. It waits 10 seconds after each polling
   cycle before the next poll. Polling is performed in a separate task, and
   results are passed to the display loop.
3. The Orb updates its displays and writes changed Hub values to the same
   pins on its own device, at most four writes per second. Only values that
   differ from the last write are sent; pending changes wait for a connection.
   Missing or invalid values are not written; a failed poll preserves previous
   values.
4. The Hub status starts Unknown. A `true` connection-status response sets
   Online and `false` sets Offline. Failed checks preserve the previous
   status for two attempts, set Stale on the third, and Unknown on the
   twelfth. Valid responses reset the failure count. Checks paused by
   missing Wi-Fi or unsynchronized time do not change the count or status.

The Orb uses `blynk.cloud` by default; a regional hostname may be required
if Blynk responds with HTTP 308. The HTTPS API request rate depends on the
poll interval and should be checked against the Blynk plan.

## Datastreams and displays

These are datastreams on the **Hub device**. Temperatures are in Fahrenheit
and humidity is relative humidity. The Orb displays temperatures without
converting them again.

| Source | Orb display | Temperature | Humidity | Node contact | Battery percentage | Battery voltage |
| --- | --- | --- | --- | --- | --- | --- |
| Hub sensor | Orb 1 | V8 | V9 | V14 (not displayed) | - | - |
| Node 1 | Orb 2 | V0 | V4 | V10 | V30 | V20 |
| Node 2 | Orb 3 | V1 | V5 | V11 | V31 | V21 |
| Node 3 | Orb 4 | V2 | V6 | V12 | V32 | V22 |
| Node 4 | Orb 5 | V3 | V7 | V13 | V33 | V23 |

The Orb requests Hub values in one API call and mirrors V0-V14, V20-V23,
and V30-V33 to its own device. It does not display V14 or battery voltages
V20-V23. Node battery percentage is displayed in red below 10%. Configure
matching datastream types and ranges on the Orb, including `-999` where
the Hub can report an unavailable numeric value.

| Orb-device pin | Type | Direction | Purpose |
| --- | --- | --- | --- |
| V0-V14, V20-V23, V30-V33 | Same as Hub | Orb to dashboard | Mirrored Hub values |
| V15 | String | Orb to dashboard | Orb firmware version, sent once after boot |
| V101 | String | Dashboard to Orb | Hub device auth token |

V15 and V101 belong to the **Orb device**, not the Hub device. Configure them
in the Orb device's template and dashboard. Refer to the Hub project's
README for node wiring, pairing, Hub controls, and Hub datastream setup.

## Status, freshness, and failures

- **Orb 1 connection:** Its status label indicates the Orb's own
  Wi-Fi/Blynk connection. A separate `Hub: Online/Stale/Offline/Unknown`
  label uses the Hub-token `isHardwareConnected` response: `true` means
  Online and `false` means Offline. The first two failed checks preserve the
  previous status; the third sets Stale, and the twelfth sets Unknown.
  A valid response resets the failure count. It starts Unknown and resets
  when the Hub token changes or becomes invalid. Checks paused by missing
  Wi-Fi or unsynchronized time do not change the status or count.
  A connected Hub may still have stopped publishing fresh data; Blynk may
  take time to detect disconnection.
- **Node status:** When the Hub is Stale or Offline, known Node statuses
  show Stale and their known ages continue to increase; Unknown statuses stay Unknown.
  Otherwise, Node screens follow their received contact values.
- **Hub display receipt time:** `Updated` is the Orb's local receipt time
  of a successful Hub request in Los Angeles time, including daylight
  saving time. It is not the time the Hub or node took a measurement. The
  HTTPS response does not provide source timestamps for these values.
- **Failed or incomplete requests:** Failed polling leaves previous values
  visible and marks the Hub data stale. If the Hub status is Stale or
  Offline, previously known Node statuses show Stale and Unknown statuses
  remain Unknown; otherwise Node statuses show Unknown on a failed data request.
  A response missing expected values is marked incomplete; old values may
  remain visible. Successful polling alone does not establish freshness.
- **Node contacts:** The Hub sends `--:--` before a valid contact time,
  `ONLINE` plus the contact time for a recent report, or `STALE` plus the
  time for an old or restored report. The time can be `--:--` if the Hub
  had not synchronized its clock; `ONLINE --:--` shows `Unknown` on the Orb.
  The Orb also accepts `STALE` alone and legacy `OFFLINE` values. It displays
  `Age HH:MM`, recalculated on each poll and capped at `99:59`, including
  when the Hub or Node is stale. A stale value with no time retains a
  previously known time; without one, age shows `--:--`. Offline or
  unrecognized contact values clear the stored age. It recognizes unprefixed
  and prefixed 12-hour times and legacy elapsed times. Clock times have minute
  precision and no date, so the age can be up to a minute early and an old
  saved time can appear recent after an Orb restart. Missing or unrecognized
  status shows `Unknown`.
- **Clock:** The Hub and Orb synchronize time over the internet. A Hub
  reading received before clock synchronization can have `--:--` until a
  later report; the Orb waits for time synchronization before HTTPS polling.

## Credentials and storage

Blynk stores device datastream values separately for the Hub and Orb.
Edgent stores each device's own provisioning information on that device.
Node pairing information persists on the node, while pending Hub packets are
held in RAM. The Hub token placed in Orb V101 is stored in Blynk and used by
the Orb in memory; access to that Orb datastream exposes the token. Restrict
dashboard and account access, never share tokens or unredacted diagnostic
logs, and rotate a token if it is exposed.

## Orb firmware updates

The default PlatformIO environment selects `partitions.csv`, which provides
two 1.875 MiB OTA application slots (`app0` and `app1`), OTA selection data,
NVS, and a 64 KiB core-dump partition. Edgent OTA installs an application in
the inactive slot; each firmware image must fit within 1.875 MiB. A normal
OTA update leaves the partition table and NVS provisioning data in place.

The separate `partitions-debug.csv` table has only one application slot and
does not support OTA. The generated `firmware_merged.bin` includes the
bootloader, partition table, boot data, and application for USB installation
at address `0x0`; flashing it overwrites NVS, so the Orb must be provisioned
again. Use this merged image for initial installation or a partition-layout
change, not for a routine OTA update. The merged image does not include a
filesystem or core-dump image.

These descriptions reflect the current firmware; end-to-end operation,
especially after a change in network, token, or device configuration,
should be verified on the actual hardware.
