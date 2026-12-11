# CanWeather for Palm OS

CanWeather is a Palm OS client for Environment and Climate Change
Canada's GeoMet weather services. It displays current conditions, alerts, a
five-day temperature graph, a multi-period forecast, city search, and an
animated rain-rate radar view.

The radar view combines GeoMet radar frames with Natural Resources Canada's
Canada Base Map – Transportation. It caches and animates eleven frames spanning
one hour. The application decodes PNG images directly with Mark Adler's small
`puff` DEFLATE implementation and supports classic 160x160 displays. On Palm OS
5 devices with a dynamic input area, the UI adapts to the live form and control
bar bounds in portrait or landscape, including devices such as the Palm TX.

## Screenshots

| Current conditions | Weekly forecast |
| --- | --- |
| ![Current conditions in Toronto](docs/screenshots/current-conditions.png) | ![Weekly weather forecast](docs/screenshots/weekly-forecast.png) |
| Radar | City selection |
| ![Animated radar view](docs/screenshots/radar.png) | ![Searchable Canadian city list](docs/screenshots/city-selection.png) |

Captured in CloudpilotEmu with a Tungsten E3 ROM. Weather and radar content is
representative.

## Repository layout

- `src/`: application, networking, weather parsing, radar decoding, and views
- `resources/`: Palm resources, city catalogue, and condition artwork
- `tests/`: host-side HTTP buffer, weather parser, radar, and city catalogue tests
- `tools/`: scripts for regenerating the catalogue and weather artwork
- `toolchain/`: the application linker script

## Requirements

- macOS with Xcode Command Line Tools and Homebrew, or Linux with ordinary
  build tools
- Python 3 with Pillow
- ImageMagick with SVG support
- sibling `palm-toolchain` and `palm-tls` repositories

The expected layout is:

```text
projects/
  palm-toolchain/
  palm-tls/
  palm-canada-weather/
```

Set `TOOLCHAIN_ROOT`, `PALM_TOOLCHAIN_PREFIX`, or `PALM_TLS_ROOT` when using a
different layout.

## Setup and build

Bootstrap `palm-toolchain` and `palm-tls` according to their READMEs first.
Use the [PalmTLS v0.1.15 source tag](https://github.com/palmsnipe/palm-tls/tree/v0.1.15)
to match the release build. Set
`PALM_TLS_ROOT` to a separate checkout of that tag if needed.
The Palm OS SDK is provided by the user while bootstrapping the toolchain.

Install this repository's small set of host tools:

```sh
brew bundle
```

On Ubuntu 24.04, install the equivalent application-specific packages:

```sh
sudo apt-get install -y \
  imagemagick librsvg2-bin nodejs python3 python3-pil
```

Build the default debug application, PalmTLS Modern dependency, and run all
host and PRC checks:

```sh
make test
```

Build the optimized application with:

```sh
make release
```

Generated files remain under the ignored `build/` directory. `make clean`
removes them. The source weather artwork and generated city catalogue required
for an offline build are committed to the repository.

## Automated builds and releases

The GitHub Actions workflow builds and tests CanWeather on pushes to `main` and
on manual runs. It uses the pinned Palm toolchain container and checks out the
exact PalmTLS revision recorded in the workflow. Every successful run provides
`CanWeather.prc` as a downloadable workflow artifact for 30 days.
PalmTLS itself is not rebuilt by this workflow because its own repository
already builds and validates the installable library variants.

Tags matching the version in `app.mk` create a draft GitHub release containing
the release PRC and the checksum-verified PalmTLS Modern libraries for 68K and
ARM devices. For example, version `0.1.5` is released by pushing tag `v0.1.5`.
Review and publish the draft from GitHub after testing the PRCs.

Because the toolchain container includes the user-supplied Palm OS SDK, the
repository needs a `PALM_TOOLCHAIN_REGISTRY_TOKEN` Actions secret with read
access to the private `ghcr.io/palmsnipe/palm-toolchain-sdk` package.

## Install

CanWeather targets Palm OS 3.5 and later. The bundled PalmTLS 0.1.15 Modern
libraries support Palm OS 4 and later on 68K and Palm OS 5 on ARM.
Download a GitHub release and install the library for your device.

```text
PalmTLS68K-Modern.prc  (68K Palm OS 4 devices)
PalmTLSArm-Modern.prc  (ARM Palm OS 5 devices)
```

Then install:

```text
CanWeather.prc
```

HTTP parsing is compiled directly into CanWeather, so there is no additional
HTTP PRC to install.

CanWeather selects TLS 1.2 when the installed library supports it and TLS 1.3
otherwise. CanWeather does not supply trust anchors or verify server
certificates. Do not use it for sensitive information.

## Emulator testing

Use a copy of a prepared CloudpilotEmu session and enable native networking.
For example, with a Palm m515 session and the sibling emulator checkout:

```sh
cp /path/to/m515-session.img build/m515-test.img
../cloudpilot-emu/src/cloudpilot/cloudpilot-emu \
  --net-native --overclock 128 build/m515-test.img
```

Once `automation-status` reports ready, install the 68K Modern library and
`build/release/CanWeather.prc`, then run `launch CanWeather`. For an ARM session,
use `cp-uarm --net-native` and the ARM Modern library instead.

The native 68K CLI's `--speed` accelerates Palm OS timers as well as execution.
Use `--overclock` (available in the sibling fork's native CLI) for CPU-only
acceleration, equivalent to the browser emulator's **Overclock** control. Very
high native speeds can expire networking deadlines before a server responds;
at `--speed 512`, the radar basemap can time out during the TLS handshake and
leave only the precipitation overlay visible. Leave `--speed` at its default
of 1 for networking tests.

## Refresh bundled data

The normal build is offline. To download the current Environment and Climate
Change Canada fallback GIF artwork and regenerate the GeoMet city catalogue,
run:

```sh
make assets
```

This intentionally changes tracked files; review those changes before
committing them. See [THIRD_PARTY.md](THIRD_PARTY.md) for attribution and reuse
terms.

## License

Copyright (C) 2026 Cyril Morales.

Original source code in this repository is licensed under the GNU General
Public License, version 3 or (at your option) any later version. See `LICENSE`.
Bundled third-party code, data, and artwork retain their own terms as described
in `THIRD_PARTY.md`.
