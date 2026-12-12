# GitHub publishing checklist

Publish the **contents** of this folder as a new source code repository, not the local development folder or its history. Do not publish build intermediates at the same time.

1. Verify that `LICENSE`, `README.md`, `THIRD_PARTY_NOTICES.md`, the files linked from the README (`CONTRIBUTING.md`, `SECURITY.md`, `docs/PUBLISHING.md`, `docs/USER_GUIDE.md`, `docs/images/README.md`), `CLIENT_VERSION`, `CLIENT_BUILD_NUMBER`, `client_version.cmake` and the sibling directories required by the platforms are included. Do not let GitHub add a second license alongside the README.
2. Review the list and contents of the files to be published. Also look for hidden files and machine-specific paths. The release must not contain working credentials, IP addresses from your own environment, device or user identifiers, keys, profiles, virtual environments, logs, private images, voice recordings or old repository history. Keep the third-party licenses and required copyright notices. `.gitignore` is only an additional safeguard.
3. Create a new, initially private repository on GitHub without an automatic README or license. Add only this reviewed source tree to it. Check GitHub's file view and the content of the first change. If you also want to keep the account owner's identity separate, check the account's public name and email visibility before publishing. Enable private security reporting and make the repository public only after the review.
4. Run the [platform-specific builds](../README.md#building-per-platform) starting from a clean source tree. Record in the release information only the platforms and build methods that were actually tested. If you distribute binaries, publish them separately from the source repository and include the necessary third-party notices. Before sharing the Releases page, verify that it belongs to `riku2015/SVXReflectorClient`, that each version's **Assets** contains only its intended packages, that every distributed package has a published SHA-256 checksum, and that the README Downloads link opens the all-versions Releases list. Source code archives are not installation packages.
5. Review the [image inventory](images/README.md) against the files in `docs/images/`. Check the README and [user guide](USER_GUIDE.md) in both light and dark themes. Only include reviewed, anonymized images; keep raw captures **outside** the source release.

If a real key or password has already been shared, change it. Deleting the current file does not remove it from earlier history or copies.

## Screenshots and image metadata

- Use the stable filenames in the [image inventory](images/README.md). Review crops, composites and annotated illustrations as well as screenshots.
- Use fictitious server addresses, callsigns, usernames and profile names. Prefer reserved names such as `radio.example` and `N0CALL` / `OH0TEST`.
- Hide notifications, terminal history, file paths, device names, serial numbers, Wi-Fi names and any third-party personal data. Do not show logs, packet captures, recordings or settings files.
- Remove EXIF/XMP/IPTC, GPS, device, serial, owner, comment and timestamp metadata, including embedded thumbnails. Verify the cleaned file, for example with `exiftool`.
- Add a new gallery link only after its cleaned target exists. Update the inventory and inspect both the full image and its thumbnail.
- Do not hotlink images from external services or add tracking pixels. Keep screenshots in this repository so the README remains self-contained.