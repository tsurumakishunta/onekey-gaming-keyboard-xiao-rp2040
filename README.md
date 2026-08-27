# OneKey Gaming Keyboard for XIAO RP2040

[日本語](#日本語) | [English](#english)

## 日本語

### このリポジトリについて

Seeed Studio XIAO RP2040と、このプロジェクトで作成した専用積層PCBを使用する、
1キーUSBゲーミングキーボード用のファームウェアです。

MXスイッチを1回押すと、USBキーボード入力として `arigatou` を1回送信します。
同時に、MXスイッチの下へ配置されたXIAOのRGB LEDが、7色のグラデーションで
常時発光します。

> [!IMPORTANT]
> このファームウェアは、今回作成した専用積層PCBの配線と部品配置を前提にしています。
> 一般的な1キーボードや、配線の異なるXIAO RP2040基板へそのまま使用するための
> 汎用ファームウェアではありません。

### 前提となる専用ハードウェア

- Seeed Studio XIAO RP2040（標準モデル）
- このプロジェクト用に作成した専用積層PCB
- XIAOの `D0`（GPIO26）とGNDの間に接続されたMXスイッチ
- XIAO上のアドレス指定RGB LEDと光る部分が重なる、透明または半透明のMXスイッチ
- データ通信対応USB-Cケーブル

ファームウェアは、次の接続を前提にしています。

```text
XIAO D0 / GPIO26 ── MXスイッチ ── GND
```

RGB LEDについては、XIAO RP2040の次のピン定義を使用します。

- RGBデータ：GPIO12（`PIN_NEOPIXEL`）
- RGB電源：GPIO11（`NEOPIXEL_POWER`）

### 主な機能

- 1回の押下につき `arigatou` を1回入力
- 長押ししても繰り返し入力しない
- 30msのチャタリング除去
- キーを押したままUSB接続しても誤入力しない
- USB再接続後は、一度キーを離してから次の入力を受け付ける
- Enter、改行、送信操作は行わない
- 赤、オレンジ、黄、緑、シアン、青、紫の7色を滑らかに循環
- キー入力とRGBアニメーションを同時に処理
- APIキー、アカウント情報、ネットワーク接続は不要

### 「ありがとう」の入力について

この機器はUnicode文字列の「ありがとう」を直接送信するものではありません。
通常のUSBキーボードとして、`a`、`r`、`i`、`g`、`a`、`t`、`o`、`u` の順に
キー入力を送信します。

- 日本語IMEがローマ字入力になっている場合：通常は「ありがとう」と入力されます。
- IMEが英数入力の場合：`arigatou` と入力されます。

安全のためEnterは送信しないため、日本語入力が未確定のままになる場合があります。
最初の動作確認は、チャットの送信欄ではなく、
空のテキストエディターで行ってください。

### VS Codeでビルドする方法

1. [Visual Studio Code](https://code.visualstudio.com/)をインストールします。
2. VS Codeへ[PlatformIO IDE](https://platformio.org/install/ide?install=vscode)拡張機能をインストールします。
3. このリポジトリをクローンまたはダウンロードし、リポジトリのフォルダーをVS Codeで開きます。
4. PlatformIOツールバーのチェックマーク（Build）を押します。

PlatformIOターミナルからビルドする場合は、次のコマンドを使用します。

```text
pio run -e xiao_rp2040
```

ビルドに成功すると、次の場所へUF2ファイルが生成されます。

```text
.pio/build/xiao_rp2040/firmware.uf2
```

### XIAO RP2040へ書き込む方法

通常はXIAOを接続し、PlatformIOツールバーの右矢印（Upload）を押します。

手動でUF2を書き込む場合は、次の手順を使用します。

1. XIAOのB（BOOT）ボタンを押したままUSBへ接続します。
2. `RPI-RP2` ドライブが表示されたらBボタンを離します。
3. 生成された `firmware.uf2` を `RPI-RP2` ドライブへコピーします。
4. XIAOが自動的に再起動します。

### 設定を変更する場所

設定値は [`src/main.cpp`](src/main.cpp) の先頭付近にまとめています。

- `kMacroText`：入力する文字列
- `kDebounceMs`：チャタリング除去時間
- `kCharacterIntervalMs`：文字を送信する間隔
- `kLedBrightness`：RGB LEDの明るさ
- `kLedFrameMs`：RGB LEDの更新間隔
- `kColorSegmentMs`：次の色へ変化するまでの時間
- `kPalette`：循環させる7色

### ファイル構成

```text
.
├── src/
│   └── main.cpp       # ファームウェア本体
├── platformio.ini     # PlatformIOのビルド設定
├── .gitignore         # 生成物をGit管理から除外する設定
├── LICENSE            # MIT License
└── README.md          # 日本語・英語の説明
```

## English

### About this repository

This repository contains firmware for a one-key USB gaming keyboard built with
a Seeed Studio XIAO RP2040 and the custom stacked PCB designed for this project.

One press of the MX switch sends `arigatou` once as standard USB keyboard input.
At the same time, the XIAO RGB LED positioned beneath the MX switch continuously
cycles through a smooth seven-color gradient.

> [!IMPORTANT]
> This firmware assumes the wiring and component placement of the custom stacked
> PCB created for this project. It is not general-purpose firmware for arbitrary
> one-key keyboards or XIAO RP2040 boards with different wiring.

### Required custom hardware

- Seeed Studio XIAO RP2040 standard model
- The custom stacked PCB designed for this project
- An MX switch connected between XIAO `D0` (GPIO26) and GND
- A transparent or translucent MX switch whose illuminated area is aligned with
  the addressable RGB LED on the XIAO
- A USB-C cable that supports data communication

The firmware expects the following switch connection:

```text
XIAO D0 / GPIO26 ── MX switch ── GND
```

It uses the following XIAO RP2040 definitions for the RGB LED:

- RGB data: GPIO12 (`PIN_NEOPIXEL`)
- RGB power: GPIO11 (`NEOPIXEL_POWER`)

### Features

- Types `arigatou` once per physical press
- Does not repeat while the key is held
- 30ms switch debounce
- Prevents accidental typing when the key is held during USB connection
- Requires a stable key release before accepting input after reconnection
- Does not send Enter, a newline, or a submit action
- Smoothly cycles through red, orange, yellow, green, cyan, blue, and purple
- Runs keyboard input and RGB animation together
- Requires no API keys, account credentials, or network connection

### About Japanese input

The device does not send the Unicode text `ありがとう` directly. It acts as a
standard USB keyboard and sends the keys `a`, `r`, `i`, `g`, `a`, `t`, `o`, and
`u` in that order.

- With a Japanese IME in Romaji mode, this normally becomes `ありがとう`.
- With an English or alphanumeric input mode, it remains `arigatou`.

Enter is intentionally omitted for safety, so Japanese input may remain
unconfirmed. Test the firmware in an empty text
editor before using it in a chat box or any field that can submit data.

### Building with VS Code

1. Install [Visual Studio Code](https://code.visualstudio.com/).
2. Install the [PlatformIO IDE](https://platformio.org/install/ide?install=vscode) extension.
3. Clone or download this repository and open its root folder in VS Code.
4. Select Build using the checkmark in the PlatformIO toolbar.

To build from a PlatformIO terminal, run:

```text
pio run -e xiao_rp2040
```

After a successful build, the UF2 file is generated at:

```text
.pio/build/xiao_rp2040/firmware.uf2
```

### Flashing the XIAO RP2040

Normally, connect the XIAO and select Upload using the arrow in the PlatformIO
toolbar.

For manual UF2 installation:

1. Hold the XIAO B (BOOT) button while connecting USB.
2. Release B when the `RPI-RP2` drive appears.
3. Copy the generated `firmware.uf2` file to the `RPI-RP2` drive.
4. The XIAO restarts automatically.

### Configuration

The main settings are grouped near the beginning of [`src/main.cpp`](src/main.cpp).

- `kMacroText`: text entered by one press
- `kDebounceMs`: switch debounce duration
- `kCharacterIntervalMs`: interval between characters
- `kLedBrightness`: RGB LED brightness
- `kLedFrameMs`: RGB LED update interval
- `kColorSegmentMs`: transition duration between colors
- `kPalette`: seven-color animation palette

### Repository contents

```text
.
├── src/
│   └── main.cpp       # Firmware source
├── platformio.ini     # PlatformIO build configuration
├── .gitignore         # Excludes generated local files
├── LICENSE            # MIT License
└── README.md          # Japanese and English documentation
```

## License

This project is licensed under the [MIT License](LICENSE).
