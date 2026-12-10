# Lectern

[![CI](https://github.com/sifenfisaha/lectern/actions/workflows/ci.yml/badge.svg)](https://github.com/sifenfisaha/lectern/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/sifenfisaha/lectern)](https://github.com/sifenfisaha/lectern/releases/latest)
[![Licence: GPL-3.0-or-later](https://img.shields.io/badge/licence-GPL--3.0--or--later-blue)](LICENSE)

A desktop PDF reader for long, careful reading. Lectern keeps your highlights and notes inside
the PDF and turns what you read into flashcards, mind maps and a graph of your library. It is a
native Linux application in C++ and Qt, and it makes no network connections.

![A two-column paper open in Lectern with a highlight, a drawing and a note](docs/screenshots/reading.png)

## Install

Download the AppImage from the [latest release](https://github.com/sifenfisaha/lectern/releases/latest),
make it executable and run it. It works on any recent x86-64 distribution.

On Arch Linux, build a package instead:

```sh
git clone https://github.com/sifenfisaha/lectern.git
cd lectern/packaging/arch
makepkg -si
```

Or [build from source](docs/building.md).

## Documentation

The website is at [sifenfisaha.github.io/lectern](https://sifenfisaha.github.io/lectern/). Its
guides for building, shortcuts, plugins, privacy and the code are the files in [docs/](docs/).

## Licence

GNU General Public License, version 3 or later. See [LICENSE](LICENSE) and
[THIRD-PARTY.md](THIRD-PARTY.md).
