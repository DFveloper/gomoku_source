#!/usr/bin/env bash
# Isolated, pinned Rapfi CPU candidate. Does not overwrite the baseline runtime.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${SANGIN_RAPFI_WORK_DIR:-$ROOT/.run/sangin-rapfi}"
JOBS="${1:-$(getconf _NPROCESSORS_ONLN)}"
mkdir -p "$WORK"
python3 - "$ROOT" "$WORK" <<'PY'
import hashlib, json, pathlib, shutil, subprocess, sys, urllib.request
root, work = map(pathlib.Path, sys.argv[1:])
manifest = json.loads((root/'deploy/sangin-rapfi/manifest.json').read_text())
source, runtime = work/'source', work/'runtime'
runtime.mkdir(parents=True, exist_ok=True)
def run(*args):
    return subprocess.check_output(args, text=True).strip()
if not source.exists():
    run('git', 'init', str(source))
if run('git', '-C', str(source), 'status', '--porcelain'):
    raise SystemExit('Candidate source has local edits; use another SANGIN_RAPFI_WORK_DIR')
try:
    revision = run('git', '-C', str(source), 'rev-parse', '--verify', '--quiet', 'HEAD')
except subprocess.CalledProcessError:
    revision = ''
if revision != manifest['source_commit']:
    run('git', '-C', str(source), '-c', 'fetch.recurseSubmodules=false', 'fetch', '--depth=1',
        manifest['source_url'], manifest['source_commit'])
    run('git', '-C', str(source), 'checkout', '--detach', manifest['source_commit'])
for entry in manifest['files']:
    target = runtime/pathlib.Path(entry['path']).name
    digest = lambda data: hashlib.sha256(data).hexdigest()
    if not target.exists() or digest(target.read_bytes()) != entry['sha256']:
        url = '/'.join((manifest['networks_url'], manifest['networks_commit'], entry['path']))
        data = urllib.request.urlopen(url, timeout=120).read()
        if digest(data) != entry['sha256']:
            raise SystemExit('Checksum mismatch: ' + entry['path'])
        target.write_bytes(data)
shutil.copy2(root/'deploy/sangin-rapfi/config.toml', runtime/'config.toml')
shutil.copy2(source/'Copying.txt', runtime/'LICENSE.engine')
shutil.copy2(source/'AUTHORS', runtime/'AUTHORS')
shutil.copy2(root/'deploy/sangin-rapfi/manifest.json', runtime/'manifest.json')
PY
cmake -S "$WORK/source/Rapfi" -B "$WORK/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DUSE_AVX2=ON -DUSE_BMI2=ON \
    -DUSE_AVX512=OFF -DUSE_VNNI=OFF -DENABLE_LTO=ON
cmake --build "$WORK/build" --parallel "$JOBS"
cp "$WORK/build/pbrain-rapfi" "$WORK/runtime/pbrain-rapfi"
echo "SANGIN_RAPFI_PROGRAM=$WORK/runtime/pbrain-rapfi"
