# Third-party notices

## OpenFlydigi

The Flydigi identity request/reply layout, Apex 5 DeviceType allowlist, and
related protocol behavior, and the DualSense adaptive-trigger translation in
`src/dualsense/AdaptiveTriggerTranslation.*`, were ported from and
validated against OpenFlydigi:

- Project: https://github.com/mkaliaha/openflydigi
- Reference commit: `8477300f1bd0cdd0e4a277a544aa9b151c623e62`
- Reference files: `flydigi/device.py`, `flydigi/identity.py`,
  `flydigi/motion.py`, `flydigi/effects.py`, `flydigi/ds5.py`,
  `flydigi/relay.py`, and `PROTOCOL.md`
- Copyright: 2026 Mikalai Kaliaha
- License for the referenced implementation: MIT

MIT License

Copyright (c) 2026 Mikalai Kaliaha

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
## SteamlessController DualSense fork

The VIIPER request framing, patched-sidecar compatibility checks, compact
DualSense feedback framing, and Windows sidecar lifecycle in
`src/dualsense/*` and `src/platform/windows/WindowsVirtualDualSense.cpp` were
adapted from and validated against the SteamlessController DualSense fork:

- Project: https://github.com/david419kr/steamless-controller-XB-PS-NS
- Reference commit: `e19e874e00938eff2ee28d1a928dc2ab58bf9b75`
- Reference files (paths in that project at the reference commit):
  `src/app/ViiperClient.*`, `src/app/VirtualControllerTypes.*`, and
  `src/steam/SteamController.cpp`
- The VIIPER patch maintained in this repository is
  `third_party/viiper-patches/viiper-v0.9.0-asb.patch`
- Copyright: 2026 Dylan Deverill; 2026 david419kr
- License for the referenced main application implementation: MIT

MIT License

Copyright (c) 2026 Dylan Deverill
Copyright (c) 2026 david419kr

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## VIIPER and usbip-win2 runtime components

The offline installer redistributes the pinned patched VIIPER integrated
library and sidecar fallback (GPL-3.0-or-later), built from VIIPER v0.9.0
(commit `ef817d51ca1175c86c6c485c0bf52822c5d6ae49`) with
`third_party/viiper-patches/viiper-v0.9.0-asb.patch`, plus the OSSign
usbip-win2 0.9.8.0 x64 release installer built from upstream commit
`83bd1f781d57ed6efdf15530c55710cf5d4482bc` and signed through Microsoft
attestation (BSD-2-Clause). The corresponding VIIPER source reference/patch and
complete license texts are installed under `Licenses`.

## Capstone disassembler

The search for Xbox button icons (`src/xbox_icons`) reads the code of a running game with
Capstone 5.0.9. `third_party/capstone` holds its unmodified headers and `capstone.dll` from the
official Python package `capstone-5.0.9-py3-none-win_amd64.whl`:

- Project: https://www.capstone-engine.org
- License: BSD-3-Clause; the complete text is in `third_party/capstone/LICENSE.TXT` and is
  installed under `Licenses`

## VIIPER sidecar Go modules

`libVIIPER.dll` links only `golang.org/x/crypto`, `golang.org/x/exp` and
`golang.org/x/sys` (BSD-3-Clause). The fallback `viiper.exe` links the following
Go modules as well, at the versions of VIIPER v0.9.0. The charm.land,
charmbracelet, clipperhouse, atotto, lucasb-eyer, mattn, muesli, rivo and xo
modules and `golang.org/x/sync` are new with VIIPER v0.9.0 (its interactive
installer interface, which ApexSenseBridge never opens).

| Module | Version | License | Copyright |
|---|---|---|---|
| charm.land/bubbles/v2 | v2.2.1 | MIT | 2020-2026 Charmbracelet, Inc. |
| charm.land/bubbletea/v2 | v2.1.0 | MIT | 2020-2026 Charmbracelet, Inc. |
| charm.land/lipgloss/v2 | v2.0.6 | MIT | 2021-2026 Charmbracelet, Inc. |
| github.com/charmbracelet/colorprofile | v0.4.3 | MIT | 2020-2024 Charmbracelet, Inc |
| github.com/charmbracelet/ultraviolet | v0.0.0-20261008173134-6b8d4baf91b4 | MIT | 2025 Charmbracelet, Inc |
| github.com/charmbracelet/x/ansi | v0.11.9 | MIT | 2023 Charmbracelet, Inc. |
| github.com/charmbracelet/x/term | v0.2.2 | MIT | 2023 Charmbracelet, Inc. |
| github.com/charmbracelet/x/windows | v0.2.2 | MIT | 2023 Charmbracelet, Inc. |
| github.com/clipperhouse/displaywidth | v0.11.0 | MIT | 2025 Matt Sherman |
| github.com/clipperhouse/uax29/v2 | v2.7.0 | MIT | 2020 Matt Sherman |
| github.com/lucasb-eyer/go-colorful | v1.4.1 | MIT | 2013 Lucas Beyer |
| github.com/mattn/go-runewidth | v0.0.30 | MIT | 2016 Yasuhiro Matsumoto |
| github.com/muesli/cancelreader | v0.2.2 | MIT | 2022 Erik Geiser and Christian Muehlhaeuser |
| github.com/rivo/uniseg | v0.4.7 | MIT | 2019 Oliver Kuederle |
| github.com/xo/terminfo | v1.0.0 | MIT | 2016 Anmol Sethi |
| github.com/atotto/clipboard | v0.1.4 | BSD-3-Clause | 2013 Ato Araki |
| golang.org/x/sync | v0.23.0 | BSD-3-Clause | 2009 The Go Authors |
| github.com/alecthomas/kong | v1.16.1 | MIT | 2018 Alec Thomas |
| github.com/alecthomas/kong-toml | v0.4.1 | MIT | 2018 Alec Thomas |
| github.com/alecthomas/kong-yaml | v0.2.0 | no license file in the module | - |
| github.com/ncruces/zenity | v0.10.15 | MIT | 2019-2026 Nuno Cruces |
| github.com/pelletier/go-toml | v1.9.5 | MIT (`localtime.go`: Apache-2.0) | 2013-2021 Thomas Pelletier, Eric Anderton |
| gopkg.in/yaml.v3 | v3.0.1 | MIT and Apache-2.0 | 2006-2011 Kirill Simonov; 2011-2016 Canonical Ltd. |
| fyne.io/systray | v1.12.2 | Apache-2.0 | 2014 Brave New Software Project, Inc. |
| github.com/godbus/dbus/v5 | v5.1.0 | BSD-2-Clause | 2013 Georg Reinke, Google |
| golang.org/x/crypto | v0.58.0 | BSD-3-Clause | 2009 The Go Authors |
| golang.org/x/exp | v0.0.0-20260908205506-85c1c2202aba | BSD-3-Clause | 2009 The Go Authors |
| golang.org/x/image | v0.44.0 | BSD-3-Clause | 2009 The Go Authors |
| golang.org/x/sys | v0.49.0 | BSD-3-Clause | 2009 The Go Authors |
| golang.org/x/term | v0.47.0 | BSD-3-Clause | 2009 The Go Authors |

MIT License (the copyright holders are those listed above for each MIT module)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

BSD-3-Clause License (the copyright holders are those listed above for each
BSD-3-Clause module; the third clause names The Go Authors' employer, Google
LLC, for the golang.org/x modules and @atotto for github.com/atotto/clipboard)

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.
3. Neither the name of Google LLC nor the names of its contributors may be used
   to endorse or promote products derived from this software without specific
   prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

BSD-2-Clause License (github.com/godbus/dbus/v5)

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Apache License 2.0 (fyne.io/systray, `localtime.go` of github.com/pelletier/go-toml,
and the files of gopkg.in/yaml.v3 not covered by its MIT license; the yaml.v3
notice reads "Copyright 2011-2016 Canonical Ltd."): the complete text is in the
`LICENSE` file of each module at the version listed above and at
http://www.apache.org/licenses/LICENSE-2.0.

## HidHide

The mandatory DualSense-mode physical-controller isolation uses the public HidHide IOCTL
contract and configuration semantics. The implementation was validated against:

- Project: https://github.com/nefarius/HidHide
- Reference commit: `2b950fd9393e1644b4199f6eb4999e1720f0c6e9`
- Reference files: `Shared/HidHideIoctlContract.h`,
  `HidHideCLI/src/FilterDriverProxy.cpp`, and `DEVELOPER.md`
- Copyright: 2020 Eric Korff de Gidts; 2021-2024 Benjamin Höglinger-Stelzer
- License: MIT

The offline installer redistributes the official signed HidHide 1.5.230 x64
installer and its MIT license. It leaves a pre-existing installation owned by
the user unless complete dependency removal is explicitly requested.

## Playnite SDK

The Playnite integration plugin (`playnite/ApexSenseBridge`) references and compiles against the Playnite SDK:

- Project: https://github.com/JosefNemec/Playnite
- Reference: Playnite SDK 6.16 (Playnite 10 / 11)
- Copyright: 2017-2023 Josef Nemec
- License: MIT

MIT License

Copyright (c) 2017-2023 Josef Nemec

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Playnite NX Audio Switcher

The Windows `IPolicyConfig` declaration and three-role default-endpoint update
used by `WindowsAudioEndpointProtection.cpp` were adapted from Playnite NX
Audio Switcher's `AudioDeviceManager.cs`:

- Project: https://github.com/Naerian/playnite-nx-audio-switcher
- Reference file: `AudioDeviceManager.cs`
- License: MIT

MIT License

Copyright (c) Naerian

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## Chromium Core Audio

The device-topology route used to resolve an audio endpoint to its controller
`PKEY_Device_InstanceId` was adapted from Chromium's Core Audio utility:

- Project: https://chromium.googlesource.com/chromium/src
- Reference commit: `0760405a9f0330d4a79a6d4beb48f290afc96a28`
- Reference file: `media/audio/win/core_audio_util_win.cc`
- Copyright: 2012 The Chromium Authors
- License: BSD-style (3-clause)

Copyright (c) 2012 The Chromium Authors. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.
3. Neither the name of Google Inc. nor the names of its contributors may be
   used to endorse or promote products derived from this software without
   specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## Xbox controller button glyphs

The View, Menu, D-pad and bumper (LB/RB) shapes drawn in the Tray touchpad
remapping panel (`ApexSenseBridgeTray/GameListWindow.xaml.cs`) are redrawn from
vector files on Wikimedia Commons (`Xbox View button.svg`, `Xbox Menu button.svg`,
`Xbox D-pad (U).svg`, `Xbox D-pad (R).svg`, `Xbox LB bumper.svg`,
`Xbox RB bumper.svg`):

- Source: https://commons.wikimedia.org/wiki/Category:Xbox_controller_buttons
- Author: Mliu92
- License: CC BY-SA 4.0 (https://creativecommons.org/licenses/by-sa/4.0/)
- Changes: path data copied into WPF geometry and scaled; the LB/RB label is
  drawn as text instead of the original SVG text element.
