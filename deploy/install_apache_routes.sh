#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SOURCE="$SCRIPT_DIR/apache-gomoku-paths.conf"
TARGET="/etc/apache2/conf-available/gomoku-paths-vhost.inc"
VHOST="/etc/apache2/sites-available/aeonthic-docs.conf"
if [[ -f /etc/apache2/sites-enabled/000-aeonthic-training.conf ]]; then
    VHOST="$(readlink -f /etc/apache2/sites-enabled/000-aeonthic-training.conf)"
fi
INCLUDE_LINE="    IncludeOptional $TARGET"

if [ "${EUID:-$(id -u)}" -ne 0 ]; then
    exec sudo "$0" "$@"
fi

install -m 0644 "$SOURCE" "$TARGET"
a2enmod proxy proxy_http rewrite >/dev/null
a2disconf gomoku-paths >/dev/null 2>&1 || true

backup=""
if ! grep -Fq "$INCLUDE_LINE" "$VHOST"; then
    backup="$VHOST.bak-gomoku-$(date +%Y%m%d-%H%M%S)"
    cp --preserve=all "$VHOST" "$backup"
    python3 - "$VHOST" "$INCLUDE_LINE" <<'PYTHON'
import pathlib, re, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text()
hosts = re.finditer(r'(?ims)^\s*<VirtualHost\s+\*:443>.*?^\s*</VirtualHost>', text)
matches = [h for h in hosts if re.search(r'(?im)^\s*ServerName\s+aeonthic\.com\s*$', h.group())]
if len(matches) != 1:
    sys.exit("Expected one HTTPS virtual host for aeonthic.com")
at = matches[0].end() - len('</VirtualHost>')
path.write_text(text[:at] + sys.argv[2] + '\n' + text[at:])
PYTHON
fi

if ! apache2ctl configtest; then
    if [ -n "$backup" ]; then cp --preserve=all "$backup" "$VHOST"; fi
    apache2ctl configtest
    exit 1
fi
systemctl reload apache2

echo "Apache routes installed and reloaded."
