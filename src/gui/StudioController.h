// The model behind Studio.qml (the `studio` context property): opens an SDAT, lists what it holds, plays a selection
// through ds_studio_playback, builds the piano roll or stream waveform in the background and runs the exports.
// Everything the window shows is a property here and everything it does is a slot, so the tests drive the same
// paths as a click. Sequences and effects export to WAV, MIDI and SoundFont; a stream exports to WAV only.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <optional>
#include <thread>

#include "playback.h"
#include "SongNames.h"
#include "sdat_catalog.h"

class StudioController : public QObject
{
    Q_OBJECT
    // The archive
    Q_PROPERTY(bool hasArchive READ hasArchive NOTIFY changed)
    Q_PROPERTY(QString archivePath READ archivePath NOTIFY changed)
    Q_PROPERTY(QString archiveName READ archiveName NOTIFY changed)
    Q_PROPERTY(QString archiveSummary READ archiveSummary NOTIFY changed)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    Q_PROPERTY(QStringList recent READ recent NOTIFY changed)
    // Song names: the file chosen for this archive's sequences and streams (display only)
    Q_PROPERTY(QString songNames READ songNames NOTIFY libraryChanged)            // the game of the names in use, or empty
    Q_PROPERTY(QString songNamesChoice READ songNamesChoice NOTIFY libraryChanged)  // "auto", "none" or a game
    Q_PROPERTY(QString songNamesSuggestion READ songNamesSuggestion NOTIFY libraryChanged)  // a game worth offering, or empty
    Q_PROPERTY(QVariantList songNamesOptions READ songNamesOptions NOTIFY libraryChanged)  // maps with value and label
    // The library: tab is "sequences", "effects", "streams" or "banks"
    Q_PROPERTY(QString tab READ tab NOTIFY libraryChanged)
    Q_PROPERTY(QString query READ query NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY libraryChanged)
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY libraryChanged)
    // The selection ("sequence:N", "effect:SSAR:ENTRY", "stream:N" or "bank:N"; empty for none)
    Q_PROPERTY(QString selection READ selection NOTIFY changed)
    Q_PROPERTY(QString kind READ kind NOTIFY changed)  // "sequence", "effect", "stream", "bank" or ""
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY changed)
    Q_PROPERTY(QVariantList details READ details NOTIFY detailsChanged)  // maps with label and value
    Q_PROPERTY(bool canPlay READ canPlay NOTIFY changed)
    Q_PROPERTY(bool canExportWav READ canExportWav NOTIFY changed)
    Q_PROPERTY(bool canExportMidi READ canExportMidi NOTIFY changed)
    Q_PROPERTY(bool canExportSoundFont READ canExportSoundFont NOTIFY changed)
    Q_PROPERTY(QString midiNote READ midiNote NOTIFY changed)  // why MIDI and SoundFont are unavailable, or empty
    // Transport
    Q_PROPERTY(QString state READ state NOTIFY changed)  // Ready, Playing, Paused, Finished or Error
    Q_PROPERTY(bool active READ active NOTIFY changed)   // a playback exists (playing or paused)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool seekable READ seekable NOTIFY changed)
    Q_PROPERTY(double position READ position NOTIFY progressChanged)
    Q_PROPERTY(double rollPosition READ rollPosition NOTIFY progressChanged)  // position folded into one pass of the roll
    Q_PROPERTY(int loopPass READ loopPass NOTIFY progressChanged)
    Q_PROPERTY(double duration READ duration NOTIFY changed)  // 0 when unknown
    Q_PROPERTY(QString clock READ clock NOTIFY progressChanged)
    Q_PROPERTY(double levelLeft READ levelLeft NOTIFY progressChanged)
    Q_PROPERTY(double levelRight READ levelRight NOTIFY progressChanged)
    Q_PROPERTY(int volume READ volume NOTIFY changed)
    Q_PROPERTY(bool repeat READ repeat NOTIFY changed)
    Q_PROPERTY(bool drumsOnPiano READ drumsOnPiano NOTIFY changed)  // percussion plays piano keys, or sits in its own box
    Q_PROPERTY(QString backend READ backend NOTIFY changed)
    // Exports
    Q_PROPERTY(bool exportBusy READ exportBusy NOTIFY changed)
    Q_PROPERTY(QString lastExport READ lastExport NOTIFY changed)
    Q_PROPERTY(int wavSeconds READ wavSeconds NOTIFY changed)  // longest WAV of a sequence, in seconds
    Q_PROPERTY(bool loopMarkers READ loopMarkers NOTIFY changed)  // Duke Nukem CC 116/117 markers in MIDI
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    // The piano roll: one pass of notes as little-endian float32 sextuples (start s, end s, key, part, velocity, drum)
    Q_PROPERTY(QString rollState READ rollState NOTIFY rollChanged)  // none, building, ready, empty or failed
    Q_PROPERTY(QByteArray rollNotes READ rollNotes NOTIFY rollChanged)
    Q_PROPERTY(int rollCount READ rollCount NOTIFY rollChanged)
    Q_PROPERTY(double rollSeconds READ rollSeconds NOTIFY rollChanged)
    Q_PROPERTY(double rollLoopStart READ rollLoopStart NOTIFY rollChanged)  // -1 without a loop
    Q_PROPERTY(double rollLoopEnd READ rollLoopEnd NOTIFY rollChanged)
    Q_PROPERTY(int rollParts READ rollParts NOTIFY rollChanged)  // bit k: track k plays notes
    Q_PROPERTY(int rollKeyLow READ rollKeyLow NOTIFY rollChanged)
    Q_PROPERTY(int rollKeyHigh READ rollKeyHigh NOTIFY rollChanged)
    Q_PROPERTY(bool rollHasDrums READ rollHasDrums NOTIFY rollChanged)
    Q_PROPERTY(int rollAllKeyLow READ rollAllKeyLow NOTIFY rollChanged)  // the same range with percussion keys included
    Q_PROPERTY(int rollAllKeyHigh READ rollAllKeyHigh NOTIFY rollChanged)
    // A stream's overview: float32 min/max pairs, one per column
    Q_PROPERTY(QByteArray waveform READ waveform NOTIFY rollChanged)
    Q_PROPERTY(int waveformChannels READ waveformChannels NOTIFY rollChanged)

public:
    // `settings` holds recent files and preferences (tests pass a temporary file). nullDevice plays in real time
    // without sound.
    explicit StudioController(QSettings *settings, bool nullDevice = false, QObject *parent = nullptr);
    ~StudioController() override;

    bool hasArchive() const { return m_archive != nullptr; }
    QString archivePath() const { return m_path; }
    QString archiveName() const;
    QString archiveSummary() const;
    QStringList warnings() const { return m_warnings; }
    QStringList recent() const { return m_recent; }
    QString songNames() const;
    QString songNamesChoice() const { return m_songNamesChoice; }
    QString songNamesSuggestion() const;
    QVariantList songNamesOptions() const;
    QString tab() const { return m_tab; }
    QString query() const { return m_query; }
    QVariantList entries() const { return m_visible; }
    QVariantMap counts() const;
    QString selection() const { return m_selection; }
    QString kind() const;
    QString title() const;
    QString subtitle() const;
    QVariantList details() const { return m_details; }
    bool canPlay() const;
    bool canExportWav() const;
    bool canExportMidi() const;
    bool canExportSoundFont() const;
    QString midiNote() const;
    QString state() const { return m_state; }
    bool active() const { return m_playback != nullptr; }
    bool paused() const { return m_playback && m_playback->paused(); }
    bool seekable() const { return m_playback && m_playback->seekable(); }
    double position() const { return m_position; }
    double rollPosition() const;
    int loopPass() const;
    double duration() const { return m_duration; }
    QString clock() const;
    double levelLeft() const { return m_levelLeft; }
    double levelRight() const { return m_levelRight; }
    int volume() const { return m_volume; }
    bool repeat() const { return m_repeat; }
    bool drumsOnPiano() const { return m_drumsOnPiano; }
    QString backend() const { return m_backend; }
    bool exportBusy() const { return m_exportThread.joinable(); }
    QString lastExport() const { return m_lastExport; }
    int wavSeconds() const { return m_wavSeconds; }
    bool loopMarkers() const { return m_loopMarkers; }
    QString error() const { return m_error; }
    QString status() const { return m_status; }
    QString rollState() const { return m_rollState; }
    QByteArray rollNotes() const { return m_rollNotes; }
    int rollCount() const { return m_rollCount; }
    double rollSeconds() const { return m_rollSeconds; }
    double rollLoopStart() const { return m_rollLoopStart; }
    double rollLoopEnd() const { return m_rollLoopEnd; }
    int rollParts() const { return m_rollParts; }
    int rollKeyLow() const { return m_rollKeyLow; }
    int rollKeyHigh() const { return m_rollKeyHigh; }
    bool rollHasDrums() const { return m_rollHasDrums; }
    int rollAllKeyLow() const { return m_rollAllKeyLow; }
    int rollAllKeyHigh() const { return m_rollAllKeyHigh; }
    QByteArray waveform() const { return m_waveform; }
    int waveformChannels() const { return m_waveformChannels; }

public Q_SLOTS:
    void browse();                      // an open dialog, then openArchive
    bool openArchive(const QString &pathOrUrl);
    void closeArchive();
    // Reads every *.json of these folders (the constructor reads the built-in :/song-names); later folders win per game.
    void loadSongNames(const QStringList &folders);
    void setSongNames(const QString &choice);  // "auto", "none" or a game
    void useSuggestedSongNames();
    void setTab(const QString &tab);
    void search(const QString &text);
    void select(const QString &id);
    void selectNext(int step);          // moves the selection within the visible list
    void play();                        // starts, pauses or resumes
    void stop();
    void seek(double seconds);          // streams only
    void setVolume(int percent);
    void setRepeat(bool on);
    void setDrumsOnPiano(bool on);
    void setWavSeconds(int seconds);
    void setLoopMarkers(bool on);
    // Each export asks for a file first; the To variant takes it. Existing files are replaced only with overwrite.
    void exportWav();
    void exportMidi();
    void exportSoundFont();
    bool exportWavTo(const QString &file, bool overwrite = false);
    bool exportMidiTo(const QString &file, bool overwrite = false);
    bool exportSoundFontTo(const QString &file, bool overwrite = false);
    void clearMessages();
    void quit();

Q_SIGNALS:
    void changed();
    void progressChanged();
    void libraryChanged();
    void detailsChanged();
    void rollChanged();
    void playbackFinished();
    void exportFinished(bool ok);

private:
    struct Analysis;
    enum class Export { wav, midi, soundfont };

    void rebuildLibrary();
    void chooseSongNames();
    QString label(const ds_studio::Asset &asset) const;  // a sequence's or stream's song name, else its own name
    void applyFilter();
    const ds_studio::Asset *asset(ds_studio::AssetKind kind, std::uint32_t index) const;
    struct Target {
        QString kind;
        std::uint32_t index = 0;
        std::optional<std::uint32_t> effect;
        std::optional<std::uint32_t> bank;  // the SBNK INFO index a SoundFont would hold
        QString name;
        QString original;  // the SDAT's own name when a song name replaced it
    };
    std::optional<Target> target() const;
    void refreshDetails();
    void startAnalysis();
    void analysisDone(const QString &key, std::shared_ptr<Analysis> result);
    void tick();
    void endPlayback(const QString &state);
    bool beginExport(Export what, const QString &file, bool overwrite);
    void finishExport(const QString &message, const QString &file, bool ok, bool replacing);
    void browseExport(Export what);
    QString suggestedName(const QString &extension) const;
    void fail(const QString &text);
    void saveSettings();
    void remember(const QString &path);

    QSettings *m_settings;
    bool m_nullDevice;
    QTimer m_timer;

    std::unique_ptr<ds_studio::OpenSdat> m_archive;
    QString m_path;
    QStringList m_warnings, m_recent;
    QVariantList m_all, m_visible, m_details;
    QList<ds_studio::SongNames> m_songNameFiles;
    QStringList m_songNameNotes;
    QString m_songNamesChoice = QStringLiteral("auto");
    int m_songNamesActive = -1, m_songNamesSuggested = -1;  // indexes into m_songNameFiles
    QString m_tab = QStringLiteral("sequences"), m_query, m_selection;
    QString m_state = QStringLiteral("Ready"), m_error, m_status, m_lastExport, m_backend;

    std::unique_ptr<ds_studio::Playback> m_playback;
    double m_position = 0, m_duration = 0, m_levelLeft = 0, m_levelRight = 0;
    int m_volume = 80, m_wavSeconds = 120;
    bool m_repeat = false, m_loopMarkers = true, m_drumsOnPiano = true, m_rollHasDrums = false;

    QString m_rollState = QStringLiteral("none"), m_rollKey, m_wantedKey;
    QByteArray m_rollNotes, m_waveform;
    int m_rollCount = 0, m_rollParts = 0, m_rollKeyLow = 0, m_rollKeyHigh = 0, m_rollAllKeyLow = 0, m_rollAllKeyHigh = 0, m_waveformChannels = 0;
    double m_rollSeconds = 0, m_rollLoopStart = -1, m_rollLoopEnd = -1;
    QVariantList m_facts;  // what the analysis learned about the selection
    std::thread m_analysisThread, m_exportThread;
    bool m_analysisRunning = false;
};
