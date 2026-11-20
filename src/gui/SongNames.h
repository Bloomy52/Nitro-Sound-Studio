// Song names: friendly titles for the sequences and streams of one game (docs/SONG_NAMES.md). A name file is display
// metadata only: the controller shows its title instead of the SDAT's own name and keeps the old one for the tooltip,
// the filter and the details. Nothing the player, the bank and wave links or the exports read is changed, and sound
// effects (SSAR entries) are never named.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace ds_studio {

struct SongNames {
    QString path;              // where it was read from, for the notes
    QString game;              // "Pokemon Diamond"; also the identity (a later file of the same game replaces an earlier one)
    QStringList sdatSha256;    // SHA-256 of .sdat files it applies to, lower case hex: chosen automatically
    QStringList fileNames;     // .sdat file names that make it a suggestion only, lower case
    // SSEQ / STRM INFO index, and the SYMB name when the file has one (case-sensitive).
    QHash<quint32, QString> sequenceByIndex, streamByIndex;
    QHash<QString, QString> sequenceBySymbol, streamBySymbol;
    int skipped = 0;           // entries that were malformed and left out
};

// Parses one file. Fails (with `why`) only when the JSON is unusable as a whole; a malformed entry is skipped and counted.
std::optional<SongNames> parseSongNames(const QByteArray &json, const QString &path, QString &why);

// Reads every *.json of each folder, in order; a file of a game already read replaces it. `notes` says what could not be read.
QList<SongNames> loadSongNames(const QStringList &folders, QStringList &notes);

// The file a .sdat's SHA-256 names, if any.
const SongNames *detectSongNames(const QList<SongNames> &all, const QString &sdatSha256);

// A file that lists this .sdat file name: only ever offered to the user, never applied by itself.
const SongNames *suggestSongNames(const QList<SongNames> &all, const QString &sdatFileName);

enum class NamedKind { sequence, stream };

// The title for one SSEQ or STRM, or an empty string when the file does not name it. A symbol hit wins over an index hit.
QString songName(const SongNames &names, NamedKind kind, quint32 index, const QString &symbol);

}  // namespace ds_studio
