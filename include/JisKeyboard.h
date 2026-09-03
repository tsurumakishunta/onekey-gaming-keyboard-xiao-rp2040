#pragma once

#include <Arduino.h>

namespace onekey {

struct JisKeyStroke {
  uint8_t modifier;
  uint8_t keycode;
};

class JisKeyboard {
 public:
  void begin();
  bool pressAscii(char character);
  void releaseAll();
  static bool mapAscii(char character, JisKeyStroke& stroke);

 private:
  bool sendReport(uint8_t modifier, uint8_t keycode);
};

extern JisKeyboard KeyboardJis;

}  // namespace onekey
