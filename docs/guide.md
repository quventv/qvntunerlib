# The guide and the description of services

What qvntuner reads from the broadcast about programmes and services, what it keeps, and where a caller finds it. The routes are specified in [native-api.md](native-api.md), the options of the host in [host-configuration.md](host-configuration.md), and the C++ interface in [sdk.md](sdk.md).

## What is read

The guide is made of the event information tables, all of them from `0x4E` to `0x6F`: present and following, and schedule, of this transport stream and of the others a carrier announces. Each section is checked before it is used; a section that is not valid or not long is dropped without a trace in the guide.

The descriptors of an event give its fields:

| Descriptor | Gives |
|---|---|
| Short event (`0x4D`) | the title and the short description |
| Extended event (`0x4E`) | the long description, joined from its parts |
| Content (`0x54`) | the genres, as pairs of nibbles and a byte of the broadcaster |
| Parental rating (`0x55`) | an age code for each country |
| Component (`0x50`) | the kind, the type, the tag and the language of a stream of the event |

An event is identified by its service and its number; a later section with the same identifiers replaces the earlier one. An event that has already ended, one with a start or a length that cannot be represented, and any event once the store holds 200000 are refused, each counted and reported once.

A text is decoded by the character set the broadcaster names, with the default of the standard where it names none. A descriptor that is cut short adds nothing to the event, and neither does a rating that names a country that is not a code of three letters; each is counted and written at trace level.

## What an event says

**Genres.** The first level of a content pair names the main genre, from `Movie/Drama` (1) to `Leisure hobbies` (10). Zero, the levels above ten and the ones a broadcaster defines for itself name no genre and are left out. The second level and the byte of the broadcaster are kept in the snapshot and not published. Each genre appears once for an event.

A broadcaster is the one that decides what it sends. A multiplex may state the same pair, such as `Movie/Drama`, for every event of its services, news included; the library publishes what is transmitted and makes no guess from the title or the channel.

**Ratings.** A parental rating byte from 1 to 15 means an age of that value plus three, from 4 to 18. Zero, which means that no rating is given, and the values from 16 up, which a broadcaster defines for itself, are not published. A rating is published for each country the event lists.

**Streams of an event.** The component descriptors are kept with the event and in the snapshot of the guide. They are not served yet.

## What a service says

The service description table gives the name and the type of each service, the provider, and whether it is scrambled. The programme map gives its streams: video with its codec, audio with its codec, language and purpose, subtitles, teletext pages and data. The type of a service tells whether it is television, radio or data and, for most types, whether its picture is high definition; a type that leaves the size open gives `null`.

These are served on `GET /api/v1/channels/<number>` and, in short, on `GET /api/v1/lineup`. In the C++ interface each `qvntuner::Channel` carries them in `details`, a `ServiceDetails`.

A field that the tables did not give is null and not a guess: `null` for the type, the provider or the scrambling means the service description table was not read, and `null` for the streams that the programme map was not read. In `ServiceDetails` the type, the scrambling, the high definition flag and the streams are empty optionals where the HTTP interface gives `null`, and the provider is an empty string.

## The clock

An event has ended when its end is before now, so the guide trusts the clock of the machine. The library compares it with the time and date table (`0x70`) and the time offset table (`0x73`) each time one is read. The skew is the broadcast time minus the local time; more than 120 seconds either way is called suspect and is written once as a warning, and once more as information when the clock is right again.

`GET /api/v1/guide/clock` and `Session::clock_check` give the last comparison, or nothing before the first time table was read.

## Filling the guide

The guide fills in three ways:

- At start, the host listens to each carrier of the line-up for the seconds given by `--guide-seconds` (20 by default; 0 turns it off).
- While any channel is watched or recorded, the events of the multiplex it is received from are read at the same time.
- On request: `POST /api/v1/guide/refresh` visits each carrier of the line-up in turn, for 20 seconds each, on a tuner nobody holds. A viewer or a recording takes the tuner at any moment and the refresh lets it go; a carrier for which no tuner came free in 30 seconds is given up. A carrier that does not lock, or whose reception faults, is given up and the refresh goes on; the end says how many were. The C++ interface has `Session::start_guide_refresh`, `stop_guide_refresh` and `guide_refresh_status`, described in [sdk.md](sdk.md).

## Keeping the guide

With `--data`, the guide is kept in `guide.json` beside the line-up: the events that have not ended are read back when the host starts, and the snapshot is written again every minute and when the host stops, only if an event was stored since the last write. The file holds at most 64 MiB and 200000 events; a snapshot with a text longer than 64 KiB, or more than 256 genres, ratings or streams for one event, is refused as a whole. A snapshot that is malformed, in another version, or outside these limits is kept aside as `guide.json.rejected` and the guide starts empty. Temporary files left by an interrupted write are removed at the start once they are a minute old.

## Reading it

| What | HTTP | C++ interface |
|---|---|---|
| The event on the air and the next one of each channel | `GET /api/v1/guide/now` | `Session::guide_now` |
| The whole guide as XMLTV | `GET /api/v1/guide.xml` | `Session::guide_xmltv` |
| The comparison of the clock | `GET /api/v1/guide/clock` | `Session::clock_check` |
| The description of a channel | `GET /api/v1/channels/<number>` | `Channel::details` of `Session::channels` |
| A refresh of the guide | `GET`, `POST`, `DELETE /api/v1/guide/refresh` | `Session::guide_refresh_status`, `start_guide_refresh`, `stop_guide_refresh` |

XMLTV gives a `category` for each genre and a `rating` named `DVB-<country>` for each age, and uses the numbers of the line-up as the identifiers of the channels.

## What is not published

Episode numbers, pictures, audio description and signing flags, and the second level of a genre are not read or not served. An event of a service that the line-up does not hold is kept and not shown.