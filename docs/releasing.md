# Releasing

1. Set the version in `CMakeLists.txt` and in `packaging/arch/PKGBUILD`.
2. Add a section for it at the top of `CHANGELOG.md`.
3. Tag the commit and push the tag: `git tag v0.1.0 && git push origin v0.1.0`.

The Release workflow checks that the tag matches the version, builds, runs the module tests and
publishes the release with that section as its notes. The release carries an AppImage, a build
for Arch Linux and their checksums.

`packaging/appimage/build.sh build out` makes the AppImage from a build on your machine. CI
makes one on every pull request and runs it on Ubuntu 22.04.
