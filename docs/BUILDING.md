# Building From Source

[← README](../README.md) · [Release checklist](../RELEASE_CHECKLIST.md)

## Build Requirements

- Windows 10 / 11 x64
- Visual Studio 2022 or 2026 Build Tools (Desktop C++ & Windows SDK)
- MSBuild and .NET Framework 4.6.2 targeting tools for Tray and Playnite
- CMake 3.25+
- Inno Setup 6 (for packaging)

```powershell
# 1. Build native engine and tests
.\scripts\build-windows.ps1
ctest --test-dir .\build-win -C Release --output-on-failure

# 2. Build VIIPER backend and installer
.\scripts\build-libviiper-windows.ps1
.\scripts\build-installer.ps1
.\scripts\verify-version-consistency.ps1 -CheckArtifacts
```

There is one canonical local Tray executable:
`build-win\Release\ApexSenseBridgeTray.exe`. Files below `obj` are compiler
intermediates and must not be launched; the Tray build removes its intermediate
executable automatically. The repository root never contains runnable copies,
and `dist` is reserved for packaged release artifacts. The portable build
removes its expanded staging directory after creating the ZIP.

Before publishing a tag, follow the clean-VM matrix in
[`RELEASE_CHECKLIST.md`](../RELEASE_CHECKLIST.md). The release workflow rejects a
tag/version mismatch, a stale package, a bad checksum or an unsigned payload.

