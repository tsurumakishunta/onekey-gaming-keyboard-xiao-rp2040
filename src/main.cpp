// このファイルは、1キーUSBキーボードの動作をすべてまとめたプログラムです。
#include <Arduino.h>            // Arduinoの基本機能（pinMode、digitalRead、millisなど）を使えるようにします。
#include <Adafruit_NeoPixel.h>  // XIAOに搭載されたアドレス指定RGB LEDを制御できるようにします。
#include <Keyboard.h>           // XIAOをUSBキーボードとして動作させる機能を使えるようにします。
#include <tusb.h>               // USBがPCやAndroidへ接続済みか確認する機能を使えるようにします。

#ifndef PIN_NEOPIXEL                                                               // 選択したボード定義にRGB LEDの信号ピンが存在するか確認します。
#error "Wrong board selected: PIN_NEOPIXEL is missing. Select Seeed XIAO RP2040."  // 別のボードを選んだ場合は、安全のためビルドを中止します。
#endif                                                                             // RGB LED信号ピンの確認をここで終了します。

#ifndef NEOPIXEL_POWER                                                               // 選択したボード定義にRGB LEDの電源ピンが存在するか確認します。
#error "Wrong board selected: NEOPIXEL_POWER is missing. Select Seeed XIAO RP2040."  // 別のボードを選んだ場合は、安全のためビルドを中止します。
#endif                                                                               // RGB LED電源ピンの確認をここで終了します。

int usb_hid_poll_interval = 1;  // USBホストがHID入力をポーリングする間隔（bInterval）を1msに設定します。

namespace {  // このファイルの中だけで使用する変数や関数をまとめます。

constexpr uint8_t kButtonPin = D0;         // MXスイッチが接続されているXIAOのD0（GPIO26）を指定します。
constexpr char kMacroText[] = "arigatou";  // キーを1回押したときに入力する文字列を指定します。

constexpr uint32_t kDebounceMs = 30;           // 接点の細かな振動を1回の押下としてまとめる時間を30msにします。
constexpr uint32_t kCharacterIntervalMs = 30;  // 文字を1文字ずつ送信する間隔を30msにします。

constexpr uint8_t kLedBrightness = 32;     // RGB LEDの明るさを32/255に抑えて、消費電力と発熱を減らします。
constexpr uint32_t kLedFrameMs = 25;       // RGB LEDの色を25msごと（毎秒40回）に更新します。
constexpr uint32_t kColorSegmentMs = 750;  // 1つの色から次の色へ750msかけて変化させます。

struct Rgb {      // 1色分の赤・緑・青の明るさをひとまとめにする構造体です。
  uint8_t red;    // 赤色の明るさを0～255で保持します。
  uint8_t green;  // 緑色の明るさを0～255で保持します。
  uint8_t blue;   // 青色の明るさを0～255で保持します。
};                // Rgb構造体の定義をここで終了します。

constexpr Rgb kPalette[] = {  // ゲーミング風グラデーションで順番に使う7色を定義します。
    {255, 0, 0},              // 1色目は赤です。
    {255, 96, 0},             // 2色目はオレンジです。
    {255, 255, 0},            // 3色目は黄色です。
    {0, 255, 0},              // 4色目は緑です。
    {0, 255, 255},            // 5色目はシアン（水色）です。
    {0, 0, 255},              // 6色目は青です。
    {180, 0, 255},            // 7色目は紫です。
};                            // 7色の一覧をここで終了します。

constexpr size_t kPaletteSize = sizeof(kPalette) / sizeof(kPalette[0]);  // 配列から色の数「7」を自動計算します。

Adafruit_NeoPixel pixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);  // XIAO上の1個のGRB順・800kHz RGB LEDを制御するオブジェクトを作ります。

struct ButtonState {            // スイッチの現在状態と誤入力防止状態をまとめる構造体です。
  bool rawReleased = false;     // 補正前の生の入力が「離されている」か保持します。
  bool stableReleased = false;  // チャタリング除去後の入力が「離されている」か保持します。
  bool armed = false;           // 次の押下で文字を入力してよい状態か保持します。
  uint32_t rawChangedAtMs = 0;  // 生の入力が最後に変化した時刻をミリ秒で保持します。
};                              // ButtonState構造体の定義をここで終了します。

struct TypingState {               // 文字列を少しずつ送信するための進行状態をまとめる構造体です。
  bool active = false;             // 現在文字列を送信中か保持します。
  size_t index = 0;                // 次に送信する文字が文字列の何文字目か保持します。
  uint32_t nextCharacterAtMs = 0;  // 次の文字を送信してよい時刻を保持します。
};                                 // TypingState構造体の定義をここで終了します。

ButtonState button;                 // スイッチ状態を保存する変数を1つ作ります。
TypingState typing;                 // 文字入力状態を保存する変数を1つ作ります。
uint32_t animationStartedAtMs = 0;  // RGBグラデーションを開始した時刻を保持します。
uint32_t lastLedFrameAtMs = 0;      // RGB LEDを最後に更新した時刻を保持します。

// 指定時間が経過したかを、millisの周回にも耐えられる方法で安全に判定する関数です。
bool elapsed(uint32_t now, uint32_t since, uint32_t duration) {
  return static_cast<uint32_t>(now - since) >= duration;  // millisが約49日で周回しても正しく比較できる引き算を使います。
}                                                         // elapsed関数をここで終了します。

// 現在時刻が指定した予定時刻へ到達したかを安全に判定する関数です。
bool deadlineReached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;  // 現在時刻と予定時刻の差が0以上なら到達済みと判断します。
}                                                    // deadlineReached関数をここで終了します。

// 変化前と変化後の2色から、現在位置に応じた1つの色成分を計算する関数です。
uint8_t blendChannel(uint8_t from, uint8_t to, uint32_t position) {
  const uint32_t remaining = kColorSegmentMs - position;                                                  // 現在の色が残る割合に使う時間を計算します。
  const uint32_t value = static_cast<uint32_t>(from) * remaining + static_cast<uint32_t>(to) * position;  // 現在色と次色を経過時間に応じて混ぜます。
  return static_cast<uint8_t>((value + kColorSegmentMs / 2) / kColorSegmentMs);                           // 四捨五入して0～255の明るさへ戻します。
}                                                                                                         // blendChannel関数をここで終了します。

// 現在時刻に合わせて、7色のゲーミンググラデーションを1段階更新する関数です。
void updateGamingRainbow(uint32_t now) {
  if (!elapsed(now, lastLedFrameAtMs, kLedFrameMs)) {  // 前回のLED更新から25ms未満なら更新を見送ります。
    return;                                            // 更新時刻ではないため、すぐ呼び出し元へ戻ります。
  }                                                    // LED更新間隔の確認をここで終了します。

  lastLedFrameAtMs = now;  // 今回LEDを更新する時刻を、次回の判定用に保存します。

  const uint32_t animationTime = now - animationStartedAtMs;                // アニメーション開始からの経過時間を計算します。
  const size_t segment = (animationTime / kColorSegmentMs) % kPaletteSize;  // 現在どの2色の間を移動中か求めます。
  const size_t nextSegment = (segment + 1) % kPaletteSize;                  // 次の色を求め、紫の次では剰余演算によって先頭の赤へ戻します。
  const uint32_t position = animationTime % kColorSegmentMs;                // 2色間の変化がどこまで進んだか求めます。

  const Rgb from = kPalette[segment];                                  // 変化を始める側の色を取り出します。
  const Rgb to = kPalette[nextSegment];                                // 変化して向かう側の色を取り出します。
  const uint8_t red = blendChannel(from.red, to.red, position);        // 赤成分の現在値を計算します。
  const uint8_t green = blendChannel(from.green, to.green, position);  // 緑成分の現在値を計算します。
  const uint8_t blue = blendChannel(from.blue, to.blue, position);     // 青成分の現在値を計算します。

  pixel.setPixelColor(0, red, green, blue);  // 計算したRGB値を0番目のLEDへ設定します。
  pixel.show();                              // 設定した色データを実際のRGB LEDへ送信します。
}                                            // updateGamingRainbow関数をここで終了します。

// 文字列「arigatou」を先頭から送信するための状態を準備する関数です。
void startTyping(uint32_t now) {
  typing.active = true;            // 文字列を送信中の状態へ切り替えます。
  typing.index = 0;                // 最初の文字「a」から送信するよう位置を0へ戻します。
  typing.nextCharacterAtMs = now;  // 最初の文字は待たずに送れるよう、予定時刻を現在時刻にします。
}                                  // startTyping関数をここで終了します。

// USBの接続状態を確認しながら、予定した時刻ごとに文字列を1文字ずつ送信する関数です。
void updateTyping(uint32_t now, bool usbMounted) {
  if (!typing.active) {  // 現在文字列を送信中でないか確認します。
    return;              // 送る文字がないため、すぐ呼び出し元へ戻ります。
  }                      // 文字列を送信中かどうかの確認をここで終了します。

  if (!usbMounted) {        // 送信途中でUSB接続が切れたか確認します。
    typing.active = false;  // 古い入力が再接続後に続かないよう送信を中止します。
    typing.index = 0;       // 送信位置を先頭へ戻して途中状態を破棄します。
    return;                 // USBがないため、これ以上のキーボード通信を行わず戻ります。
  }                         // USB接続状態の確認をここで終了します。

  if (!deadlineReached(now, typing.nextCharacterAtMs)) {  // 次の文字を送る予定時刻になったか確認します。
    return;                                               // まだ早い場合は何も送らず呼び出し元へ戻ります。
  }                                                       // 次の文字を送信できる時刻かどうかの確認をここで終了します。

  const char character = kMacroText[typing.index];  // 今回送る1文字を文字列から取り出します。

  if (character == '\0') {  // 文字列の末尾を表すヌル文字へ到達したか確認します。
    Keyboard.releaseAll();  // 念のため、押されたままになっている可能性のあるキーをすべて離します。
    typing.active = false;  // 文字列の送信を完了状態へ切り替えます。
    return;                 // すべての文字を送り終えたため呼び出し元へ戻ります。
  }                         // 文字列末尾の確認をここで終了します。

  Keyboard.write(static_cast<uint8_t>(character));        // 取り出した1文字を通常のUSBキーボード入力として送ります。
  ++typing.index;                                         // 次回は文字列の次の1文字を取り出すよう位置を進めます。
  typing.nextCharacterAtMs = now + kCharacterIntervalMs;  // 次の文字は30ms後に送信するよう予定します。
}                                                         // updateTyping関数をここで終了します。

// スイッチを読み取り、チャタリング除去と安全な1回押下の判定を行う関数です。
void updateButton(uint32_t now, bool usbMounted) {
  const bool rawReleased = digitalRead(kButtonPin) == HIGH;  // D0を読み、HIGHならスイッチが離されていると判断します。

  if (rawReleased != button.rawReleased) {  // 生の入力値が前回から変化したか確認します。
    button.rawReleased = rawReleased;       // 新しい生の入力値を保存します。
    button.rawChangedAtMs = now;            // 入力が変化した時刻を保存し、安定時間の計測を始めます。
  }                                         // 生の入力変化に対する処理をここで終了します。

  const bool inputIsStable = elapsed(now, button.rawChangedAtMs, kDebounceMs);  // 同じ入力が30ms続いて安定したか判定します。

  if (inputIsStable && button.stableReleased != button.rawReleased) {  // 安定した状態が前回の確定状態と異なるか確認します。
    button.stableReleased = button.rawReleased;                        // 安定した新しい状態を正式なスイッチ状態として保存します。

    if (button.stableReleased) {                           // 今回確定した変化が「キーを離した」動作か確認します。
      button.armed = usbMounted && !typing.active;         // USB接続済みかつ送信中でなければ、次の押下を受け付けます。
    } else {                                               // 今回確定した変化が「キーを押した」動作だった場合の処理です。
      if (usbMounted && button.armed && !typing.active) {  // 安全に入力を開始できる条件がすべて揃っているか確認します。
        button.armed = false;                              // 同じ長押しで再送しないよう、入力受付状態を解除します。
        startTyping(now);                                  // `arigatou`の文字送信を開始します。
      } else {                                             // USB未接続、未準備、または送信中だった場合の処理です。
        button.armed = false;                              // この押下を無視し、誤入力を防ぎます。
      }                                                    // 安全に入力できるかどうかの分岐をここで終了します。
    }                                                      // キーを離した場合と押した場合の分岐をここで終了します。
  }                                                        // 安定したスイッチ状態の変化に対する処理をここで終了します。

  if (!usbMounted) {       // USBがPCやAndroidへ接続されていないか確認します。
    button.armed = false;  // 再接続時の誤入力を防ぐため、入力受付状態を解除します。
    return;                // USB未接続中はこれ以上の準備を行わず戻ります。
  }                        // USB未接続時の処理をここで終了します。

  if (inputIsStable && button.rawReleased && button.stableReleased && !typing.active) {  // USB接続後にキーが安定して離されているか確認します。
    button.armed = true;                                                                 // 安全な解放状態を確認できたので、次の1回の押下を受け付けます。
  }                                                                                      // 起動時および再接続時の入力受付準備をここで終了します。
}                                                                                        // updateButton関数をここで終了します。

// MXスイッチ照明とは別に搭載されている、active-low方式の3色表示LEDを消灯する関数です。
void turnOffStatusLed() {
#ifdef PIN_LED_R                  // 赤色表示LEDのピン定義が存在する場合だけ、次の処理を有効にします。
  pinMode(PIN_LED_R, OUTPUT);     // 赤色表示LEDのピンを出力として設定します。
  digitalWrite(PIN_LED_R, HIGH);  // 赤色表示LEDはLOW点灯のため、HIGHにして消灯します。
#endif                            // 赤色表示LEDに対する処理をここで終了します。
#ifdef PIN_LED_G                  // 緑色表示LEDのピン定義が存在する場合だけ、次の処理を有効にします。
  pinMode(PIN_LED_G, OUTPUT);     // 緑色表示LEDのピンを出力として設定します。
  digitalWrite(PIN_LED_G, HIGH);  // 緑色表示LEDはLOW点灯のため、HIGHにして消灯します。
#endif                            // 緑色表示LEDに対する処理をここで終了します。
#ifdef PIN_LED_B                  // 青色表示LEDのピン定義が存在する場合だけ、次の処理を有効にします。
  pinMode(PIN_LED_B, OUTPUT);     // 青色表示LEDのピンを出力として設定します。
  digitalWrite(PIN_LED_B, HIGH);  // 青色表示LEDはLOW点灯のため、HIGHにして消灯します。
#endif                            // 青色表示LEDに対する処理をここで終了します。
}                                 // turnOffStatusLed関数をここで終了します。

}  // このファイル内だけで使う無名namespaceをここで終了します。

// XIAOの電源投入後に1回だけ実行され、スイッチ・USB・RGB LEDを初期化する関数です。
void setup() {
  pinMode(kButtonPin, INPUT_PULLUP);  // D0を内部プルアップ付き入力にし、押下時LOWとして読めるようにします。
  turnOffStatusLed();                 // MX照明以外の表示LEDを消して、余計な光を抑えます。

  pixel.begin();                                                                 // RGB LEDのデータピンを出力として初期化し、先にLOWで安定させます。
  pixel.clear();                                                                 // RGB LEDへ送る内部色データを消灯状態にします。
  pinMode(NEOPIXEL_POWER, OUTPUT);                                               // RGB LEDへ給電するGPIO11を出力として設定します。
  digitalWrite(NEOPIXEL_POWER, HIGH);                                            // GPIO11をHIGHにしてRGB LEDへ電源を供給します。
  delay(10);                                                                     // RGB LEDの電源が安定するまで10msだけ待ちます。
  pixel.setBrightness(kLedBrightness);                                           // RGB LEDへ送る全色の出力輝度を32/255相当に調整します。
  pixel.setPixelColor(0, kPalette[0].red, kPalette[0].green, kPalette[0].blue);  // 起動直後の色をパレット先頭の赤に設定します。
  pixel.show();                                                                  // 起動直後の赤色データを実際のRGB LEDへ送信します。

  Keyboard.begin();  // XIAOをUSBキーボードとして使用する準備を開始します。

  const uint32_t now = millis();                         // 初期化時点の起動後経過時間を取得します。
  button.rawReleased = digitalRead(kButtonPin) == HIGH;  // 起動直後の生のスイッチ状態を読み取ります。
  button.stableReleased = button.rawReleased;            // 起動直後は生の状態を仮の安定状態として保存します。
  button.rawChangedAtMs = now;                           // ここから30ms安定したか測るため、現在時刻を保存します。
  button.armed = false;                                  // 押したまま起動した場合に誤入力しないよう、必ず未受付状態から始めます。

  animationStartedAtMs = now;  // RGBグラデーションの開始時刻を現在時刻に設定します。
  lastLedFrameAtMs = now;      // LED更新間隔を測る基準時刻を現在時刻に設定します。
}                              // setup関数をここで終了します。

// loop関数はsetup関数の終了後から電源が切れるまで、内部の処理を上から順に何度も繰り返す特別な関数です。
void loop() {
  const uint32_t now = millis();          // 今回の繰り返し処理で共通して使う現在時刻を取得します。
  const bool usbMounted = tud_mounted();  // USBがホストに認識され通信可能か確認します。

  updateButton(now, usbMounted);  // スイッチ状態を更新し、必要なら文字入力を開始します。
  updateTyping(now, usbMounted);  // 送信中なら、予定時刻に次の1文字を送ります。
  updateGamingRainbow(now);       // キー入力を妨げずにRGBグラデーションを更新します。
}                                 // loop関数をここで終了し、直後にまた先頭から繰り返します。
