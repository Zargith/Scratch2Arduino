#!/usr/bin/env bash
# Installs the .rpm built on Ubuntu in a Fedora or openSUSE container, checks it, then removes it (#316).
# The CI (rpm-install job) runs it as root: docker run -v "$PWD/packages:/pkgs:ro" -v "$PWD/tools/ci:/ci:ro" <image> bash /ci/rpm-install-test.sh
# The requirements found by rpmbuild come from Ubuntu libraries: dnf or zypper fails here when one of
# them has another name (or a newer version) in the distribution.
set -euo pipefail

pkg_dir="${1:-/pkgs}"
shopt -s nullglob
rpms=("$pkg_dir"/scratch2arduino-*.rpm)
[ "${#rpms[@]}" -eq 1 ] || { echo "::error::expected one scratch2arduino .rpm in $pkg_dir, found ${#rpms[@]}"; exit 1; }
rpm_file="${rpms[0]}"
# shellcheck source=/dev/null
. /etc/os-release
echo "Installing $(basename "$rpm_file") on $PRETTY_NAME"

if command -v dnf >/dev/null 2>&1; then
    dnf install -y "$rpm_file"
    remove=(dnf remove -y scratch2arduino)
elif command -v zypper >/dev/null 2>&1; then
    # The CI package is not signed (no key yet, as for the release files).
    zypper --non-interactive install --allow-unsigned-rpm "$rpm_file"
    remove=(zypper --non-interactive remove scratch2arduino)
else
    echo "::error::neither dnf nor zypper in this image"; exit 1
fi

rpm -q --requires scratch2arduino
for file in /usr/bin/scratch2arduino /usr/bin/s2a-cli /usr/libexec/scratch2arduino/arduino-cli \
            /usr/share/scratch2arduino/frontend/index.html /usr/share/applications/scratch2arduino.desktop \
            /usr/share/icons/hicolor/256x256/apps/scratch2arduino.png /usr/lib/udev/rules.d/60-scratch2arduino.rules; do
    test -e "$file" || { echo "::error::missing $file on $PRETTY_NAME"; exit 1; }
done
grep -q '^Exec=/usr/bin/scratch2arduino' /usr/share/applications/scratch2arduino.desktop
# The window cannot open without a display: check that every library of the application is found.
missing=$(ldd /usr/bin/scratch2arduino | grep 'not found' || true)
[ -z "$missing" ] || { echo "::error::libraries not found on $PRETTY_NAME: $missing"; exit 1; }
s2a-cli version
s2a-cli boards >/dev/null

"${remove[@]}"
test ! -e /usr/bin/scratch2arduino || { echo "::error::/usr/bin/scratch2arduino left after removal"; exit 1; }
test ! -e /usr/share/scratch2arduino || { echo "::error::/usr/share/scratch2arduino left after removal"; exit 1; }
echo "The .rpm installs, runs and uninstalls on $PRETTY_NAME"
