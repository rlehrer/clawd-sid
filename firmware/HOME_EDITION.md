# Home edition ("Sid edition") — Waveshare ESP32-C6-Touch-AMOLED-2.16

A second build of Trip Buddy for a friend at home: a big SF clock with
weather and tides, a fishing page for Pacifica, and Clawd's face, the Clawd
alarm and the game. No relay, no Mac, no BLE pairing, nothing personal.

* Env: `waveshare_amoled_216_c6_home` (`-DTRIP_BUDDY=1 -DHOME_EDITION=1`). Same
  partition table as the trip env (`partitions_c6_trip.csv`).
* `build_src_filter` leaves out `trip.cpp`, `trip_ui.cpp`, `trip_net.cpp`,
  `trip_data.cpp`, `trip_voice.cpp`, `trip_phrase.cpp`, `trip_recap.cpp`,
  `trip_map.cpp`: no itinerary, chat, texts, printer, map, recap, voice,
  phrasebook, relay URL / token code or demo data is compiled in. The shared
  pages (`trip_face`, `trip_wake`, `trip_game`, `trip_saver`, `trip_actors`,
  `trip_pix`) are kept; `src/home*.cpp` implement the `trip.h` hooks.
* Code: `src/home.h` (overview), `src/home.cpp` (config, clock, Clawd alarm,
  buttons, serial), `src/home_net.cpp` (Wi-Fi, fetches, caches),
  `src/home_portal.cpp` (SoftAP + captive portal), `src/home_ui.cpp` (pages),
  `src/home_logic.h` (pure math / parsing, `test/test_home_logic`).

```bash
cd ~/projects/Clawdmeter-src/csb-sid
~/.local/bin/pio run -d firmware -e waveshare_amoled_216_c6_home -t upload --upload-port /dev/cu.usbmodem21201
c++ -std=c++17 -I firmware/src firmware/test/test_home_logic/test_main.cpp -o /tmp/t && /tmp/t
```

## Data (no keys, public APIs)

| what | source | how often |
|---|---|---|
| clock | SNTP (pool.ntp.org, time.google.com, time.cloudflare.com) -> PCF85063 RTC | SNTP hourly |
| weather (city) | Open-Meteo forecast, plain HTTP | 15 min |
| wind at the spot | Open-Meteo forecast at the spot, plain HTTP | 30 min |
| waves / swell / sea temp (model) | Open-Meteo marine, plain HTTP | 60 min |
| tides | NOAA CO-OPS predictions, **9414131 Pillar Point Harbor**, hilo + hourly, 8 days from yesterday, HTTPS (pinned DigiCert Global Root G2) | 12 h; cached in `/tides.bin` |
| water temperature | NOAA CO-OPS 9415020 Point Reyes (open coast), latest, HTTPS | 60 min |
| sunrise / sunset / first light, moon phase, solunar bite times | computed on the board (`home_logic.h`) | - |

Tide station choice (2026-12-16): the NOAA metadata API
(`mdapi/prod/webapi/stations.json?type=tidepredictions`) ranked by distance
from Pacifica Pier (37.633, -122.495) gives four San Francisco Bay stations
first (Seaplane Harbor 9414413, 9.9 km, etc.), but those are inside the bay
on the other side of the peninsula. The nearest open-coast stations are
9414131 Pillar Point Harbor, Half Moon Bay (14.6 km, a harmonic "R" station:
hilo and hourly predictions) and 9414275 Ocean Beach (15.9 km, subordinate:
hilo only). 9414131 was picked and checked with live `datagetter` requests.
It has no sensors, so water temperature comes from 9415020 Point Reyes (open
coast, reporting; 9414290 San Francisco lists the sensor but returned "No data"
on 2026-12-16), falling back to the Open-Meteo marine model's sea temperature.

Everything is cached on LittleFS (`/tides.bin`, `/wx.bin`), so a board with no
Wi-Fi still shows the tides for about 7 days and the last weather (with its
age); sun / moon / bite times need only the clock (RTC).

## Pages

PWR and left/right swipes: **Home -> Sid -> Tides -> Fishing -> Face -> Clawd
alarm -> Game -> Home**. Long touch = brightness (not on Face/Game).

* **Home:** city, weather glyph + temp, big clock, date, "Fog - H 60° L 45°",
  a tide panel ("Tide rising - 3.2 ft now", next two highs / lows; tap ->
  Tides), the Clawd alarm chip (tap -> editor) and Wi-Fi (tap -> setup).
* **Sid** (`home_sid.cpp`): 31 mini Clawds (scale 2) run in from the left,
  right and bottom edges and line up as block letters **S I D**; a wave of
  raised arms ripples through them and the big Clawd below hops and says
  "Sid!" through the speaker (0.47 s Samantha clip, 3.8 KB of IMA ADPCM baked
  in as `src/home_sid_clip.h`, made by `tools/make_sid_clip.sh`; no phrases
  partition needed) with a "Sid!" speech bubble. Tap = they scatter and come
  back. Painted through `trip_pix` like the actors, static state only.
* **Tides:** the day's curve (hourly predictions, cosine between highs and
  lows where hourly is missing), the "now" line, highs / lows with times, a
  list below. Tap or swipe up/down = other days (8 cached).
* **Fishing:** waves, wind (gusts), water temp; first light, sunrise, sunset,
  dark; moon phase + %; the next three solunar periods ("Best bite" = moon
  overhead / underfoot +-1 h, "Good bite" = moonrise / moonset +-30 min).
* **Face, Clawd alarm, Game, screensaver:** as in TRIP_BUDDY.md. The Clawd
  alarm **beeps only** (no phrase-audio image on this board).

## Wi-Fi setup (what Sid does)

1. Plug Clawd in. With no Wi-Fi saved he shows **"Hi! Set me up"** with a QR code.
   (Later: hold the **PWR** button ~3 s until it says "Release for Wi-Fi setup", let go.)
2. Open the iPhone **Camera**, point it at the QR code, tap **Join "Clawd-Setup"**.
   (No camera: Settings > Wi-Fi > Clawd-Setup.)
3. The setup page opens by itself. Pick **Home Wi-Fi**, choose the network from
   the list (or type its name), type the password, tap **Save**.
4. Clawd says "Joining ..." and shows the clock page; the Wi-Fi chip shows the
   network name once he's online.
5. Optional: open setup again and add the **iPhone hotspot** (Settings >
   Personal Hotspot: Allow Others to Join + **Maximize Compatibility**) and an
   **Other** network. Up to 3; the board scans and joins whichever saved one is
   in range (the last one that worked first, then the strongest). The same page
   (under "Clock city and fishing spot") changes the city, time zone, spot and
   NOAA stations.

The AP is open and only runs while setup is open (15 min without a phone, it
closes itself once a network is saved). Passwords are stored only in NVS
(namespace `home`), never in source or git.

Wi-Fi behaviour (same as the trip build): about 12 s per network, radio off
between attempts, retries back off 15 s -> 30 s -> 60 s (cap), 5 s after a
drop, and any page change retries right away (at most every 10 s).

## Serial

`info`, `mem`, `sky` (today's sun / moon / bite times), `tides` (cached
highs / lows), `fetch` (everything now), `setup` / `setup stop`, `wifi list`,
`wifi scan`, `wifi clear`, `wifi add <0|1|2> <ssid> <password>` (test aid),
`page home|tides|fish|face|wake|game|setup|alarms`, `wake`, `wake set HH:MM`,
`wake in N`, `wake clear`, `time`, `time set <epoch>`, `bright`, `face ...`
(TRIP_BUDDY.md).

## "Rick says hi" notes (relay contract v9)

The board polls `GET <relay>/sid/note?k=<sid token>` every 60 s while online
(HTTPS with the pinned Amazon roots from `trip_ca.h`, ETag / 304, 404 = no
note), in turn with the other fetches and under the same 70 KB / 20 KB heap
guard. The relay base URL and the read-only token are **only in NVS**
(namespace `note`), set over serial and never echoed:

    note cfg https://<relay-base> <token>     -> "note cfg saved"
    note cfg clear
    note                                      -> configured / last http / seen id
    note show Hi Sid!\nTight lines           -> a fake note (not recorded as seen)
    note dismiss

A note whose `id` differs from the last one tapped away takes over the screen
from any page (Face / Clawd alarm / Sid stop painting, a running game pauses,
the screensaver ends): a bouncing happy Clawd, "<from> says:", the text in the
largest font that fits (Styrene 48 -> Tiempos 34 -> Styrene 28 -> 24), and a
giggle chirp. A tap (or PWR) closes it, stores the id as seen and returns to
the page. Not yet tapped away = shown again after a reboot (kept in NVS).
