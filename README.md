# OneKey Studio for XIAO RP2040

[日本語](#日本語) | [English](#english)

**Web configurator:**
[https://tsurumakishunta.github.io/onekey-gaming-keyboard-xiao-rp2040/](https://tsurumakishunta.github.io/onekey-gaming-keyboard-xiao-rp2040/)

![OneKey Studio Web configurator](docs/images/onekey-studio-configurator.png)

## 日本語

### 概要

Seeed Studio XIAO RP2040と専用積層PCBを使った、設定を本体へ保存できる
1キーUSBキーボードです。WindowsのOneKey Studio画面からUSB接続し、
キーを押したときの文字列とRGB LEDの動作を変更できます。

設定後はWeb画面や専用アプリを起動しなくても動作します。Windows、iPhone／iPad、
Androidへ通常のUSB HIDキーボードとして接続し、保存済みの文字列を入力できます。
iOS／iPadOSとAndroidは文字入力のみを対象とし、設定変更には使用しません。

### 必要なハードウェア

- Seeed Studio XIAO RP2040
- XIAOの`D0`（GPIO26）とGNDの間に接続されたMXスイッチ
- XIAO上のアドレス指定RGB LED
- データ通信対応USB-Cケーブル
- iPhone／iPad／Androidでは、機種に合ったUSBアダプターまたはOTG接続

このリポジトリのファームウェアは、元プロジェクトの専用積層PCBを前提にしています。
配線は次のとおりです。

```text
XIAO D0 / GPIO26 ── MXスイッチ ── GND
```

### 実装済みの設定

- 入力文字列：1～128文字の半角英数字、半角記号、半角スペース
- 入力間隔：10／30／50／100 ms
- Enter、改行、タブ、日本語文字、全角文字は保存不可
- LEDは「常時光らせる」「押したときだけ光らせる」のどちらか一方
- 常時LED：単色、ゆっくり明滅、レインボー、カラーグラデーション
- 押下時LED：一瞬光る、フェード発光、2回点滅、ランダムカラー、ランダムフェード発光
- RGB色、明るさ0～100%、速度または発光時間
- 設定はXIAOのフラッシュへ保存され、USBを抜いても保持
- Web画面は日本語／英語切り替え対応

### 1. ファームウェアを書き込む

すぐ試せるビルド済みUF2は
`release/OneKey_Studio_XIAO_RP2040_v2.0.0.uf2`です。

VS CodeへPlatformIO IDE拡張機能を入れ、このフォルダーを開いてBuildを実行します。
コマンドラインでは次を実行します。

```text
pio run -e xiao_rp2040
```

生成されるファイルは次の場所です。

```text
.pio/build/xiao_rp2040/firmware.uf2
```

UF2を手動で書き込む場合は、XIAOのBOOTボタンを押したままUSBへ接続し、
表示された`RPI-RP2`ドライブへ`firmware.uf2`をコピーします。

### 2. Webコンフィギュレーターを開く

Windows版Google ChromeまたはMicrosoft Edgeで、次の公開ページを開きます。

[OneKey Studioを開く](https://tsurumakishunta.github.io/onekey-gaming-keyboard-xiao-rp2040/)

このページはGitHub PagesからHTTPSで配信され、Web Serialを使ってブラウザーから
XIAOへ直接通信します。入力文字や設定は外部サーバーへ送信されません。

オフライン時や開発中は、従来どおりlocalhost版も利用できます。
`web/index.html`を直接ダブルクリックするのではなく、次のどちらかを使用します。

最も簡単な方法は、リポジトリ直下の`start-configurator.cmd`をダブルクリックする方法です。
PlatformIO内のPythonまたは通常のPython 3を自動的に探し、
`http://127.0.0.1:8765/`を開きます。

手動で起動する場合：

```text
python tools/serve_configurator.py
```

### 3. XIAOへ接続して保存する

1. データ通信対応USBケーブルでXIAOをWindowsへ接続します。
2. OneKey Studioで「接続する」を押します。
3. ブラウザーの一覧からXIAO RP2040を選びます。
4. 本体の設定が画面へ読み込まれます。
5. 文字列とLEDを変更し、「本体へ保存」を押します。
6. 「本体に保存済みです」と表示されたら完了です。

設定画面とファームウェアは、USB CDCシリアル上の改行区切りJSONで通信します。
仕様は[`docs/USB_PROTOCOL.md`](docs/USB_PROTOCOL.md)にあります。

`main`ブランチの`web/`を更新すると、GitHub Actionsが公開ページを自動更新します。

### JIS配列について

ファームウェアは日本語JIS配列のHIDキー位置を使ってASCII文字を送ります。
接続先OSのハードウェアキーボード配列も「日本語／JIS」に設定してください。
英字のキー位置は共通ですが、`@`、`"`、`:`、`[`、`]`、`\`などの記号は、
接続先がUS配列設定だと別の文字になります。

`arigatou`のようなローマ字を保存した場合、日本語IMEがローマ字入力中なら
通常は「ありがとう」になります。IMEが英数入力なら`arigatou`のままです。
誤送信防止のためEnterは一切送信しません。

### 対応範囲

| 環境 | 文字入力 | OneKey Studioで設定 |
|---|---:|---:|
| Windows + Chrome／Edge | 対応 | 対応 |
| iOS／iPadOS | USB HIDとして対応 | 非対応 |
| Android | USB HIDとして対応 | 非対応 |

iOS／iPadOSとAndroidでの認識や給電は端末、OSバージョン、USBアダプターに依存するため、
最終確認は実機で行ってください。

### 安全な動作

- 30 msのチャタリング除去
- 長押しで文字列を繰り返さない
- 押したまま起動・再接続しても入力しない
- 文字送信中にUSBが切れた場合はキーを解放して中止
- 受信設定を全項目検証してから保存
- 保存データはバージョン番号とCRC32で破損検出
- 破損または未保存の場合は安全な初期設定へ復帰

### ファイル構成

```text
.
├── include/
│   ├── JisKeyboard.h
│   └── OneKeyConfig.h
├── src/
│   ├── JisKeyboard.cpp       # JIS ASCII→USB HID変換
│   ├── OneKeyConfig.cpp      # 検証、JSON変換、フラッシュ保存
│   └── main.cpp              # キー、LED、USB設定プロトコル
├── web/
│   └── index.html            # OneKey Studio
├── tools/
│   └── serve_configurator.py # localhostサーバー
├── docs/
│   └── USB_PROTOCOL.md
├── .github/workflows/
│   └── deploy-pages.yml     # Web画面をGitHub Pagesへ公開
├── release/
│   └── OneKey_Studio_XIAO_RP2040_v2.0.0.uf2
├── start-configurator.cmd
└── platformio.ini
```

## English

### Overview

OneKey Studio is a configurable one-key USB keyboard for the Seeed Studio
XIAO RP2040 and the custom stacked PCB. On Windows, its browser interface
connects over USB and changes the text sent by the key and the RGB LED effect.
Settings are stored in the XIAO flash and continue to work without the browser.

The saved key sequence is exposed as a standard USB HID keyboard on Windows,
iPhone/iPad, and Android. Mobile platforms are intended for text output only;
configuration is performed on Windows.

### Features

- 1–128 printable ASCII characters, including half-width symbols and spaces
- 10, 30, 50, or 100 ms character interval
- Enter, line breaks, tabs, Unicode, and full-width characters are rejected
- Either always-on lighting or press-only lighting
- Always-on: solid, breathing, rainbow, and color gradient
- On press: flash, fade, double blink, random color, and random fade
- Configurable RGB color, 0–100% brightness, and timing
- CRC-protected persistent settings
- Japanese and English configurator UI

### Build and flash

A ready-to-flash build is available at
`release/OneKey_Studio_XIAO_RP2040_v2.0.0.uf2`.

Open this folder with VS Code and PlatformIO IDE, or run:

```text
pio run -e xiao_rp2040
```

The UF2 is generated at `.pio/build/xiao_rp2040/firmware.uf2`. To flash
manually, connect the XIAO while holding BOOT and copy the UF2 to the
`RPI-RP2` drive.

### Configure on Windows

Open the hosted configurator in Google Chrome or Microsoft Edge on Windows:

[Open OneKey Studio](https://tsurumakishunta.github.io/onekey-gaming-keyboard-xiao-rp2040/)

The page is served over HTTPS by GitHub Pages and communicates directly with
the XIAO through Web Serial. Macro text and settings are not sent to an
external server.

For offline use or local development, run `start-configurator.cmd`, or run:

```text
python tools/serve_configurator.py
```

Open `http://127.0.0.1:8765/` in Chrome or Edge, select **Connect**, choose
the XIAO RP2040, edit the settings, and select **Save to device**. Do not open
`web/index.html` directly because Web Serial requires a secure context.

Pushes that change `web/` on the `main` branch automatically deploy the hosted
configurator through GitHub Actions.

### Japanese JIS output

The firmware maps printable ASCII characters to Japanese JIS HID key
positions. Set the hardware keyboard layout on the host OS to Japanese/JIS.
Symbols can differ if the host is configured for a US keyboard. An IME decides
whether a Romaji sequence such as `arigatou` appears as Japanese or ASCII.
Enter is never sent.

### Platform scope

| Platform | USB HID text | Configuration UI |
|---|---:|---:|
| Windows + Chrome/Edge | Supported | Supported |
| iOS/iPadOS | Supported as USB HID | Not supported |
| Android | Supported as USB HID | Not supported |

Actual mobile recognition and power behavior depend on the device, OS version,
cable, and USB adapter, so verify the final combination on real hardware.

## License

MIT. See [`LICENSE`](LICENSE).
