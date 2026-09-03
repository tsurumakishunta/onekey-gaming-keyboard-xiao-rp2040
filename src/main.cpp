// OneKey Studioのボタン入力、USBキーボード出力、LED表示、設定通信を統括します。
#include <Arduino.h>           // GPIO、時刻、シリアル通信などのArduino基本APIを使います。
#include <Adafruit_NeoPixel.h> // XIAO RP2040上のNeoPixelを制御します。
#include <ArduinoJson.h>       // WebコンフィギュレーターとのJSON通信を処理します。
#include <tusb.h>              // TinyUSBからUSB接続状態を取得します。

#include "JisKeyboard.h" // JIS配列に合わせたUSBキーボード送信機能を使います。
#include "OneKeyConfig.h" // 設定の検証、JSON変換、フラッシュ保存機能を使います。

#ifndef PIN_NEOPIXEL // 対象ボードにNeoPixelのピン定義があることを確認します。
#error "Wrong board selected: PIN_NEOPIXEL is missing. Select Seeed XIAO RP2040." // 誤ったボード設定ではビルドを停止します。
#endif // PIN_NEOPIXELの確認を終了します。
#ifndef NEOPIXEL_POWER // 対象ボードにNeoPixel電源のピン定義があることを確認します。
#error "Wrong board selected: NEOPIXEL_POWER is missing. Select Seeed XIAO RP2040." // 電源を制御できないボードではビルドを停止します。
#endif // NEOPIXEL_POWERの確認を終了します。

int usb_hid_poll_interval = 1; // HIDのポーリング間隔を1ミリ秒にして入力遅延を抑えます。

namespace { // このファイル内だけで使う状態と補助関数をまとめます。

using onekey::AlwaysPattern; // 常時発光パターン型を短い名前で参照します。
using onekey::Config;        // 本体設定型を短い名前で参照します。
using onekey::LedMode;       // LED動作モード型を短い名前で参照します。
using onekey::PressEffect;   // 押下時エフェクト型を短い名前で参照します。
using onekey::RgbColor;      // RGB色型を短い名前で参照します。

constexpr uint8_t kButtonPin = D0;          // キースイッチを接続するD0ピンです。
constexpr uint32_t kDebounceMs = 30;        // チャタリングを無視する安定待ち時間です。
constexpr uint32_t kLedFrameMs = 20;        // LEDを約50fpsで更新する間隔です。
constexpr uint32_t kKeyHoldMs = 8;          // HIDキーを押下状態に保つ時間です。
constexpr size_t kSerialLineCapacity = 768; // JSONコマンド1行分の受信容量です。
constexpr char kFirmwareVersion[] = "2.0.0"; // Web側へ通知するファームウェア版です。

Adafruit_NeoPixel pixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800); // 搭載NeoPixel 1個をGRB方式で制御します。
Config config; // 現在適用中の設定を保持します。

struct ButtonState {           // デバウンスを含む物理ボタンの状態です。
  bool rawReleased = false;    // GPIOから読んだ未確定の開放状態です。
  bool stableReleased = false; // デバウンス後に確定した開放状態です。
  bool armed = false;          // 次の押下を受け付けられるかを示します。
  uint32_t rawChangedAtMs = 0; // 生入力が最後に変化した時刻です。
};                             // ボタン状態の定義を終了します。

struct TypingState {           // 文字列を非同期送信するための状態です。
  bool active = false;         // 文字列送信が進行中かを示します。
  bool keyIsDown = false;      // HIDキーを押下中かを示します。
  size_t index = 0;            // 次に処理する文字位置です。
  uint32_t lastPressAtMs = 0;  // 直前のキーを押した時刻です。
  uint32_t nextActionAtMs = 0; // 次の押下または解放の予定時刻です。
};                             // 文字列送信状態の定義を終了します。

struct PressAnimationState {  // 押下時LED演出の状態です。
  bool active = false;        // アニメーションが再生中かを示します。
  uint32_t startedAtMs = 0;   // アニメーションを開始した時刻です。
  RgbColor color = {0, 0, 0}; // 今回の演出で使用する色です。
};                            // 押下時LED状態の定義を終了します。

ButtonState button;                 // ボタン入力の現在状態です。
TypingState typing;                 // 文字列送信の現在状態です。
PressAnimationState pressAnimation; // 押下時LED演出の現在状態です。
uint32_t ledAnimationStartedAtMs = 0; // 常時LEDアニメーションの基準時刻です。
uint32_t lastLedFrameAtMs = 0;        // LEDを最後に描画した時刻です。
char serialLine[kSerialLineCapacity]; // JSON 1行を蓄える受信領域です。
size_t serialLineLength = 0;          // 受信領域に格納済みの文字数です。
bool serialLineOverflow = false;      // 現在行が容量を超えたかを示します。

// millis()の周回を考慮して、指定時間が経過したかを返します。
bool elapsed(uint32_t now, uint32_t since, uint32_t duration) { // 現在時刻、開始時刻、待機時間を受け取ります。
  return static_cast<uint32_t>(now - since) >= duration; // 符号なし差分で周回後も正しく判定します。
} // 経過時間判定を終了します。

// millis()の周回を考慮して、予定時刻へ到達したかを返します。
bool deadlineReached(uint32_t now, uint32_t deadline) { // 現在時刻と予定時刻を受け取ります。
  return static_cast<int32_t>(now - deadline) >= 0; // 符号付き差分で予定時刻の前後を判定します。
} // 予定時刻判定を終了します。

// 2つの色成分をposition/durationの割合で線形補間します。
uint8_t blendChannel(uint8_t from, uint8_t to, uint32_t position, uint32_t duration) { // 1色分の始点、終点、進行度を受け取ります。
  if (duration == 0) return to; // ゼロ除算を避け、即座に終点を返します。
  const uint32_t value = static_cast<uint32_t>(from) * (duration - position) + // 始点側の重み付き値を求めます。
                         static_cast<uint32_t>(to) * position; // 終点側の重み付き値を加えます。
  return static_cast<uint8_t>((value + duration / 2U) / duration); // 四捨五入して8ビット値へ戻します。
} // 1色分の補間を終了します。

// 2つのRGB色を指定割合で補間して中間色を返します。
RgbColor blendColor(const RgbColor& from, const RgbColor& to, uint32_t position, uint32_t duration) { // RGB全成分を補間します。
  return { // 算出した3成分をRGB色として返します。
      blendChannel(from.red, to.red, position, duration), // 赤成分を補間します。
      blendChannel(from.green, to.green, position, duration), // 緑成分を補間します。
      blendChannel(from.blue, to.blue, position, duration), // 青成分を補間します。
  }; // RGB色の初期化を完了します。
} // RGB色の補間を終了します。

// 0～1535の位相を赤から一周する色相環のRGB色へ変換します。
RgbColor wheelColor(uint16_t phase) { // 色相環上の位置を受け取ります。
  phase %= 1536; // 位相を色相環1周の範囲へ収めます。
  const uint8_t segment = static_cast<uint8_t>(phase / 256U); // 6つの色区間から現在区間を求めます。
  const uint8_t position = static_cast<uint8_t>(phase % 256U); // 区間内の進行度を求めます。
  switch (segment) { // 区間ごとのRGB変化へ分岐します。
    case 0: return {255, position, 0}; // 赤から黄へ変化させます。
    case 1: return {static_cast<uint8_t>(255 - position), 255, 0}; // 黄から緑へ変化させます。
    case 2: return {0, 255, position}; // 緑から水色へ変化させます。
    case 3: return {0, static_cast<uint8_t>(255 - position), 255}; // 水色から青へ変化させます。
    case 4: return {position, 0, 255}; // 青から紫へ変化させます。
    default: return {255, 0, static_cast<uint8_t>(255 - position)}; // 紫から赤へ変化させます。
  } // 色相区間の分岐を終了します。
} // 色相からRGBへの変換を終了します。

// 指定色へ明るさとアニメーション強度を掛け、NeoPixelへ反映します。
void showColor(const RgbColor& color, uint8_t brightnessPercent, uint8_t intensity = 255) { // 色、明るさ、強度を受け取ります。
  const uint32_t divisor = 100U * 255U; // パーセントと強度を正規化する除数です。
  const uint8_t red = static_cast<uint8_t>((static_cast<uint32_t>(color.red) * brightnessPercent * intensity + divisor / 2U) / divisor); // 赤の出力値です。
  const uint8_t green = static_cast<uint8_t>((static_cast<uint32_t>(color.green) * brightnessPercent * intensity + divisor / 2U) / divisor); // 緑の出力値です。
  const uint8_t blue = static_cast<uint8_t>((static_cast<uint32_t>(color.blue) * brightnessPercent * intensity + divisor / 2U) / divisor); // 青の出力値です。
  pixel.setPixelColor(0, red, green, blue); // NeoPixelへ計算済みRGBを設定します。
  pixel.show(); // 設定した色を実際のLEDへ転送します。
} // 色の反映を終了します。

// NeoPixelを消灯して直ちに反映します。
void turnLedOff() { // 引数と戻り値はありません。
  pixel.setPixelColor(0, 0); // NeoPixelを黒に設定します。
  pixel.show(); // 消灯状態をLEDへ転送します。
} // NeoPixelの消灯を終了します。

// 常時LED設定から現在の1フレームを計算して表示します。
void updateAlwaysLed(uint32_t now) { // 現在時刻を受け取ります。
  const uint32_t animationTime = now - ledAnimationStartedAtMs; // 開始からの経過時間を求めます。
  switch (config.always.pattern) { // 選択中の常時発光パターンへ分岐します。
    case AlwaysPattern::Solid: // 単色点灯を処理します。
      showColor(config.always.color, config.always.brightness); // 指定色をそのまま表示します。
      break; // 単色パターンを終了します。
    case AlwaysPattern::Breathe: { // 呼吸するような明滅を処理します。
      const uint32_t halfCycle = config.always.speedMs; // 暗から明または明から暗へ移る時間です。
      const uint32_t cycle = halfCycle * 2U; // 1往復の総時間を求めます。
      const uint32_t position = animationTime % cycle; // 現在の往復内の位置を求めます。
      const uint32_t triangle = position <= halfCycle ? position : cycle - position; // 往復する三角波へ変換します。
      const uint8_t intensity = static_cast<uint8_t>((triangle * 255U) / halfCycle); // 0～255の強度へ変換します。
      showColor(config.always.color, config.always.brightness, intensity); // 呼吸の明るさを掛けて表示します。
      break; // 呼吸パターンを終了します。
    } // 呼吸パターンのスコープを閉じます。
    case AlwaysPattern::Rainbow: { // 色相が連続変化する表示を処理します。
      const uint32_t cycle = static_cast<uint32_t>(config.always.speedMs) * 6U; // 色相環を1周する時間です。
      const uint16_t phase = static_cast<uint16_t>(((animationTime % cycle) * 1536U) / cycle); // 時間を色相位相へ変換します。
      showColor(wheelColor(phase), config.always.brightness); // 位相に対応する色を表示します。
      break; // レインボーパターンを終了します。
    } // レインボーのスコープを閉じます。
    case AlwaysPattern::Gradient: { // 3色を循環補間する表示を処理します。
      const RgbColor colors[3] = { // 補間に使う3色を作ります。
          config.always.color, // 1色目は指定色です。
          {config.always.color.green, config.always.color.blue, config.always.color.red}, // 2色目はRGB成分を巡回します。
          {config.always.color.blue, config.always.color.red, config.always.color.green}, // 3色目は逆方向へ巡回します。
      }; // 3色の初期化を完了します。
      const uint32_t segmentDuration = config.always.speedMs; // 隣の色へ移る時間です。
      const uint8_t segment = static_cast<uint8_t>((animationTime / segmentDuration) % 3U); // 現在の色区間です。
      const uint8_t next = static_cast<uint8_t>((segment + 1U) % 3U); // 次に向かう色の添字です。
      const uint32_t position = animationTime % segmentDuration; // 区間内の経過時間です。
      showColor(blendColor(colors[segment], colors[next], position, segmentDuration), config.always.brightness); // 中間色を表示します。
      break; // グラデーションを終了します。
    } // グラデーションのスコープを閉じます。
  } // 常時発光パターンの分岐を終了します。
} // 常時LEDの更新を終了します。

// キー押下時LEDアニメーションを開始し、必要なら今回のランダム色を決めます。
void startPressAnimation(uint32_t now) { // 押下が確定した時刻を受け取ります。
  pressAnimation.active = true; // アニメーションを再生中にします。
  pressAnimation.startedAtMs = now; // 再生時間の基準時刻を保存します。
  const bool randomColor = config.press.effect == PressEffect::Random || // 通常のランダム発光か確認します。
                           config.press.effect == PressEffect::RandomFade; // ランダムフェード発光かも確認します。
  pressAnimation.color = randomColor // ランダム系かどうかで色の決め方を変えます。
      ? wheelColor(static_cast<uint16_t>(random(0, 1536))) // ランダム系なら毎回異なる色を選びます。
      : config.press.color; // それ以外なら指定色を使います。
} // 押下時アニメーションの開始を終了します。

// 経過時間に応じて押下時LEDエフェクトの1フレームを表示します。
void updatePressLed(uint32_t now) { // 現在時刻を受け取ります。
  if (!pressAnimation.active) { // 再生中の演出がないか確認します。
    turnLedOff(); // 待機中はLEDを消灯します。
    return; // このフレームを終了します。
  } // 非再生時の処理を閉じます。
  const uint32_t duration = config.press.durationMs; // 発光時間を取得します。
  const uint32_t position = now - pressAnimation.startedAtMs; // 開始からの経過時間です。
  if (position >= duration) { // 発光時間を過ぎたか確認します。
    pressAnimation.active = false; // 演出を完了状態にします。
    turnLedOff(); // 演出終了と同時に消灯します。
    return; // このフレームを終了します。
  } // 終了判定を閉じます。

  uint8_t intensity = 255; // 初期値は最大発光強度です。
  switch (config.press.effect) { // 選択中の押下エフェクトへ分岐します。
    case PressEffect::Fade: // 指定色のフェードを処理します。
    case PressEffect::RandomFade: // ランダム色のフェードも同じ減衰を使います。
      intensity = static_cast<uint8_t>(((duration - position) * 255U) / duration); // 時間経過に合わせて暗くします。
      break; // フェード計算を終了します。
    case PressEffect::BlinkTwice: { // 発光期間内で2回点滅させます。
      const uint8_t quarter = static_cast<uint8_t>((position * 4U) / duration); // 時間を4区間へ分割します。
      intensity = (quarter == 0 || quarter == 2) ? 255 : 0; // 1区間目と3区間目だけ点灯します。
      break; // 2回点滅の計算を終了します。
    } // 2回点滅のスコープを閉じます。
    case PressEffect::Flash: // 指定色の一瞬発光です。
    case PressEffect::Random: // ランダム色の一瞬発光です。
      break; // 最大強度を保ったまま終了します。
  } // 押下エフェクトの分岐を終了します。
  showColor(pressAnimation.color, config.press.brightness, intensity); // 決定した色と強度を表示します。
} // 押下時LEDの更新を終了します。

// 更新間隔を守りながら、選択中のLEDモードを1フレーム描画します。
void updateLed(uint32_t now) { // 現在時刻を受け取ります。
  if (!elapsed(now, lastLedFrameAtMs, kLedFrameMs)) return; // 次の描画時刻までは待機します。
  lastLedFrameAtMs = now; // 今回描画した時刻を保存します。
  if (config.ledMode == LedMode::Always) updateAlwaysLed(now); // 常時モードを更新します。
  else updatePressLed(now); // 押下時モードを更新します。
} // LED更新を終了します。

// 文字列送信を中止し、押下中のHIDキーと内部状態を安全に解除します。
void stopTyping() { // 引数と戻り値はありません。
  if (typing.keyIsDown) onekey::KeyboardJis.releaseAll(); // 押したままのキーがあれば解放します。
  typing = {}; // 文字列送信状態を初期値へ戻します。
} // 文字列送信の停止を終了します。

// 設定文字列を先頭から送信する非同期処理を開始します。
void startTyping(uint32_t now) { // 押下が確定した時刻を受け取ります。
  typing.active = true; // 文字列送信を進行中にします。
  typing.index = 0; // 送信位置を先頭へ戻します。
  typing.nextActionAtMs = now; // 次のループで最初の文字を送れるようにします。
} // 文字列送信の開始を終了します。

// HIDキーの押下と解放を時間分割し、設定文字列を1文字ずつ送信します。
void updateTyping(uint32_t now, bool usbMounted) { // 現在時刻とUSB接続状態を受け取ります。
  if (!typing.active) return; // 送信中でなければ戻ります。
  if (!usbMounted) { // 送信途中でUSB接続が失われたか確認します。
    stopTyping(); // 押しっぱなしを防いで送信を停止します。
    return; // USB切断中は送信しません。
  } // USB切断時の処理を閉じます。
  if (!deadlineReached(now, typing.nextActionAtMs)) return; // 次の操作時刻まで待機します。

  if (typing.keyIsDown) { // 現在の文字のキーが押下中か確認します。
    onekey::KeyboardJis.releaseAll(); // 現在押しているキーを解放します。
    typing.keyIsDown = false; // 内部状態も解放済みにします。
    ++typing.index; // 次に送る文字へ進めます。
    if (config.macroText[typing.index] == '\0') { // 次が文字列終端か確認します。
      typing.active = false; // 全文字を送信済みにします。
      return; // 今回の更新を終了します。
    } // 終端判定を閉じます。
    typing.nextActionAtMs = typing.lastPressAtMs + config.characterIntervalMs; // 前回押下を基準に次の予定時刻を求めます。
    if (deadlineReached(now, typing.nextActionAtMs)) typing.nextActionAtMs = now; // 遅延済みなら直ちに再開できるよう補正します。
    return; // 解放フレームでは次の押下を行いません。
  } // HIDキー押下中の処理を閉じます。

  const char character = config.macroText[typing.index]; // 次に送るASCII文字を取得します。
  if (character == '\0') { // 念のため終端か確認します。
    typing.active = false; // 送る文字がなければ完了します。
    return; // 今回の更新を終了します。
  } // 終端処理を閉じます。
  if (!onekey::KeyboardJis.pressAscii(character)) { // JIS配列へ変換して押下を試します。
    typing.nextActionAtMs = now + 1U; // 一時的に送れなければ1ミリ秒後に再試行します。
    return; // 成功までは文字位置を進めません。
  } // HID押下失敗時の処理を閉じます。
  typing.keyIsDown = true; // HIDキーを押下中として記録します。
  typing.lastPressAtMs = now; // 今回の押下時刻を保存します。
  typing.nextActionAtMs = now + kKeyHoldMs; // 所定時間後にキーを解放します。
} // 文字列送信の更新を終了します。

// スイッチをデバウンスし、確定した1回の押下から文字列送信とLED演出を始めます。
void updateButton(uint32_t now, bool usbMounted) { // 現在時刻とUSB接続状態を受け取ります。
  const bool rawReleased = digitalRead(kButtonPin) == HIGH; // プルアップ入力なのでHIGHを開放として読みます。
  if (rawReleased != button.rawReleased) { // 生入力が前回から変わったか確認します。
    button.rawReleased = rawReleased; // 新しい生入力状態を保存します。
    button.rawChangedAtMs = now; // 安定時間の起点を更新します。
  } // 生入力変化時の処理を閉じます。

  const bool inputIsStable = elapsed(now, button.rawChangedAtMs, kDebounceMs); // 入力が一定時間安定したか判定します。
  if (inputIsStable && button.stableReleased != button.rawReleased) { // 確定状態と異なる場合だけ遷移します。
    button.stableReleased = button.rawReleased; // 安定した入力を正式な状態にします。
    if (button.stableReleased) { // キーが開放された遷移か確認します。
      button.armed = usbMounted && !typing.active; // 接続中かつ送信停止中なら次の押下を待ちます。
    } else if (usbMounted && button.armed && !typing.active) { // 有効な待受状態から押されたか確認します。
      button.armed = false; // 長押しによる再発火を防ぎます。
      startTyping(now); // 設定文字列の送信を開始します。
      if (config.ledMode == LedMode::Press) startPressAnimation(now); // 押下時モードならLED演出も始めます。
    } else { // 未接続時や送信中の押下を処理します。
      button.armed = false; // 無効な押下では待受を解除します。
    } // ボタン遷移の分岐を終了します。
  } // デバウンス後の状態更新を閉じます。

  if (!usbMounted) { // USBホストが接続されているか確認します。
    button.armed = false; // 未接続中は押下を受け付けません。
    return; // 再接続まで更新を終了します。
  } // USB未接続時の処理を閉じます。
  if (inputIsStable && button.rawReleased && button.stableReleased && !typing.active) { // 安定して開放され、送信も終わったか確認します。
    button.armed = true; // 次の1回の押下を受け付けます。
  } // 待受状態の再設定を閉じます。
} // ボタン入力の更新を終了します。

// JSONレスポンスをUSBシリアルへ1行で送信します。
void sendResponse(JsonDocument& response) { // 送信するJSON文書を受け取ります。
  serializeJson(response, Serial); // JSONをUSBシリアルへ直列化します。
  Serial.println(); // 1レスポンスの終端として改行を送ります。
} // JSONレスポンスの送信を終了します。

// エラーコードと任意の詳細を共通形式のJSONとして送信します。
void sendError(const char* code, const String& detail = String()) { // 機械判定用コードと補足を受け取ります。
  JsonDocument response; // エラー応答用のJSON文書を作ります。
  response["ok"] = false; // 処理失敗であることを示します。
  response["error"] = code; // エラーコードを格納します。
  if (detail.length() > 0) response["detail"] = detail; // 補足がある場合だけ追加します。
  sendResponse(response); // 完成したエラー応答を送ります。
} // エラー応答の送信を終了します。

// 接続確認レスポンスへデバイス情報と通信プロトコル番号を追加します。
void addDeviceInfo(JsonDocument& response) { // 追記先のJSON文書を受け取ります。
  response["device"] = "OneKey Studio"; // 対応デバイス名を格納します。
  response["board"] = "XIAO RP2040"; // マイコンボード名を格納します。
  response["firmware"] = kFirmwareVersion; // ファームウェア版を格納します。
  response["protocol"] = onekey::kProtocolVersion; // 通信プロトコル版を格納します。
} // デバイス情報の追加を終了します。

// 新しい設定を反映し、途中のキー送信とLED演出を安全に初期化します。
void applyConfig(const Config& nextConfig, uint32_t now) { // 検証済み設定と反映時刻を受け取ります。
  stopTyping(); // 設定切替中のキー押しっぱなしを防ぎます。
  config = nextConfig; // 現在設定を置き換えます。
  pressAnimation = {}; // 押下時LED演出を初期状態へ戻します。
  ledAnimationStartedAtMs = now; // 常時LED演出を先頭から再開します。
  lastLedFrameAtMs = now - kLedFrameMs; // 次の更新で直ちに描画できるようにします。
  turnLedOff(); // 古い設定の色が残らないよう消灯します。
} // 設定反映を終了します。

// Web側から受け取ったJSONコマンドを解析し、処理と応答を行います。
void processCommand(const char* line, uint32_t now) { // JSON 1行と受信時刻を受け取ります。
  JsonDocument request; // 受信JSONを格納する文書です。
  const DeserializationError parseError = deserializeJson(request, line); // JSONとして解析します。
  if (parseError) { // 解析できなかったか確認します。
    sendError("invalid_json", parseError.c_str()); // 詳細を添えてエラーを返します。
    return; // 不正な内容を処理しません。
  } // JSON解析失敗時の処理を閉じます。

  const char* command = request["command"] | ""; // commandがなければ空文字として取得します。
  if (strcmp(command, "hello") == 0) { // 接続確認コマンドか判定します。
    JsonDocument response; // 接続確認の応答文書です。
    response["ok"] = true; // 成功したことを示します。
    addDeviceInfo(response); // デバイス情報を追加します。
    sendResponse(response); // 接続確認結果を送信します。
    return; // helloの処理を終了します。
  } // helloの分岐を閉じます。
  if (strcmp(command, "get") == 0) { // 現在設定の取得コマンドか判定します。
    JsonDocument response; // 設定取得の応答文書です。
    response["ok"] = true; // 成功したことを示します。
    JsonObject target = response["config"].to<JsonObject>(); // configオブジェクトを作ります。
    onekey::encodeConfig(config, target); // 現在設定をJSONへ変換します。
    sendResponse(response); // 設定を含む応答を送信します。
    return; // getの処理を終了します。
  } // getの分岐を閉じます。
  if (strcmp(command, "set") == 0) { // 新しい設定の保存コマンドか判定します。
    Config candidate{}; // 受信設定の一時領域を初期化します。
    String error; // 設定検証のエラー説明を保持します。
    if (!onekey::decodeConfig(request["config"], candidate, error)) { // JSONを設定へ変換して検証します。
      sendError("invalid_config", error); // 不正な理由をWeb側へ返します。
      return; // 不正な設定は保存しません。
    } // 設定検証失敗時の処理を閉じます。
    if (!onekey::saveConfig(candidate)) { // 検証済み設定をフラッシュへ保存します。
      sendError("storage_write_failed"); // 保存失敗をWeb側へ返します。
      return; // 保存失敗時は現在設定を維持します。
    } // 保存失敗時の処理を閉じます。
    applyConfig(candidate, now); // 保存した設定を直ちに反映します。
    JsonDocument response; // 保存成功の応答文書です。
    response["ok"] = true; // 成功したことを示します。
    JsonObject target = response["config"].to<JsonObject>(); // configオブジェクトを作ります。
    onekey::encodeConfig(config, target); // 実際の適用設定をJSONへ変換します。
    sendResponse(response); // 適用後設定を含む応答を送ります。
    return; // setの処理を終了します。
  } // setの分岐を閉じます。
  if (strcmp(command, "factoryReset") == 0) { // 初期設定へ戻すコマンドか判定します。
    const Config defaults = onekey::makeDefaultConfig(); // 初期設定を生成します。
    if (!onekey::saveConfig(defaults)) { // 初期設定をフラッシュへ保存します。
      sendError("storage_write_failed"); // 保存失敗をWeb側へ返します。
      return; // 保存失敗時は現在設定を維持します。
    } // 初期設定の保存失敗処理を閉じます。
    applyConfig(defaults, now); // 初期設定を直ちに反映します。
    JsonDocument response; // 初期化成功の応答文書です。
    response["ok"] = true; // 成功したことを示します。
    JsonObject target = response["config"].to<JsonObject>(); // configオブジェクトを作ります。
    onekey::encodeConfig(config, target); // 初期設定をJSONへ変換します。
    sendResponse(response); // 初期設定を含む応答を送ります。
    return; // factoryResetの処理を終了します。
  } // factoryResetの分岐を閉じます。
  sendError("unknown_command"); // 未対応のコマンド名をエラーとして返します。
} // JSONコマンド処理を終了します。

// USBシリアルを非ブロッキングで読み、改行ごとのJSONコマンドとして処理します。
void updateSerial(uint32_t now) { // コマンド反映用の現在時刻を受け取ります。
  while (Serial.available() > 0) { // 受信文字がある間だけ読み取ります。
    const char character = static_cast<char>(Serial.read()); // 次の1バイトを取得します。
    if (character == '\r') continue; // CRは無視しLFだけを行末にします。
    if (character == '\n') { // JSON 1行を受信し終えたか確認します。
      if (serialLineOverflow) sendError("line_too_long"); // 容量超過行は解析せずエラーを返します。
      else if (serialLineLength > 0) { // 空行でなければ処理します。
        serialLine[serialLineLength] = '\0'; // C文字列の終端を置きます。
        processCommand(serialLine, now); // 完成した行をコマンド処理へ渡します。
      } // 通常行の処理を閉じます。
      serialLineLength = 0; // 次の行を先頭から格納します。
      serialLineOverflow = false; // 容量超過状態を解除します。
      continue; // 行末自体は格納しません。
    } // 行末処理を閉じます。
    if (serialLineOverflow) continue; // 超過済み行は改行まで読み捨てます。
    if (serialLineLength + 1 >= kSerialLineCapacity) { // 終端文字も容量内に収まるか確認します。
      serialLineOverflow = true; // この行を容量超過として記録します。
      continue; // 入らない文字を書き込みません。
    } // 容量超過処理を閉じます。
    serialLine[serialLineLength++] = character; // 受信文字を末尾へ追加します。
  } // 現在受信可能な全バイトの処理を終了します。
} // USBシリアルの更新を終了します。

// NeoPixel以外の搭載RGBステータスLEDを消灯して混色を防ぎます。
void turnOffStatusLed() { // ボード定義に存在する色だけを処理します。
#ifdef PIN_LED_R // 赤LEDの定義がある場合だけ有効にします。
  pinMode(PIN_LED_R, OUTPUT); // 赤LEDピンを出力にします。
  digitalWrite(PIN_LED_R, HIGH); // アクティブLOWの赤LEDを消灯します。
#endif // 赤LEDの処理を終了します。
#ifdef PIN_LED_G // 緑LEDの定義がある場合だけ有効にします。
  pinMode(PIN_LED_G, OUTPUT); // 緑LEDピンを出力にします。
  digitalWrite(PIN_LED_G, HIGH); // アクティブLOWの緑LEDを消灯します。
#endif // 緑LEDの処理を終了します。
#ifdef PIN_LED_B // 青LEDの定義がある場合だけ有効にします。
  pinMode(PIN_LED_B, OUTPUT); // 青LEDピンを出力にします。
  digitalWrite(PIN_LED_B, HIGH); // アクティブLOWの青LEDを消灯します。
#endif // 青LEDの処理を終了します。
} // 搭載RGB LEDの消灯を終了します。

}  // ファイル内限定の匿名名前空間を閉じます。

// 起動時にGPIO、LED、USB HID、設定ストレージと各状態を初期化します。
void setup() { // Arduinoフレームワークから起動時に1回呼ばれます。
  pinMode(kButtonPin, INPUT_PULLUP); // ボタンを内部プルアップ入力にします。
  turnOffStatusLed(); // 搭載RGB LEDを消灯します。

  pixel.begin(); // NeoPixel制御を初期化します。
  pixel.clear(); // 全ピクセル色を黒へ初期化します。
  pinMode(NEOPIXEL_POWER, OUTPUT); // NeoPixel電源ピンを出力にします。
  digitalWrite(NEOPIXEL_POWER, HIGH); // NeoPixelへ電源を供給します。
  delay(10); // 電源が安定するまで短く待ちます。
  pixel.setBrightness(255); // 設定値側で調光するためライブラリ上は最大にします。
  pixel.show(); // 初期の消灯状態をLEDへ転送します。

  Serial.begin(115200); // Web設定用USBシリアルを開始します。
  onekey::KeyboardJis.begin(); // JIS配列対応USB HIDを開始します。
  onekey::beginConfigStorage(); // フラッシュの設定領域を初期化します。
  if (!onekey::loadConfig(config)) { // 有効な保存設定を読めたか確認します。
    config = onekey::makeDefaultConfig(); // 読めない場合は初期設定を使います。
    onekey::saveConfig(config); // 次回起動用に初期設定を保存します。
  } // 起動時設定の読み込みを終了します。

  randomSeed(rp2040.hwrand32()); // ハードウェア乱数でランダム発光を初期化します。
  const uint32_t now = millis(); // 全状態に使う初期時刻を取得します。
  button.rawReleased = digitalRead(kButtonPin) == HIGH; // 起動時の生ボタン状態を読みます。
  button.stableReleased = button.rawReleased; // 確定状態を生状態へそろえます。
  button.rawChangedAtMs = now; // デバウンスの起点を設定します。
  button.armed = false; // 起動中の押しっぱなしでは発火させません。
  ledAnimationStartedAtMs = now; // LED演出の基準時刻を設定します。
  lastLedFrameAtMs = now - kLedFrameMs; // 最初のloopで直ちに描画できるようにします。
} // 起動時初期化を終了します。

// シリアル、ボタン、HID文字列送信、LEDを短い周期で更新します。
void loop() { // Arduinoフレームワークから繰り返し呼ばれます。
  const uint32_t now = millis(); // このループで共有する現在時刻を取得します。
  const bool usbMounted = tud_mounted(); // USBホストとの接続状態を取得します。
  updateSerial(now); // Web側から届いたコマンドを処理します。
  updateButton(now, usbMounted); // ボタンを読み、必要な処理を開始します。
  updateTyping(now, usbMounted); // 文字列のHID送信を進めます。
  updateLed(now); // 選択中のLEDモードを更新します。
} // メインループ1回分を終了します。
