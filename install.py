"""Set up the record player: log in to Spotify, then build and flash the board.

    python install.py              full setup
    python install.py --login      only redo the Wi-Fi / Spotify login
    python install.py --flash      only rebuild and flash (after changing config.h)

Needs Python 3.9+. Installs PlatformIO with pip if it's missing.
"""
import argparse
import base64
import getpass
import http.server
import json
import pathlib
import re
import secrets
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request
import webbrowser

ROOT = pathlib.Path(__file__).resolve().parent
FIRMWARE = ROOT / "firmware"
SECRETS = FIRMWARE / "include" / "secrets.h"
REDIRECT = "http://127.0.0.1:8888/callback"
SCOPES = " ".join([
    "user-read-playback-state",
    "user-modify-playback-state",
    "user-read-currently-playing",
    "user-library-read",
    "user-library-modify",
])


def read_saved():
    if not SECRETS.exists():
        return {}
    text = SECRETS.read_text(encoding="utf-8")
    return {k: v.replace('\\"', '"').replace("\\\\", "\\")
            for k, v in re.findall(r'#define (\w+) "((?:[^"\\]|\\.)*)"', text)}


def ask(label, saved, hidden=False):
    hint = " [Enter keeps the saved one]" if saved else ""
    answer = (getpass.getpass if hidden else input)(f"{label}{hint}: ").strip()
    return answer or saved or ""


def wait_for_spotify_code(client_id):
    """Open the Spotify consent page and catch the redirect on localhost."""
    state = secrets.token_urlsafe(16)
    url = "https://accounts.spotify.com/authorize?" + urllib.parse.urlencode({
        "client_id": client_id, "response_type": "code", "redirect_uri": REDIRECT,
        "scope": SCOPES, "state": state,
    })
    result = {}

    class Callback(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            if not self.path.startswith("/callback"):
                self.send_response(404)
                self.end_headers()
                return
            query = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
            result.update({k: v[0] for k, v in query.items()})
            ok = "code" in result and result.get("state") == state
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.end_headers()
            message = "Logged in. You can close this tab." if ok else "Login failed, check the terminal."
            self.wfile.write(f"<p style='font:20px sans-serif'>{message}</p>".encode())

        def log_message(self, *args):
            pass

    server = http.server.HTTPServer(("127.0.0.1", 8888), Callback)
    print("\nOpening Spotify in your browser. Approve the app there.")
    webbrowser.open(url)
    while "code" not in result and "error" not in result:
        server.handle_request()
    server.server_close()

    if result.get("state") != state or "code" not in result:
        sys.exit(f"Spotify login failed: {result.get('error', 'unexpected reply')}")
    return result["code"]


def exchange_code(code, client_id, client_secret):
    auth = base64.b64encode(f"{client_id}:{client_secret}".encode()).decode()
    request = urllib.request.Request(
        "https://accounts.spotify.com/api/token",
        data=urllib.parse.urlencode({
            "grant_type": "authorization_code", "code": code, "redirect_uri": REDIRECT,
        }).encode(),
        headers={"Authorization": f"Basic {auth}",
                 "Content-Type": "application/x-www-form-urlencoded"})
    try:
        return json.load(urllib.request.urlopen(request))["refresh_token"]
    except urllib.error.HTTPError as e:
        sys.exit(f"Spotify rejected the login ({e.code}): {e.read().decode(errors='replace')}\n"
                 "Check the Client ID and secret.")


def c_string(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def login():
    print("Spotify login\n")
    print("You need a Spotify app (free) and a Premium account:")
    print("  1. Open https://developer.spotify.com/dashboard and click Create app.")
    print(f"  2. Set the Redirect URI to exactly: {REDIRECT}")
    print("  3. Tick 'Web API', save, then open Settings to find the Client ID and secret.\n")

    saved = read_saved()
    if saved:
        print("Found your previous settings.\n")
    ssid = ask("Wi-Fi name (must be 2.4 GHz)", saved.get("WIFI_SSID"))
    wifi_password = ask("Wi-Fi password", saved.get("WIFI_PASS"), hidden=True)
    client_id = ask("Spotify Client ID", saved.get("SPOTIFY_CLIENT_ID"))
    client_secret = ask("Spotify Client secret", saved.get("SPOTIFY_CLIENT_SECRET"), hidden=True)
    if not (ssid and client_id and client_secret):
        sys.exit("Wi-Fi name, Client ID and Client secret are all needed.")

    code = wait_for_spotify_code(client_id)
    refresh_token = exchange_code(code, client_id, client_secret)

    SECRETS.write_text(
        "// Written by install.py. Contains your Wi-Fi password and Spotify keys: don't share it.\n"
        "#pragma once\n"
        f"#define WIFI_SSID {c_string(ssid)}\n"
        f"#define WIFI_PASS {c_string(wifi_password)}\n"
        f"#define SPOTIFY_CLIENT_ID {c_string(client_id)}\n"
        f"#define SPOTIFY_CLIENT_SECRET {c_string(client_secret)}\n"
        f"#define SPOTIFY_REFRESH_TOKEN {c_string(refresh_token)}\n",
        encoding="utf-8")
    print(f"Saved to {SECRETS.relative_to(ROOT)}\n")


def ensure_platformio():
    check = subprocess.run([sys.executable, "-m", "platformio", "--version"], capture_output=True)
    if check.returncode == 0:
        return
    answer = input("PlatformIO (the ESP32 build tool) isn't installed. Install it with pip now? [Y/n] ")
    if answer.strip().lower() not in ("", "y", "yes"):
        sys.exit("PlatformIO is needed to build the firmware: https://platformio.org/install")
    subprocess.run([sys.executable, "-m", "pip", "install", "--upgrade", "platformio"], check=True)


def flash():
    ensure_platformio()
    input("Plug the board in over USB-C, then press Enter. "
          "(The first build downloads the ESP32 tools and takes a few minutes.)")
    result = subprocess.run([sys.executable, "-m", "platformio", "run", "-d", str(FIRMWARE), "-t", "upload"])
    if result.returncode != 0:
        sys.exit("\nFlashing failed. If the port is busy, close anything using the board's serial port "
                 "(Arduino IDE, a serial monitor) and run: python install.py --flash")
    print("\nDone. The board restarts, joins your Wi-Fi and shows what you're playing.")


def main():
    if sys.version_info < (3, 9):
        sys.exit("Python 3.9 or newer is needed.")
    parser = argparse.ArgumentParser(description="Set up the Spotify record player.")
    parser.add_argument("--login", action="store_true", help="only redo the Wi-Fi / Spotify login")
    parser.add_argument("--flash", action="store_true", help="only build and flash the board")
    args = parser.parse_args()

    if not args.flash:
        login()
    if not args.login:
        if not SECRETS.exists():
            sys.exit("Run the login first: python install.py")
        flash()


if __name__ == "__main__":
    main()
