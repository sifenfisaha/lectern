# Build, install and run

How to get Lectern running from a release or from source.

## Install on any distribution

Download `Lectern-<version>-x86_64.AppImage` from the
[latest release](https://github.com/sifenfisaha/lectern/releases/latest), then:

```sh
chmod +x Lectern-*-x86_64.AppImage
./Lectern-*-x86_64.AppImage
```

The AppImage carries the libraries Lectern needs. It uses the graphics drivers, fonts and
speech engine of your system. It is tested on Ubuntu 22.04, and needs an x86-64 machine.

- If it says it cannot mount, your system has no FUSE. Run it with
  `--appimage-extract-and-run`, or install the `fuse3` package.
- Text recognition reads English. For other languages, build from source and install their
  Tesseract data.

## Install on Arch Linux

Build a package from the latest release:

```sh
git clone https://github.com/sifenfisaha/lectern.git
cd lectern/packaging/arch
makepkg -si
```

Each [release](https://github.com/sifenfisaha/lectern/releases) also carries a build made on
Arch Linux, with checksums. It links to Arch's libraries, so on other distributions use the
AppImage.

## Build from source

You need a C++23 compiler, CMake 3.24 or later, Ninja, Qt 6.9 or later, Poppler with its Qt 6
bindings, Tesseract, Lua 5.5 and NSS.

On Arch Linux:

```sh
sudo pacman -S --needed qt6-base qt6-declarative qt6-shadertools qt6-svg qt6-speech \
    poppler-qt6 tesseract tesseract-data-eng lua nss cmake ninja gcc
```

Then:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

A clean build takes about five minutes on a 16-thread laptop.

Signing a PDF writes the signature's visible text in a system font, so the machine needs at
least one TrueType font, such as `ttf-liberation`. Most desktops already have one.

## Run

```sh
build/src/app/lectern                 # opens the library
build/src/app/lectern paper.pdf       # opens a file
```

To put Lectern in your application menu, install it into your home folder:

```sh
cmake --install build --prefix ~/.local
```

This installs the binary, the bundled plugins, a desktop entry and the icon. Make sure
`~/.local/bin` is on your `PATH`.

## Reading aloud needs a voice

Lectern speaks through the speech engine of your system. It does not bundle one. Without an
engine, the speaker button explains what to install. On Arch Linux, either of these works:

```sh
sudo pacman -S speech-dispatcher espeak-ng     # many languages
sudo pacman -S flite                           # small, English
```

To see which engine Lectern found:

```sh
build/src/app/lectern --speech-check
```

It prints the engine and its number of voices, or `speech: none`.

## Text recognition languages

Scanned pages are read with Tesseract's English data. Lectern recognises text on the pages you
visit, then works through the rest of the document in the background. The result is cached, so
a document is read only once.
