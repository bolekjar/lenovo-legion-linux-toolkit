#!/bin/bash
# Builds the Fedora package from the git checkout (the committed state): the version from the release tag, the same as
# the Arch and Debian packages (release/2.31.0 -> 2.31.0, between the releases 2.31.0.r3.gabc1234), the package in
# <topdir>/RPMS/x86_64 (default ~/rpmbuild, RPM_TOPDIR).
#
# Build dependencies: sudo dnf builddep fedora/lenovo-legion-linux-toolkit.spec (cuda-nvml-devel from the NVIDIA
# repository, see the README)
set -euo pipefail

cd "$(dirname "$0")/.."

tag="$(git describe --exact-match --tags --match 'release/*' 2>/dev/null | sed 's|^release/||' || true)"
dev="$(git describe --long --tags --match 'release/*' | sed 's|^release/||;s/\([^-]*-g\)/r\1/;s/-/./g')"
version="${tag:-$dev}"
topdir="${RPM_TOPDIR:-$HOME/rpmbuild}"

# Time of the build (reproducible): the time of the commit instead of the fixed date of %changelog (rpmbuild takes it
# from %changelog only without the variable). The QML files are in the resources of the application with this time and
# Qt checks its cache of the compiled QML by it: a new release would run the QML of the old one.
export SOURCE_DATE_EPOCH="$(git log -1 --format=%ct)"

mkdir -p "$topdir/SOURCES"
git archive --prefix="lenovo-legion-linux-toolkit-$version/" -o "$topdir/SOURCES/lenovo-legion-linux-toolkit-$version.tar.gz" HEAD

rpmbuild -bb --define "_topdir $topdir" --define "pkgver $version" ${tag:+--define "legion_version $tag"} \
    fedora/lenovo-legion-linux-toolkit.spec
