#!/usr/bin/env bash
# Check that apt never takes the library away from a package that needs it (see debian/rules).
# It installs packages, so run it in the container only, with the library installed (docker/build.sh).
# Usage: docker/test_upgrade.sh <.deb of the library>
set -euo pipefail
LIB_NOW="$(realpath "$1")"
SOURCE="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$(mktemp -d)"
chmod 755 "${WORK}"
mkdir -p "${WORK}/now" "${WORK}/next" "${WORK}/bin"
cp "${LIB_NOW}" "${WORK}/now/"

# Two packages with a program that needs the library: OLD does not limit its version, like all packages before that
# limit existed (it has the name of a real one, because debian/control lists those), and NEW does.
OLD=ros-jazzy-sas-common
NEW=sas-upgrade-test
cat > "${WORK}/main.cpp" <<'CPP'
#include <marinholab/sas/core/sas_clock.hpp>
int main()
{
    marinholab::sas::core::Clock clock(0.01, false);
    clock.init();
    clock.update_and_sleep();
}
CPP

package() { # <folder> <name> <dependencies> [program]
    local root="${WORK}/root"
    rm -rf "${root}" && mkdir -p "${root}/DEBIAN" "${root}/usr/bin" "${root}/usr/share/doc/$2"
    touch "${root}/usr/share/doc/$2/test" # dpkg forgets a package when others have all of its files and folders
    if [ -n "${4:-}" ]; then cp "$4" "${root}/usr/bin/$2"; fi
    printf 'Package: %s\nVersion: %s\nArchitecture: %s\nMaintainer: Test <test@localhost>\nDepends: %s\nDescription: test\n' \
        "$2" "${VERSION}" "$(dpkg --print-architecture)" "$3" > "${root}/DEBIAN/control"
    dpkg-deb --build "${root}" "$1/$2.deb" > /dev/null
}

programs() { # <folder> <more dependencies>: build the packages for the installed version of the library
    VERSION="$(dpkg-query -W -f '${Version}' libmarinholab-sas-core)"
    g++ "${WORK}/main.cpp" -I/usr/include/eigen3 -o "${WORK}/program" -lmarinholab_sas_core -ldqrobotics
    mkdir -p "${WORK}/debian" && printf 'Source: test\n\nPackage: test\nArchitecture: any\n' > "${WORK}/debian/control"
    local depends
    depends="$(cd "${WORK}" && dpkg-shlibdeps -O program | sed 's/^shlibs:Depends=//')"
    echo "A package built with ${VERSION} depends on ${depends}"
    package "$1" "${NEW}" "${depends}$2" "${WORK}/program"
    package "$1" "${NEW}-2" "${depends}" "${WORK}/program"
    package "$1" "${OLD}" "$(sed -E 's/libmarinholab-sas-core \(<<[^)]*\),? ?//' <<< "${depends}")$2" "${WORK}/program"
}

check() { # <description> <month of the library that is expected>
    local version
    version="$(dpkg-query -W -f '${Version}' libmarinholab-sas-core)"
    [ "${version%.*}" = "$2" ] || { echo "FAIL: $1: the library is ${version}, expected $2"; exit 1; }
    for name in "${OLD}" "${NEW}"; do
        "/usr/bin/${name}" > /dev/null || { echo "FAIL: $1: ${name} does not start"; exit 1; }
    done
    echo "PASS: $1 (library ${version})"
}

programs "${WORK}/now" ""

# The library of the next month
printf '#!/bin/sh\nexec /usr/bin/date -d "%s" "$@"\n' "$(date -d "$(date +%Y-%m-15) +1 month" +%Y-%m-%d)" > "${WORK}/bin/date"
chmod +x "${WORK}/bin/date"
mkdir "${WORK}/source" && cp -R "${SOURCE}"/{cmake,CMakeLists.txt,debian,include,src,tools} "${WORK}/source/"
(cd "${WORK}/source" && export PATH="${WORK}/bin:${PATH}" && bash tools/bump-changelog.sh && dpkg-buildpackage -us -uc -b) \
    > "${WORK}/build.log" 2>&1 || { tail -40 "${WORK}/build.log"; exit 1; }
cp "${WORK}"/libmarinholab-sas-core_*.deb "${WORK}/next/"
NOW="$(dpkg-query -W -f '${Version}' libmarinholab-sas-core)" && NOW="${NOW%.*}"
dpkg -i "${WORK}"/next/libmarinholab-sas-core_*.deb > /dev/null
NEXT="$(dpkg-query -W -f '${Version}' libmarinholab-sas-core)" && NEXT="${NEXT%.*}"
# The next versions of the packages need one more package, so a plain "apt-get upgrade" can't install them
package "${WORK}/next" "${NEW}-extra" "libc6"
programs "${WORK}/next" ", ${NEW}-extra"

(cd "${WORK}/next" && dpkg-scanpackages . > Packages 2> /dev/null)
echo "deb [trusted=yes] file:${WORK}/next ./" > "${WORK}/sources.list"
APT=(apt-get -y -q -o "Dir::Etc::SourceList=${WORK}/sources.list" -o Dir::Etc::SourceParts=/dev/null)
"${APT[@]}" update > /dev/null

start() { # Go back to the versions of this month
    dpkg --purge --force-depends "${NEW}" "${NEW}-2" "${NEW}-extra" "${OLD}" > /dev/null 2>&1
    dpkg -i "${WORK}"/now/libmarinholab-sas-core_*.deb "${WORK}/now/${NEW}.deb" "${WORK}/now/${OLD}.deb" > /dev/null 2>&1
    check "$1: before" "${NOW}"
}

start "apt-get upgrade"
"${APT[@]}" upgrade
check "apt-get upgrade keeps the library when it can't upgrade all packages" "${NOW}"

start "apt-get upgrade --with-new-pkgs"
"${APT[@]}" upgrade --with-new-pkgs
check "apt-get upgrade --with-new-pkgs upgrades the library and the packages" "${NEXT}"

start "apt-get install"
"${APT[@]}" install "${NEW}-2"
check "apt-get install of a new package upgrades the others too" "${NEXT}"
rm -rf "${WORK}"
