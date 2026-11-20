#include "SongNames.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace ds_studio {

namespace {

constexpr int kVersion = 1;
constexpr qint64 kMaxFile = 4 << 20;

QStringList stringList(const QJsonValue &v, bool upper)
{
    QStringList out;
    for (const QJsonValue &s : v.toArray()) {
        const QString t = s.toString().trimmed();
        if (!t.isEmpty()) out << (upper ? t.toUpper() : t.toLower());
    }
    return out;
}

// "0005", 5 and 5.0 all mean index 5.
std::optional<quint32> number(const QJsonValue &v)
{
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d >= 0 && d <= 0xFFFF && d == static_cast<quint32>(d)) return static_cast<quint32>(d);
        return std::nullopt;
    }
    bool ok = false;
    const quint32 n = v.toString().trimmed().toUInt(&ok, 10);
    if (ok && n <= 0xFFFF) return n;
    return std::nullopt;
}

// One entry of "sequences" or "streams". Every key is checked before any is stored, so a malformed entry changes nothing.
// An entry with an empty name is a spot not filled in yet: it is skipped without counting as malformed.
bool addEntry(SongNames &n, const QJsonObject &e, bool isSequence, bool &placeholder)
{
    const QString name = e.value(QStringLiteral("name")).toString().trimmed();
    placeholder = name.isEmpty();
    if (placeholder) return false;
    std::optional<quint32> index;
    QString symbol;
    if (e.contains(QStringLiteral("index"))) {
        index = number(e.value(QStringLiteral("index")));
        if (!index) return false;
    }
    if (e.contains(QStringLiteral("symbol"))) {
        symbol = e.value(QStringLiteral("symbol")).toString().trimmed();
        if (symbol.isEmpty()) return false;
    }
    if (!index && symbol.isEmpty()) return false;
    if (index) (isSequence ? n.sequenceByIndex : n.streamByIndex).insert(*index, name);
    if (!symbol.isEmpty()) (isSequence ? n.sequenceBySymbol : n.streamBySymbol).insert(symbol, name);
    return true;
}

}  // namespace

std::optional<SongNames> parseSongNames(const QByteArray &json, const QString &path, QString &why)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (doc.isNull() || !doc.isObject()) {
        why = path + QStringLiteral(": not a JSON object")
              + (err.error != QJsonParseError::NoError ? QStringLiteral(" (") + err.errorString() + QLatin1Char(')') : QString());
        return std::nullopt;
    }
    const QJsonObject o = doc.object();
    const int version = o.contains(QStringLiteral("version")) ? o.value(QStringLiteral("version")).toInt(-1) : kVersion;
    if (version < 1 || version > kVersion) {
        why = path + QStringLiteral(": song names version %1 is not supported (this app reads version %2)").arg(version).arg(kVersion);
        return std::nullopt;
    }
    SongNames n;
    n.path = path;
    n.game = o.value(QStringLiteral("game")).toString().trimmed();
    if (n.game.isEmpty()) {
        why = path + QStringLiteral(": no \"game\"");
        return std::nullopt;
    }
    const QJsonObject match = o.value(QStringLiteral("match")).toObject();
    n.sdatSha256 = stringList(match.value(QStringLiteral("sdatSha256")), false);
    n.fileNames = stringList(match.value(QStringLiteral("fileNames")), false);
    for (const QJsonValue &v : o.value(QStringLiteral("sequences")).toArray()) {
        bool blank = false;
        if ((!v.isObject() || !addEntry(n, v.toObject(), true, blank)) && !blank) ++n.skipped;
    }
    for (const QJsonValue &v : o.value(QStringLiteral("streams")).toArray()) {
        bool blank = false;
        if ((!v.isObject() || !addEntry(n, v.toObject(), false, blank)) && !blank) ++n.skipped;
    }
    return n;
}

QList<SongNames> loadSongNames(const QStringList &folders, QStringList &notes)
{
    QList<SongNames> out;
    for (const QString &folder : folders) {
        const QDir dir(folder);
        if (!dir.exists()) continue;
        for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
            QFile f(fi.filePath());
            if (fi.size() > kMaxFile || !f.open(QIODevice::ReadOnly)) {
                notes << fi.filePath() + QStringLiteral(": cannot be read");
                continue;
            }
            QString why;
            std::optional<SongNames> n = parseSongNames(f.readAll(), fi.filePath(), why);
            if (!n) {
                notes << why;
                continue;
            }
            if (n->skipped) notes << QStringLiteral("%1: %2 malformed entries skipped").arg(fi.fileName()).arg(n->skipped);
            for (qsizetype i = 0; i < out.size(); ++i) {
                if (out[i].game.compare(n->game, Qt::CaseInsensitive) == 0) {
                    out.removeAt(i);
                    break;
                }
            }
            out.push_back(std::move(*n));
        }
    }
    return out;
}

const SongNames *detectSongNames(const QList<SongNames> &all, const QString &sdatSha256)
{
    if (sdatSha256.isEmpty()) return nullptr;
    for (const SongNames &n : all) {
        if (n.sdatSha256.contains(sdatSha256.toLower())) return &n;
    }
    return nullptr;
}

const SongNames *suggestSongNames(const QList<SongNames> &all, const QString &sdatFileName)
{
    for (const SongNames &n : all) {
        if (n.fileNames.contains(sdatFileName.toLower())) return &n;
    }
    return nullptr;
}

QString songName(const SongNames &names, NamedKind kind, quint32 index, const QString &symbol)
{
    const bool isSequence = kind == NamedKind::sequence;
    const auto &bySymbol = isSequence ? names.sequenceBySymbol : names.streamBySymbol;
    const auto &byIndex = isSequence ? names.sequenceByIndex : names.streamByIndex;
    if (!symbol.isEmpty()) {
        if (const auto hit = bySymbol.constFind(symbol); hit != bySymbol.cend()) return *hit;
    }
    return byIndex.value(index);
}

}  // namespace ds_studio
