#!/usr/bin/env bash
set -euo pipefail

sudo apt-get update
sudo apt-get install -y clang-18 libclang-rt-18-dev g++ cmake make libboost-dev \
    libgtest-dev libnghttp2-dev libssl-dev nghttp2-client openssl curl wrk python3

work=$(mktemp -d)
trap 'rm -f "$work/h2spec.tar.gz" "$work/h2spec" && rmdir "$work"' EXIT
curl --fail --silent --show-error --location \
    https://github.com/summerwind/h2spec/releases/download/v2.6.0/h2spec_linux_amd64.tar.gz \
    --output "$work/h2spec.tar.gz"
echo "157ee0de702e01ad40e752dbf074b366027e550c8e7504f9450da2809e279318  $work/h2spec.tar.gz" | sha256sum -c -
tar -xzf "$work/h2spec.tar.gz" -C "$work" h2spec
sudo install -m 0755 "$work/h2spec" /usr/local/bin/h2spec
docker info --format '{{.ServerVersion}}'
docker buildx version
