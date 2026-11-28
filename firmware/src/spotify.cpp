#include "spotify.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <base64.h>

#include "config.h"
#include "cover.h"
#include "secrets_or_example.h"
#include "state.h"

namespace {

constexpr size_t JPEG_MAX = 200 * 1024;
constexpr int LABEL_BUFFERS = 8;  // enough for every reference in labelInUse() plus one spare

Preferences prefs;
String refreshToken, accessToken;
uint32_t tokenExpires = 0;

// Certificates aren't checked (see README); the API calls still go over TLS.
WiFiClientSecure apiConn, imageConn;

uint8_t *jpegBuf;
uint16_t *coverBuf;
uint16_t *labels[LABEL_BUFFERS];

// The song playing now, plus the ones either side, each with its label ready.
Track current, previous, next;

uint32_t nextPollAt = 0;

// ---- HTTP -------------------------------------------------------------------

bool refreshAccessToken() {
  WiFiClientSecure conn;
  conn.setInsecure();
  HTTPClient http;
  http.begin(conn, "https://accounts.spotify.com/api/token");
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  http.addHeader("Authorization", "Basic " + base64::encode(String(SPOTIFY_CLIENT_ID) + ":" + SPOTIFY_CLIENT_SECRET));
  int code = http.POST("grant_type=refresh_token&refresh_token=" + refreshToken);
  String body = http.getString();
  http.end();
  if (code != 200) {
    Serial.printf("Token refresh failed (%d): %s\n", code, body.c_str());
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;
  accessToken = doc["access_token"].as<String>();
  tokenExpires = millis() + (doc["expires_in"] | 3600) * 1000UL;

  // Spotify sometimes rotates the refresh token. Keep the newest one in flash,
  // tagged with the token it replaced so a fresh login (new secrets.h) still wins.
  if (doc["refresh_token"].is<const char *>()) {
    refreshToken = doc["refresh_token"].as<String>();
    prefs.putString("from", SPOTIFY_REFRESH_TOKEN);
    prefs.putString("token", refreshToken);
  }
  return true;
}

// Returns the HTTP status, or -1 if we couldn't get a token at all.
int api(const char *method, const String &path, String *response = nullptr) {
  if (!tokenExpires || (int32_t)(tokenExpires - millis()) < 60000) {
    if (!refreshAccessToken()) return -1;
  }
  HTTPClient http;
  http.setReuse(true);
  http.begin(apiConn, "https://api.spotify.com/v1" + path);
  http.addHeader("Authorization", "Bearer " + accessToken);
  if (strcmp(method, "GET") != 0) http.addHeader("Content-Length", "0");
  int code = http.sendRequest(method, (uint8_t *)nullptr, 0);
  if (response && code == 200) *response = http.getString();
  else if (code >= 400) Serial.printf("%s %s -> %d %s\n", method, path.c_str(), code, http.getString().c_str());
  http.end();
  if (code == 401) tokenExpires = 0;
  return code;
}

String encodeUri(const char *uri) {
  String s = uri;
  s.replace(":", "%3A");
  return s;
}

// ---- covers -------------------------------------------------------------------

// A label buffer that no track, and not the screen, is holding on to.
uint16_t *freeLabelBuffer() {
  StateLock lock;
  const uint16_t *inUse[] = {player.labelOnScreen, player.label, player.next.label, player.previous.label,
                             current.label, previous.label, next.label};
  for (uint16_t *buf : labels) {
    bool used = false;
    for (const uint16_t *u : inUse) used |= u == buf;
    if (!used) return buf;
  }
  return nullptr;
}

size_t download(const String &url) {
  HTTPClient http;
  http.begin(imageConn, url);
  int code = http.GET();
  size_t got = 0;
  if (code == 200) {
    int size = http.getSize();  // -1 if the server didn't say
    NetworkClient *stream = http.getStreamPtr();
    uint32_t start = millis();
    while (millis() - start < 8000 && got < JPEG_MAX && (size < 0 || got < (size_t)size)) {
      int avail = stream->available();
      if (avail > 0) got += stream->readBytes(jpegBuf + got, min((size_t)avail, JPEG_MAX - got));
      else if (!http.connected()) break;
      else delay(2);
    }
  } else {
    Serial.printf("Cover download failed (%d)\n", code);
  }
  http.end();
  return got;
}

void loadCover(const String &url, Track &t) {
  t.label = nullptr;
  memset(t.tint, 255, 3);
  if (!url.length()) return;
  int w, h;
  size_t len = download(url);
  if (!len || !decodeCover(jpegBuf, len, coverBuf, w, h)) {
    Serial.println("Couldn't decode cover");
    return;
  }
  uint16_t *buf = freeLabelBuffer();
  if (!buf) return;
  makeLabel(coverBuf, w, h, buf);
  coverTint(coverBuf, w, h, t.tint);
  t.label = buf;
}

// ---- tracks -------------------------------------------------------------------

bool isLiked(const char *uri) {
  String body;
  return *uri && api("GET", "/me/library/contains?uris=" + encodeUri(uri), &body) == 200 && body.indexOf("true") >= 0;
}

void addTrackFields(JsonObject f) {
  f["id"] = true;
  f["uri"] = true;
  f["name"] = true;
  f["duration_ms"] = true;
  f["artists"][0]["name"] = true;
  f["show"]["name"] = true;  // podcasts
  f["album"]["images"][0]["url"] = true;
  f["album"]["images"][0]["width"] = true;
  f["images"][0]["url"] = true;
  f["images"][0]["width"] = true;
}

// Reads a track or episode object. Returns the URL of the cover closest to 300 px.
String readTrack(JsonObject item, Track &t) {
  t = Track();
  String title = item["name"] | "";
  String id = item["id"].is<const char *>() ? item["id"].as<String>() : title;
  String artists;
  for (JsonObject a : item["artists"].as<JsonArray>()) {
    if (artists.length()) artists += ", ";
    artists += a["name"].as<const char *>();
  }
  if (!artists.length()) artists = item["show"]["name"] | "";

  strlcpy(t.id, id.c_str(), sizeof t.id);
  strlcpy(t.uri, item["uri"] | "", sizeof t.uri);
  strlcpy(t.title, title.c_str(), sizeof t.title);
  strlcpy(t.artist, artists.c_str(), sizeof t.artist);
  t.durationMs = item["duration_ms"] | 1;

  JsonArray images = item["album"]["images"].is<JsonArray>() ? item["album"]["images"].as<JsonArray>()
                                                              : item["images"].as<JsonArray>();
  String best;
  int bestScore = INT_MAX;
  for (JsonObject img : images) {
    int w = img["width"] | 300;
    int score = abs(w - 300) + (w < 250 ? 1000 : 0);
    if (score < bestScore) {
      bestScore = score;
      best = img["url"].as<String>();
    }
  }
  return best;
}

void loadTrack(const String &coverUrl, Track &t) {
  loadCover(coverUrl, t);
  t.liked = isLiked(t.uri);
  t.ready = true;
}

void shareNeighbours() {
  StateLock lock;
  player.next = next;
  player.previous = previous;
}

void preloadNext() {
  String body;
  if (api("GET", "/me/player/queue", &body) != 200) return;
  JsonDocument filter;
  addTrackFields(filter["queue"][0].to<JsonObject>());
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return;
  JsonObject item = doc["queue"][0];
  if (item.isNull()) return;

  Track t;
  String url = readTrack(item, t);
  if (!strcmp(t.id, current.id) || (next.ready && !strcmp(t.id, next.id))) return;
  loadTrack(url, t);
  next = t;
  shareNeighbours();
  Serial.printf("Ready next: %s - %s\n", t.title, t.artist);
}

// Returns how long to wait before polling again.
uint32_t poll() {
  uint32_t gesturesBefore;
  {
    StateLock lock;
    gesturesBefore = player.gestureCount;
  }

  String body;
  int code = api("GET", "/me/player?additional_types=episode&market=from_token", &body);
  if (code == 204 || (code == 200 && !body.length())) {
    showStatus("Nothing playing", "Play something on Spotify");
    return 5000;
  }
  if (code == -1) {
    showStatus("Spotify login failed", "Run install.py again");
    return 30000;
  }
  if (code == 429) return 30000;  // rate limited
  if (code != 200) return 5000;

  JsonDocument filter;
  filter["is_playing"] = true;
  filter["progress_ms"] = true;
  addTrackFields(filter["item"].to<JsonObject>());
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return 5000;
  JsonObject item = doc["item"];
  if (item.isNull()) {
    showStatus("Ad or private session", "");
    return 5000;
  }

  Track playing;
  String coverUrl = readTrack(item, playing);
  bool fetchQueue = false;
  if (!current.ready || strcmp(playing.id, current.id)) {
    if (next.ready && !strcmp(playing.id, next.id)) {
      previous = current;
      current = next;
      next = Track();
      fetchQueue = true;
    } else if (previous.ready && !strcmp(playing.id, previous.id)) {
      next = current;
      current = previous;
      previous = Track();
    } else {
      loadTrack(coverUrl, playing);
      previous = current;
      current = playing;
      next = Track();
      fetchQueue = true;
    }
    shareNeighbours();
    Serial.printf("Now playing: %s - %s\n", current.title, current.artist);
  }

  bool isPlaying;
  uint32_t left;
  {
    StateLock lock;
    uint32_t now = millis();
    // If the user did something while we were waiting on Spotify, this answer is
    // already out of date: keep what the screen shows and check again soon.
    bool stale = player.gestureCount != gesturesBefore;
    if (!stale) {
      if (!player.hasTrack || strcmp(player.shownId, current.id)) showTrack(current, now);
      player.playing = doc["is_playing"];
      player.progressMs = doc["progress_ms"];
      player.progressAt = now;
    }
    player.durationMs = current.durationMs;
    isPlaying = player.playing;
    left = player.durationMs > player.progressMs ? player.durationMs - player.progressMs : 0;
  }

  if (fetchQueue || (!next.ready && isPlaying)) preloadNext();
  if (isPlaying && left < 3000) return left + 400;  // catch the song change right away
  return isPlaying ? 3000 : 5000;
}

void run(Command c) {
  bool playing, liked;
  uint32_t seekMs;
  {
    StateLock lock;
    playing = player.playing;  // already flipped by sendCommand()
    liked = player.liked;
    seekMs = player.seekMs;
  }

  int code = 0;
  switch (c) {
    case Command::TogglePlay: code = api("PUT", playing ? "/me/player/play" : "/me/player/pause"); break;
    case Command::Next: code = api("POST", "/me/player/next"); break;
    case Command::Previous: code = api("POST", "/me/player/previous"); break;
    case Command::Seek: code = api("PUT", "/me/player/seek?position_ms=" + String(seekMs)); break;
    case Command::ToggleLike:
      if (*current.uri) code = api(liked ? "PUT" : "DELETE", "/me/library?uris=" + encodeUri(current.uri));
      if (code >= 200 && code < 300) current.liked = liked;
      break;
  }
  if (code == 404) showStatus("No active device", "Open Spotify on your phone or laptop");

  // Give Spotify a moment, then check what actually happened.
  bool skip = c == Command::Next || c == Command::Previous;
  nextPollAt = millis() + (skip ? 350 : 800);
}

}  // namespace

void spotifyBegin() {
  jpegBuf = (uint8_t *)heap_caps_malloc(JPEG_MAX, MALLOC_CAP_SPIRAM);
  coverBuf = (uint16_t *)heap_caps_malloc(COVER_MAX * COVER_MAX * 2, MALLOC_CAP_SPIRAM);
  for (auto &l : labels) l = (uint16_t *)heap_caps_malloc(LABEL_TEX * LABEL_TEX * 2, MALLOC_CAP_SPIRAM);

  prefs.begin("spotify", false);
  refreshToken = SPOTIFY_REFRESH_TOKEN;
  if (prefs.isKey("from") && prefs.getString("from") == SPOTIFY_REFRESH_TOKEN) refreshToken = prefs.getString("token");

  apiConn.setInsecure();
  imageConn.setInsecure();
}

void spotifyLoop() {
  Command c;
  if (nextCommand(c)) {
    run(c);
    return;
  }
  if ((int32_t)(millis() - nextPollAt) >= 0) nextPollAt = millis() + poll();
}
