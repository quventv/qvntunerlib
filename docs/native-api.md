# HTTP API

Version 1, under `/api/v1` on port 5005. JSON in UTF-8, errors as `{"code":"<code>"}`. A route marked "token" needs `Authorization: Bearer <QVNTUNER_TOKEN>`, else 401 `token.invalid`. With no token configured it answers 403.

## Routes

| Method and path | Returns | Errors |
|---|---|---|
| `GET /health` | `{status, api, lineup: empty\|restored\|scanned, version, scanRefusal?, logFailures?}` | 503 `lineup.unknown` |
| `GET /devices` | `[{name, detail, systems, vendorId, productId, state: ready\|tuning\|locked\|removed\|error, connection: usb\|network\|pcie\|unknown}]`. A removed device keeps its position | 503 tuner code |
| `GET /tuners` | Token. `[{index, device, state: free\|viewing\|recording\|scanning\|refreshing\|probing, channel, viewers, leases, bytes, continuityErrors, flaggedPackets}]` for the current multiplex | 401, 403 `tuners.disabled` |
| `POST /signal/probe` with `{"carrier":"<spec>"}` | Token. 202 `{tuner}`, whose readings carry `probe: true`. Ends five minutes after the last `GET /signal`, or when a viewer, lease, scan or refresh takes the tuner | 400 `probe.invalid`, `scan.invalid_carrier`; 401; 403 `probe.disabled`; 409 `tuner.busy`; 503 |
| `DELETE /signal/probe` | Token. 204 | 401, 403 `probe.disabled` |
| `GET /events` | Token. [Event stream](#events), `?kinds=scan,lineup,device,guide,lease,tuner` | 400 `events.invalid`, 401, 403 `events.disabled`, 503 `events.busy` |
| `GET /devices/<n>/capabilities` | [Device passport](#device-passport) | 404 `device.unknown`, 501 `passport.unsupported`, 503 `device.busy` or tuner code |
| `GET /lineup` | `[{number, name, originalNetwork, transportStream, service, kind: television\|radio\|data\|unclassified, provider, scrambled, highDefinition, logo: null\|{version, contentType}}]` | |
| `GET /channels?service=<onid>.<tsid>.<sid>` | As `GET /channels/<number>`, found by DVB identity, which a rescan keeps | 400 `channel.invalid_identity`, 404 `channel.unknown` |
| `GET /channels/<number>/logo` | The image, with `ETag` | 400 `channel.invalid`, 404 `channel.unknown`, `logo.absent` |
| `PUT /channels/<number>/logo` | Token. Body: PNG, JPEG or WebP up to 256 KiB, at most 2,048 services. Returns `{version, contentType, size}` | 400, 401, 403 `logo.disabled`, 404, 409 `logo.store_full`, 411, 413 `logo.too_large`, 415 `logo.unsupported` |
| `DELETE /channels/<number>/logo` | Token. 204 | 400, 401, 403, 404 |
| `GET /channels/<number>` | Line-up entry plus `serviceType` and `components: [{pid, kind: video\|audio\|subtitle\|teletext\|data, ...}]`, `null` if not read | 400 `channel.invalid`, 404 `channel.unknown` |
| `GET /guide/now` | `[{number, name, now, next}]`, each [event](#guide) or `null` | |
| `GET /guide?channel=<n>&from=<unix>&to=<unix>` | Events of a channel in a window of up to 14 days | 400 `channel.invalid`, `guide.invalid_window`; 404 |
| `GET /guide.xml` | XMLTV. Channel ids are line-up numbers | |
| `GET /guide/clock` | `{known, skewSeconds, observed, suspect, toleranceSeconds}` against the broadcast time | |
| `GET /guide/refresh` | `{running, total, visited, skipped, events, outcome: none\|completed\|interrupted\|failed, refusal}` | |
| `POST /guide/refresh` | Token. 202. Reads every line-up carrier on idle tuners, `--guide-seconds` each (20) | 401, 403 `guide.refresh_disabled`, 409 `guide.refresh_running`, `guide.refresh_empty_lineup`, 503 `guide.refresh_worker_unavailable` |
| `DELETE /guide/refresh` | Token. 204 | 401, 403 |
| `GET /scan` | [Scan status](#scan) | |
| `POST /scan` with no body, `{}` or `{"plan":"<name>"}` | Token. 202 with the scan status. Scans the configured plan, or the named one | 400 `scan.invalid`, `scan.plan_unavailable`; 401; 403 `scan.disabled`; 404 `band_plan.unknown_plan`; 409 `scan.already_running`, `tuner.busy`, `scan.generation_exhausted`; 503 `scan.persistence_refused`, `scan.worker_unavailable` |
| `POST /scan` with `{"carriers":["<spec>",...]}` | Token. 202. One to 64 distinct [carriers](host-configuration.md#carriers). Never resumes | 400 `scan.invalid`, `scan.invalid_carrier`, then as above |
| `GET /scan/plans` | `[{name, title, countries, systems, carriers, estimatedSeconds}]` | |
| `DELETE /scan` | Token. 204 | 401, 403 `scan.disabled` |
| `GET /signal` | `[{tuner, open, locked, strength, noiseRatio, quality}]`, only `{tuner, open: false}` for a closed tuner. A measure is `{value, unit: counter\|percent\|millidecibel}` or `null` | |
| `GET /signal` with `Accept: text/event-stream` | The same once a second, up to eight streams | 503 `signal.busy` |
| `POST /recordings/leases` with `{"channel":<number>}` | Token. 201 `{lease, channel, tuner}` | 400 `recording.invalid`, 401, 403 `recording.disabled`, 404 `channel.unknown`, 409 `tuner.busy`, 503 tuner code |
| `GET /recordings/leases` | Token. The leases held | 401, 403 |
| `DELETE /recordings/leases/<id>` | Token. 204, also for an unknown id | 401, 403, 503 `tuner.failed` |
| `GET /channels/<n>/teletext` | `{sequence, pages: [{page, subcodes}]}`. `?wait=<ms>`, up to 10 s | 400, 404 `channel.unknown`, `teletext.absent`; 409, 503 tuner code; 503 `teletext.session_limit`, `teletext.opening`, `teletext.busy` |
| `GET /channels/<n>/teletext/<page>[/<subcode>]` | [Teletext page](#teletext). `?wait=<ms>` | 404 `teletext.page_unknown`, plus the above |
| `GET /channels/<n>/teletext/events` | Event stream: `open`, `page`, `missed` | as above |
| `GET /channels/<n>/teletext/subtitles/<page>` | Event stream: `open`, `cue {start, duration, lines}` in 90 kHz ticks | as above |

## Scan

`{running, asked, total, services, outcome, resumedFrom, issues, band, preview, generation, origin, plan}`

| Member | Meaning |
|---|---|
| `outcome` | `none`, `completed`, `interrupted` or `nothing_found`, of the last scan that ended |
| `resumedFrom` | Carrier groups already done when a scan resumes, else `null` |
| `issues` | `[{frequency, delivery, plp, code}]`, the carriers skipped. `tuner.no_signal` means no lock or no packets, `tuner.no_service_table` packets without a service table, and `tuner.busy` a scan that stopped for a tuner in use. A carrier can also report `tuner.plp_required`, `tuner.plp_unsupported`, `tuner.failed` or `tuner.gone` |
| `band` | `[{frequency, channels}]` in scan order. `channels` is `null` while pending |
| `preview` | The first 12 service names found |
| `generation` | Rises by one at each accepted scan, and survives restarts with `--data` |
| `origin` | `none`, `configured`, `plan` or `carriers` |

A stopped scan keeps the previous line-up and can resume within 15 minutes. While a scan runs, `lineup_status.json` reports its progress.

## Recording leases

A lease takes a tuner from viewers or a scan of another multiplex, while viewers of the same multiplex keep sharing it. Stream it at `/auto/v<number>?lease=<id>`, no token (404 `lease.unknown`, 409 `lease.channel_mismatch`). Ids are secret 128-bit values. An unused lease expires after 60 seconds.

## Events

| Event | Data |
|---|---|
| `scan` | `{finished, asked, total, services, outcome}` |
| `lineup` | `{origin, channels}` |
| `device` | `{change: added\|state\|removed, ordinal, state}` |
| `guide` | `{change: updated\|refresh_finished, events, outcome}` |
| `lease` | `{change: taken\|released\|expired, channel, tuner}` |
| `tuner` | `{index, state, channel}` |
| `lagged` | `{missed}`. Read the state again |
| `ended` | `{reason: session_closed}` |

The `open` event starts the stream and a comment arrives every 15 seconds. Up to eight streams, without replay. Progress events collapse to the latest one. Events come from polling the session every 250 ms (devices every 2 s), so read the state when you need it.

## Guide

An event is `{event, start, stop, title, description, extendedDescription, genres, ratings: [{country, age}], seriesCrid, episodeCrid, runningStatus}` with Unix times and main genres only. Ages run from 4 to 18. Episode numbers, pictures and accessibility flags are not published. In XMLTV the CRIDs are `episode-num` with systems `crid` and `crid-series`, and ratings are named `DVB-<country>`. A clock skew above 120 seconds is `suspect`.

JSON returns `description` and `extendedDescription` as broadcast. XMLTV puts both in one `desc`, writes once a short text that the extended one repeats and leaves out text that is only spaces and punctuation. The two count as one text cut in half when the title and the short text take 236 bytes or more, enough to fill the DVB descriptor. An event broadcast without a title takes the name of its channel as `title`, or the channel number if the channel has no name.

| The two texts | Between them |
|---|---|
| Either side has a space or a line break at the join, or the second starts with `,`, `;`, `:` or `)` | nothing |
| Not cut | a new line |
| Cut before closing punctuation | nothing |
| Cut after `.`, `!`, `?` or an ellipsis | a new line |
| Cut beside the apostrophe of an elision, inside a number or at a hyphen | nothing |
| Cut between letters, the second a capital | a space |
| Cut between letters, the second a small letter | a space when the words of the guide show two words, otherwise nothing |
| Any other cut | a space |

The guide fills at start, while channels are watched and on `POST /guide/refresh`.

## Teletext

A page is `{page, subcode, pts, flags, nationalOption, rows}`. Its `flags` are the header bits (`erase`, `newsflash`, `subtitle`, `suppressHeader`, `update`, `interrupted`, `inhibitDisplay`, `serial`) and `rows` hold 25 rows of 40 cells `[text, foreground, background, flags]`. Colours 0 to 7 are black, red, green, yellow, blue, magenta, cyan and white. Cell flags add 1 flashing, 2 boxed, 4 concealed, 8 mosaic, 16 separated, 32 and 64 upper and lower half of double height. Levels 1 and 1.5 are decoded.

Two channels can be open at once, each for 30 seconds after its last user, with four event streams and four waiting requests.

## Device passport

Version 1 has `schema`, `library`, `platform`, `device`, `systems`, `measures`, `probe`, `notices` and `trial`. Unread fields are `null`. Reading it never tunes the device, and later versions only add fields. [devicePassportCases.json](../tests/contract/devicePassportCases.json) has examples.

| Member | Content |
|---|---|
| `device` | `{ordinal, vendorId, productId, model, driver: {name, version}, tunerGroup, state, connection}` |
| `systems` | `{name, frequencyHz, symbolRate, bandwidthsHz, modulations, features: {multiplePlp, diseqc, fecAuto}}` |
| `measures` | `kind`: `strength`, `quality`, `snr`, `ber`; `unit`: `dBm`, `dB`, `percent`, `raw`, `count`; `scale`: `calibrated`, `uncalibrated`, `unknown`; `source` |
| `probe` | `{step, result: ok\|unsupported\|failed\|skipped, code}` |
| `notices` | `BDA_UNKNOWN`, `BDA_UNCALIBRATED`, `BDA_MALFORMED_ID`, `UNKNOWN_DELIVERY_SYSTEM`, `STATISTICS_NOT_REPORTED`, `QUIRK_APPLIED`, `STATISTIC_SCALE_UNKNOWN` |
| `trial` | `{system, frequencyHz, result, lockMillis}` or `null` |

## Limits

- Bodies up to 64 KiB (logo 256 KiB), else 413 `request.too_large`. Chunked bodies get 411 `request.length_required`.
- Read and keep-alive timeout 2 s, write 10 s.
- 500 `frontend.failed` on an internal error. `tuner.failed` also covers internal faults.

## HDHomeRun frontend

Port 5004, `GET` only, no token.

| Path | Content |
|---|---|
| `/discover.json` | `FriendlyName`, `ModelNumber`, `FirmwareName`, `FirmwareVersion`, `DeviceID`, `TunerCount`, `BaseURL`, `LineupURL` |
| `/lineup.json` | `[{GuideNumber, GuideName, URL, VideoCodec, AudioCodec, HD, DRM}]`, the last four when they apply |
| `/lineup_status.json` | Scan progress and source |
| `/auto/v<number>` | The channel as `video/mp2t`, ending after 30 seconds without data |

`/auto/v<number>?components=video,audio:ita,subtitle:eng` picks components as `kind[:language][@pid]` (`video`, `audio`, `subtitle`, `teletext`, `data`; up to 16; language a three letter code, none for `video` and `data`; PID `0x0010` to `0x1FFE`). Without it every component is sent, and a selector that matches nothing is no error. It refuses with 404 `channel.unknown`; 503 `tuner.busy` with `X-HDHomeRun-Error: 805`, `tuner.no_signal`, `tuner.failed`, `tuner.gone`, `tuner.plp_required`, `tuner.plp_unsupported`; 409 `tuner.cancelled`; 400 `stream.invalid_components`.

## SAT>IP

`--satip` serves DVB-T, DVB-T2 and DVB-C over RTSP (port 8554, description at `:8555/satip.xml`) with unicast RTP and RTCP. It supports `OPTIONS`, `SETUP`, `PLAY` and `TEARDOWN` with all PIDs or up to 32. A session with no RTSP request or RTCP report for 30 seconds is closed, and 64 sessions can be open. Changing the carrier or the PIDs needs a new session. Recording takes priority. DVB-S, multicast and RTP over TCP are not served, so a plan with no terrestrial or cable carrier (`usa`) cannot start it. With `--discovery` and a LAN address it also announces itself and answers SSDP searches. It needs a build with LIVE555.

The `satip` backend receives from a SAT>IP server. It has been tested against a simulated server only.
