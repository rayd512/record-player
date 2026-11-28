# Record player

A round touchscreen that turns whatever you're playing on Spotify into a spinning vinyl record. The album cover is the label, the green ring around the edge is the song's progress, and you control playback by touching the record.

<!-- Add a GIF or photo here: ![Record player](docs/demo.gif) -->

Runs on its own over Wi-Fi. No computer needed once it's set up.

## Controls

| Gesture | Does |
| --- | --- |
| Tap | Play / pause |
| Double tap | Like or unlike the song |
| Swipe left / right on the cover | Next / previous song |
| Drag around the grooves | Scrub through the song. One full turn is 30 seconds |

## What you need

- A [Waveshare ESP32-S3-Touch-LCD-1.46](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.46) (either version, with or without the cover glass) and a USB-C cable
- Spotify Premium. Spotify only lets Premium accounts control playback through its API.
- A 2.4 GHz Wi-Fi network. The ESP32 can't join 5 GHz-only networks.
- Python 3.9 or newer on your computer

## Setup

1. Download this repo (green **Code** button, then **Download ZIP**, or `git clone`).
2. Create a Spotify app at [developer.spotify.com/dashboard](https://developer.spotify.com/dashboard):
   - Any name and description
   - Redirect URI: `http://127.0.0.1:8888/callback` (exactly this)
   - Tick **Web API** and save
3. Open a terminal in the repo folder and run:

   ```
   python install.py
   ```

   It asks for your Wi-Fi details and the app's Client ID and secret (from the app's Settings page), opens Spotify in your browser so you can approve it, then builds and flashes the board. The first build downloads the ESP32 toolchain, so give it a few minutes.

That's it. The board restarts, joins your Wi-Fi and starts showing what you're playing on any device.

Changed Wi-Fi? Run `python install.py --login`. Changed a setting in `config.h`? Run `python install.py --flash`.

## Tweaking

The top of [`firmware/src/config.h`](firmware/src/config.h) has the settings worth playing with:

- `SPIN_DEG_PER_SEC`: how fast the record spins (200 is a real 33⅓ rpm)
- `COVER_BEND`: how the square cover fits the round label. 0 crops the corners off, 1 bends the whole cover into the circle. The default 0.5 keeps most of the art without warping the middle.
- `SCRUB_SECONDS_PER_TURN`: how far one turn of the record seeks
- `BACKLIGHT`: screen brightness

## How it works

The ESP32-S3 has two cores, and the project uses both:

- **Core 1** talks to Spotify. It polls what's playing every few seconds, sends your commands, and downloads covers. As soon as a song starts it looks at your queue and prepares the next song's cover in the background, so skipping feels instant.
- **Core 0** draws the screen at about 40 fps. The grooves, text and progress ring are drawn once into a background layer. Each frame only the square around the label is resent, with the cover rotated on the fly as the pixels go out.

Square covers are bent into the round label with an [elliptical grid mapping](https://arxiv.org/abs/1509.06344), blended with a plain crop so faces and text in the middle stay undistorted.

| File | What's in it |
| --- | --- |
| `main.cpp` | Startup and Wi-Fi |
| `spotify.cpp` | Spotify Web API: polling, commands, preloading the next song |
| `record.cpp` | Drawing the record, the progress ring and the gesture icons |
| `gestures.cpp` | Turning touches into taps, swipes and scrubs |
| `cover.cpp` | JPEG decoding and bending the cover into a circle |
| `touch.cpp`, `display.cpp` | Drivers for the board's touch controller and screen |
| `text.cpp` | Anti-aliased text |

## Troubleshooting

- **"No active device"**: start playing on your phone or computer first. The record controls an existing Spotify session; it isn't a speaker.
- **"Spotify login failed"**: run `python install.py --login` again.
- **Upload fails with "port is busy"**: close anything else talking to the board (Arduino IDE, a serial monitor, a browser tab using Web Serial) and run `python install.py --flash`.
- **Song titles show `?`**: the font only covers Latin letters, so Japanese, Korean and other scripts show as question marks. Accented letters lose their accents.

## Notes

- Your Wi-Fi password and Spotify keys are saved in `firmware/include/secrets.h` and flashed onto the board. That file is in `.gitignore`. Don't share it or the board's flash dump.
- The board doesn't verify Spotify's TLS certificates. Traffic is still encrypted, but a device on your network could impersonate Spotify. Fine for a desk toy; worth knowing.
- Not affiliated with Spotify.

## Credits

- `esp_lcd_spd2010.c/.h`: Espressif's SPD2010 display driver (Apache-2.0)
- Touch controller sequence based on Waveshare's demo code for this board
- [JPEGDEC](https://github.com/bitbank2/JPEGDEC), [ArduinoJson](https://arduinojson.org), and the fonts from [Adafruit GFX](https://github.com/adafruit/Adafruit-GFX-Library)

## License

MIT, see [LICENSE](LICENSE).
