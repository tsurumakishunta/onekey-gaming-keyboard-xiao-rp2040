// このファイルは、ASCII文字を日本語JIS配列のUSB HIDキーへ変換する機能の公開仕様を定義します。
#pragma once  // 同じヘッダーファイルが複数回読み込まれても、定義が重複しないようにします。

#include <Arduino.h>  // uint8_tやArduino環境の基本型を使用できるようにします。

namespace onekey {  // OneKey専用の型や機能を他のライブラリと区別する名前空間を開始します。

struct JisKeyStroke {  // 1文字を送るために必要な修飾キーと通常キーをひとまとめにします。
  uint8_t modifier;    // Shiftなどの修飾キーをUSB HIDのビット値で保持します。
  uint8_t keycode;     // 実際に押す通常キーをUSB HID Usage IDで保持します。
};                     // JisKeyStroke構造体の定義をここで終了します。

class JisKeyboard {  // 日本語JIS配列としてASCII文字を送信するクラスを定義します。
 public:             // アプリケーション側から呼び出せる公開機能をここから定義します。
  // USB HIDキーボードを初期化し、押されたままのキーがない状態にするメソッドです。
  void begin();  // JISキーボード送信機能の使用準備を開始します。

  // 指定されたASCII文字をJIS配列のキー押下として送信し、成功したか返すメソッドです。
  bool pressAscii(char character);  // 文字をキー情報へ変換してUSB HIDレポートを送ります。

  // 現在押されている修飾キーと通常キーをすべて解放するメソッドです。
  void releaseAll();  // 全キー解放レポートをUSBホストへ送ります。

  // ASCII文字をJIS配列の修飾キーとキーコードへ変換し、対応可否を返すメソッドです。
  static bool mapAscii(char character, JisKeyStroke& stroke);  // 変換結果を呼び出し元のstrokeへ格納します。

 private:  // クラス内部だけで使用し、外部へ直接公開しない機能をここから定義します。
  // 修飾キーと通常キーからUSB HIDキーボードレポートを作って送るメソッドです。
  bool sendReport(uint8_t modifier, uint8_t keycode);  // TinyUSBが送信可能なときだけレポートを送ります。
};  // JisKeyboardクラスの定義をここで終了します。

extern JisKeyboard KeyboardJis;  // プログラム全体で共有するJISキーボード送信オブジェクトを宣言します。

}  // OneKey専用の名前空間をここで終了します。
