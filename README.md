# Mithnah (مئذنة)

> A free, open-source mosque display for Shia Ithna Ashari (Twelver)
> communities. It works without the internet and is free forever.

Mithnah is a Windows desktop application for a mosque's main-hall display.
It shows the clock, the Hijri date, the five daily prayer times with a
next-prayer countdown, banners for the coming Islamic occasions, a library
of duas, a prayer (rak'at) tracker, and an announcement banner. A phone on
the same Wi-Fi can control the screen.

**Name:** *Mithnah* is the transliteration of **مئذنة**, the minaret.
**License:** MIT (see [`LICENSE`](./LICENSE)).

## For mosque operators (non-technical)

Start here, in Arabic:

- [`docs/FOR-MOSQUE-OPERATORS.md`](./docs/FOR-MOSQUE-OPERATORS.md): the
  step-by-step guide (install, first run, mosque name and support contact,
  what to do after a power cut, pairing a phone, updates, forgotten PIN).
- [`docs/CARD-AR.md`](./docs/CARD-AR.md) and
  [`docs/card/card-ar.html`](./docs/card/card-ar.html): a one-page A4 card to
  print and hang next to the computer.

### What to download

Download the installer, **`Mithnah-<version>-setup.exe`**, from the
[GitHub Releases](../../releases) page of this repository. It is a per-user
installer (installing needs no administrator password; only the optional phone-permission
step may ask for one). The same release
carries the update packages (`*.mup`), which the installed program uses;
you do not need them for a first install.

The installer is **not code-signed yet**. Windows SmartScreen shows an
"unknown publisher" warning; the guide explains the two buttons to press
(«مزيد من المعلومات», then «تشغيل على أي حال»). Only run an installer you got
from the project's release page or from the person who supports your mosque.

Windows 7 SP1 or later (32-bit build) is the target.

### What the first release is set up for

The first release is set up for **Al-Ahsa** (Saudi Arabia): Jafari method
(the Al-Ahsa and Qatif calendar, astronomical Fajr at 18 degrees), Jafari
Hijri calendar, Riyadh time. Other places can be chosen at first run. The
city list is inside the program, so no internet is needed for that.

### Updates

- **Automatic update is on by default.** It needs an internet connection;
  without one nothing happens and no error is shown. It installs only at a
  quiet time (usually at night, away from prayer times) and rolls back by
  itself if the new version fails. It can be turned off in the settings
  (F3, then "متقدّم").
- **Update from a USB stick** is the dependable way for a mosque without
  internet: the program asks on the screen when a stick with an update
  package is put in. The guide describes it.
- **What has been shown for online update.** It is proven by rehearsal on the
  real feed: by the delta package (1.0.0 to 1.0.1, 1.0.1 to 1.0.2) and by the
  full package (1.0.0 to 1.0.2). Not shown on the real feed: a download cut in
  the middle, and "install now". Online update on Windows 7 is not proven, and
  the USB stick is the way there.

### The phone

Pairing is done from the screen: open the menu, choose "إقران الجوال",
then scan the **QR code** with the phone camera, or open the shown address
in the phone browser and type the **six-digit code**. The phone and the
computer must be on the same Wi-Fi network (or the computer's mobile
hotspot). The code and picture are valid for two minutes and renew
themselves. The PIN of the settings (4 to 8 digits, optional) is a different
thing: it protects the settings, pairing and quitting on the screen itself.

## For developers

This branch (`rebuild`) is the native rewrite: C++17 and Qt 5.15.2 Widgets.
The earlier Electron/JavaScript version (`src/`, `build-output/`,
`package.json`, and the old Node tests under `tests/`) is not part of the CMake
build, and nothing in the rebuild reads `src/` or `build-output/` (ruling 422:
ci.yml deletes both before it builds and tests). `src/` is the old Electron tree,
not built, kept only until it is removed right after 1.0.2.
`tests/fixtures/legacy-src/` is a frozen copy of the old files that the
content import tools, the golden generators and the comparison tests still
need (its README lists them). The settings import (`app/integration/legacy_migration.cpp`)
reads the old app's saved settings file on the computer, not `src/`.
Do not use the old `npm run dist:win` or `MITHNAH_*` environment variables:
they belong to that version.

### Layout

```
core/       QtCore only: prayer times, Hijri calendar, events, config, update logic
app/        Qt Widgets: the wall (mithnah.exe)
launcher/   Win32 supervisor (launcher.exe): restarts the app, applies updates
remote/     phone server (QtNetwork, QtWebSockets), phone web page, protocol schema
packaging/  NSIS installer script (packaging/nsis/mithnah.nsi)
tools/      build-time scripts (CI, update packages, PE audit); never shipped
docs/       guides; docs/rebuild/ holds the engineering conventions and rulings
```

### Build and test

The toolchain rules (Qt 5.15.2 official binaries only, one 32-bit MinGW 8.1
build on Windows, flags, no newer-than-Windows-7 APIs) are in
[`docs/rebuild/CONVENTIONS.md`](./docs/rebuild/CONVENTIONS.md). The exact,
tested commands are in [`.github/workflows/ci.yml`](./.github/workflows/ci.yml).
On Linux they come down to:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="<Qt 5.15.2 gcc_64 dir>"
cmake --build build -j 4
tools/ci/ctest-tz.sh build        # ctest under several time zones
```

### Releases

A version tag runs `.github/workflows/release.yml`, which builds the installer
(`Mithnah-<version>-setup.exe`) and the update packages and attaches them to a
**draft** release. The procedure is in [`docs/RELEASE.md`](./docs/RELEASE.md)
and the signing-key notes are in
[`docs/KEYS-PROCEDURE.md`](./docs/KEYS-PROCEDURE.md).

## Contributing

See [`CONTRIBUTING.md`](./CONTRIBUTING.md) (it may still describe the Electron
era). Pull requests are welcome and are reviewed on a best-effort basis.

## License

MIT. Third-party licences are listed in `packaging/licenses`.
