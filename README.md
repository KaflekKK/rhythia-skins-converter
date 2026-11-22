# Rhythia Skins Converter

Use Rhythia skins (`.rhs`) made on Windows on Linux.

Fixes the **"File path contains a symbolic link or reparse point"** error: the converter rewrites
the skin's Windows paths, copies its textures into your game folder and adds the skin to Rhythia
as a new settings profile.

Website: **https://rhythia.kaflek.pl/converter**

## Why it happens

Skins made on Windows store the paths to their files (cursor, border, color set) as Windows paths,
e.g. `C:\Users\Player\AppData\Roaming\CapoRhythia\skins\cursors\cursor.png`. Linux has no `C:`
drive, so Rhythia rejects them.

On Flatpak Steam the in-game **Import settings** dialog fails with the same error even for fixed
files: the file chooser hands the game a sandbox (document portal) path, and Rhythia rejects every
such path. That's why the converter adds the skin as a profile directly instead.

## Install

```sh
curl -fsSL https://rhythia.kaflek.pl/converter/install.sh | bash
```

Installs to `~/.local` only (no root), adds the app to your menu, gives you the `rsc` command and
makes double-clicking a `.rhs` file open the converter. Read the script first if you like:
[`install.sh`](install.sh).

**Requirements:** `unzip`, and for the GUI `zenity` (or `kdialog` on KDE):

```sh
sudo pacman -S zenity      # Arch
sudo apt install zenity    # Debian / Ubuntu / Mint
sudo dnf install zenity    # Fedora
```

Prefer not to use the installer? Grab the binary from
[Releases](../../releases), or build it yourself (below).

## Usage

1. Download a skin (`.rhs`) made on Windows.
2. Double-click it → **Add skin**.
   (Or open *Rhythia Skins Converter* from the app menu and pick the file.)
3. (Re)start Rhythia → **Settings** → pick the skin in the profile list at the top.

Terminal:

```sh
rsc MySkin.rhs             # add the skin
rsc MySkin.rhs --dry-run   # only show what would happen
rsc                        # open the GUI
rsc --where                # show where the game folder is
rsc --help
```

Works with Flatpak Steam, native Steam and Snap on any x86_64 distro.

## What it does exactly

1. Reads the skin with the system `unzip` (`config` + bundled textures).
2. Rewrites Windows paths (and paths from someone else's Linux) to the local game folder — the
   same absolute-path format Rhythia writes when it exports a skin on Linux.
3. Copies the textures into `CapoRhythia/skins/borders|cursors|colorsets|...`.
4. Creates a **new** profile `CapoRhythia/<SkinName>.json`: your most recently used profile
   (volume, sensitivity, …) with the skin's settings on top.

It never modifies the original `.rhs` or your existing profiles (adding the same skin again
creates `<SkinName> 2`). It makes no network connections and only writes inside the CapoRhythia
folder; `..` components in skin paths are dropped, so a crafted skin can't write elsewhere.

External commands it uses: `unzip`, `zenity` / `kdialog`, `xdg-user-dir` and `notify-send`
(only if no dialog tool is installed). Whether the game is running is checked by reading
process names from `/proc`. They are started with
`fork`/`execvp`, never through a shell string.

## Build from source

One C++ file, no dependencies beyond libc:

```sh
./build.sh
# or
g++ -O2 -static -s -o rhythia-skins-converter rhythia-skins-converter.cpp
```

The build is reproducible: with the same toolchain you get a byte-identical binary.
Release binaries are built by [GitHub Actions](.github/workflows/build.yml) on GitHub's
servers from the released source, with the sha256 attached. The v1.4.1 binary served on the website was built with
GCC 13.3 on Ubuntu 24.04:

```
fc7736bd059ca2ce7dd060e94755687a30c67ca10da924c06cc0ba9d3774362b  rhythia-skins-converter
```

## Uninstall

```sh
curl -fsSL https://rhythia.kaflek.pl/converter/install.sh | bash -s -- --uninstall
```

Skins you already added stay in the game; delete their profiles in Rhythia if you don't want them.

## License

[MIT](LICENSE). Unofficial tool, not affiliated with the Rhythia developers.

<sub>vibecoded with Claude</sub>
