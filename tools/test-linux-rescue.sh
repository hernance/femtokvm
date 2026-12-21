#!/bin/sh
# Optional integration test. Only docker containers get an installer and a fake S3.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
tools/femtokvm package --output "$tmp/kit.tgz"
mkdir "$tmp/usb"
python3 tools/femtokvm_disk.py "$tmp/disk.img"
python3 tools/tests/read_disk.py "$tmp/disk.img" "$tmp/usb"
GOOS=linux GOARCH=$(go env GOARCH) CGO_ENABLED=0 go build -o "$tmp/pty" tools/tests/rescue_pty.go
cp tools/tests/systemctl-stub "$tmp/systemctl"
chmod +x "$tmp/systemctl"
for image in alpine:3.21 debian:13-slim archlinux:base; do
    echo "Testing $image"
    docker run --rm --init --network none -v "$tmp:/test:ro" "$image" sh -ec '
        if ! test -f /etc/alpine-release; then
            mkdir -p /run/systemd/system
            export FEMTOKVM_SYSTEMD_ROOT=/run/systemd/system PATH=/test:$PATH
        fi
        blkid /test/disk.img | grep -q "LABEL=\"FEMTO\""
        export FEMTOKVM_TTY_SYSFS=/test-sys/tty
        mkdir -p /test-sys/tty/ttyACM99 /test-sys/usb/1-1/1-1:1.2
        ln -s /test-sys/usb/1-1/1-1:1.2 /test-sys/tty/ttyACM99/device
        echo 303a > /test-sys/usb/1-1/idVendor
        echo "FemtoKVM test" > /test-sys/usb/1-1/product
        /test/pty /test/usb/rescate
        test ! -e /usr/local/sbin/femtokvm-console-arm
        sh /test/usb/install
        mkdir /kit
        tar -xzf - -C /kit </test/kit.tgz
        test "$(cksum </kit/femtokvm-console-arm)" = "$(cksum </usr/local/sbin/femtokvm-console-arm)"
        test "$(cksum </kit/femtokvm-build-id)" = "$(cksum </usr/local/bin/femtokvm-build-id)"
        sh /kit/femtokvm-install-rescue --check
        sh /kit/femtokvm-install-rescue
        sh /kit/femtokvm-install-rescue
        /usr/local/sbin/femtokvm-console-arm check
        /test/pty /usr/local/sbin/femtokvm-console-arm
    '
done
