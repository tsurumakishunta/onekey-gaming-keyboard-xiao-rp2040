# OneKey Studio USB protocol

The configurator and firmware communicate over the XIAO RP2040 USB CDC serial
interface. The same USB connection also exposes the standard HID keyboard
interface. Every protocol message is one UTF-8 JSON object followed by `LF`.
The current protocol version is `1`.

## Commands

### Identify the device

Request:

```json
{"command":"hello"}
```

Response:

```json
{"ok":true,"device":"OneKey Studio","board":"XIAO RP2040","firmware":"2.0.0","protocol":1}
```

### Read the saved configuration

Request:

```json
{"command":"get"}
```

Successful responses contain the full `config` object described below.

### Validate, save, and immediately apply a configuration

Request:

```json
{
  "command": "set",
  "config": {
    "text": "arigatou",
    "intervalMs": 30,
    "ledMode": "always",
    "always": {
      "pattern": "rainbow",
      "color": "#766CFF",
      "brightness": 100,
      "speedMs": 750
    },
    "press": {
      "effect": "fade",
      "color": "#FF78C9",
      "brightness": 100,
      "durationMs": 300
    }
  }
}
```

The firmware validates the whole object before writing flash. A successful
response returns the normalized full configuration. A rejected request returns
`{"ok":false,"error":"invalid_config","detail":"..."}` and does not
change the active or saved settings.

### Restore firmware defaults

Request:

```json
{"command":"factoryReset"}
```

This command is supported by the firmware protocol but is intentionally not
exposed in the current web interface.

## Accepted values

- `text`: 1–128 printable ASCII characters (`U+0020` through `U+007E`)
- `intervalMs`: `10`, `30`, `50`, or `100`
- `ledMode`: `always` or `press`
- always `pattern`: `solid`, `breathe`, `rainbow`, or `gradient`
- press `effect`: `flash`, `fade`, `blink2`, `random`, or `randomFade`
- colors: `#RRGGBB`
- brightness: integer `0`–`100`
- always `speedMs`: `200`–`2400`, in 50 ms steps
- press `durationMs`: `50`–`1500`, in 50 ms steps

Enter, line feed, tab, and all non-ASCII characters are rejected.
