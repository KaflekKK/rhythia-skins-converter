#!/usr/bin/env bash
# Rhythia Skins Converter installer - downloads the ready-made program (no compiling).
#   curl -fsSL https://rhythia.kaflek.pl/converter/install.sh | bash
#   curl -fsSL https://rhythia.kaflek.pl/converter/install.sh | bash -s -- --uninstall
set -euo pipefail

BASE_URL="${RSC_URL:-https://rhythia.kaflek.pl/converter}"
NAME="rhythia-skins-converter"
BIN_DIR="$HOME/.local/bin"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}"
APP_DIR="$DATA/applications"
ICON_DIR="$DATA/icons/hicolor/scalable/apps"
MIME_DIR="$DATA/mime"

c_ok=$'\e[32m'; c_warn=$'\e[33m'; c_err=$'\e[31m'; c_b=$'\e[1m'; c_0=$'\e[0m'
say(){ printf '%s\n' "$*"; }
ok(){ printf '%s✔%s %s\n' "$c_ok" "$c_0" "$*"; }
warn(){ printf '%s!%s %s\n' "$c_warn" "$c_0" "$*"; }
die(){ printf '%s✘ %s%s\n' "$c_err" "$*" "$c_0" >&2; exit 1; }

refresh(){
    command -v update-mime-database >/dev/null 2>&1 && update-mime-database "$MIME_DIR" >/dev/null 2>&1 || true
    command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$APP_DIR" >/dev/null 2>&1 || true
}

if [ "${1:-}" = "--uninstall" ]; then
    rm -f "$BIN_DIR/$NAME" "$BIN_DIR/rsc" "$APP_DIR/$NAME.desktop" "$ICON_DIR/$NAME.svg" \
          "$MIME_DIR/packages/rhythia-skin.xml"
    refresh
    ok "Rhythia Skins Converter uninstalled (skins you already added stay in the game)."
    exit 0
fi

[ "$(id -u)" -eq 0 ] && warn "You are running as root - better run it without sudo (it would install for root only)."
say "${c_b}Installing Rhythia Skins Converter...${c_0}"

arch="$(uname -m)"
case "$arch" in x86_64|amd64) ;; *)
    die "The prebuilt program is for x86_64, but this machine is $arch. Please contact the author.";;
esac

fetch(){
    if command -v curl >/dev/null 2>&1; then curl -fsSL "$1" -o "$2"
    elif command -v wget >/dev/null 2>&1; then wget -qO "$2" "$1"
    else die "Neither curl nor wget found - install one of them."; fi
}

mkdir -p "$BIN_DIR" "$APP_DIR" "$ICON_DIR" "$MIME_DIR/packages"
tmp="$(mktemp)"; trap 'rm -f "$tmp"' EXIT
say "Downloading..."
fetch "$BASE_URL/download/$NAME" "$tmp" || die "Could not download the program from $BASE_URL"
head -c4 "$tmp" | grep -q $'\x7fELF' || die "The downloaded file is not a program - check the address $BASE_URL"
install -m 755 "$tmp" "$BIN_DIR/$NAME"
ln -sf "$NAME" "$BIN_DIR/rsc"                     # short command: rsc
ok "Program: $BIN_DIR/$NAME (command: ${c_b}rsc${c_0})"

fetch "$BASE_URL/download/$NAME.svg" "$ICON_DIR/$NAME.svg" 2>/dev/null || true

# .rhs file type -> "Rhythia skin"
cat > "$MIME_DIR/packages/rhythia-skin.xml" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-rhythia-skin">
    <comment>Rhythia skin</comment>
    <glob pattern="*.rhs" weight="80"/>
  </mime-type>
</mime-info>
EOF

cat > "$APP_DIR/$NAME.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Rhythia Skins Converter
GenericName=Rhythia skin fixer
Comment=Fixes Rhythia skins (.rhs) made on Windows so they work on Linux
Exec=$BIN_DIR/$NAME --gui %f
Icon=$NAME
Terminal=false
Categories=Game;Utility;
MimeType=application/x-rhythia-skin;
Keywords=rhythia;skin;rhs;converter;
EOF
refresh
# double-clicking a .rhs file opens the converter
command -v xdg-mime >/dev/null 2>&1 && xdg-mime default "$NAME.desktop" application/x-rhythia-skin 2>/dev/null || true
ok "Added to the app menu - double-clicking a .rhs file now opens the converter"

distro(){ . /etc/os-release 2>/dev/null; echo "${ID:-} ${ID_LIKE:-}"; }
d="$(distro)"
pkg(){ case "$d" in *arch*)echo "sudo pacman -S $1";; *debian*|*ubuntu*)echo "sudo apt install $1";;
       *fedora*|*rhel*)echo "sudo dnf install $1";; *suse*)echo "sudo zypper install $1";;
       *)echo "install: $1";; esac; }

command -v unzip >/dev/null 2>&1 && ok "unzip found" \
    || warn "'unzip' is missing (the program needs it): $(pkg unzip)"
if command -v zenity >/dev/null 2>&1 || command -v kdialog >/dev/null 2>&1; then
    ok "GUI ready"
else
    warn "The GUI needs zenity: $(pkg zenity)  (KDE usually has kdialog)"
fi

case ":$PATH:" in *":$BIN_DIR:"*) ;; *)
    warn "$BIN_DIR is not in your PATH. Add this to ~/.bashrc (or ~/.zshrc):"
    say  "    export PATH=\"\$HOME/.local/bin:\$PATH\"";;
esac

say ""
say "${c_b}Done!${c_0} Double-click a downloaded .rhs file or open ${c_b}Rhythia Skins Converter${c_0} from your app menu."
say "The skin is added to Rhythia as a new settings profile - restart the game and pick it in Settings."
