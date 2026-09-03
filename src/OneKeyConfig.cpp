#include "OneKeyConfig.h"

#include <EEPROM.h>
#include <stddef.h>
#include <string.h>

namespace onekey {
namespace {

constexpr uint32_t kStorageMagic = 0x4F4E454BUL;  // "ONEK"
constexpr uint16_t kStorageVersion = 1;
constexpr size_t kEepromBytes = 512;

struct PersistentRecord {
  uint32_t magic;
  uint16_t storageVersion;
  uint16_t recordSize;
  Config config;
  uint32_t crc32;
};

static_assert(sizeof(PersistentRecord) <= kEepromBytes, "Configuration does not fit in EEPROM emulation");

uint32_t calculateCrc32(const uint8_t* data, size_t length) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t index = 0; index < length; ++index) {
    crc ^= data[index];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1U) ^ (0xEDB88320UL & (0U - (crc & 1U)));
    }
  }
  return ~crc;
}

size_t boundedTextLength(const char* text) {
  size_t length = 0;
  while (length <= kMaxMacroLength && text[length] != '\0') {
    ++length;
  }
  return length;
}

bool isAllowedInterval(uint16_t intervalMs) {
  return intervalMs == 10 || intervalMs == 30 || intervalMs == 50 || intervalMs == 100;
}

bool parseLedMode(const char* value, LedMode& result) {
  if (value && strcmp(value, "always") == 0) {
    result = LedMode::Always;
    return true;
  }
  if (value && strcmp(value, "press") == 0) {
    result = LedMode::Press;
    return true;
  }
  return false;
}

bool parseAlwaysPattern(const char* value, AlwaysPattern& result) {
  if (value && strcmp(value, "solid") == 0) result = AlwaysPattern::Solid;
  else if (value && strcmp(value, "breathe") == 0) result = AlwaysPattern::Breathe;
  else if (value && strcmp(value, "rainbow") == 0) result = AlwaysPattern::Rainbow;
  else if (value && strcmp(value, "gradient") == 0) result = AlwaysPattern::Gradient;
  else return false;
  return true;
}

bool parsePressEffect(const char* value, PressEffect& result) {
  if (value && strcmp(value, "flash") == 0) result = PressEffect::Flash;
  else if (value && strcmp(value, "fade") == 0) result = PressEffect::Fade;
  else if (value && strcmp(value, "blink2") == 0) result = PressEffect::BlinkTwice;
  else if (value && strcmp(value, "random") == 0) result = PressEffect::Random;
  else if (value && strcmp(value, "randomFade") == 0) result = PressEffect::RandomFade;
  else return false;
  return true;
}

uint8_t hexDigit(char character) {
  if (character >= '0' && character <= '9') return static_cast<uint8_t>(character - '0');
  if (character >= 'a' && character <= 'f') return static_cast<uint8_t>(character - 'a' + 10);
  if (character >= 'A' && character <= 'F') return static_cast<uint8_t>(character - 'A' + 10);
  return 0xFF;
}

bool parseColor(const char* value, RgbColor& color) {
  if (!value || strlen(value) != 7 || value[0] != '#') return false;
  uint8_t digits[6];
  for (uint8_t index = 0; index < 6; ++index) {
    digits[index] = hexDigit(value[index + 1]);
    if (digits[index] == 0xFF) return false;
  }
  color.red = static_cast<uint8_t>((digits[0] << 4U) | digits[1]);
  color.green = static_cast<uint8_t>((digits[2] << 4U) | digits[3]);
  color.blue = static_cast<uint8_t>((digits[4] << 4U) | digits[5]);
  return true;
}

void colorToText(const RgbColor& color, char output[8]) {
  snprintf(output, 8, "#%02X%02X%02X", color.red, color.green, color.blue);
}

bool copyMacroText(const char* source, char destination[kMaxMacroLength + 1]) {
  if (!source) return false;
  const size_t length = strlen(source);
  if (length == 0 || length > kMaxMacroLength) return false;
  memcpy(destination, source, length + 1);
  return true;
}

}  // namespace

Config makeDefaultConfig() {
  Config config{};
  strcpy(config.macroText, "arigatou");
  config.characterIntervalMs = 30;
  config.ledMode = LedMode::Always;
  config.always.pattern = AlwaysPattern::Rainbow;
  config.always.color = {0x76, 0x6C, 0xFF};
  config.always.brightness = 100;
  config.always.speedMs = 750;
  config.press.effect = PressEffect::Fade;
  config.press.color = {0xFF, 0x78, 0xC9};
  config.press.brightness = 100;
  config.press.durationMs = 300;
  return config;
}

bool validateConfig(const Config& config, String& error) {
  const size_t macroLength = boundedTextLength(config.macroText);
  if (macroLength == 0 || macroLength > kMaxMacroLength) {
    error = "macro_length";
    return false;
  }
  for (size_t index = 0; index < macroLength; ++index) {
    const uint8_t character = static_cast<uint8_t>(config.macroText[index]);
    if (character < 0x20 || character > 0x7E) {
      error = "macro_ascii";
      return false;
    }
  }
  if (!isAllowedInterval(config.characterIntervalMs)) {
    error = "interval";
    return false;
  }
  if (config.ledMode != LedMode::Always && config.ledMode != LedMode::Press) {
    error = "led_mode";
    return false;
  }
  if (static_cast<uint8_t>(config.always.pattern) > static_cast<uint8_t>(AlwaysPattern::Gradient)) {
    error = "always_pattern";
    return false;
  }
  if (config.always.brightness > 100) {
    error = "always_brightness";
    return false;
  }
  if (config.always.speedMs < 200 || config.always.speedMs > 2400 || config.always.speedMs % 50 != 0) {
    error = "always_speed";
    return false;
  }
  if (static_cast<uint8_t>(config.press.effect) > static_cast<uint8_t>(PressEffect::RandomFade)) {
    error = "press_effect";
    return false;
  }
  if (config.press.brightness > 100) {
    error = "press_brightness";
    return false;
  }
  if (config.press.durationMs < 50 || config.press.durationMs > 1500 || config.press.durationMs % 50 != 0) {
    error = "press_duration";
    return false;
  }
  error = "";
  return true;
}

bool decodeConfig(JsonVariantConst source, Config& config, String& error) {
  if (!source.is<JsonObjectConst>()) {
    error = "config_object";
    return false;
  }

  const JsonObjectConst object = source.as<JsonObjectConst>();
  const JsonObjectConst alwaysObject = object["always"].as<JsonObjectConst>();
  const JsonObjectConst pressObject = object["press"].as<JsonObjectConst>();
  if (alwaysObject.isNull() || pressObject.isNull()) {
    error = "led_sections";
    return false;
  }

  Config candidate{};
  if (!copyMacroText(object["text"].as<const char*>(), candidate.macroText)) {
    error = "macro_length";
    return false;
  }
  if (!object["intervalMs"].is<uint16_t>() ||
      !alwaysObject["brightness"].is<uint8_t>() ||
      !alwaysObject["speedMs"].is<uint16_t>() ||
      !pressObject["brightness"].is<uint8_t>() ||
      !pressObject["durationMs"].is<uint16_t>()) {
    error = "number_type";
    return false;
  }

  candidate.characterIntervalMs = object["intervalMs"].as<uint16_t>();
  candidate.always.brightness = alwaysObject["brightness"].as<uint8_t>();
  candidate.always.speedMs = alwaysObject["speedMs"].as<uint16_t>();
  candidate.press.brightness = pressObject["brightness"].as<uint8_t>();
  candidate.press.durationMs = pressObject["durationMs"].as<uint16_t>();

  if (!parseLedMode(object["ledMode"].as<const char*>(), candidate.ledMode) ||
      !parseAlwaysPattern(alwaysObject["pattern"].as<const char*>(), candidate.always.pattern) ||
      !parsePressEffect(pressObject["effect"].as<const char*>(), candidate.press.effect)) {
    error = "enum_value";
    return false;
  }
  if (!parseColor(alwaysObject["color"].as<const char*>(), candidate.always.color) ||
      !parseColor(pressObject["color"].as<const char*>(), candidate.press.color)) {
    error = "color";
    return false;
  }
  if (!validateConfig(candidate, error)) return false;

  config = candidate;
  return true;
}

void encodeConfig(const Config& config, JsonObject target) {
  target["text"] = config.macroText;
  target["intervalMs"] = config.characterIntervalMs;
  target["ledMode"] = ledModeName(config.ledMode);

  char alwaysColor[8];
  char pressColor[8];
  colorToText(config.always.color, alwaysColor);
  colorToText(config.press.color, pressColor);

  JsonObject alwaysObject = target["always"].to<JsonObject>();
  alwaysObject["pattern"] = alwaysPatternName(config.always.pattern);
  alwaysObject["color"] = alwaysColor;
  alwaysObject["brightness"] = config.always.brightness;
  alwaysObject["speedMs"] = config.always.speedMs;

  JsonObject pressObject = target["press"].to<JsonObject>();
  pressObject["effect"] = pressEffectName(config.press.effect);
  pressObject["color"] = pressColor;
  pressObject["brightness"] = config.press.brightness;
  pressObject["durationMs"] = config.press.durationMs;
}

void beginConfigStorage() {
  EEPROM.begin(kEepromBytes);
}

bool loadConfig(Config& config) {
  PersistentRecord record{};
  EEPROM.get(0, record);
  if (record.magic != kStorageMagic || record.storageVersion != kStorageVersion ||
      record.recordSize != sizeof(PersistentRecord)) {
    return false;
  }
  const uint32_t crc = calculateCrc32(reinterpret_cast<const uint8_t*>(&record), offsetof(PersistentRecord, crc32));
  if (crc != record.crc32) return false;

  String error;
  if (!validateConfig(record.config, error)) return false;
  config = record.config;
  return true;
}

bool saveConfig(const Config& config) {
  String error;
  if (!validateConfig(config, error)) return false;

  PersistentRecord record{};
  record.magic = kStorageMagic;
  record.storageVersion = kStorageVersion;
  record.recordSize = sizeof(PersistentRecord);
  record.config = config;
  record.crc32 = calculateCrc32(reinterpret_cast<const uint8_t*>(&record), offsetof(PersistentRecord, crc32));
  EEPROM.put(0, record);
  return EEPROM.commit();
}

const char* ledModeName(LedMode mode) {
  return mode == LedMode::Press ? "press" : "always";
}

const char* alwaysPatternName(AlwaysPattern pattern) {
  switch (pattern) {
    case AlwaysPattern::Solid: return "solid";
    case AlwaysPattern::Breathe: return "breathe";
    case AlwaysPattern::Gradient: return "gradient";
    case AlwaysPattern::Rainbow:
    default: return "rainbow";
  }
}

const char* pressEffectName(PressEffect effect) {
  switch (effect) {
    case PressEffect::Flash: return "flash";
    case PressEffect::BlinkTwice: return "blink2";
    case PressEffect::Random: return "random";
    case PressEffect::RandomFade: return "randomFade";
    case PressEffect::Fade:
    default: return "fade";
  }
}

}  // namespace onekey
