#include "StudioController.h"

#include "export_midi.h"
#include "export_sf2.h"
#include "piano_roll.h"
#include "render_wav.h"
#include "stream_decoder.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace ds_studio;

namespace {

constexpr int maxRecent = 8;
constexpr unsigned wavRate = 32768;

std::filesystem::path fsPath(const QString &path)
{
#ifdef _WIN32
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(path.toStdString());
#endif
}

QString name(const std::string &text)
{
    return QString::fromLatin1(text.data(), static_cast<qsizetype>(text.size()));
}

QString plural(qsizetype n, const char *one, const char *many)
{
    return QStringLiteral("%1 %2").arg(n).arg(QLatin1String(n == 1 ? one : many));
}

QString minutes(double seconds, bool tenths = false)
{
    if (tenths) {
        const int t = static_cast<int>(seconds * 10);
        return QStringLiteral("%1:%2.%3").arg(t / 600).arg(t / 10 % 60, 2, 10, QLatin1Char('0')).arg(t % 10);
    }
    const int whole = static_cast<int>(std::floor(seconds + 0.5));
    return QStringLiteral("%1:%2").arg(whole / 60).arg(whole % 60, 2, 10, QLatin1Char('0'));
}

QString size(std::uint32_t bytes)
{
    return bytes < 1024 ? QStringLiteral("%1 B").arg(bytes)
                        : QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', bytes < 10240 ? 1 : 0);
}

QVariantMap fact(const QString &label, const QString &value)
{
    return {{QStringLiteral("label"), label}, {QStringLiteral("value"), value}};
}

QString diagnosticText(const Diagnostic &d)
{
    QString text = QString::fromStdString(d.code).replace(QLatin1Char('_'), QLatin1Char(' '));
    text += QStringLiteral(" in %1").arg(QString::fromStdString(d.table));
    if (d.index) text += QStringLiteral(" #%1").arg(*d.index);
    if (d.slot) text += QStringLiteral(" slot %1").arg(*d.slot);
    if (d.reference) text += QStringLiteral(" (reference %1)").arg(*d.reference);
    return text;
}

}

struct StudioController::Analysis {
    QString state = QStringLiteral("none");
    QString error;
    QByteArray notes, waveform;
    bool hasDrums = false;
    int count = 0, parts = 0, keyLow = 0, keyHigh = 0, allKeyLow = 0, allKeyHigh = 0, channels = 0;
    double seconds = 0, loopStart = -1, loopEnd = -1;
    QVariantList facts;
};

StudioController::StudioController(QSettings *settings, bool nullDevice, QObject *parent)
    : QObject(parent), m_settings(settings), m_nullDevice(nullDevice)
{
    m_recent = m_settings->value(QStringLiteral("recent")).toStringList();
    m_volume = std::clamp(m_settings->value(QStringLiteral("volume"), 80).toInt(), 0, 100);
    m_repeat = m_settings->value(QStringLiteral("repeat"), false).toBool();
    m_drumsOnPiano = m_settings->value(QStringLiteral("drumsOnPiano"), true).toBool();
    m_wavLoops = std::clamp(m_settings->value(QStringLiteral("wavLoops"), 2).toInt(), 1, 100);
    m_loopMarkers = m_settings->value(QStringLiteral("loopMarkers"), true).toBool();
    m_songNamesChoice = m_settings->value(QStringLiteral("songNames"), m_songNamesChoice).toString();
    loadSongNames({QStringLiteral(":/song-names")});  // song-names/*.json of the source tree, compiled in
    m_timer.setInterval(33);
    connect(&m_timer, &QTimer::timeout, this, &StudioController::tick);
}

StudioController::~StudioController()
{
    m_timer.stop();
    m_playback.reset();
    if (m_analysisThread.joinable()) m_analysisThread.join();
    if (m_exportThread.joinable()) m_exportThread.join();
}

QString StudioController::archiveName() const
{
    return m_archive ? QFileInfo(m_path).fileName() : QString();
}

QString StudioController::archiveSummary() const
{
    if (!m_archive) return {};
    const auto c = counts();
    return QStringList{plural(c[QStringLiteral("sequences")].toInt(), "sequence", "sequences"),
                       plural(c[QStringLiteral("effects")].toInt(), "effect", "effects"),
                       plural(c[QStringLiteral("streams")].toInt(), "stream", "streams"),
                       plural(c[QStringLiteral("banks")].toInt(), "bank", "banks")}
        .join(QStringLiteral(" · "));
}

QVariantMap StudioController::counts() const
{
    QVariantMap result{{QStringLiteral("sequences"), 0}, {QStringLiteral("effects"), 0},
                       {QStringLiteral("streams"), 0}, {QStringLiteral("banks"), 0}};
    for (const auto &entry : m_all) {
        const auto tab = entry.toMap().value(QStringLiteral("tab")).toString();
        result[tab] = result[tab].toInt() + 1;
    }
    return result;
}

const Asset *StudioController::asset(AssetKind kind, std::uint32_t index) const
{
    if (!m_archive) return nullptr;
    for (const auto &candidate : m_archive->catalog.assets) {
        if (candidate.kind == kind && candidate.index == index) return &candidate;
    }
    return nullptr;
}

std::optional<StudioController::Target> StudioController::target() const
{
    const auto parts = m_selection.split(QLatin1Char(':'));
    if (!m_archive || parts.size() < 2) return {};
    Target t;
    t.kind = parts[0];
    t.index = parts[1].toUInt();
    if (t.kind == QLatin1String("sequence")) {
        const auto *sequence = asset(AssetKind::sequence, t.index);
        if (!sequence) return {};
        t.name = label(*sequence);
        if (t.name != name(sequence->display_name)) t.original = name(sequence->display_name);
        if (sequence->bank_id) t.bank = *sequence->bank_id;
    } else if (t.kind == QLatin1String("effect") && parts.size() == 3) {
        const auto *archive = asset(AssetKind::sequence_archive, t.index);
        const auto entry = parts[2].toUInt();
        if (!archive || entry >= archive->sequences.size()) return {};
        t.effect = entry;
        t.name = name(archive->sequences[entry].name.display_name);
        if (archive->sequences[entry].bank_id) t.bank = *archive->sequences[entry].bank_id;
    } else if (t.kind == QLatin1String("stream")) {
        const auto *stream = asset(AssetKind::stream, t.index);
        if (!stream) return {};
        t.name = label(*stream);
        if (t.name != name(stream->display_name)) t.original = name(stream->display_name);
    } else if (t.kind == QLatin1String("bank")) {
        const auto *bank = asset(AssetKind::bank, t.index);
        if (!bank) return {};
        t.name = name(bank->display_name);
        t.bank = t.index;
    } else {
        return {};
    }
    return t;
}

QString StudioController::kind() const
{
    const auto t = target();
    return t ? t->kind : QString();
}

QString StudioController::title() const
{
    const auto t = target();
    return t ? t->name : QString();
}

QString StudioController::subtitle() const
{
    const auto t = target();
    if (!t) return {};
    if (t->kind == QLatin1String("sequence")) return QStringLiteral("Sequence · SSEQ #%1").arg(t->index);
    if (t->kind == QLatin1String("effect")) {
        const auto *archive = asset(AssetKind::sequence_archive, t->index);
        return QStringLiteral("Effect %1 of %2").arg(*t->effect).arg(archive ? name(archive->display_name) : QString());
    }
    if (t->kind == QLatin1String("stream")) return QStringLiteral("Stream · STRM #%1").arg(t->index);
    return QStringLiteral("Instrument bank · SBNK #%1").arg(t->index);
}

bool StudioController::canPlay() const
{
    const auto k = kind();
    return k == QLatin1String("sequence") || k == QLatin1String("effect") || k == QLatin1String("stream");
}

bool StudioController::canExportWav() const
{
    return canPlay();
}

bool StudioController::canExportMidi() const
{
    const auto k = kind();
    return k == QLatin1String("sequence") || k == QLatin1String("effect");
}

bool StudioController::canExportSoundFont() const
{
    const auto t = target();
    return t && t->kind != QLatin1String("stream") && t->bank;
}

QString StudioController::midiNote() const
{
    const auto k = kind();
    if (k == QLatin1String("stream"))
        return tr("Streams are recorded audio with no notes or instruments, so they cannot be exported as MIDI or a SoundFont.");
    if (k == QLatin1String("bank")) return tr("A bank holds instruments, not notes: export it as a SoundFont.");
    if (k.isEmpty()) return tr("Select a sequence or an effect first.");
    if (!canExportSoundFont()) return tr("This entry has no instrument bank, so there is no SoundFont to export.");
    return {};
}

QString StudioController::clock() const
{
    if (!m_playback) return QStringLiteral("0:00.0");
    return m_duration > 0 ? minutes(m_position, true) + QStringLiteral(" / ") + minutes(m_duration, true)
                          : minutes(m_position, true);
}

double StudioController::rollPosition() const
{
    if (m_rollLoopEnd > m_rollLoopStart && m_rollLoopStart >= 0 && m_position > m_rollLoopEnd) {
        return m_rollLoopStart + std::fmod(m_position - m_rollLoopStart, m_rollLoopEnd - m_rollLoopStart);
    }
    return m_position;
}

int StudioController::loopPass() const
{
    if (m_rollLoopEnd > m_rollLoopStart && m_rollLoopStart >= 0 && m_position > m_rollLoopEnd) {
        return 1 + static_cast<int>((m_position - m_rollLoopStart) / (m_rollLoopEnd - m_rollLoopStart));
    }
    return 1;
}

void StudioController::fail(const QString &text)
{
    m_error = text;
    Q_EMIT changed();
}

void StudioController::clearMessages()
{
    m_error.clear();
    m_status.clear();
    Q_EMIT changed();
}

void StudioController::saveSettings()
{
    m_settings->setValue(QStringLiteral("recent"), m_recent);
    m_settings->setValue(QStringLiteral("volume"), m_volume);
    m_settings->setValue(QStringLiteral("repeat"), m_repeat);
    m_settings->setValue(QStringLiteral("drumsOnPiano"), m_drumsOnPiano);
    m_settings->setValue(QStringLiteral("wavLoops"), m_wavLoops);
    m_settings->setValue(QStringLiteral("loopMarkers"), m_loopMarkers);
    m_settings->setValue(QStringLiteral("songNames"), m_songNamesChoice);
    m_settings->sync();
}

void StudioController::remember(const QString &path)
{
    m_recent.removeAll(path);
    m_recent.prepend(path);
    while (m_recent.size() > maxRecent) m_recent.removeLast();
    saveSettings();
}

// ---- the archive and the library ---------------------------------------------------------------------------------

void StudioController::browse()
{
    const auto start = m_path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                                        : QFileInfo(m_path).absolutePath();
    const auto file = QFileDialog::getOpenFileName(nullptr, tr("Open sound data"), start,
                                                   tr("Nitro sound data (*.sdat);;All files (*)"));
    if (!file.isEmpty()) openArchive(file);
}

bool StudioController::openArchive(const QString &pathOrUrl)
{
    QString path = pathOrUrl;
    if (const QUrl url(pathOrUrl); url.isLocalFile()) path = url.toLocalFile();
    std::unique_ptr<OpenSdat> opened;
    try {
        opened = std::make_unique<OpenSdat>(open_sdat(fsPath(path)));
    } catch (const std::exception &e) {
        fail(tr("Could not open %1: %2").arg(QFileInfo(path).fileName(), QString::fromUtf8(e.what())));
        return false;
    }
    stop();
    m_archive = std::move(opened);
    m_path = QFileInfo(path).absoluteFilePath();
    m_warnings.clear();
    for (const auto &d : m_archive->catalog.diagnostics) m_warnings << diagnosticText(d);
    m_selection.clear();
    m_query.clear();
    m_error.clear();
    m_status = tr("Opened %1").arg(QFileInfo(m_path).fileName());
    chooseSongNames();
    m_warnings << m_songNameNotes;
    rebuildLibrary();
    select(QString());
    remember(m_path);
    Q_EMIT libraryChanged();
    Q_EMIT changed();
    return true;
}

void StudioController::closeArchive()
{
    stop();
    m_archive.reset();
    m_path.clear();
    m_warnings.clear();
    m_all.clear();
    m_visible.clear();
    m_selection.clear();
    m_status.clear();
    m_songNamesActive = m_songNamesSuggested = -1;
    select(QString());
    Q_EMIT libraryChanged();
    Q_EMIT changed();
}

// ---- song names: display titles for sequences and streams ------------------------------------------------------------

void StudioController::loadSongNames(const QStringList &folders)
{
    m_songNameNotes.clear();
    m_songNameFiles = ds_studio::loadSongNames(folders, m_songNameNotes);
    if (!m_archive) return;
    chooseSongNames();
    rebuildLibrary();
    refreshDetails();
    Q_EMIT libraryChanged();
    Q_EMIT changed();
}

void StudioController::chooseSongNames()
{
    m_songNamesActive = m_songNamesSuggested = -1;
    if (!m_archive || m_songNamesChoice == QLatin1String("none") || m_songNameFiles.isEmpty()) return;
    if (m_songNamesChoice != QLatin1String("auto")) {
        for (qsizetype i = 0; i < m_songNameFiles.size(); ++i) {
            if (m_songNameFiles[i].game == m_songNamesChoice) m_songNamesActive = static_cast<int>(i);
        }
        return;
    }
    // The .sdat's hash (only computed when some file lists hashes); else a guess from its file name that is only suggested.
    const bool wanted = std::any_of(m_songNameFiles.cbegin(), m_songNameFiles.cend(),
                                    [](const SongNames &n) { return !n.sdatSha256.isEmpty(); });
    if (wanted) {
        const auto hash = QCryptographicHash::hash(
            QByteArrayView(reinterpret_cast<const char *>(m_archive->bytes.data()), static_cast<qsizetype>(m_archive->bytes.size())),
            QCryptographicHash::Sha256).toHex();
        if (const auto *found = detectSongNames(m_songNameFiles, QString::fromLatin1(hash))) {
            m_songNamesActive = static_cast<int>(found - m_songNameFiles.constData());
            return;
        }
    }
    if (const auto *guess = suggestSongNames(m_songNameFiles, QFileInfo(m_path).fileName())) {
        m_songNamesSuggested = static_cast<int>(guess - m_songNameFiles.constData());
    }
}

QString StudioController::label(const Asset &asset) const
{
    const auto own = name(asset.display_name);
    if (m_songNamesActive < 0 || (asset.kind != AssetKind::sequence && asset.kind != AssetKind::stream)) return own;
    const auto symbol = asset.source_name ? name(*asset.source_name) : QString();
    const auto kind = asset.kind == AssetKind::sequence ? NamedKind::sequence : NamedKind::stream;
    const auto title = songName(m_songNameFiles[m_songNamesActive], kind, asset.index, symbol);
    return title.isEmpty() ? own : title;
}

QString StudioController::songNames() const
{
    return m_songNamesActive >= 0 ? m_songNameFiles[m_songNamesActive].game : QString();
}

QString StudioController::songNamesSuggestion() const
{
    return m_songNamesSuggested >= 0 ? m_songNameFiles[m_songNamesSuggested].game : QString();
}

QVariantList StudioController::songNamesOptions() const
{
    const auto option = [](const QString &value, const QString &text) {
        return QVariant(QVariantMap{{QStringLiteral("value"), value}, {QStringLiteral("label"), text}});
    };
    QVariantList out{option(QStringLiteral("auto"), tr("Auto")), option(QStringLiteral("none"), tr("None"))};
    for (const auto &n : m_songNameFiles) out.push_back(option(n.game, n.game));
    return out;
}

void StudioController::setSongNames(const QString &choice)
{
    if (choice == m_songNamesChoice) return;
    m_songNamesChoice = choice;
    if (m_archive) {
        chooseSongNames();
        rebuildLibrary();
        refreshDetails();
    }
    saveSettings();
    Q_EMIT libraryChanged();
    Q_EMIT changed();
}

void StudioController::useSuggestedSongNames()
{
    if (m_songNamesSuggested >= 0) setSongNames(m_songNameFiles[m_songNamesSuggested].game);
}

void StudioController::rebuildLibrary()
{
    m_all.clear();
    const auto add = [this](const QString &tabName, const QString &id, const QString &title, const QString &sub,
                            std::uint32_t index, const QString &own = QString()) {
        // `original` is the SDAT's own name, only when a song name replaced it
        m_all.append(QVariantMap{{QStringLiteral("tab"), tabName}, {QStringLiteral("id"), id},
                                 {QStringLiteral("title"), title}, {QStringLiteral("subtitle"), sub},
                                 {QStringLiteral("index"), index},
                                 {QStringLiteral("original"), own == title ? QString() : own}});
    };
    for (const auto &a : m_archive->catalog.assets) {
        const auto shown = label(a);
        switch (a.kind) {
        case AssetKind::sequence: {
            const auto *bank = a.bank_id ? asset(AssetKind::bank, *a.bank_id) : nullptr;
            add(QStringLiteral("sequences"), QStringLiteral("sequence:%1").arg(a.index), shown,
                bank ? name(bank->display_name) : tr("no bank"), a.index, name(a.display_name));
            break;
        }
        case AssetKind::sequence_archive:
            for (const auto &e : a.sequences) {
                if (!e.event_offset) continue;
                add(QStringLiteral("effects"), QStringLiteral("effect:%1:%2").arg(a.index).arg(e.name.index),
                    name(e.name.display_name), QStringLiteral("%1 · #%2").arg(shown).arg(e.name.index), a.index);
            }
            break;
        case AssetKind::stream:
            add(QStringLiteral("streams"), QStringLiteral("stream:%1").arg(a.index), shown,
                tr("player %1").arg(a.player_id.value_or(0)), a.index, name(a.display_name));
            break;
        case AssetKind::bank: {
            QStringList waves;
            for (const auto &id : a.wave_archive_ids) {
                if (id) waves << QStringLiteral("SWAR #%1").arg(*id);
            }
            add(QStringLiteral("banks"), QStringLiteral("bank:%1").arg(a.index), shown,
                waves.isEmpty() ? tr("no waves") : waves.join(QStringLiteral(", ")), a.index);
            break;
        }
        case AssetKind::wave_archive:
            break;
        }
    }
    applyFilter();
}

void StudioController::applyFilter()
{
    m_visible.clear();
    const auto needle = m_query.trimmed();
    for (const auto &v : m_all) {
        const auto e = v.toMap();
        if (e[QStringLiteral("tab")].toString() != m_tab) continue;
        if (!needle.isEmpty()
            && !e[QStringLiteral("title")].toString().contains(needle, Qt::CaseInsensitive)
            && !e[QStringLiteral("original")].toString().contains(needle, Qt::CaseInsensitive)
            && !e[QStringLiteral("subtitle")].toString().contains(needle, Qt::CaseInsensitive)) continue;
        m_visible.append(e);
    }
}

void StudioController::setTab(const QString &tab)
{
    if (tab == m_tab || (tab != QLatin1String("sequences") && tab != QLatin1String("effects")
                         && tab != QLatin1String("streams") && tab != QLatin1String("banks"))) return;
    m_tab = tab;
    applyFilter();
    Q_EMIT libraryChanged();
}

void StudioController::search(const QString &text)
{
    if (text == m_query) return;
    m_query = text;
    applyFilter();
    Q_EMIT libraryChanged();
}

void StudioController::selectNext(int step)
{
    if (m_visible.isEmpty()) return;
    int at = -1;
    for (int i = 0; i < m_visible.size(); ++i) {
        if (m_visible[i].toMap()[QStringLiteral("id")].toString() == m_selection) at = i;
    }
    const int next = at < 0 ? (step > 0 ? 0 : m_visible.size() - 1) : std::clamp(at + step, 0, int(m_visible.size()) - 1);
    select(m_visible[next].toMap()[QStringLiteral("id")].toString());
}

void StudioController::select(const QString &id)
{
    if (id == m_selection && !id.isEmpty()) return;
    stop();
    m_selection = id;
    m_error.clear();
    m_state = QStringLiteral("Ready");
    m_facts.clear();
    m_rollState = QStringLiteral("none");
    m_rollNotes.clear();
    m_waveform.clear();
    m_rollCount = m_rollParts = m_rollKeyLow = m_rollKeyHigh = m_waveformChannels = 0;
    m_rollSeconds = 0;
    m_rollLoopStart = m_rollLoopEnd = -1;
    m_position = m_duration = 0;
    refreshDetails();
    startAnalysis();
    Q_EMIT rollChanged();
    Q_EMIT progressChanged();
    Q_EMIT changed();
}

void StudioController::refreshDetails()
{
    m_details.clear();
    const auto t = target();
    if (t) {
        if (t->kind == QLatin1String("sequence")) {
            const auto *a = asset(AssetKind::sequence, t->index);
            if (!t->original.isEmpty()) m_details << fact(tr("Original name"), t->original);
            m_details << fact(tr("File size"), size(a->file.length));
            const auto *bank = a->bank_id ? asset(AssetKind::bank, *a->bank_id) : nullptr;
            m_details << fact(tr("Bank"), bank ? name(bank->display_name) : tr("missing"));
            if (bank) {
                QStringList waves;
                for (const auto &id : bank->wave_archive_ids) {
                    if (const auto *w = id ? asset(AssetKind::wave_archive, *id) : nullptr) waves << name(w->display_name);
                }
                m_details << fact(tr("Waves"), waves.isEmpty() ? tr("none") : waves.join(QStringLiteral(", ")));
            }
            m_details << fact(tr("Player"), QString::number(a->player_id.value_or(0)))
                      << fact(tr("Volume"), QString::number(a->volume.value_or(127)))
                      << fact(tr("Channel priority"), QString::number(a->channel_priority.value_or(64)));
        } else if (t->kind == QLatin1String("effect")) {
            const auto *a = asset(AssetKind::sequence_archive, t->index);
            const auto &e = a->sequences[*t->effect];
            const auto *bank = e.bank_id ? asset(AssetKind::bank, *e.bank_id) : nullptr;
            m_details << fact(tr("Archive"), name(a->display_name))
                      << fact(tr("Bank"), bank ? name(bank->display_name) : tr("missing"))
                      << fact(tr("Player"), QString::number(e.player_id))
                      << fact(tr("Volume"), QString::number(e.volume))
                      << fact(tr("Channel priority"), QString::number(e.channel_priority))
                      << fact(tr("Player priority"), QString::number(e.player_priority));
        } else if (t->kind == QLatin1String("stream")) {
            const auto *a = asset(AssetKind::stream, t->index);
            if (!t->original.isEmpty()) m_details << fact(tr("Original name"), t->original);
            m_details << fact(tr("File size"), size(a->file.length))
                      << fact(tr("Stream player"), QString::number(a->player_id.value_or(0)));
        } else {
            const auto *a = asset(AssetKind::bank, t->index);
            QStringList waves;
            for (const auto &id : a->wave_archive_ids) {
                if (const auto *w = id ? asset(AssetKind::wave_archive, *id) : nullptr) waves << name(w->display_name);
            }
            int users = 0;
            for (const auto &s : m_archive->catalog.assets) {
                if (s.kind == AssetKind::sequence && s.bank_id == t->index) ++users;
            }
            m_details << fact(tr("File size"), size(a->file.length))
                      << fact(tr("Waves"), waves.isEmpty() ? tr("none") : waves.join(QStringLiteral(", ")))
                      << fact(tr("Used by"), plural(users, "sequence", "sequences"));
        }
    }
    m_details += m_facts;
    Q_EMIT detailsChanged();
}

// ---- background analysis: the roll of a sequence, the waveform of a stream -----------------------------------------

void StudioController::startAnalysis()
{
    const auto t = target();
    if (!t || t->kind == QLatin1String("bank")) {
        m_wantedKey.clear();  // a result still in flight belongs to something no longer selected
        return;
    }
    m_wantedKey = m_path + QLatin1Char('|') + m_selection;
    if (m_analysisRunning) return;  // analysisDone starts the newest request
    m_rollState = QStringLiteral("building");
    const auto key = m_wantedKey;
    const auto path = fsPath(m_path);
    const auto target = *t;
    m_analysisRunning = true;
    if (m_analysisThread.joinable()) m_analysisThread.join();
    m_analysisThread = std::thread([this, key, path, target] {
        auto result = std::make_shared<Analysis>();
        try {
            if (target.kind == QLatin1String("stream")) {
                const auto audio = decode_stream(path, target.index);
                constexpr int columns = 900;
                const auto frames = audio.frames();
                std::vector<float> peaks(columns * 2, 0.0f);
                for (int c = 0; c < columns; ++c) {
                    const auto from = frames * c / columns, to = std::max(frames * (c + 1) / columns, from + 1);
                    float lo = 1, hi = -1;
                    for (auto f = from; f < to && f < frames; ++f) {
                        for (unsigned ch = 0; ch < audio.channels; ++ch) {
                            const float v = audio.pcm[f * audio.channels + ch] / 32768.0f;
                            lo = std::min(lo, v);
                            hi = std::max(hi, v);
                        }
                    }
                    peaks[2 * c] = std::min(lo, hi);
                    peaks[2 * c + 1] = hi;
                }
                result->waveform = QByteArray(reinterpret_cast<const char *>(peaks.data()),
                                              static_cast<qsizetype>(peaks.size() * sizeof(float)));
                result->channels = static_cast<int>(audio.channels);
                result->state = QStringLiteral("ready");
                result->seconds = double(frames) / audio.rate;
                result->facts << fact(QObject::tr("Channels"), audio.channels == 1 ? QObject::tr("mono") : QObject::tr("stereo"))
                              << fact(QObject::tr("Sample rate"), QStringLiteral("%1 Hz").arg(audio.rate))
                              << fact(QObject::tr("Length"), minutes(result->seconds))
                              << fact(QObject::tr("Loop"), audio.loop
                                          ? QObject::tr("from %1 s").arg(double(audio.loop_start) / audio.rate, 0, 'f', 2)
                                          : QObject::tr("none"));
            } else {
                const auto roll = build_piano_roll(path, target.index, target.effect);
                std::vector<float> packed;
                packed.reserve(roll.notes.size() * 6);
                for (const auto &n : roll.notes) {
                    result->hasDrums |= n.drum;
                    packed.insert(packed.end(), {float(n.start), float(n.end), float(n.key), float(n.part),
                                                 float(n.velocity), n.drum ? 1.0f : 0.0f});
                }
                result->notes = QByteArray(reinterpret_cast<const char *>(packed.data()),
                                           static_cast<qsizetype>(packed.size() * sizeof(float)));
                result->count = static_cast<int>(roll.notes.size());
                result->seconds = roll.seconds;
                result->loopStart = roll.loop_start;
                result->loopEnd = roll.loop_end;
                result->parts = static_cast<int>(roll.parts);
                result->keyLow = static_cast<int>(roll.key_low);
                result->keyHigh = static_cast<int>(roll.key_high);
                result->allKeyLow = static_cast<int>(roll.all_key_low);
                result->allKeyHigh = static_cast<int>(roll.all_key_high);
                result->state = roll.notes.empty() ? QStringLiteral("empty") : QStringLiteral("ready");
                int tracks = 0;
                for (unsigned p = roll.parts; p; p >>= 1) tracks += p & 1;
                result->facts << fact(QObject::tr("Length"), minutes(roll.seconds) + (roll.limited ? QObject::tr(" (cut at the limit)") : QString()))
                              << fact(QObject::tr("Notes"), QString::number(roll.notes.size()))
                              << fact(QObject::tr("Tracks"), QString::number(tracks))
                              << fact(QObject::tr("Loop"), roll.loop_start >= 0
                                          ? QObject::tr("%1 s to %2 s").arg(roll.loop_start, 0, 'f', 2).arg(roll.loop_end, 0, 'f', 2)
                                          : QObject::tr("none"));
                if (roll.state != PlaybackState::finished && roll.state != PlaybackState::playing) {
                    result->facts << fact(QObject::tr("Stops"), QString::fromLatin1(playback_state_name(roll.state)));
                }
            }
        } catch (const std::exception &e) {
            result->state = QStringLiteral("failed");
            result->error = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, key, result] { analysisDone(key, result); }, Qt::QueuedConnection);
    });
    Q_EMIT rollChanged();
}

void StudioController::analysisDone(const QString &key, std::shared_ptr<Analysis> r)
{
    m_analysisRunning = false;
    if (m_analysisThread.joinable()) m_analysisThread.join();
    if (key != m_wantedKey) {
        startAnalysis();
        return;
    }
    m_rollState = r->state;
    m_rollNotes = r->notes;
    m_waveform = r->waveform;
    m_waveformChannels = r->channels;
    m_rollCount = r->count;
    m_rollSeconds = r->seconds;
    m_rollLoopStart = r->loopStart;
    m_rollLoopEnd = r->loopEnd;
    m_rollParts = r->parts;
    m_rollKeyLow = r->keyLow;
    m_rollKeyHigh = r->keyHigh;
    m_rollAllKeyLow = r->allKeyLow;
    m_rollHasDrums = r->hasDrums;
    m_rollAllKeyHigh = r->allKeyHigh;
    m_facts = r->facts;
    if (!r->error.isEmpty()) m_status = tr("Could not read %1: %2").arg(title(), r->error);
    refreshDetails();
    Q_EMIT rollChanged();
    Q_EMIT changed();
}

// ---- transport -----------------------------------------------------------------------------------------------------

void StudioController::play()
{
    if (m_playback) {
        m_playback->set_paused(!m_playback->paused());
        m_state = m_playback->paused() ? QStringLiteral("Paused") : QStringLiteral("Playing");
        Q_EMIT changed();
        return;
    }
    const auto t = target();
    if (!t || !canPlay()) {
        fail(tr("Select a sequence, effect or stream to play."));
        return;
    }
    const auto path = fsPath(m_path);
    const auto index = t->index;
    const auto effect = t->effect;
    const bool stream = t->kind == QLatin1String("stream");
    try {
        m_playback = std::make_unique<Playback>([=] {
            return stream ? make_stream_source(path, index) : make_sequence_source(path, index, effect);
        }, m_nullDevice, m_volume, m_repeat);
    } catch (const std::exception &e) {
        m_state = QStringLiteral("Error");
        fail(tr("Cannot play %1: %2").arg(t->name, QString::fromUtf8(e.what())));
        return;
    }
    m_error.clear();
    m_state = QStringLiteral("Playing");
    m_backend = QString::fromStdString(m_playback->backend());
    m_duration = m_playback->duration();
    m_position = 0;
    m_timer.start();
    Q_EMIT changed();
    Q_EMIT progressChanged();
}

void StudioController::endPlayback(const QString &state)
{
    m_timer.stop();
    const auto problem = m_playback ? QString::fromStdString(m_playback->error()) : QString();
    m_playback.reset();
    m_position = 0;
    m_levelLeft = m_levelRight = 0;
    m_state = problem.isEmpty() ? state : QStringLiteral("Error");
    if (!problem.isEmpty()) m_error = tr("Playback stopped: %1").arg(problem);
    Q_EMIT progressChanged();
    Q_EMIT changed();
}

void StudioController::stop()
{
    if (!m_playback) return;
    endPlayback(QStringLiteral("Ready"));
}

void StudioController::tick()
{
    if (!m_playback) return;
    m_position = m_playback->position();
    double left = 0, right = 0;
    m_playback->take_levels(left, right);
    m_levelLeft = std::max(left, m_levelLeft * 0.85);
    m_levelRight = std::max(right, m_levelRight * 0.85);
    if (m_playback->finished()) {
        endPlayback(QStringLiteral("Finished"));
        Q_EMIT playbackFinished();
        return;
    }
    Q_EMIT progressChanged();
}

void StudioController::seek(double seconds)
{
    if (m_playback && m_playback->seekable()) {
        m_playback->seek(seconds);
        m_position = std::clamp(seconds, 0.0, m_duration);
        Q_EMIT progressChanged();
    }
}

void StudioController::setVolume(int percent)
{
    m_volume = std::clamp(percent, 0, 100);
    if (m_playback) m_playback->set_volume(m_volume);
    saveSettings();
    Q_EMIT changed();
}

void StudioController::setDrumsOnPiano(bool on)
{
    m_drumsOnPiano = on;
    saveSettings();
    Q_EMIT changed();
}

void StudioController::setRepeat(bool on)
{
    m_repeat = on;
    if (m_playback) m_playback->set_repeat(on);
    saveSettings();
    Q_EMIT changed();
}

void StudioController::setWavLoops(int loops)
{
    m_wavLoops = std::clamp(loops, 1, 100);
    saveSettings();
    Q_EMIT changed();
}

void StudioController::setLoopMarkers(bool on)
{
    m_loopMarkers = on;
    saveSettings();
    Q_EMIT changed();
}

void StudioController::quit()
{
    stop();
    QCoreApplication::quit();
}

// ---- exports -------------------------------------------------------------------------------------------------------

QString StudioController::suggestedName(const QString &extension) const
{
    QString base = title();
    base.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]+")), QStringLiteral("_"));
    if (base.isEmpty()) base = QStringLiteral("export");
    const auto dir = m_settings->value(QStringLiteral("exportDir"),
                                       QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).toString();
    return QDir(dir).filePath(base + extension);
}

void StudioController::browseExport(Export what)
{
    const bool wav = what == Export::wav, midi = what == Export::midi;
    const auto extension = wav ? QStringLiteral(".wav") : midi ? QStringLiteral(".mid") : QStringLiteral(".sf2");
    const auto filter = wav ? tr("WAV audio (*.wav)") : midi ? tr("Standard MIDI file (*.mid)") : tr("SoundFont (*.sf2)");
    const auto file = QFileDialog::getSaveFileName(nullptr, tr("Export"), suggestedName(extension), filter);
    if (file.isEmpty()) return;
    m_settings->setValue(QStringLiteral("exportDir"), QFileInfo(file).absolutePath());
    // The dialog has already asked about replacing an existing file.
    if (wav) exportWavTo(file, true);
    else if (midi) exportMidiTo(file, true);
    else exportSoundFontTo(file, true);
}

void StudioController::exportWav() { browseExport(Export::wav); }
void StudioController::exportMidi() { browseExport(Export::midi); }
void StudioController::exportSoundFont() { browseExport(Export::soundfont); }
bool StudioController::exportWavTo(const QString &file, bool overwrite) { return beginExport(Export::wav, file, overwrite); }
bool StudioController::exportMidiTo(const QString &file, bool overwrite) { return beginExport(Export::midi, file, overwrite); }
bool StudioController::exportSoundFontTo(const QString &file, bool overwrite) { return beginExport(Export::soundfont, file, overwrite); }

bool StudioController::beginExport(Export what, const QString &file, bool overwrite)
{
    const auto t = target();
    if (!t) {
        fail(tr("Select something to export first."));
        return false;
    }
    // A stream is recorded audio: there is no score or instrument set to write as MIDI or SF2.
    if (what != Export::wav && t->kind == QLatin1String("stream")) {
        fail(midiNote());
        return false;
    }
    if (what == Export::midi && !canExportMidi()) {
        fail(midiNote());
        return false;
    }
    if (what == Export::soundfont && !canExportSoundFont()) {
        fail(midiNote());
        return false;
    }
    if (what == Export::wav && !canExportWav()) {
        fail(tr("A bank has no sound of its own to render: export it as a SoundFont."));
        return false;
    }
    if (exportBusy()) {
        fail(tr("Another export is still running."));
        return false;
    }
    if (m_exportThread.joinable()) m_exportThread.join();
    const QFileInfo info(file);
    if (info.exists() && !overwrite) {
        fail(tr("%1 already exists. Choose a new name.").arg(info.fileName()));
        return false;
    }
    // A replaced file is only swapped in once the new one is complete.
    const bool replacing = info.exists();
    const auto written = replacing ? file + QStringLiteral(".part") : file;
    if (replacing) QFile::remove(written);

    const auto archive = fsPath(m_path);
    const auto destination = fsPath(written);
    const auto target = *t;
    const int loops = m_wavLoops;
    const bool markers = m_loopMarkers;
    m_error.clear();
    m_status = tr("Exporting %1…").arg(info.fileName());
    m_exportThread = std::thread([=] {
        QString message;
        bool ok = true;
        try {
            if (what == Export::wav) {
                if (target.kind == QLatin1String("stream")) {
                    render_stream_wav(archive, target.index, destination);
                    message = QObject::tr("Saved the stream as WAV");
                } else {
                    const auto report = render_wav(archive, target.index, target.effect, destination, wavRate,
                                                   3600, static_cast<unsigned>(loops));
                    if (report.state != PlaybackState::finished && report.state != PlaybackState::playing)
                        throw std::runtime_error(std::string(playback_state_name(report.state)) + " at track "
                                                 + std::to_string(report.stop_track));
                    message = QObject::tr("Saved %1 s of audio").arg(double(report.frames) / wavRate, 0, 'f', 1);
                    if (report.state == PlaybackState::playing && !report.loop_count_reached) message += QObject::tr(" (safety limit reached)");
                    if (report.export_loop) message += QObject::tr(", with loop points");
                }
            } else if (what == Export::midi) {
                const auto report = export_midi(archive, target.index, target.effect, destination, 46080, markers);
                message = QObject::tr("Saved MIDI, %1 ticks").arg(report.ticks);
                if (report.loop_markers) message += QObject::tr(", with loop markers");
                if (report.duration_limited) message += QObject::tr(" (tick limit reached)");
                if (report.ambiguous_loop) message += QObject::tr(" (no single loop to mark)");
            } else {
                const auto report = export_sf2(archive, *target.bank, destination);
                message = QObject::tr("Saved SoundFont: %1 presets, %2 samples").arg(report.presets).arg(report.samples);
                if (report.skipped_zones) message += QObject::tr(" (%1 zones skipped)").arg(report.skipped_zones);
            }
        } catch (const std::exception &e) {
            ok = false;
            message = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [=] { finishExport(message, file, ok, replacing); }, Qt::QueuedConnection);
    });
    Q_EMIT changed();
    return true;
}

void StudioController::finishExport(const QString &message, const QString &file, bool ok, bool replacing)
{
    if (m_exportThread.joinable()) m_exportThread.join();
    if (!ok && replacing) QFile::remove(file + QStringLiteral(".part"));
    if (ok && replacing) {
        QFile::remove(file);
        if (!QFile::rename(file + QStringLiteral(".part"), file)) {
            ok = false;
            fail(tr("Could not replace %1").arg(QFileInfo(file).fileName()));
        }
    }
    if (ok) {
        m_status = message;
        m_lastExport = file;
        m_error.clear();
    } else if (m_error.isEmpty()) {
        m_error = tr("Export failed: %1").arg(message);
        m_status.clear();
    }
    Q_EMIT changed();
    Q_EMIT exportFinished(ok);
}
