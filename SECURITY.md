# Security Policy

## Supported Versions

Only the latest release (`1.1.x`) receives security and stability fixes.

## Reporting a Vulnerability

If you discover a security issue (for example, path handling, subprocess argument escaping, installer permissions, or media parser crashes), please report it responsibly:

- Open a **GitHub Security Advisory** (Private Vulnerability Reporting) on the repository if enabled, or open an issue without posting exploit payloads publicly until fixed.

## Architecture Security Notes

- FeatherWall contains zero network calls, zero telemetry, and zero embedded browser/JS engines.
- Out-of-process pickers and thumbnail generators pass normalized arguments without shell invocation (`cmd.exe` is only used during post-exit directory cleanup in user-writable AppData uninstall flows).
- Always verify downloaded `FeatherWall.exe` hashes against `SHA256SUMS.txt` published alongside each GitHub Release.
