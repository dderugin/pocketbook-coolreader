# CoolReader for PocketBook

[![Latest release](https://img.shields.io/github/v/release/dderugin/pocketbook-coolreader)](https://github.com/dderugin/pocketbook-coolreader/releases/latest)
[![License: GPL v2](https://img.shields.io/badge/license-GPL%20v2-blue.svg)](LICENSE)

CoolReader is a free, open-source EPUB and FB2 reader for PocketBook Linux.
Adjust the page to suit your eyes, look up words offline, and pick up where you
left off.

[Get CoolReader](https://readertools.eu/coolreader/downloads/) · [Check compatibility](DEVICE-SUPPORT.md) · [Read the manual](https://readertools.eu/coolreader/manual/) · [Release notes](docs/releases/)

## What you can do

- **Fine-tune the page.** Adjust font weight, line spacing, and margins. Use reader defaults or save settings for an individual book.
- **Look up a word while you read.** Keep the page in view with offline StarDict and PocketBook dictionaries.
- **Read Arabic and Hebrew.** CoolReader 1.0.12 supports right-to-left text in EPUB and FB2, including Arabic ligatures and Hebrew vowel marks.
- **Find your place again.** Reopen a book at your saved position, or use bookmarks, chapter navigation, and in-book search.

## Screenshots

CoolReader 1.0.12 on a PocketBook Touch HD 3, showing settings, an offline
word lookup, and right-to-left reading in Arabic and Hebrew.

<p>
<a href="docs/screenshots/1.0.12/settings.png"><img src="docs/screenshots/1.0.12/settings.png" width="185" alt="Settings screen showing the Reader defaults scope and the Font &amp; text, Page layout, Screen &amp; sleep, and Controls groups"></a>
<a href="docs/screenshots/1.0.12/dictionary-on-page.png"><img src="docs/screenshots/1.0.12/dictionary-on-page.png" width="185" alt="CoolReader dictionary panel open over Pride and Prejudice, showing the entry for humour"></a>
<a href="docs/screenshots/1.0.12/reading-arabic.png"><img src="docs/screenshots/1.0.12/reading-arabic.png" width="185" alt="Kalila wa Dimna open in CoolReader with connected Arabic letters and right-aligned text"></a>
<a href="docs/screenshots/1.0.12/reading-hebrew.png"><img src="docs/screenshots/1.0.12/reading-hebrew.png" width="185" alt="The Legend of Three and Four open in CoolReader with Hebrew vowel marks"></a>
</p>

## Performance in our tests

In a controlled ARM64 Linux engine benchmark, CoolReader opened an illustrated
FB2 in a ZIP in a median **1.04 s**, compared with **1.22 s** for KOReader
v2026.07.1. Results varied by book. The test excluded physical PocketBook
storage and E Ink refresh. [More results and methodology](https://readertools.eu/coolreader/#performance).

## Compatibility

The shared package requires a registered PocketBook model with ARMv7 Linux
soft-float firmware and firmware API 6.10 or later. Automated firmware checks
cover Touch HD 3, Verse, Verse Pro, Era, InkPad 4, and InkPad Color 3. See the
[device matrix](DEVICE-SUPPORT.md) for tested firmware versions, experimental
profiles, and physical-device validation status.

## Install and update

1. Download the shared CoolReader ZIP and close CoolReader if it is running.
2. Connect the reader by USB, back up the existing installation, and merge the
   ZIP's `system/` and `applications/` folders into the reader's storage.
3. Safely eject the reader and open **Applications → CoolReader**.

To choose which books open in CoolReader, use **Settings → Default reader**.
For offline dictionaries, open **Dictionary** from the reader menu, tap the
current dictionary name, and choose **Get dictionaries**.

Existing shared installations can check for Wi-Fi updates in **Settings →
About & updates → Check for updates**. Use USB for the first shared installation
when upgrading from the older Touch HD 3-only build. Backups and troubleshooting
are covered in the [installation guide](README-pocketbook-armv7.txt).

## Build and test

With Docker, Python 3.9 or later, and `curl` available, run this from the repository root:

```sh
CR3_REVISION=local bash tools/docker-build-pocketbook.sh pocketbook-armv7-softfp
```

The build checks the ARM binary against the pinned firmware, runs the regression
suite, and writes the shared ZIP, checksum, test report, and debug symbols to
`dist/`. See [BUILDING.md](BUILDING.md) for Docker setup on Apple Silicon,
native Linux builds, and the separate `pb632-fw6` target.

## License

This fork builds on [blchinezu/pocketbook-coolreader](https://github.com/blchinezu/pocketbook-coolreader)
and the original CoolReader by Vadim Lopatin and contributors. The project is
licensed under [GPL version 2](LICENSE). Third-party components retain their own licenses.
