# Command Line

[← README](../README.md) · [Troubleshooting](../TROUBLESHOOTING.md)

`ApexSenseBridge.exe` is the engine. Without a command it opens the Tray app;
`ApexSenseBridge.exe help` lists every command and option.

```text
ApexSenseBridge.exe list
ApexSenseBridge.exe diagnose [--all-hid] [--json]
ApexSenseBridge.exe identify [index]
ApexSenseBridge.exe input-status [index] [--seconds N] [--json]
ApexSenseBridge.exe audio-devices [--json]
ApexSenseBridge.exe test-rt [index]
ApexSenseBridge.exe test-trigger [index] [--side lt|rt|both] [--seconds N]
ApexSenseBridge.exe test-rumble [index] [--left 0..255] [--right 0..255] [--seconds N]
ApexSenseBridge.exe test-audio-haptics [index] --pid N [--delay 0..400] [--strength 0..200]
ApexSenseBridge.exe test-gyro [index] [--stream] [--seconds N]
ApexSenseBridge.exe test-profile-switch [index] [--target 1..4]
ApexSenseBridge.exe xbox-icons [--folder PATH]
ApexSenseBridge.exe restore-controller-visibility
```

The options of a session (`bridge-triggers`) are described with the matching setting in
[Tray settings](SETTINGS.md), [Touchpad](TOUCHPAD.md) and [APEX 6 Pro haptics](APEX6_HAPTICS.md).
