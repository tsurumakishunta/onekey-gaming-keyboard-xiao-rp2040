#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <ArduinoJson.h>
#include <tusb.h>

#include "JisKeyboard.h"
#include "OneKeyConfig.h"

#ifndef PIN_NEOPIXEL
#error "Wrong board selected: PIN_NEOPIXEL is missing. Select Seeed XIAO RP2040."
#endif
#ifndef NEOPIXEL_POWER
#error "Wrong board selected: NEOPIXEL_POWER is missing. Select Seeed XIAO RP2040."
#endif

int usb_hid_poll_interval = 1;

namespace {

using onekey::AlwaysPattern;
using onekey::Config;
using onekey::LedMode;
using onekey::PressEffect;
using onekey::RgbColor;

constexpr uint8_t kButtonPin = D0;
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kLedFrameMs = 20;
constexpr uint32_t kKeyHoldMs = 8;
constexpr size_t kSerialLineCapacity = 768;
constexpr char kFirmwareVersion[] = "2.0.0";

Adafruit_NeoPixel pixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);
Config config;

struct ButtonState {
  bool rawReleased = false;
  bool stableReleased = false;
  bool armed = false;
  uint32_t rawChangedAtMs = 0;
};

struct TypingState {
  bool active = false;
  bool keyIsDown = false;
  size_t index = 0;
  uint32_t lastPressAtMs = 0;
  uint32_t nextActionAtMs = 0;
};

struct PressAnimationState {
  bool active = false;
  uint32_t startedAtMs = 0;
  RgbColor color = {0, 0, 0};
};

ButtonState button;
TypingState typing;
PressAnimationState pressAnimation;
uint32_t ledAnimationStartedAtMs = 0;
uint32_t lastLedFrameAtMs = 0;
char serialLine[kSerialLineCapacity];
size_t serialLineLength = 0;
bool serialLineOverflow = false;

bool elapsed(uint32_t now, uint32_t since, uint32_t duration) {
  return static_cast<uint32_t>(now - since) >= duration;
}

bool deadlineReached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

uint8_t blendChannel(uint8_t from, uint8_t to, uint32_t position, uint32_t duration) {
  if (duration == 0) return to;
  const uint32_t value = static_cast<uint32_t>(from) * (duration - position) +
                         static_cast<uint32_t>(to) * position;
  return static_cast<uint8_t>((value + duration / 2U) / duration);
}

RgbColor blendColor(const RgbColor& from, const RgbColor& to, uint32_t position, uint32_t duration) {
  return {
      blendChannel(from.red, to.red, position, duration),
      blendChannel(from.green, to.green, position, duration),
      blendChannel(from.blue, to.blue, position, duration),
  };
}

RgbColor wheelColor(uint16_t phase) {
  phase %= 1536;
  const uint8_t segment = static_cast<uint8_t>(phase / 256U);
  const uint8_t position = static_cast<uint8_t>(phase % 256U);
  switch (segment) {
    case 0: return {255, position, 0};
    case 1: return {static_cast<uint8_t>(255 - position), 255, 0};
    case 2: return {0, 255, position};
    case 3: return {0, static_cast<uint8_t>(255 - position), 255};
    case 4: return {position, 0, 255};
    default: return {255, 0, static_cast<uint8_t>(255 - position)};
  }
}

void showColor(const RgbColor& color, uint8_t brightnessPercent, uint8_t intensity = 255) {
  const uint32_t divisor = 100U * 255U;
  const uint8_t red = static_cast<uint8_t>((static_cast<uint32_t>(color.red) * brightnessPercent * intensity + divisor / 2U) / divisor);
  const uint8_t green = static_cast<uint8_t>((static_cast<uint32_t>(color.green) * brightnessPercent * intensity + divisor / 2U) / divisor);
  const uint8_t blue = static_cast<uint8_t>((static_cast<uint32_t>(color.blue) * brightnessPercent * intensity + divisor / 2U) / divisor);
  pixel.setPixelColor(0, red, green, blue);
  pixel.show();
}

void turnLedOff() {
  pixel.setPixelColor(0, 0);
  pixel.show();
}

void updateAlwaysLed(uint32_t now) {
  const uint32_t animationTime = now - ledAnimationStartedAtMs;
  switch (config.always.pattern) {
    case AlwaysPattern::Solid:
      showColor(config.always.color, config.always.brightness);
      break;
    case AlwaysPattern::Breathe: {
      const uint32_t halfCycle = config.always.speedMs;
      const uint32_t cycle = halfCycle * 2U;
      const uint32_t position = animationTime % cycle;
      const uint32_t triangle = position <= halfCycle ? position : cycle - position;
      const uint8_t intensity = static_cast<uint8_t>((triangle * 255U) / halfCycle);
      showColor(config.always.color, config.always.brightness, intensity);
      break;
    }
    case AlwaysPattern::Rainbow: {
      const uint32_t cycle = static_cast<uint32_t>(config.always.speedMs) * 6U;
      const uint16_t phase = static_cast<uint16_t>(((animationTime % cycle) * 1536U) / cycle);
      showColor(wheelColor(phase), config.always.brightness);
      break;
    }
    case AlwaysPattern::Gradient: {
      const RgbColor colors[3] = {
          config.always.color,
          {config.always.color.green, config.always.color.blue, config.always.color.red},
          {config.always.color.blue, config.always.color.red, config.always.color.green},
      };
      const uint32_t segmentDuration = config.always.speedMs;
      const uint8_t segment = static_cast<uint8_t>((animationTime / segmentDuration) % 3U);
      const uint8_t next = static_cast<uint8_t>((segment + 1U) % 3U);
      const uint32_t position = animationTime % segmentDuration;
      showColor(blendColor(colors[segment], colors[next], position, segmentDuration), config.always.brightness);
      break;
    }
  }
}

void startPressAnimation(uint32_t now) {
  pressAnimation.active = true;
  pressAnimation.startedAtMs = now;
  const bool randomColor = config.press.effect == PressEffect::Random ||
                           config.press.effect == PressEffect::RandomFade;
  pressAnimation.color = randomColor
      ? wheelColor(static_cast<uint16_t>(random(0, 1536)))
      : config.press.color;
}

void updatePressLed(uint32_t now) {
  if (!pressAnimation.active) {
    turnLedOff();
    return;
  }
  const uint32_t duration = config.press.durationMs;
  const uint32_t position = now - pressAnimation.startedAtMs;
  if (position >= duration) {
    pressAnimation.active = false;
    turnLedOff();
    return;
  }

  uint8_t intensity = 255;
  switch (config.press.effect) {
    case PressEffect::Fade:
    case PressEffect::RandomFade:
      intensity = static_cast<uint8_t>(((duration - position) * 255U) / duration);
      break;
    case PressEffect::BlinkTwice: {
      const uint8_t quarter = static_cast<uint8_t>((position * 4U) / duration);
      intensity = (quarter == 0 || quarter == 2) ? 255 : 0;
      break;
    }
    case PressEffect::Flash:
    case PressEffect::Random:
      break;
  }
  showColor(pressAnimation.color, config.press.brightness, intensity);
}

void updateLed(uint32_t now) {
  if (!elapsed(now, lastLedFrameAtMs, kLedFrameMs)) return;
  lastLedFrameAtMs = now;
  if (config.ledMode == LedMode::Always) updateAlwaysLed(now);
  else updatePressLed(now);
}

void stopTyping() {
  if (typing.keyIsDown) onekey::KeyboardJis.releaseAll();
  typing = {};
}

void startTyping(uint32_t now) {
  typing.active = true;
  typing.index = 0;
  typing.nextActionAtMs = now;
}

void updateTyping(uint32_t now, bool usbMounted) {
  if (!typing.active) return;
  if (!usbMounted) {
    stopTyping();
    return;
  }
  if (!deadlineReached(now, typing.nextActionAtMs)) return;

  if (typing.keyIsDown) {
    onekey::KeyboardJis.releaseAll();
    typing.keyIsDown = false;
    ++typing.index;
    if (config.macroText[typing.index] == '\0') {
      typing.active = false;
      return;
    }
    typing.nextActionAtMs = typing.lastPressAtMs + config.characterIntervalMs;
    if (deadlineReached(now, typing.nextActionAtMs)) typing.nextActionAtMs = now;
    return;
  }

  const char character = config.macroText[typing.index];
  if (character == '\0') {
    typing.active = false;
    return;
  }
  if (!onekey::KeyboardJis.pressAscii(character)) {
    typing.nextActionAtMs = now + 1U;
    return;
  }
  typing.keyIsDown = true;
  typing.lastPressAtMs = now;
  typing.nextActionAtMs = now + kKeyHoldMs;
}

void updateButton(uint32_t now, bool usbMounted) {
  const bool rawReleased = digitalRead(kButtonPin) == HIGH;
  if (rawReleased != button.rawReleased) {
    button.rawReleased = rawReleased;
    button.rawChangedAtMs = now;
  }

  const bool inputIsStable = elapsed(now, button.rawChangedAtMs, kDebounceMs);
  if (inputIsStable && button.stableReleased != button.rawReleased) {
    button.stableReleased = button.rawReleased;
    if (button.stableReleased) {
      button.armed = usbMounted && !typing.active;
    } else if (usbMounted && button.armed && !typing.active) {
      button.armed = false;
      startTyping(now);
      if (config.ledMode == LedMode::Press) startPressAnimation(now);
    } else {
      button.armed = false;
    }
  }

  if (!usbMounted) {
    button.armed = false;
    return;
  }
  if (inputIsStable && button.rawReleased && button.stableReleased && !typing.active) {
    button.armed = true;
  }
}

void sendResponse(JsonDocument& response) {
  serializeJson(response, Serial);
  Serial.println();
}

void sendError(const char* code, const String& detail = String()) {
  JsonDocument response;
  response["ok"] = false;
  response["error"] = code;
  if (detail.length() > 0) response["detail"] = detail;
  sendResponse(response);
}

void addDeviceInfo(JsonDocument& response) {
  response["device"] = "OneKey Studio";
  response["board"] = "XIAO RP2040";
  response["firmware"] = kFirmwareVersion;
  response["protocol"] = onekey::kProtocolVersion;
}

void applyConfig(const Config& nextConfig, uint32_t now) {
  stopTyping();
  config = nextConfig;
  pressAnimation = {};
  ledAnimationStartedAtMs = now;
  lastLedFrameAtMs = now - kLedFrameMs;
  turnLedOff();
}

void processCommand(const char* line, uint32_t now) {
  JsonDocument request;
  const DeserializationError parseError = deserializeJson(request, line);
  if (parseError) {
    sendError("invalid_json", parseError.c_str());
    return;
  }

  const char* command = request["command"] | "";
  if (strcmp(command, "hello") == 0) {
    JsonDocument response;
    response["ok"] = true;
    addDeviceInfo(response);
    sendResponse(response);
    return;
  }
  if (strcmp(command, "get") == 0) {
    JsonDocument response;
    response["ok"] = true;
    JsonObject target = response["config"].to<JsonObject>();
    onekey::encodeConfig(config, target);
    sendResponse(response);
    return;
  }
  if (strcmp(command, "set") == 0) {
    Config candidate{};
    String error;
    if (!onekey::decodeConfig(request["config"], candidate, error)) {
      sendError("invalid_config", error);
      return;
    }
    if (!onekey::saveConfig(candidate)) {
      sendError("storage_write_failed");
      return;
    }
    applyConfig(candidate, now);
    JsonDocument response;
    response["ok"] = true;
    JsonObject target = response["config"].to<JsonObject>();
    onekey::encodeConfig(config, target);
    sendResponse(response);
    return;
  }
  if (strcmp(command, "factoryReset") == 0) {
    const Config defaults = onekey::makeDefaultConfig();
    if (!onekey::saveConfig(defaults)) {
      sendError("storage_write_failed");
      return;
    }
    applyConfig(defaults, now);
    JsonDocument response;
    response["ok"] = true;
    JsonObject target = response["config"].to<JsonObject>();
    onekey::encodeConfig(config, target);
    sendResponse(response);
    return;
  }
  sendError("unknown_command");
}

void updateSerial(uint32_t now) {
  while (Serial.available() > 0) {
    const char character = static_cast<char>(Serial.read());
    if (character == '\r') continue;
    if (character == '\n') {
      if (serialLineOverflow) sendError("line_too_long");
      else if (serialLineLength > 0) {
        serialLine[serialLineLength] = '\0';
        processCommand(serialLine, now);
      }
      serialLineLength = 0;
      serialLineOverflow = false;
      continue;
    }
    if (serialLineOverflow) continue;
    if (serialLineLength + 1 >= kSerialLineCapacity) {
      serialLineOverflow = true;
      continue;
    }
    serialLine[serialLineLength++] = character;
  }
}

void turnOffStatusLed() {
#ifdef PIN_LED_R
  pinMode(PIN_LED_R, OUTPUT);
  digitalWrite(PIN_LED_R, HIGH);
#endif
#ifdef PIN_LED_G
  pinMode(PIN_LED_G, OUTPUT);
  digitalWrite(PIN_LED_G, HIGH);
#endif
#ifdef PIN_LED_B
  pinMode(PIN_LED_B, OUTPUT);
  digitalWrite(PIN_LED_B, HIGH);
#endif
}

}  // namespace

void setup() {
  pinMode(kButtonPin, INPUT_PULLUP);
  turnOffStatusLed();

  pixel.begin();
  pixel.clear();
  pinMode(NEOPIXEL_POWER, OUTPUT);
  digitalWrite(NEOPIXEL_POWER, HIGH);
  delay(10);
  pixel.setBrightness(255);
  pixel.show();

  Serial.begin(115200);
  onekey::KeyboardJis.begin();
  onekey::beginConfigStorage();
  if (!onekey::loadConfig(config)) {
    config = onekey::makeDefaultConfig();
    onekey::saveConfig(config);
  }

  randomSeed(rp2040.hwrand32());
  const uint32_t now = millis();
  button.rawReleased = digitalRead(kButtonPin) == HIGH;
  button.stableReleased = button.rawReleased;
  button.rawChangedAtMs = now;
  button.armed = false;
  ledAnimationStartedAtMs = now;
  lastLedFrameAtMs = now - kLedFrameMs;
}

void loop() {
  const uint32_t now = millis();
  const bool usbMounted = tud_mounted();
  updateSerial(now);
  updateButton(now, usbMounted);
  updateTyping(now, usbMounted);
  updateLed(now);
}
