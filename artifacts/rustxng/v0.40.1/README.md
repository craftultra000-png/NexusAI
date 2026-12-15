# RustXNG v0.40.1 — Android aarch64 backup

This directory contains the verified RustXNG executable built and tested on Termux/Android aarch64.

- Version: `v0.40.1`
- Target: `aarch64-linux-android`
- SHA-256: `7a1976a98b77317648912e9cb73b97764000aad393cf779c01ecebf5a8079e69`
- Service address: `http://127.0.0.1:29483`

The executable is a backup/release artifact, not a host-native Sandbox binary. On Termux, install it with:

```sh
install -m 0755 rustxng-v0.40.1-aarch64-android "$PREFIX/bin/rustxng"
rustxng --bind 127.0.0.1 --port 29483
```

The PDF extraction helper packages remain separate Termux dependencies (`poppler` and `poppler-data`).
