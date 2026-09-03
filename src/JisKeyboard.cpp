#include "JisKeyboard.h"

#include <Keyboard.h>
#include <RP2040USB.h>
#include <tusb.h>
#include <class/hid/hid.h>
#include <class/hid/hid_device.h>

namespace onekey {
namespace {

constexpr uint8_t kShift = KEYBOARD_MODIFIER_LEFTSHIFT;

JisKeyStroke stroke(uint8_t keycode, bool shifted = false) {
  return {shifted ? kShift : static_cast<uint8_t>(0), keycode};
}

}  // namespace

void JisKeyboard::begin() {
  // Referencing the Arduino-Pico Keyboard object installs its HID descriptor.
  Keyboard.begin();
  releaseAll();
}

bool JisKeyboard::mapAscii(char character, JisKeyStroke& result) {
  const uint8_t value = static_cast<uint8_t>(character);

  if (value >= 'a' && value <= 'z') {
    result = stroke(static_cast<uint8_t>(HID_KEY_A + value - 'a'));
    return true;
  }
  if (value >= 'A' && value <= 'Z') {
    result = stroke(static_cast<uint8_t>(HID_KEY_A + value - 'A'), true);
    return true;
  }
  if (value >= '1' && value <= '9') {
    result = stroke(static_cast<uint8_t>(HID_KEY_1 + value - '1'));
    return true;
  }
  if (value == '0') {
    result = stroke(HID_KEY_0);
    return true;
  }

  switch (value) {
    case ' ': result = stroke(HID_KEY_SPACE); break;
    case '!': result = stroke(HID_KEY_1, true); break;
    case '"': result = stroke(HID_KEY_2, true); break;
    case '#': result = stroke(HID_KEY_3, true); break;
    case '$': result = stroke(HID_KEY_4, true); break;
    case '%': result = stroke(HID_KEY_5, true); break;
    case '&': result = stroke(HID_KEY_6, true); break;
    case '\'': result = stroke(HID_KEY_7, true); break;
    case '(': result = stroke(HID_KEY_8, true); break;
    case ')': result = stroke(HID_KEY_9, true); break;
    case '*': result = stroke(HID_KEY_APOSTROPHE, true); break;
    case '+': result = stroke(HID_KEY_SEMICOLON, true); break;
    case ',': result = stroke(HID_KEY_COMMA); break;
    case '-': result = stroke(HID_KEY_MINUS); break;
    case '.': result = stroke(HID_KEY_PERIOD); break;
    case '/': result = stroke(HID_KEY_SLASH); break;
    case ':': result = stroke(HID_KEY_APOSTROPHE); break;
    case ';': result = stroke(HID_KEY_SEMICOLON); break;
    case '<': result = stroke(HID_KEY_COMMA, true); break;
    case '=': result = stroke(HID_KEY_MINUS, true); break;
    case '>': result = stroke(HID_KEY_PERIOD, true); break;
    case '?': result = stroke(HID_KEY_SLASH, true); break;
    case '@': result = stroke(HID_KEY_BRACKET_LEFT); break;
    case '[': result = stroke(HID_KEY_BRACKET_RIGHT); break;
    case '\\': result = stroke(HID_KEY_KANJI1); break;
    case ']': result = stroke(HID_KEY_EUROPE_1); break;
    case '^': result = stroke(HID_KEY_EQUAL); break;
    case '_': result = stroke(HID_KEY_KANJI1, true); break;
    case '`': result = stroke(HID_KEY_BRACKET_LEFT, true); break;
    case '{': result = stroke(HID_KEY_BRACKET_RIGHT, true); break;
    case '|': result = stroke(HID_KEY_KANJI3, true); break;
    case '}': result = stroke(HID_KEY_EUROPE_1, true); break;
    case '~': result = stroke(HID_KEY_EQUAL, true); break;
    default: return false;
  }
  return true;
}

bool JisKeyboard::sendReport(uint8_t modifier, uint8_t keycode) {
  uint8_t keycodes[6] = {keycode, 0, 0, 0, 0, 0};
  CoreMutex lock(&__usb_mutex);
  tud_task();
  if (!__USBHIDReady()) return false;
  const bool sent = tud_hid_keyboard_report(__USBGetKeyboardReportID(), modifier, keycodes);
  tud_task();
  return sent;
}

bool JisKeyboard::pressAscii(char character) {
  JisKeyStroke key{};
  return mapAscii(character, key) && sendReport(key.modifier, key.keycode);
}

void JisKeyboard::releaseAll() {
  sendReport(0, 0);
}

JisKeyboard KeyboardJis;

}  // namespace onekey
