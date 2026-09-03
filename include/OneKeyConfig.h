// このファイルは、OneKey本体へ保存する設定データと設定操作の公開仕様を定義します。
#pragma once  // 同じヘッダーファイルが複数回読み込まれても、定義が重複しないようにします。

#include <Arduino.h>      // String、size_t、固定幅整数型などArduinoの基本機能を使用します。
#include <ArduinoJson.h>  // Web画面と交換するJSON設定を読み書きする型を使用します。

namespace onekey {  // OneKey専用の設定型や関数を他のライブラリと区別する名前空間を開始します。

constexpr size_t kMaxMacroLength = 128;   // 保存できる入力文字列の最大長を128文字にします。
constexpr uint16_t kProtocolVersion = 1;  // Web画面とのUSB設定通信プロトコルの版を1にします。

enum class LedMode : uint8_t {  // LEDをいつ光らせるかを表す選択肢を定義します。
  Always = 0,                   // USB接続中にLEDを常時光らせる設定を表します。
  Press = 1,                    // キーを押したときだけLEDを光らせる設定を表します。
};                              // LedMode列挙型の定義をここで終了します。

enum class AlwaysPattern : uint8_t {  // 常時LEDで使用できる発光パターンを定義します。
  Solid = 0,                         // 指定した1色で点灯し続けるパターンを表します。
  Breathe = 1,                       // 指定色がゆっくり明滅するパターンを表します。
  Rainbow = 2,                       // 色相が連続的に変化するレインボーを表します。
  Gradient = 3,                      // 基準色から作った3色間を滑らかに移動するパターンを表します。
};                                   // AlwaysPattern列挙型の定義をここで終了します。

enum class PressEffect : uint8_t {  // 押下時LEDで使用できる発光エフェクトを定義します。
  Flash = 0,                        // 指定色で一定時間光る一瞬発光を表します。
  Fade = 1,                         // 指定色が徐々に暗くなるフェード発光を表します。
  BlinkTwice = 2,                   // 指定時間内に2回点滅するエフェクトを表します。
  Random = 3,                       // 押すたびに選んだランダム色で光るエフェクトを表します。
  RandomFade = 4,                   // 押すたびに選んだランダム色でフェードするエフェクトを表します。
};                                  // PressEffect列挙型の定義をここで終了します。

struct RgbColor {  // RGB LEDの1色分の赤・緑・青をまとめる構造体です。
  uint8_t red;     // 赤成分の明るさを0～255で保持します。
  uint8_t green;   // 緑成分の明るさを0～255で保持します。
  uint8_t blue;    // 青成分の明るさを0～255で保持します。
};                 // RgbColor構造体の定義をここで終了します。

struct AlwaysLedConfig {   // 常時LEDの設定項目をひとまとめにする構造体です。
  AlwaysPattern pattern;   // 使用する常時発光パターンを保持します。
  RgbColor color;          // 単色・明滅・グラデーションで使う基準色を保持します。
  uint8_t brightness;      // 最大明るさを0～100パーセントで保持します。
  uint16_t speedMs;        // 色や明るさが変化する基準時間をミリ秒で保持します。
};                         // AlwaysLedConfig構造体の定義をここで終了します。

struct PressLedConfig {  // キー押下時だけ光らせるLED設定をひとまとめにする構造体です。
  PressEffect effect;    // キーを押したときに再生する発光エフェクトを保持します。
  RgbColor color;        // 固定色を使うエフェクトの発光色を保持します。
  uint8_t brightness;    // 発光時の最大明るさを0～100パーセントで保持します。
  uint16_t durationMs;   // 1回の発光エフェクト全体の長さをミリ秒で保持します。
};                       // PressLedConfig構造体の定義をここで終了します。

struct Config {                                // 本体へ保存する全設定をひとまとめにする構造体です。
  char macroText[kMaxMacroLength + 1];         // 入力文字列と末尾のヌル文字を最大129バイトで保持します。
  uint16_t characterIntervalMs;                // 文字を1文字ずつ送る間隔をミリ秒で保持します。
  LedMode ledMode;                             // 常時発光と押下時発光のどちらを使用するか保持します。
  AlwaysLedConfig always;                      // 常時発光を選んだ場合に使用する設定を保持します。
  PressLedConfig press;                        // 押下時発光を選んだ場合に使用する設定を保持します。
};                                             // Config構造体の定義をここで終了します。

// 初回起動や設定破損時に使用する安全な初期設定を作る関数です。
Config makeDefaultConfig();  // 初期値をすべて設定したConfigを値として返します。

// Config内の全項目を検証し、問題があれば識別名をerrorへ格納する関数です。
bool validateConfig(const Config& config, String& error);  // すべて有効ならtrue、無効ならfalseを返します。

// Web画面から受信したJSONを検証しながらConfigへ変換する関数です。
bool decodeConfig(JsonVariantConst source, Config& config, String& error);  // 変換成功時だけconfigを書き換えます。

// ConfigをWeb画面へ返せるJSONオブジェクトへ変換する関数です。
void encodeConfig(const Config& config, JsonObject target);  // targetへ全設定項目を書き込みます。

// フラッシュ上のEEPROMエミュレーション領域を初期化する関数です。
void beginConfigStorage();  // 設定データを読み書きできる状態にします。

// フラッシュから設定を読み、形式・CRC・内容が正しければConfigへ格納する関数です。
bool loadConfig(Config& config);  // 正常な保存データを読み込めた場合だけtrueを返します。

// 検証済み設定をCRC付きレコードとしてフラッシュへ保存する関数です。
bool saveConfig(const Config& config);  // フラッシュへの確定書き込みが成功した場合だけtrueを返します。

// LED動作タイミングをUSB設定プロトコルで使う文字列へ変換する関数です。
const char* ledModeName(LedMode mode);  // alwaysまたはpressの固定文字列を返します。

// 常時発光パターンをUSB設定プロトコルで使う文字列へ変換する関数です。
const char* alwaysPatternName(AlwaysPattern pattern);  // パターンに対応する固定文字列を返します。

// 押下時発光エフェクトをUSB設定プロトコルで使う文字列へ変換する関数です。
const char* pressEffectName(PressEffect effect);  // エフェクトに対応する固定文字列を返します。

}  // OneKey専用の名前空間をここで終了します。
