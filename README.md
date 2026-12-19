# mixxx-to-engine

Standalone Linux CLI that exports a Mixxx 2.5.x library (`mixxxdb.sqlite`, schema 39) to an Engine DJ `Engine Library/Database2/m.db` **without copying or duplicating audio files**.

Mixxx's built-in Engine DJ exporter copies every track into a flat `mixxx-export/` folder ([mixxxdj/mixxx#14133](https://github.com/mixxxdj/mixxx/issues/14133)). This tool instead maps Mixxx paths from `--source-root` onto `--dest-root` and writes Engine DJ metadata, crates, playlists, beatgrids, hot cues, loops, and waveforms that point at the files already on the drive.

Typical workflow:

1. Keep music in folders such as `Lossless/`, `complete/`, `Mp3/`, and `Lossy/`.
2. `rsync` those folders one-way onto a FAT32 USB drive (`GURUDRIVE`).
3. Run `mixxx-to-engine` so the Prime Go can play the existing files with Mixxx cues and analysis.

## Dependencies (Pop!_OS 22.04 / 24.04)

```bash
sudo apt update
sudo apt install -y build-essential cmake git libsqlite3-dev zlib1g-dev
```

`libdjinterop` is fetched automatically by CMake (pinned commit `d61727c`, library version 0.28.0). No protobuf package is required: Mixxx beatgrid and waveform blobs are decoded with a small built-in reader.

## Build

```bash
git clone <this-repo> mixxx-to-engine
cd mixxx-to-engine
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

The binary is `build/mixxx-to-engine`.

## Run

Close Mixxx if you want a fully quiescent library, but the exporter opens `mixxxdb.sqlite` **read-only** and snapshots it first, so it is safe to run while Mixxx is open.

```bash
./build/mixxx-to-engine \
  --mixxx-db ~/.var/app/org.mixxx.Mixxx/.mixxx/mixxxdb.sqlite \
  --source-root /home/thomasmay/Music \
  --dest-root /media/thomasmay/GURUDRIVE \
  --schema 3.0.0
```

If Mixxx is installed from a distro package rather than Flatpak, omit `--mixxx-db` and the tool will fall back to `~/.mixxx/mixxxdb.sqlite`.

While it runs, the tool prints live stage progress to stderr: snapshot/read of `mixxxdb.sqlite`, mapping tracks against `--dest-root`, writing the Engine database, then integrity verification and the atomic swap. Use `--quiet` / `-q` to hide that progress. Root paths are normalized once; each track then does a single destination `exists()` check so a large USB library can be scanned quickly.

Useful flags:

| Flag | Meaning |
| --- | --- |
| `--mixxx-db <path>` | Mixxx SQLite library. Default: Flatpak path, then `~/.mixxx/mixxxdb.sqlite`. |
| `--analysis-dir <dir>` | Mixxx waveform cache. Default: directory of `mixxxdb.sqlite` plus `/analysis`. |
| `--source-root <dir>` | Local music root that Mixxx paths live under. |
| `--dest-root <dir>` | Drive root that already contains the same relative folders. |
| `--schema <version>` | Engine schema. Default `3.0.0` (Engine OS 4.1–4.2). Use `3.0.1` for Engine OS 4.3.x. |
| `--crates <name,...>` | Export only the named crates and/or playlists. |
| `--dry-run` | Print the plan without writing `m.db`. Snapshot, read, and scan progress still go to stderr. |
| `--no-waveforms` | Skip waveform conversion for a faster metadata/cues/beatgrid export. |
| `--quiet`, `-q` | Suppress live progress output on stderr. The final summary still prints on stdout. |
| `--help` | Show usage. |

Preview first:

```bash
./build/mixxx-to-engine \
  --source-root /home/thomasmay/Music \
  --dest-root /media/thomasmay/GURUDRIVE \
  --dry-run
```

## What gets written

- A new `Engine Library/Database2/m.db` on `--dest-root`.
- Track paths stored relative to `Engine Library`, for example `../Lossless/Artist/Track.flac`.
- Metadata, musical key, beatgrids decoded from Mixxx `BeatGrid-2.0` / `BeatMap-1.0` blobs, hot cues, loops, and overview waveforms decoded from Mixxx analysis files.
- Visible crates (`show = 1`) and non-hidden playlists (`hidden = 0`). Duplicate track IDs inside a playlist are dropped because Engine DJ requires unique playlist entries.

The tool **never** copies, modifies, or deletes audio files or music folders on `--dest-root`. It only creates/updates `Engine Library/Database2`. If an `m.db` already exists, it is copied to a temp backup path, the new database is built and verified off the USB stick, then swapped into place.

Tracks are skipped when:

- the Mixxx path is outside `--source-root`
- the mapped file is missing on `--dest-root`
- the extension is not Engine-supported (`.flac`, `.mp3`, `.m4a`, `.aac`, `.wav`, `.aiff`, `.aif`, `.ogg`, `.alac`)
- `--crates` is set and the track is not in the selected crates/playlists

## Tests

`ctest` builds a synthetic Mixxx schema-39 SQLite fixture with tracks, crates, playlists, cues, loops, beatgrids, and waveform blobs, plus a mock `--dest-root` tree. It runs `mixxx-to-engine`, then reads `m.db` back through `libdjinterop` and checks SQLite `PRAGMA integrity_check` and `PRAGMA foreign_key_check`.
