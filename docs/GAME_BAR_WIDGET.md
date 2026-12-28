# Xbox Game Bar Widget

[← README](../README.md) · [Tray settings](SETTINGS.md)

- A widget for Xbox Game Bar (Win+G) shows the bridge state and, in game and with the controller alone, changes the trigger and grip strength, grip mute, trigger effects and the touchpad profile, listing the profile's gestures with the Tray's glyphs. **Remember for this game** stores the strengths as that game's tuning. It follows the Tray language. It needs the Tray running or, in the Xbox full-screen experience through Playnite (where the Tray is not started), the Playnite extension, which then answers the widget itself; in that case **Remember for this game** is not offered.
- It is a separate MSIX package, not in the installer or the release assets yet. `scripts\build-widget.ps1` (with `-TestCertificate`, `-CertificatePath` and `-CertificatePassword`, or `-Unsigned`) builds it into `dist\widget` and writes `ApexSenseBridgeWidget-<version>-x64.zip`: the package, its framework dependencies and `Install-ApexSenseBridgeWidget.ps1`. Building needs the Visual Studio *Universal Windows Platform build tools* component.
- Install it as the normal user with `Install-ApexSenseBridgeWidget.ps1` (Windows 10 1809 or later, Xbox Game Bar installed). A package signed with the test certificate also needs `-TrustCertificate`; `-Uninstall` removes it. Then open Game Bar and pick **ApexSenseBridge** in the widget menu.

