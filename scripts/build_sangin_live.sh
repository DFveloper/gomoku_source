#!/usr/bin/env bash
# Build Rapfi 0.44.1 with root visit notifications and the updated model for the spectator view.
set -euo pipefail
cd "$(dirname "$0")/.."
src="${RAPFI_UPDATE_SOURCE:-$PWD/.run/rapfi-update-src}"
work="$PWD/.run/rapfi-live"
mkdir -p "$work/runtime"
if [[ ! -d "$src/Rapfi" ]]; then
  git init "$src"
  git -C "$src" fetch --depth=1 https://github.com/dhbloo/rapfi.git 1387d11312190ec66665d361ff07a7c70221b78a
  git -C "$src" checkout --detach FETCH_HEAD
fi
test "$(git -C "$src" rev-parse HEAD)" = 1387d11312190ec66665d361ff07a7c70221b78a
rm -rf "$work/Rapfi" "$work/build"
cp -a "$src/Rapfi" "$work/"
# Enable POS/DONE with aspiration windows and export the neural policy.
patch --batch -d "$work/Rapfi" -p1 < scripts/rapfi-live.patch
cmake -S "$work/Rapfi" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DUSE_AVX2=ON -DUSE_BMI2=ON -DUSE_AVX512=OFF -DUSE_VNNI=OFF -DENABLE_LTO=OFF
cmake --build "$work/build" --parallel "${1:-6}"
for file in third_party/runtime/rapfi/{*.bin.lz4,AUTHORS} third_party/rapfi-src/Copying.txt; do
  ln -sfn "$PWD/$file" "$work/runtime/"
done
ln -sfn "$PWD/deploy/sangin-rapfi/config.toml" "$work/runtime/config.toml"
model="$work/runtime/model260809.bin"
if [[ -f "$src/Networks/classical/model260809.bin" ]]; then
  cp "$src/Networks/classical/model260809.bin" "$model"
else
  curl -fsSL https://raw.githubusercontent.com/dhbloo/rapfi-networks/7eeb19b55219a48138756293f92211a1539bab4d/classical/model260809.bin -o "$model"
fi
echo "8d4f518c58f9c7abe017de383a87d2d7506c62936ea5188004b7eb1780b99393  $model" | sha256sum -c -
install -m 755 "$work/build/pbrain-rapfi" "$work/runtime/pbrain-rapfi.new"
mv "$work/runtime/pbrain-rapfi.new" "$work/runtime/pbrain-rapfi"
