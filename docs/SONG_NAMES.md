# Song names

A song-names file gives the sequences and streams of one game their real titles in the library list (`Route 201` instead of `SEQ_BGM_0042`). It is display metadata only. It never changes what is played, the sequence → bank → wave links, the piano roll or the exports' contents.

The format follows JAudio Studio's song catalogs. "Catalog" is not used here because Nitro Sound Studio already calls the parsed contents of an SDAT its catalog.

## How it behaves

- Once an archive opens, the chosen file is looked up entry by entry. A hit replaces the title shown for that sequence or stream; a miss changes nothing.
- The row shows only the new title. Hovering shows the SDAT's own name. The details panel lists it as **Original name**.
- The filter box matches the new title, the original name and the subtitle.
- The title is what the window header shows and what export file names start from.
- Only the library's display layer is touched. `Asset` records (`index`, `bank_id`, `wave_archive_ids`) are never rewritten, so bank and wave resolution, playback and exports read exactly what they read without a names file.
- **Sound effects are not named.** The Effects tab (SSAR entries) and banks always show their own names; an `effects` array in a file is ignored.

## Which file is used

The **Names** menu in the top bar holds the choice (remembered between runs): **Auto**, **None**, or one game.

Auto tries, in order:

1. **SDAT hash.** The SHA-256 of the whole `.sdat`, matched against `match.sdatSha256`. Only computed when some file lists a hash.
2. **A suggestion.** If the `.sdat`'s file name is in `match.fileNames`, the menu offers "Looks like *game*: use its names". A suggestion is never applied by itself, since many games share a name like `sound_data.sdat`.

If nothing matches, no names change and nothing is reported. An SDAT carries no game ID, so unlike JAudio Studio there is no disc-ID step.

## File format

```json
{
  "version": 1,
  "game": "Example Game",
  "match": {
    "sdatSha256": ["<64 hex digits>"],
    "fileNames": ["sound_data.sdat"]
  },
  "sequences": [
    { "index": 5, "symbol": "SEQ_BGM_0005", "name": "Route 201" }
  ],
  "streams": [
    { "index": 0, "name": "Title Theme" }
  ]
}
```

| Field | Meaning |
|---|---|
| `version` | Format version, currently `1`. Missing means 1. A higher number is refused with a note. |
| `game` | The game's name. It is the file's identity: a later file with the same `game` (case-insensitive) replaces an earlier one. Required. |
| `match.sdatSha256` | Hex SHA-256 of the `.sdat`, either case. Chosen automatically. |
| `match.fileNames` | `.sdat` file names, case-insensitive. Suggestion only. |
| `sequences[]`, `streams[]` | The entries. `name` is required, and each entry needs at least one key below. |

Entry keys:

| Key | Matches |
|---|---|
| `index` | The SSEQ or STRM's INFO index: the number in the fallback name (`SSEQ_0005`) and after `#` in the details. Written as `5` or `"0005"`, 0–65535. |
| `symbol` | The SYMB name, case-sensitive. Only archives that carry symbols can match it. |

When an entry has both keys, either one may match it. A symbol hit beats an index hit, so a file written with symbols survives an archive whose entries were renumbered.

An entry with an empty `name` is a spot not filled in yet and is ignored silently. Any other malformed entry (a bad `index`, a blank `symbol`, no key) is skipped as a whole and counted in the archive's warnings; a file that is not usable at all (not a JSON object, no `game`, unsupported `version`) is reported there and ignored. Unknown fields are ignored. Files over 4 MiB are not read.

## Where files live

`song-names/*.json` in the source tree, compiled into the app as the Qt resource `:/song-names` (see `src/gui/CMakeLists.txt`). To add a game, drop a file there and rebuild; CMake notices the new file by itself, so no list needs editing. There is no per-user folder: a name file is part of the build. Titles are not readable from the game files, so only checked names belong in a file (for example, `song-names/mkds.json` for Mario Kart DS).

## Code

| Piece | File |
|---|---|
| Parsing, detection, lookup | `src/gui/SongNames.{h,cpp}` |
| Files and the resource | `song-names/`, `qt_add_resources` in `src/gui/CMakeLists.txt` |
| Choice, hash, labels, filter, details | `chooseSongNames`, `label`, `setSongNames` in `src/gui/StudioController.cpp` |
| Menu and tooltip | `src/gui/Studio.qml` |
| Tests | `songNames*` and `songNameFilesAreParsedStrictly` in `tests/test_studio.cpp` |
