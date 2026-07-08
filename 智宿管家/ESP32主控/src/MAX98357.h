#pragma once

#include <Arduino.h>

// WiFi / API config. Values passed by platformio.ini build_flags take priority.
#ifndef WIFI_SSID
#define WIFI_SSID "espp4"
#endif

#ifndef WIFI_PASS
#define WIFI_PASS "12345678"
#endif

#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD WIFI_PASS
#endif

#ifndef MINIMAX_API_KEY_PIO
#define MINIMAX_API_KEY_PIO ""
#endif

#ifndef TTS_PROXY_BASE_URL
#define TTS_PROXY_BASE_URL ""
#endif

// Initialize I2S + SPIFFS + Audio. Volume range follows ESP32-audioI2S, usually 0-21.
bool max98357Begin(int bclkPin, int lrcPin, int doutPin, int volume = 20);

// Select voice ID. If not called, max98357.cpp uses its default voice.
void max98357SetVoice(const String &voiceId);

// Request online TTS and start playback.
bool max98357Speak(const String &text);

// Call repeatedly from loop() to keep the audio decoder/player running.
void max98357Loop();

// Play a short sine-wave startup tone through MAX98357.
void max98357PlayStartupTone(uint32_t duration_ms = 100);
