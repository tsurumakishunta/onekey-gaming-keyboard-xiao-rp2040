#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

namespace onekey {

constexpr size_t kMaxMacroLength = 128;
constexpr uint16_t kProtocolVersion = 1;

enum class LedMode : uint8_t {
  Always = 0,
  Press = 1,
};

enum class AlwaysPattern : uint8_t {
  Solid = 0,
  Breathe = 1,
  Rainbow = 2,
  Gradient = 3,
};

enum class PressEffect : uint8_t {
  Flash = 0,
  Fade = 1,
  BlinkTwice = 2,
  Random = 3,
  RandomFade = 4,
};

struct RgbColor {
  uint8_t red;
  uint8_t green;
  uint8_t blue;
};

struct AlwaysLedConfig {
  AlwaysPattern pattern;
  RgbColor color;
  uint8_t brightness;
  uint16_t speedMs;
};

struct PressLedConfig {
  PressEffect effect;
  RgbColor color;
  uint8_t brightness;
  uint16_t durationMs;
};

struct Config {
  char macroText[kMaxMacroLength + 1];
  uint16_t characterIntervalMs;
  LedMode ledMode;
  AlwaysLedConfig always;
  PressLedConfig press;
};

Config makeDefaultConfig();
bool validateConfig(const Config& config, String& error);
bool decodeConfig(JsonVariantConst source, Config& config, String& error);
void encodeConfig(const Config& config, JsonObject target);

void beginConfigStorage();
bool loadConfig(Config& config);
bool saveConfig(const Config& config);

const char* ledModeName(LedMode mode);
const char* alwaysPatternName(AlwaysPattern pattern);
const char* pressEffectName(PressEffect effect);

}  // namespace onekey
