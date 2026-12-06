#!/bin/sh
set -eu

# Override ESPHOME_VERSION to compile against a different ESPHome release.
version=${ESPHOME_VERSION:-2026.11.0}
source_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
work_dir=$(mktemp -d "${TMPDIR:-/var/tmp}/toshiba-esphome.XXXXXXXXXX")
trap 'rm -rf -- "$work_dir"' EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM

# Stage only the external component and template so the build never reads real secrets.
cp -R "$source_dir/template_v3.yaml" "$source_dir/toshiba_controller" "$work_dir/"
cat > "$work_dir/secrets.yaml" <<'EOF'
api_key: "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8="
ota_password: "compile-test-ota"
wifi_ssid: "compile-test"
wifi_password: "compile-test-wifi"
wifi_fallback_password: "compile-test-fallback"
EOF

podman run --rm \
    --volume "$work_dir:/config:Z" \
    --volume toshiba-esphome-cache:/cache \
    "ghcr.io/esphome/esphome:$version" compile /config/template_v3.yaml
