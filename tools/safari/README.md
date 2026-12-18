# Radium Safari Web Extension (MV3)

Safari for Windows was discontinued by Apple, so native desktop execution of Radium remains Windows-first (`radium-nmh.exe --safari` accepts the `--safari` flag cleanly for diagnostics/cross-platform parity).

To package the Radium MV3 extension for Safari on macOS:

1. Run `pwsh tools/safari/build_safari_extension.ps1` (stages `extension/` with `manifest.safari.json` as `manifest.json` into `build/safari-extension`).
2. Copy `build/safari-extension` to macOS and run:
   ```bash
   xcrun safari-web-extension-converter build/safari-extension \
     --app-name "Radium Safari Companion" \
     --bundle-identifier org.radiumdownloadmanager.safari
   ```
3. Build and sign the generated Xcode App Extension target, which communicates with `radium-nmh --safari` via `browser.runtime.sendNativeMessage`.
