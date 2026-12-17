#!/usr/bin/env bash
# Dedicated classical opponent, never installed over the human or white engine.
set -euo pipefail
cd "$(dirname "$0")/.."
src="${RAPFI_EASY_SOURCE:-$PWD/.run/rapfi-update-src}"
work="$PWD/.run/rapfi-easy"
mkdir -p "$work/runtime"
if [[ ! -d "$src/Rapfi" ]]; then
  git init "$src"
  git -C "$src" fetch --depth=1 https://github.com/dhbloo/rapfi.git 1387d11312190ec66665d361ff07a7c70221b78a
  git -C "$src" checkout --detach FETCH_HEAD
fi
test "$(git -C "$src" rev-parse HEAD)" = 1387d11312190ec66665d361ff07a7c70221b78a
model="$work/runtime/model210901.bin"
if [[ -f "$src/Networks/classical/model210901.bin" ]]; then
  cp "$src/Networks/classical/model210901.bin" "$model"
else
  curl -fsSL https://raw.githubusercontent.com/dhbloo/rapfi-networks/7eeb19b55219a48138756293f92211a1539bab4d/classical/model210901.bin -o "$model"
fi
echo "b3425ab5dbb73b25aad6f1c816e4700438c1fca265bf7a9c42aa3c2c006444af  $model" | sha256sum -c -
cp -a "$src/Rapfi" "$work/"
patch --batch -d "$work/Rapfi" -p1 < scripts/rapfi-easy.patch
cmake -S "$work/Rapfi" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DUSE_AVX2=ON -DUSE_BMI2=ON -DUSE_AVX512=OFF -DUSE_VNNI=OFF -DENABLE_LTO=OFF
cmake --build "$work/build" --parallel "${1:-6}"
cp "$src/Copying.txt" "$src/AUTHORS" "$work/runtime/"
cp deploy/sangin-rapfi/easy.toml "$work/runtime/config.toml"
install -m 755 "$work/build/pbrain-rapfi" "$work/runtime/pbrain-rapfi.new"
mv "$work/runtime/pbrain-rapfi.new" "$work/runtime/pbrain-rapfi"
