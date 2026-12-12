# Image library

The [front page](../../README.md#screenshots) and the [illustrated user guide](../USER_GUIDE.md) use local images. Screenshots come from different builds, in Finnish and English. Examples use fictional labels in place of identifying details. They illustrate the controls, not the status of testing for a particular release.

## Screenshots

| Platform | View | File |
| --- | --- | --- |
| Linux | Main window | [Main](linux-main.png) |
| macOS | Main window · history excerpt · profile form · audio · PTT · settings menu · general settings | [Main](macos-main.png) · [History](macos-history.png) · [Profile](macos-server.png) · [Audio FI](macos-audio-fi.png) · [Audio EN](macos-audio-en.png) · [PTT FI](macos-ptt-fi.png) · [PTT EN](macos-ptt-en.png) · [Menu FI](macos-menu-fi.png) · [Menu EN](macos-menu-en.png) · [General FI](macos-general-fi.png) · [General EN](macos-general-en.png) |
| Windows | Busy channel · settings menu | [Main](windows-main.png) · [Settings](windows-settings.png) |
| Android | Full mode · speech history · compact radio main/history/settings, 160 × 128 · handset photo | [Full](android-full.png) · [Full history](android-history.png) · [POC main](android-poc.png) · [POC history](android-poc-history.png) · [POC settings](android-poc-settings.png) · [Radio](poc-radio.jpg) |
| iOS | iPhone main screen | [Main](ios-main.png) |
| Desktop CLI | Terminal excerpt from the installed macOS client’s `--help` output (no connection) | [Help](desktop-cli-help.png) |

## Illustrations

- [Showcase](showcase.png) combines desktop and Android captures. The compact screen is enlarged for readability. Android POC history and settings captures are also displayed enlarged in the front page and guides.
- [Desktop control map in English](controls-map.png) uses Linux. [The Finnish version](controls-map-fi.png) uses macOS. Match the nine numbers to the [English](../USER_GUIDE.md#desktop-controls) and [Finnish](../USER_GUIDE.fi.md#työpöydän-säätimet) tables.
- [Framed PoC radio](poc-radio-framed.png) shows the [handset photo](poc-radio.jpg) on an illustrated background.
- The history diagrams illustrate playback in [English](guide-history-flow.svg) and [Finnish](guide-history-flow-fi.svg). `brand-*.svg` supplies the wordmark, badges and navigation buttons. Keep SVGs static and self-contained.

## Adding or replacing a screenshot

1. Keep the original **outside the repository**. Use an isolated test reflector and fictitious profiles, addresses and callsigns. Never include a password, key or certificate.
2. Crop to the application. Remove notifications, other windows, device identifiers, server details, personal information and any identifying history entries. Replace private pixels irreversibly in a flattened export. Check the preview and full resolution.
3. Export a clean PNG without EXIF, text comments, timestamps, location data or embedded thumbnails. For example, with ImageMagick and ExifTool, from the release root:

   ```sh
   magick /path/to/reviewed-crop.png -strip docs/images/linux-main.png
   exiftool docs/images/linux-main.png
   ```

4. Confirm the file and any derived images are safe to share. Do not substitute screenshots from a different platform. Update this inventory and link the finished image from the guide or gallery with meaningful alternative text. The installed-Mac `--help` excerpt is documentation evidence only; it does not mean the release-copy CLI was run.
5. Follow the [publishing checklist](../PUBLISHING.md). Check for stray originals and hidden files, not just the images linked from Markdown.
