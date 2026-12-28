#!/usr/bin/env bash
# Installs the .rpm built on Ubuntu in a Fedora or openSUSE container, checks it, then removes it (#316).
# The CI (rpm-install job) runs it as root: docker run -v "$PWD/packages:/pkgs:ro" -v "$PWD/tools/ci:/ci:ro" <image> bash /ci/rpm-install-test.sh
# The requirements found by rpmbuild come from Ubuntu libraries: dnf or zypper fails here when one of
# them has another name (or a newer version) in the distribution.
set -euo pipefail

pkg_dir="${1:-/pkgs}"
shopt -s nullglob
rpms=("$pkg_dir"/emboite-*.rpm)
[ "${#rpms[@]}" -eq 1 ] || { echo "::error::expected one emboite .rpm in $pkg_dir, found ${#rpms[@]}"; exit 1; }
rpm_file="${rpms[0]}"
# shellcheck source=/dev/null
. /etc/os-release
echo "Installing $(basename "$rpm_file") on $PRETTY_NAME"

if command -v dnf >/dev/null 2>&1; then
    dnf install -y "$rpm_file"
    remove=(dnf remove -y emboite)
elif command -v zypper >/dev/null 2>&1; then
    # The CI package is not signed (no key yet, as for the release files).
    zypper --non-interactive install --allow-unsigned-rpm "$rpm_file"
    remove=(zypper --non-interactive remove emboite)
else
    echo "::error::neither dnf nor zypper in this image"; exit 1
fi

rpm -q --requires emboite
for file in /usr/bin/emboite /usr/bin/emboite-cli /usr/libexec/emboite/arduino-cli \
            /usr/share/emboite/frontend/index.html /usr/share/applications/emboite.desktop \
            /usr/share/icons/hicolor/256x256/apps/emboite.png /usr/lib/udev/rules.d/60-emboite.rules; do
    test -e "$file" || { echo "::error::missing $file on $PRETTY_NAME"; exit 1; }
done
grep -q '^Exec=/usr/bin/emboite' /usr/share/applications/emboite.desktop
# The window cannot open without a display: check that every library of the application is found.
missing=$(ldd /usr/bin/emboite | grep 'not found' || true)
[ -z "$missing" ] || { echo "::error::libraries not found on $PRETTY_NAME: $missing"; exit 1; }
emboite-cli version
emboite-cli boards >/dev/null

"${remove[@]}"
test ! -e /usr/bin/emboite || { echo "::error::/usr/bin/emboite left after removal"; exit 1; }
test ! -e /usr/share/emboite || { echo "::error::/usr/share/emboite left after removal"; exit 1; }
echo "The .rpm installs, runs and uninstalls on $PRETTY_NAME"
