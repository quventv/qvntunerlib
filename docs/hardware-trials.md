# Hardware trials

The test suites run on synthetic streams and scripted bridges, so they pass on a machine with no tuner. This page records what was tried on a real one, and the steps to repeat it. A row is a fact about one device on one day; it claims nothing about other hardware.

## Devices tried

| Device | System | Driver path | Version | Date |
|---|---|---|---|---|
| Hauppauge WinTV-soloHD (USB `2040:8268`) | Windows 11 x64 | TSDuck on DirectShow BDA | 0.5.4 with the fixes of 0.5.5 | 2026-12-10 |

The stick shows two tuner filters, one for DVB-C and one for DVB-T and DVB-T2. The trials used the terrestrial one, first on the small antenna supplied with the stick and then on a wall socket of a roof antenna; each row says which.

## Results

| Trial | Result |
|---|---|
| Inventory | Both filters listed with their systems and USB identifiers, in about 60 ms |
| Band scan, 36 groups of the European plan, supplied antenna | 298 services on 13 carriers, one of them DVB-T2, in 8 min 23 s; 10 min 53 s while a silent carrier still closed the device |
| Band scan, same plan, roof antenna | 314 services, one carrier discovered from a network table, in 8 min 27 s |
| One viewer, 20 s | 73,010 whole packets, no continuity error |
| One viewer, 30 s, with three inventory calls meanwhile | 116,609 whole packets, no continuity error, lock kept |
| Two viewers of one multiplex | Both streams whole, no continuity error |
| Third viewer on another multiplex | Refused with 503 and `X-HDHomeRun-Error: 805` |
| Scan asked while a viewer watches | Refused with 409 |
| Change of multiplex right after a viewer leaves | Stream whole, no continuity error |
| Recording lease | Taken, streamed and released; a viewer on another multiplex refused meanwhile |
| DVB-T2 channel, 15 s | Opened and locked |
| Guide after the scan | 3,221 programmes on 298 channels, 2,794 with a description |
| Another program holding the tuner, on 0.5.4 | Every carrier refused as `tuner.busy` for the whole band; stopping at the first refusal is proved by the suite, not yet on the device |

The driver gives no calibrated strength or signal-to-noise ratio for this stick, so a reading carries the lock alone.

## Repeating a trial

Close every program that uses the tuner, the vendor's application and its tray service included. Then start the host on a scratch data folder, so the stored line-up of an installation is left alone:

```
qvntuner --device "<device name>" --data <scratch folder> --port 5104 --api-port 5105 --no-discovery --verbose
```

`GET /api/v1/devices` on the API port lists the device names, and `GET /api/v1/scan` follows the scan. A stream is `GET /auto/v<number>` on the HDHomeRun port; TSDuck's `tsp -I file <capture> -P continuity -O drop` counts the continuity errors of a capture. Unplugging the device during a scan, a stream and a recording stays a manual step, and so does suspending the machine.

No capture of a broadcast belongs in the repository. Keep captures in a folder outside it and remove them when the trial ends.
