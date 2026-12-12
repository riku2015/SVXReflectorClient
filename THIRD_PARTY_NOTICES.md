# Third-party licenses

This project's own client code is licensed under the [GPL-3.0-only](LICENSE) terms (GNU General Public License v3, only this version; no choice of later versions). Copyright (c) 2026 SvxReflector Client contributors. External code is subject to its original terms.

| Component | How it is used | License and notices |
| --- | --- | --- |
| Opus 1.5.2 | Source code for Android and iOS builds; on desktop a system or package-manager library | BSD-3-Clause; [COPYING](third_party/opus-1.5.2/COPYING) and any component-specific notices |
| Sonic | Tempo of the shared speech history | Apache-2.0; [LICENSE](svxreflector_client_core/third_party/sonic/LICENSE) and [version information](svxreflector_client_core/third_party/sonic/PINNED.md) |
| SQLite | Amalgamation shipped with Windows; elsewhere a system library | Public Domain; [SQLite Copyright](https://www.sqlite.org/copyright.html) |
| SDL2 | External dependency of the desktop build | [zlib license](https://github.com/libsdl-org/SDL/blob/SDL2/LICENSE.txt) |
| OpenSSL 3 or later | External dependency of the desktop build | [Apache-2.0](https://www.openssl.org/source/license.html) |

If you distribute binaries or external libraries with them, provide the license and copyright notices required by the libraries. The SvxLink server is not included in this client release.