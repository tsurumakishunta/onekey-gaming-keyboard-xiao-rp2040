// このファイルは、Web設定の検証・JSON変換・フラッシュへの永続保存を担当します。
#include "OneKeyConfig.h"  // 設定構造体、列挙型、公開関数の宣言を読み込みます。

#include <EEPROM.h>  // RP2040のフラッシュをEEPROMのように読み書きする機能を使用します。
#include <stddef.h>  // 構造体内のメンバー位置を求めるoffsetofを使用します。
#include <string.h>  // strlen、strcmp、strcpy、memcpyなどの文字列操作を使用します。

namespace onekey {  // OneKey専用の設定処理をまとめる名前空間を開始します。
namespace {         // このファイル内だけで使う保存形式と補助関数をまとめます。

constexpr uint32_t kStorageMagic = 0x4F4E454BUL;  // 保存領域がOneKey設定だと識別する4バイト値「ONEK」を定義します。
constexpr uint16_t kStorageVersion = 1;           // フラッシュ内の保存形式バージョンを1にします。
constexpr size_t kEepromBytes = 512;              // EEPROMエミュレーションで確保する領域を512バイトにします。

struct PersistentRecord {      // フラッシュへ一括保存するレコード形式を定義します。
  uint32_t magic;              // OneKeyの保存データか判定する識別値を保持します。
  uint16_t storageVersion;     // 将来の保存形式変更を判別するバージョンを保持します。
  uint16_t recordSize;         // 構造体サイズが書き込み時と一致するか確認する値を保持します。
  Config config;               // 実際に利用する文字入力とLEDの全設定を保持します。
  uint32_t crc32;              // 直前までの全バイトから計算した破損検出値を保持します。
};                             // PersistentRecord構造体の定義をここで終了します。

static_assert(sizeof(PersistentRecord) <= kEepromBytes, "Configuration does not fit in EEPROM emulation");  // 保存形式が確保領域を超えた場合はビルドを中止します。

// 指定されたバイト列から、保存データの破損検出に使うCRC32を計算する関数です。
uint32_t calculateCrc32(const uint8_t* data, size_t length) {                  // データ先頭と計算するバイト数を受け取ります。
  uint32_t crc = 0xFFFFFFFFUL;                                                // CRC32の標準的な初期値ですべてのビットを1にします。
  for (size_t index = 0; index < length; ++index) {                           // 指定された全バイトを先頭から順番に処理します。
    crc ^= data[index];                                                       // 現在の1バイトをCRCの下位側へ排他的論理和で取り込みます。
    for (uint8_t bit = 0; bit < 8; ++bit) {                                  // 1バイトに含まれる8ビットを1ビットずつ処理します。
      crc = (crc >> 1U) ^ (0xEDB88320UL & (0U - (crc & 1U)));                 // 反転CRC32多項式を使い、分岐なしで次の値を計算します。
    }                                                                          // 現在の1バイトに対する8ビット処理をここで終了します。
  }                                                                            // 指定された全バイトの処理をここで終了します。
  return ~crc;                                                                 // 最後に全ビットを反転したCRC32を返します。
}                                                                              // calculateCrc32関数をここで終了します。

// 文字列が終端されているかを最大長の範囲内で安全に確認しながら長さを求める関数です。
size_t boundedTextLength(const char* text) {                                   // 必ずConfig内配列を指す文字列先頭を受け取ります。
  size_t length = 0;                                                           // まだ1文字も確認していないため長さを0から始めます。
  while (length <= kMaxMacroLength && text[length] != '\0') {                 // 最大長+終端位置まで、ヌル文字が現れるか確認します。
    ++length;                                                                  // 通常の文字を1つ確認するたびに長さを増やします。
  }                                                                            // 終端または許容範囲の末尾へ達したら確認を終了します。
  return length;                                                               // 求めた長さを返し、最大長超過時は129になります。
}                                                                              // boundedTextLength関数をここで終了します。

// Web画面で選択可能な文字入力間隔かどうかを判定する関数です。
bool isAllowedInterval(uint16_t intervalMs) {                                  // 判定する入力間隔をミリ秒で受け取ります。
  return intervalMs == 10 || intervalMs == 30 || intervalMs == 50 || intervalMs == 100;  // 4つの許可値のいずれかならtrueを返します。
}                                                                              // isAllowedInterval関数をここで終了します。

// JSON内のLED動作文字列を内部のLedMode列挙値へ変換する関数です。
bool parseLedMode(const char* value, LedMode& result) {             // 受信文字列と変換結果の格納先を受け取ります。
  if (value && strcmp(value, "always") == 0) {                    // 文字列が存在し、常時発光を表すalwaysか確認します。
    result = LedMode::Always;                                      // 内部値を常時発光モードに設定します。
    return true;                                                   // 有効な文字列を変換できたことを返します。
  }                                                                // alwaysに対する処理をここで終了します。
  if (value && strcmp(value, "press") == 0) {                     // 文字列が存在し、押下時発光を表すpressか確認します。
    result = LedMode::Press;                                       // 内部値を押下時発光モードに設定します。
    return true;                                                   // 有効な文字列を変換できたことを返します。
  }                                                                // pressに対する処理をここで終了します。
  return false;                                                    // どちらにも一致しない値は無効としてfalseを返します。
}                                                                  // parseLedMode関数をここで終了します。

// JSON内の常時発光パターン名を内部のAlwaysPattern列挙値へ変換する関数です。
bool parseAlwaysPattern(const char* value, AlwaysPattern& result) {                         // 受信文字列と変換結果の格納先を受け取ります。
  if (value && strcmp(value, "solid") == 0) result = AlwaysPattern::Solid;                 // solidなら単色点灯を設定します。
  else if (value && strcmp(value, "breathe") == 0) result = AlwaysPattern::Breathe;        // breatheならゆっくり明滅を設定します。
  else if (value && strcmp(value, "rainbow") == 0) result = AlwaysPattern::Rainbow;        // rainbowなら色相変化を設定します。
  else if (value && strcmp(value, "gradient") == 0) result = AlwaysPattern::Gradient;      // gradientなら3色グラデーションを設定します。
  else return false;                                                                         // 既知の名前に一致しなければ無効としてfalseを返します。
  return true;                                                                               // 有効なパターン名を変換できたことを返します。
}                                                                                            // parseAlwaysPattern関数をここで終了します。

// JSON内の押下時エフェクト名を内部のPressEffect列挙値へ変換する関数です。
bool parsePressEffect(const char* value, PressEffect& result) {                         // 受信文字列と変換結果の格納先を受け取ります。
  if (value && strcmp(value, "flash") == 0) result = PressEffect::Flash;               // flashなら一瞬発光を設定します。
  else if (value && strcmp(value, "fade") == 0) result = PressEffect::Fade;            // fadeなら固定色フェードを設定します。
  else if (value && strcmp(value, "blink2") == 0) result = PressEffect::BlinkTwice;    // blink2なら2回点滅を設定します。
  else if (value && strcmp(value, "random") == 0) result = PressEffect::Random;        // randomならランダム色の一瞬発光を設定します。
  else if (value && strcmp(value, "randomFade") == 0) result = PressEffect::RandomFade;  // randomFadeならランダム色フェードを設定します。
  else return false;                                                                     // 既知の名前に一致しなければ無効としてfalseを返します。
  return true;                                                                           // 有効なエフェクト名を変換できたことを返します。
}                                                                                        // parsePressEffect関数をここで終了します。

// 16進数を表すASCII文字1文字を0～15の数値へ変換する関数です。
uint8_t hexDigit(char character) {                                                                // 変換する0～9・a～f・A～Fの候補を受け取ります。
  if (character >= '0' && character <= '9') return static_cast<uint8_t>(character - '0');          // 数字なら'0'からの差を返します。
  if (character >= 'a' && character <= 'f') return static_cast<uint8_t>(character - 'a' + 10);     // 小文字a～fなら10～15へ変換します。
  if (character >= 'A' && character <= 'F') return static_cast<uint8_t>(character - 'A' + 10);     // 大文字A～Fなら10～15へ変換します。
  return 0xFF;                                                                                    // 16進数でない文字はエラーを示す255を返します。
}                                                                                                 // hexDigit関数をここで終了します。

// 「#RRGGBB」形式の色文字列を3つの数値からなるRgbColorへ変換する関数です。
bool parseColor(const char* value, RgbColor& color) {                                      // 色文字列と変換結果の格納先を受け取ります。
  if (!value || strlen(value) != 7 || value[0] != '#') return false;                       // 未指定・長さ違い・#なしは無効として拒否します。
  uint8_t digits[6];                                                                       // 6桁の16進数をそれぞれ数値化して保持する配列を用意します。
  for (uint8_t index = 0; index < 6; ++index) {                                            // RRGGBBの6文字を先頭から順に変換します。
    digits[index] = hexDigit(value[index + 1]);                                             // #の次から1文字ずつ0～15の数値へ変換します。
    if (digits[index] == 0xFF) return false;                                                // 16進数以外が1文字でもあれば色全体を拒否します。
  }                                                                                        // 6桁すべての変換をここで終了します。
  color.red = static_cast<uint8_t>((digits[0] << 4U) | digits[1]);                         // 上位桁と下位桁を結合して赤成分を作ります。
  color.green = static_cast<uint8_t>((digits[2] << 4U) | digits[3]);                       // 上位桁と下位桁を結合して緑成分を作ります。
  color.blue = static_cast<uint8_t>((digits[4] << 4U) | digits[5]);                        // 上位桁と下位桁を結合して青成分を作ります。
  return true;                                                                             // 有効な色を変換できたことを返します。
}                                                                                          // parseColor関数をここで終了します。

// RgbColorをWeb画面へ返す「#RRGGBB」形式の大文字文字列へ変換する関数です。
void colorToText(const RgbColor& color, char output[8]) {                                   // 変換する色と8バイトの出力領域を受け取ります。
  snprintf(output, 8, "#%02X%02X%02X", color.red, color.green, color.blue);                // 各色を必ず2桁の大文字16進数として整形します。
}                                                                                           // colorToText関数をここで終了します。

// JSONから受け取った入力文字列を長さ確認後にConfigの固定長配列へコピーする関数です。
bool copyMacroText(const char* source, char destination[kMaxMacroLength + 1]) {             // コピー元と最大129バイトのコピー先を受け取ります。
  if (!source) return false;                                                                // text項目が存在しなければ無効として拒否します。
  const size_t length = strlen(source);                                                     // 受信したUTF-8バイト列の長さを求めます。
  if (length == 0 || length > kMaxMacroLength) return false;                                // 空文字または128バイト超過を拒否します。
  memcpy(destination, source, length + 1);                                                  // 文字本体と末尾のヌル文字をまとめてコピーします。
  return true;                                                                             // 安全にコピーできたことを返します。
}                                                                                          // copyMacroText関数をここで終了します。

}  // このファイル内だけで使う無名namespaceをここで終了します。

// 初回起動・保存データ破損・初期化操作で使用する既定設定を作る関数です。
Config makeDefaultConfig() {                                      // 全項目を初期値で埋めた設定を作り始めます。
  Config config{};                                                // 構造体全体を0で初期化し、余白を含めて決定的な状態にします。
  strcpy(config.macroText, "arigatou");                          // 初期の入力文字列をarigatouにします。
  config.characterIntervalMs = 30;                                // 1文字ごとの送信間隔を30ミリ秒にします。
  config.ledMode = LedMode::Always;                               // 初期LED動作を常時発光にします。
  config.always.pattern = AlwaysPattern::Rainbow;                 // 常時発光の初期パターンをレインボーにします。
  config.always.color = {0x76, 0x6C, 0xFF};                       // 常時発光の基準色を紫色#766CFFにします。
  config.always.brightness = 100;                                 // 常時発光の初期明るさを100パーセントにします。
  config.always.speedMs = 750;                                    // 色変化の基準時間を750ミリ秒にします。
  config.press.effect = PressEffect::Fade;                         // 押下時の初期エフェクトをフェード発光にします。
  config.press.color = {0xFF, 0x78, 0xC9};                        // 押下時の初期色をピンク#FF78C9にします。
  config.press.brightness = 100;                                  // 押下時発光の初期明るさを100パーセントにします。
  config.press.durationMs = 300;                                  // 押下時エフェクトの初期時間を300ミリ秒にします。
  return config;                                                   // 作成した既定設定を呼び出し元へ返します。
}                                                                  // makeDefaultConfig関数をここで終了します。

// 本体で使用する前にConfigの全文字・数値・列挙値を検証する関数です。
bool validateConfig(const Config& config, String& error) {                                            // 検証対象とエラー識別名の格納先を受け取ります。
  const size_t macroLength = boundedTextLength(config.macroText);                                     // 文字列が配列内で終端されているか確認しながら長さを求めます。
  if (macroLength == 0 || macroLength > kMaxMacroLength) {                                            // 空文字または終端なしの長すぎる文字列か確認します。
    error = "macro_length";                                                                          // 文字列長エラーの識別名を設定します。
    return false;                                                                                     // 無効な設定として直ちに検証を終了します。
  }                                                                                                  // 文字列長の確認をここで終了します。
  for (size_t index = 0; index < macroLength; ++index) {                                              // 入力文字列の全バイトを先頭から検査します。
    const uint8_t character = static_cast<uint8_t>(config.macroText[index]);                           // 符号の影響を避けて現在の文字を0～255で取得します。
    if (character < 0x20 || character > 0x7E) {                                                       // 印字可能な半角ASCII範囲外か確認します。
      error = "macro_ascii";                                                                          // 日本語・全角・制御文字を示すASCIIエラーを設定します。
      return false;                                                                                    // 使用できない文字があるため検証を終了します。
    }                                                                                                 // 現在の1文字に対する範囲確認をここで終了します。
  }                                                                                                   // 入力文字列全体の検査をここで終了します。
  if (!isAllowedInterval(config.characterIntervalMs)) {                                               // 入力間隔が画面で許可した4値のどれか確認します。
    error = "interval";                                                                               // 入力間隔エラーの識別名を設定します。
    return false;                                                                                      // 許可されない間隔のため検証を終了します。
  }                                                                                                   // 入力間隔の確認をここで終了します。
  if (config.ledMode != LedMode::Always && config.ledMode != LedMode::Press) {                         // LEDモードが定義済みの2値か確認します。
    error = "led_mode";                                                                               // LEDモードエラーの識別名を設定します。
    return false;                                                                                      // 不明な列挙値のため検証を終了します。
  }                                                                                                   // LEDモードの確認をここで終了します。
  if (static_cast<uint8_t>(config.always.pattern) > static_cast<uint8_t>(AlwaysPattern::Gradient)) {   // 常時パターンが定義範囲内か確認します。
    error = "always_pattern";                                                                         // 常時パターンエラーの識別名を設定します。
    return false;                                                                                      // 不明なパターンのため検証を終了します。
  }                                                                                                   // 常時パターンの確認をここで終了します。
  if (config.always.brightness > 100) {                                                                // 常時発光の明るさが100パーセントを超えていないか確認します。
    error = "always_brightness";                                                                      // 常時明るさエラーの識別名を設定します。
    return false;                                                                                      // 許可範囲外のため検証を終了します。
  }                                                                                                   // 常時明るさの確認をここで終了します。
  if (config.always.speedMs < 200 || config.always.speedMs > 2400 || config.always.speedMs % 50 != 0) {  // 速度が200～2400msかつ50ms刻みか確認します。
    error = "always_speed";                                                                           // 常時アニメーション速度エラーを設定します。
    return false;                                                                                      // 許可範囲または刻みと異なるため検証を終了します。
  }                                                                                                   // 常時アニメーション速度の確認をここで終了します。
  if (static_cast<uint8_t>(config.press.effect) > static_cast<uint8_t>(PressEffect::RandomFade)) {     // 押下時エフェクトが定義範囲内か確認します。
    error = "press_effect";                                                                            // 押下時エフェクトエラーの識別名を設定します。
    return false;                                                                                      // 不明なエフェクトのため検証を終了します。
  }                                                                                                   // 押下時エフェクトの確認をここで終了します。
  if (config.press.brightness > 100) {                                                                 // 押下時の明るさが100パーセントを超えていないか確認します。
    error = "press_brightness";                                                                        // 押下時明るさエラーの識別名を設定します。
    return false;                                                                                      // 許可範囲外のため検証を終了します。
  }                                                                                                   // 押下時明るさの確認をここで終了します。
  if (config.press.durationMs < 50 || config.press.durationMs > 1500 || config.press.durationMs % 50 != 0) {  // 時間が50～1500msかつ50ms刻みか確認します。
    error = "press_duration";                                                                         // 押下時発光時間エラーの識別名を設定します。
    return false;                                                                                      // 許可範囲または刻みと異なるため検証を終了します。
  }                                                                                                   // 押下時発光時間の確認をここで終了します。
  error = "";                                                                                         // 以前のエラー文字列が残らないよう空にします。
  return true;                                                                                        // 全項目が安全な設定であることを返します。
}                                                                                                     // validateConfig関数をここで終了します。

// Web画面から受信したJSON設定を型・範囲とも検証し、内部Configへ変換する関数です。
bool decodeConfig(JsonVariantConst source, Config& config, String& error) {                  // JSON値、成功時の格納先、エラー識別名の格納先を受け取ります。
  if (!source.is<JsonObjectConst>()) {                                                       // config項目がJSONオブジェクトか確認します。
    error = "config_object";                                                                // オブジェクト形式でないことを示すエラーを設定します。
    return false;                                                                            // 必要な項目を読めないため変換を終了します。
  }                                                                                          // JSONオブジェクト形式の確認をここで終了します。

  const JsonObjectConst object = source.as<JsonObjectConst>();                               // 受信値を読み取り専用JSONオブジェクトとして取得します。
  const JsonObjectConst alwaysObject = object["always"].as<JsonObjectConst>();               // 常時LED設定の子オブジェクトを取得します。
  const JsonObjectConst pressObject = object["press"].as<JsonObjectConst>();                 // 押下時LED設定の子オブジェクトを取得します。
  if (alwaysObject.isNull() || pressObject.isNull()) {                                       // 2種類のLED設定が両方存在するか確認します。
    error = "led_sections";                                                                 // LED設定セクション不足を示すエラーを設定します。
    return false;                                                                            // 完全な設定でないため変換を終了します。
  }                                                                                          // LED設定セクションの確認をここで終了します。

  Config candidate{};                                                                        // 受信途中の値で現行設定を壊さないよう候補を別領域へ0初期化します。
  if (!copyMacroText(object["text"].as<const char*>(), candidate.macroText)) {              // 入力文字列を長さ確認しながら候補へコピーします。
    error = "macro_length";                                                                  // コピーできなければ文字列長エラーを設定します。
    return false;                                                                            // 文字列が不完全なため変換を終了します。
  }                                                                                          // 入力文字列コピーの確認をここで終了します。
  if (!object["intervalMs"].is<uint16_t>() ||                                               // 入力間隔が符号なし16ビット整数か確認します。
      !alwaysObject["brightness"].is<uint8_t>() ||                                          // 常時明るさが符号なし8ビット整数か確認します。
      !alwaysObject["speedMs"].is<uint16_t>() ||                                            // 常時速度が符号なし16ビット整数か確認します。
      !pressObject["brightness"].is<uint8_t>() ||                                           // 押下時明るさが符号なし8ビット整数か確認します。
      !pressObject["durationMs"].is<uint16_t>()) {                                          // 押下時時間が符号なし16ビット整数か確認します。
    error = "number_type";                                                                  // 数値型が不正であることを示すエラーを設定します。
    return false;                                                                            // 安全に数値へ変換できないため処理を終了します。
  }                                                                                          // 全数値項目の型確認をここで終了します。

  candidate.characterIntervalMs = object["intervalMs"].as<uint16_t>();                     // 入力間隔を候補設定へ取り込みます。
  candidate.always.brightness = alwaysObject["brightness"].as<uint8_t>();                  // 常時発光の明るさを候補設定へ取り込みます。
  candidate.always.speedMs = alwaysObject["speedMs"].as<uint16_t>();                       // 常時アニメーション速度を候補設定へ取り込みます。
  candidate.press.brightness = pressObject["brightness"].as<uint8_t>();                    // 押下時発光の明るさを候補設定へ取り込みます。
  candidate.press.durationMs = pressObject["durationMs"].as<uint16_t>();                   // 押下時エフェクト時間を候補設定へ取り込みます。

  if (!parseLedMode(object["ledMode"].as<const char*>(), candidate.ledMode) ||               // LED動作タイミング名を内部値へ変換します。
      !parseAlwaysPattern(alwaysObject["pattern"].as<const char*>(), candidate.always.pattern) ||  // 常時パターン名を内部値へ変換します。
      !parsePressEffect(pressObject["effect"].as<const char*>(), candidate.press.effect)) {        // 押下時エフェクト名を内部値へ変換します。
    error = "enum_value";                                                                    // いずれかの選択名が不正であることを示すエラーを設定します。
    return false;                                                                             // 不明な動作を実行しないよう変換を終了します。
  }                                                                                           // 文字列で表された選択項目の変換をここで終了します。
  if (!parseColor(alwaysObject["color"].as<const char*>(), candidate.always.color) ||        // 常時発光色をRGB数値へ変換します。
      !parseColor(pressObject["color"].as<const char*>(), candidate.press.color)) {           // 押下時発光色をRGB数値へ変換します。
    error = "color";                                                                          // 色形式が不正であることを示すエラーを設定します。
    return false;                                                                              // 不明な色を使用しないよう変換を終了します。
  }                                                                                            // 2つの色文字列の変換をここで終了します。
  if (!validateConfig(candidate, error)) return false;                                        // 候補全体を範囲検証し、問題があればそのまま失敗を返します。

  config = candidate;                                                                          // 全検証成功後に限り、完成した候補を呼び出し元の設定へ反映します。
  return true;                                                                                 // JSONからConfigへの変換成功を返します。
}                                                                                              // decodeConfig関数をここで終了します。

// 内部ConfigをWeb画面へ返すJSONオブジェクトへ変換する関数です。
void encodeConfig(const Config& config, JsonObject target) {                     // 変換元の設定と書き込み先JSONオブジェクトを受け取ります。
  target["text"] = config.macroText;                                             // 入力文字列をtext項目へ書き込みます。
  target["intervalMs"] = config.characterIntervalMs;                            // 文字入力間隔をintervalMs項目へ書き込みます。
  target["ledMode"] = ledModeName(config.ledMode);                              // LEDモードをプロトコル文字列へ変えて書き込みます。

  char alwaysColor[8];                                                           // 常時発光色の#RRGGBB文字列を入れる領域を用意します。
  char pressColor[8];                                                            // 押下時発光色の#RRGGBB文字列を入れる領域を用意します。
  colorToText(config.always.color, alwaysColor);                                 // 常時発光色をWeb用の色文字列へ変換します。
  colorToText(config.press.color, pressColor);                                   // 押下時発光色をWeb用の色文字列へ変換します。

  JsonObject alwaysObject = target["always"].to<JsonObject>();                  // always項目に子JSONオブジェクトを作ります。
  alwaysObject["pattern"] = alwaysPatternName(config.always.pattern);           // 常時パターン名を書き込みます。
  alwaysObject["color"] = alwaysColor;                                          // 常時発光の#RRGGBB色を書き込みます。
  alwaysObject["brightness"] = config.always.brightness;                        // 常時発光の明るさを書き込みます。
  alwaysObject["speedMs"] = config.always.speedMs;                              // 常時アニメーション速度を書き込みます。

  JsonObject pressObject = target["press"].to<JsonObject>();                    // press項目に子JSONオブジェクトを作ります。
  pressObject["effect"] = pressEffectName(config.press.effect);                 // 押下時エフェクト名を書き込みます。
  pressObject["color"] = pressColor;                                            // 押下時発光の#RRGGBB色を書き込みます。
  pressObject["brightness"] = config.press.brightness;                          // 押下時発光の明るさを書き込みます。
  pressObject["durationMs"] = config.press.durationMs;                          // 押下時エフェクト時間を書き込みます。
}                                                                                // encodeConfig関数をここで終了します。

// RP2040フラッシュ上のEEPROMエミュレーション領域を設定保存用に初期化する関数です。
void beginConfigStorage() {       // 設定保存領域の使用準備を開始します。
  EEPROM.begin(kEepromBytes);     // 先頭から512バイトを読み書き対象として初期化します。
}                                 // beginConfigStorage関数をここで終了します。

// フラッシュから設定レコードを読み、識別値・版・サイズ・CRC・内容をすべて検証する関数です。
bool loadConfig(Config& config) {                                                                       // 正常時に設定を格納する領域を受け取ります。
  PersistentRecord record{};                                                                           // 保存レコードを受け取る領域を0で初期化します。
  EEPROM.get(0, record);                                                                                // EEPROMエミュレーション領域の先頭からレコード全体を読みます。
  if (record.magic != kStorageMagic || record.storageVersion != kStorageVersion ||                     // 識別値と保存形式バージョンを確認します。
      record.recordSize != sizeof(PersistentRecord)) {                                                  // 保存時の構造体サイズが現在と一致するか確認します。
    return false;                                                                                       // 未保存または互換性のないデータとして読み込みを拒否します。
  }                                                                                                    // レコード形式の確認をここで終了します。
  const uint32_t crc = calculateCrc32(reinterpret_cast<const uint8_t*>(&record), offsetof(PersistentRecord, crc32));  // CRC欄より前の保存バイトからCRC32を再計算します。
  if (crc != record.crc32) return false;                                                                // 保存値と一致しなければ破損データとして拒否します。

  String error;                                                                                         // 設定内容の検証エラーを一時的に受け取る文字列を用意します。
  if (!validateConfig(record.config, error)) return false;                                              // 保存内容が現在の許可範囲外なら読み込みを拒否します。
  config = record.config;                                                                               // 全検証を通過した設定だけを実際の設定へコピーします。
  return true;                                                                                          // 正常な保存設定を読み込めたことを返します。
}                                                                                                       // loadConfig関数をここで終了します。

// Configを再検証し、識別情報とCRC32を付けてフラッシュへ確定保存する関数です。
bool saveConfig(const Config& config) {                                                                 // 保存したい設定を読み取り専用で受け取ります。
  String error;                                                                                         // 保存前検証のエラー識別名を受け取る文字列を用意します。
  if (!validateConfig(config, error)) return false;                                                     // 無効な内容はフラッシュへ書かず失敗を返します。

  PersistentRecord record{};                                                                           // 余白を含む保存レコード全体を0で初期化します。
  record.magic = kStorageMagic;                                                                         // OneKey設定を表す識別値を書き込みます。
  record.storageVersion = kStorageVersion;                                                              // 現在の保存形式バージョンを書き込みます。
  record.recordSize = sizeof(PersistentRecord);                                                         // 現在の保存レコードサイズを書き込みます。
  record.config = config;                                                                               // 検証済みの全設定を保存レコードへコピーします。
  record.crc32 = calculateCrc32(reinterpret_cast<const uint8_t*>(&record), offsetof(PersistentRecord, crc32));  // 識別情報から設定末尾までのCRC32を計算します。
  EEPROM.put(0, record);                                                                                // レコード全体をEEPROMのRAMバッファへ書き込みます。
  return EEPROM.commit();                                                                               // RAMバッファをフラッシュへ確定し、成否を返します。
}                                                                                                       // saveConfig関数をここで終了します。

// 内部のLedMode列挙値をUSB設定プロトコルの文字列へ変換する関数です。
const char* ledModeName(LedMode mode) {                                // 変換するLEDモードを受け取ります。
  return mode == LedMode::Press ? "press" : "always";                // 押下時ならpress、それ以外は安全側のalwaysを返します。
}                                                                      // ledModeName関数をここで終了します。

// 内部のAlwaysPattern列挙値をUSB設定プロトコルの文字列へ変換する関数です。
const char* alwaysPatternName(AlwaysPattern pattern) {                  // 変換する常時発光パターンを受け取ります。
  switch (pattern) {                                                    // 列挙値ごとに対応する固定文字列を選びます。
    case AlwaysPattern::Solid: return "solid";                         // 単色点灯をsolidとして返します。
    case AlwaysPattern::Breathe: return "breathe";                     // ゆっくり明滅をbreatheとして返します。
    case AlwaysPattern::Gradient: return "gradient";                   // カラーグラデーションをgradientとして返します。
    case AlwaysPattern::Rainbow:                                        // レインボーの場合は次の既定処理と同じ文字列を使います。
    default: return "rainbow";                                         // 不明値も安全なレインボー名として返します。
  }                                                                     // 常時発光パターンの分岐をここで終了します。
}                                                                       // alwaysPatternName関数をここで終了します。

// 内部のPressEffect列挙値をUSB設定プロトコルの文字列へ変換する関数です。
const char* pressEffectName(PressEffect effect) {                        // 変換する押下時エフェクトを受け取ります。
  switch (effect) {                                                      // 列挙値ごとに対応する固定文字列を選びます。
    case PressEffect::Flash: return "flash";                            // 一瞬発光をflashとして返します。
    case PressEffect::BlinkTwice: return "blink2";                      // 2回点滅をblink2として返します。
    case PressEffect::Random: return "random";                          // ランダムカラーをrandomとして返します。
    case PressEffect::RandomFade: return "randomFade";                  // ランダムフェードをrandomFadeとして返します。
    case PressEffect::Fade:                                              // 固定色フェードの場合は次の既定処理と同じ文字列を使います。
    default: return "fade";                                             // 不明値も安全なフェード名として返します。
  }                                                                      // 押下時エフェクトの分岐をここで終了します。
}                                                                        // pressEffectName関数をここで終了します。

}  // OneKey専用の名前空間をここで終了します。
