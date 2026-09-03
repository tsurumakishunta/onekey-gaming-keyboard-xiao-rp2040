// このファイルは、印字可能なASCII文字を日本語JIS配列のUSB HID入力として送信します。
#include "JisKeyboard.h"  // JISキーボードクラスとキー変換結果の型定義を読み込みます。

#include <Keyboard.h>              // Arduino-Pico標準キーボードのHID記述子を登録するために使用します。
#include <RP2040USB.h>             // RP2040のUSB排他制御とキーボードReport ID取得機能を使用します。
#include <tusb.h>                  // TinyUSBのタスク処理とHIDレポート送信機能を使用します。
#include <class/hid/hid.h>         // USB HID Usage IDや修飾キー定数を使用します。
#include <class/hid/hid_device.h>  // HIDデバイス側からキーボードレポートを送る関数を使用します。

namespace onekey {  // OneKey専用のJISキーボード機能をまとめる名前空間を開始します。
namespace {         // このファイル内だけで使用する補助定数と関数をまとめます。

constexpr uint8_t kShift = KEYBOARD_MODIFIER_LEFTSHIFT;  // 大文字や記号で使う左Shiftの修飾ビットを定義します。

// USB HIDキーコードとShiftの有無から、JISキー送信用データを作る補助関数です。
JisKeyStroke stroke(uint8_t keycode, bool shifted = false) {                 // キーコードと省略可能なShift指定を受け取ります。
  return {shifted ? kShift : static_cast<uint8_t>(0), keycode};             // Shiftビットと通常キーを1組にして返します。
}                                                                            // stroke関数をここで終了します。

}  // このファイル内だけで使う無名namespaceをここで終了します。

// Arduino-PicoのHIDキーボード記述子を登録し、全キーを解放状態へ初期化するメソッドです。
void JisKeyboard::begin() {  // JISキーボード送信機能の初期化を開始します。
  Keyboard.begin();          // 標準Keyboardオブジェクトを参照してUSB HIDキーボード記述子を登録します。
  releaseAll();              // 起動時に押されたままのキーがないことをUSBホストへ通知します。
}                            // beginメソッドをここで終了します。

// 印字可能なASCII文字を、日本語JIS配列で同じ文字になるキー操作へ変換するメソッドです。
bool JisKeyboard::mapAscii(char character, JisKeyStroke& result) {  // 変換する1文字と結果の格納先を受け取ります。
  const uint8_t value = static_cast<uint8_t>(character);            // 符号の影響を避けて文字コードを0～255の値として扱います。

  if (value >= 'a' && value <= 'z') {                                          // 小文字の英字かどうかを確認します。
    result = stroke(static_cast<uint8_t>(HID_KEY_A + value - 'a'));             // Aキーからの差分を使って対応する英字キーを求めます。
    return true;                                                               // 小文字の変換に成功したことを返します。
  }                                                                            // 小文字に対する処理をここで終了します。
  if (value >= 'A' && value <= 'Z') {                                          // 大文字の英字かどうかを確認します。
    result = stroke(static_cast<uint8_t>(HID_KEY_A + value - 'A'), true);       // 対応する英字キーへShiftを加えます。
    return true;                                                               // 大文字の変換に成功したことを返します。
  }                                                                            // 大文字に対する処理をここで終了します。
  if (value >= '1' && value <= '9') {                                          // 1～9の数字かどうかを確認します。
    result = stroke(static_cast<uint8_t>(HID_KEY_1 + value - '1'));             // 1キーからの差分を使って対応する数字キーを求めます。
    return true;                                                               // 1～9の変換に成功したことを返します。
  }                                                                            // 1～9に対する処理をここで終了します。
  if (value == '0') {                                                          // 数字の0かどうかを確認します。
    result = stroke(HID_KEY_0);                                                // JIS配列の0キーを修飾キーなしで設定します。
    return true;                                                               // 0の変換に成功したことを返します。
  }                                                                            // 0に対する処理をここで終了します。

  switch (value) {                                                             // 英数字以外の半角記号を1文字ずつJISキーへ割り当てます。
    case ' ': result = stroke(HID_KEY_SPACE); break;                           // 半角スペースはSpaceキーとして送ります。
    case '!': result = stroke(HID_KEY_1, true); break;                         // !はJIS配列のShift+1として送ります。
    case '"': result = stroke(HID_KEY_2, true); break;                         // ダブルクォートはJIS配列のShift+2として送ります。
    case '#': result = stroke(HID_KEY_3, true); break;                         // #はJIS配列のShift+3として送ります。
    case '$': result = stroke(HID_KEY_4, true); break;                         // $はJIS配列のShift+4として送ります。
    case '%': result = stroke(HID_KEY_5, true); break;                         // %はJIS配列のShift+5として送ります。
    case '&': result = stroke(HID_KEY_6, true); break;                         // &はJIS配列のShift+6として送ります。
    case '\'': result = stroke(HID_KEY_7, true); break;                       // シングルクォートはJIS配列のShift+7として送ります。
    case '(': result = stroke(HID_KEY_8, true); break;                         // (はJIS配列のShift+8として送ります。
    case ')': result = stroke(HID_KEY_9, true); break;                         // )はJIS配列のShift+9として送ります。
    case '*': result = stroke(HID_KEY_APOSTROPHE, true); break;                // *はJIS配列のShift+コロン位置として送ります。
    case '+': result = stroke(HID_KEY_SEMICOLON, true); break;                 // +はJIS配列のShift+セミコロン位置として送ります。
    case ',': result = stroke(HID_KEY_COMMA); break;                           // ,はJIS配列のカンマキーとして送ります。
    case '-': result = stroke(HID_KEY_MINUS); break;                           // -はJIS配列のマイナスキーとして送ります。
    case '.': result = stroke(HID_KEY_PERIOD); break;                          // .はJIS配列のピリオドキーとして送ります。
    case '/': result = stroke(HID_KEY_SLASH); break;                           // /はJIS配列のスラッシュキーとして送ります。
    case ':': result = stroke(HID_KEY_APOSTROPHE); break;                      // :はJIS配列のコロン位置として送ります。
    case ';': result = stroke(HID_KEY_SEMICOLON); break;                       // ;はJIS配列のセミコロン位置として送ります。
    case '<': result = stroke(HID_KEY_COMMA, true); break;                     // <はJIS配列のShift+カンマとして送ります。
    case '=': result = stroke(HID_KEY_MINUS, true); break;                     // =はJIS配列のShift+マイナスとして送ります。
    case '>': result = stroke(HID_KEY_PERIOD, true); break;                    // >はJIS配列のShift+ピリオドとして送ります。
    case '?': result = stroke(HID_KEY_SLASH, true); break;                     // ?はJIS配列のShift+スラッシュとして送ります。
    case '@': result = stroke(HID_KEY_BRACKET_LEFT); break;                    // @はJIS配列のアットマーク位置として送ります。
    case '[': result = stroke(HID_KEY_BRACKET_RIGHT); break;                   // [はJIS配列の左角括弧位置として送ります。
    case '\\': result = stroke(HID_KEY_KANJI1); break;                       // バックスラッシュはJIS配列のろキー位置として送ります。
    case ']': result = stroke(HID_KEY_EUROPE_1); break;                        // ]はJIS配列の右角括弧位置として送ります。
    case '^': result = stroke(HID_KEY_EQUAL); break;                           // ^はJIS配列のキャレット位置として送ります。
    case '_': result = stroke(HID_KEY_KANJI1, true); break;                    // _はJIS配列のShift+ろキーとして送ります。
    case '`': result = stroke(HID_KEY_BRACKET_LEFT, true); break;              // `はJIS配列のShift+アットマーク位置として送ります。
    case '{': result = stroke(HID_KEY_BRACKET_RIGHT, true); break;             // {はJIS配列のShift+左角括弧位置として送ります。
    case '|': result = stroke(HID_KEY_KANJI3, true); break;                    // |はJIS配列のShift+円記号位置として送ります。
    case '}': result = stroke(HID_KEY_EUROPE_1, true); break;                  // }はJIS配列のShift+右角括弧位置として送ります。
    case '~': result = stroke(HID_KEY_EQUAL, true); break;                     // ~はJIS配列のShift+キャレット位置として送ります。
    default: return false;                                                     // 対応表にない文字は送信できないためfalseを返します。
  }                                                                            // 記号ごとのJISキー割り当てをここで終了します。
  return true;                                                                 // 対応する記号を設定できたことを返します。
}                                                                              // mapAsciiメソッドをここで終了します。

// 修飾キーと通常キーをTinyUSBのキーボードレポートとして安全に送信するメソッドです。
bool JisKeyboard::sendReport(uint8_t modifier, uint8_t keycode) {                     // 送信する修飾ビットとキーコードを受け取ります。
  uint8_t keycodes[6] = {keycode, 0, 0, 0, 0, 0};                                    // 6キー分の配列先頭に今回の1キーだけを設定します。
  CoreMutex lock(&__usb_mutex);                                                       // USB処理を排他ロックして別処理との同時アクセスを防ぎます。
  tud_task();                                                                         // 送信前にTinyUSBの保留中タスクを処理します。
  if (!__USBHIDReady()) return false;                                                 // HIDがまだ送信可能でなければ何も送らずfalseを返します。
  const bool sent = tud_hid_keyboard_report(__USBGetKeyboardReportID(), modifier, keycodes);  // 現在のReport IDでキー状態を送ります。
  tud_task();                                                                         // 送信直後にもTinyUSBタスクを進めてデータ転送を促します。
  return sent;                                                                        // TinyUSBがレポートを受け付けたか呼び出し元へ返します。
}                                                                                     // sendReportメソッドをここで終了します。

// ASCII文字をJISキーへ変換し、対応するキー押下レポートを送信するメソッドです。
bool JisKeyboard::pressAscii(char character) {                                   // 送信したいASCII文字を1文字受け取ります。
  JisKeyStroke key{};                                                            // 変換後の修飾キーと通常キーを入れる領域を0で初期化します。
  return mapAscii(character, key) && sendReport(key.modifier, key.keycode);       // 変換と送信が両方成功した場合だけtrueを返します。
}                                                                                 // pressAsciiメソッドをここで終了します。

// USBホストへ全キー解放レポートを送り、キーが押されたままになることを防ぐメソッドです。
void JisKeyboard::releaseAll() {  // 修飾キーと通常キーをすべて離す処理を開始します。
  sendReport(0, 0);                // 修飾ビット0・キーコード0の空レポートを送ります。
}                                  // releaseAllメソッドをここで終了します。

JisKeyboard KeyboardJis;  // プログラム全体で共有するJISキーボード送信オブジェクトを1つ生成します。

}  // OneKey専用の名前空間をここで終了します。
