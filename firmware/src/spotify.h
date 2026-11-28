#pragma once

// Talks to the Spotify Web API: keeps the access token fresh, polls what's
// playing, runs commands from the screen, and preloads the next song's cover.

void spotifyBegin();
void spotifyLoop();  // call often once Wi-Fi is up
