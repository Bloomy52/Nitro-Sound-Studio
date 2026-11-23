// The controller and the window against the synthetic archive written by tests/gui_fixture.py (DS_STUDIO_FIXTURE).
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "SongNames.h"
#include "StudioController.h"

static QStringList &qmlMessages()
{
    static QStringList messages;
    return messages;
}

static void collectMessages(QtMsgType, const QMessageLogContext &, const QString &message)
{
    // JavaScript errors in a binding or a Canvas paint arrive here, not as engine warnings.
    if (message.contains("Error") || message.contains("qml:") || message.contains(".qml")) qmlMessages() << message;
}

class StudioTest : public QObject
{
    Q_OBJECT

    QString fixture() const { return qEnvironmentVariable("DS_STUDIO_FIXTURE"); }

    struct Rig {
        QTemporaryDir dir;
        QSettings settings{dir.filePath("settings.ini"), QSettings::IniFormat};
        StudioController studio{&settings, true};
    };

    static QString idOf(StudioController &s, int row) { return s.entries().at(row).toMap().value("id").toString(); }

    static bool exportTo(StudioController &s, bool (StudioController::*fn)(const QString &, bool), const QString &file,
                         bool overwrite = false)
    {
        QSignalSpy done(&s, &StudioController::exportFinished);
        if (!(s.*fn)(file, overwrite)) return false;
        return done.wait(15000) && done.first().first().toBool();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY2(QFile::exists(fixture()), "run through tests/run_with_fixture.py");
        QStandardPaths::setTestModeEnabled(true);  // the controller must not read the developer's own song names
    }

    void opensAndListsTheArchive()
    {
        Rig r;
        QVERIFY(!r.studio.hasArchive());
        QVERIFY(r.studio.openArchive(fixture()));
        QVERIFY(r.studio.hasArchive());
        const auto counts = r.studio.counts();
        QCOMPARE(counts["sequences"].toInt(), 2);
        QCOMPARE(counts["effects"].toInt(), 1);
        QCOMPARE(counts["streams"].toInt(), 3);
        QCOMPARE(counts["banks"].toInt(), 1);
        QCOMPARE(r.studio.entries().size(), 2);
        r.studio.setTab("streams");
        QCOMPARE(r.studio.entries().size(), 3);
        r.studio.search("STRM_0001");
        QCOMPARE(r.studio.entries().size(), 1);
        r.studio.search("zzz");
        QCOMPARE(r.studio.entries().size(), 0);
        r.studio.search("");
        r.studio.setTab("bogus");
        QCOMPARE(r.studio.tab(), QString("streams"));
        QCOMPARE(r.studio.recent().size(), 1);
        QVERIFY(r.studio.archiveSummary().contains("2 sequences"));
    }

    void rejectsBadFilesAndKeepsTheOpenArchive()
    {
        Rig r;
        QVERIFY(r.studio.openArchive(QUrl::fromLocalFile(fixture()).toString()));
        QFile junk(r.dir.filePath("junk.sdat"));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write("not an archive at all, just text");
        junk.close();
        QVERIFY(!r.studio.openArchive(junk.fileName()));
        QVERIFY(r.studio.hasArchive());
        QVERIFY(r.studio.error().contains("junk.sdat"));
        QVERIFY(!r.studio.openArchive(r.dir.filePath("missing.sdat")));
        r.studio.clearMessages();
        QVERIFY(r.studio.error().isEmpty());
        r.studio.closeArchive();
        QVERIFY(!r.studio.hasArchive());
        QCOMPARE(r.studio.entries().size(), 0);
    }

    void buildsThePianoRollOfASequence()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:0");
        QCOMPARE(r.studio.kind(), QString("sequence"));
        QVERIFY(r.studio.canPlay());
        QVERIFY(r.studio.canExportMidi());
        QTRY_COMPARE_WITH_TIMEOUT(r.studio.rollState(), QString("ready"), 10000);
        QCOMPARE(r.studio.rollCount(), 7);
        QCOMPARE(r.studio.rollParts(), 3);
        QCOMPARE(r.studio.rollNotes().size(), int(7 * 6 * sizeof(float)));
        QVERIFY(qAbs(r.studio.rollSeconds() - 0.8) < 1e-6);
        QCOMPARE(r.studio.rollLoopStart(), -1.0);
        QVERIFY(r.studio.details().size() >= 6);
        // a drum note is flagged in the sextuples
        const auto *f = reinterpret_cast<const float *>(r.studio.rollNotes().constData());
        int drums = 0;
        for (int i = 0; i < 7; ++i) drums += f[i * 6 + 5] > 0;
        QCOMPARE(drums, 4);
        // percussion can sit on the piano (the default) or in its own box; the key range follows
        QVERIFY(r.studio.rollHasDrums());
        QVERIFY(r.studio.drumsOnPiano());
        QVERIFY(r.studio.rollAllKeyLow() <= r.studio.rollKeyLow());
        QVERIFY(r.studio.rollAllKeyHigh() >= r.studio.rollKeyHigh());
        r.studio.setDrumsOnPiano(false);
        QVERIFY(!r.studio.drumsOnPiano());
    }

    void aLoopingSequenceAndAnEffectGetRolls()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:1");
        QTRY_COMPARE_WITH_TIMEOUT(r.studio.rollState(), QString("ready"), 10000);
        QVERIFY(r.studio.rollLoopStart() >= 0 && r.studio.rollLoopEnd() > r.studio.rollLoopStart());
        r.studio.setTab("effects");
        QCOMPARE(r.studio.entries().size(), 1);
        r.studio.select(idOf(r.studio, 0));
        QCOMPARE(r.studio.kind(), QString("effect"));
        QTRY_COMPARE_WITH_TIMEOUT(r.studio.rollState(), QString("ready"), 10000);
        QCOMPARE(r.studio.rollCount(), 1);
        // a quick second selection: the newest request wins
        r.studio.select("sequence:0");
        r.studio.select("sequence:1");
        QTRY_COMPARE_WITH_TIMEOUT(r.studio.rollState(), QString("ready"), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(r.studio.rollLoopStart() >= 0, 10000);
    }

    void playsPausesAndStopsASequence()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:1");  // loops forever, so it keeps playing
        r.studio.play();
        QCOMPARE(r.studio.state(), QString("Playing"));
        QVERIFY(r.studio.active());
        QVERIFY(!r.studio.seekable());
        QCOMPARE(r.studio.backend(), QString("Null"));
        QTRY_VERIFY_WITH_TIMEOUT(r.studio.position() > 0.05, 5000);
        r.studio.play();
        QCOMPARE(r.studio.state(), QString("Paused"));
        QVERIFY(r.studio.paused());
        QTest::qWait(150);
        const double held = r.studio.position();
        QTest::qWait(200);
        QCOMPARE(r.studio.position(), held);
        r.studio.play();
        QCOMPARE(r.studio.state(), QString("Playing"));
        // the folded roll position stays within the loop once the song is past its end
        QTRY_VERIFY_WITH_TIMEOUT(r.studio.position() > r.studio.rollLoopEnd() + 0.05, 10000);
        QVERIFY(r.studio.rollPosition() <= r.studio.rollLoopEnd() + 1e-9);
        QVERIFY(r.studio.loopPass() >= 2);
        r.studio.stop();
        QVERIFY(!r.studio.active());
        QCOMPARE(r.studio.state(), QString("Ready"));
    }

    void aFiniteSequenceFinishesOrRepeats()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:0");
        QSignalSpy finished(&r.studio, &StudioController::playbackFinished);
        r.studio.play();
        QVERIFY(finished.wait(10000));
        QCOMPARE(r.studio.state(), QString("Finished"));
        QVERIFY(!r.studio.active());
        QVERIFY(r.studio.error().isEmpty());
        r.studio.setRepeat(true);
        r.studio.play();
        QTest::qWait(1800);  // two and a half passes of a 0.8 s song
        QVERIFY(r.studio.active());
        QVERIFY(r.studio.position() < 0.9);
        r.studio.stop();
        QVERIFY(r.studio.repeat());
    }

    void switchingSelectionStopsPlayback()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:1");
        r.studio.play();
        QVERIFY(r.studio.active());
        r.studio.select("stream:0");
        QVERIFY(!r.studio.active());
        QCOMPARE(r.studio.state(), QString("Ready"));
        r.studio.selectNext(1);
        QCOMPARE(r.studio.selection(), QString("sequence:0"));  // the stream is not in the visible tab: start at the top
    }

    void aSlowAnalysisIsDroppedWhenTheSelectionBecomesABank()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:0");  // analysis starts in the background
        r.studio.select("bank:0");
        QTest::qWait(500);  // let the worker's result arrive
        QVERIFY(r.studio.rollNotes().isEmpty());
        QCOMPARE(r.studio.rollCount(), 0);
        r.studio.closeArchive();
        QCOMPARE(r.studio.rollCount(), 0);
    }

    void streamsPlaySeekAndLoop()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.setTab("streams");
        r.studio.select("stream:0");
        QCOMPARE(r.studio.kind(), QString("stream"));
        QTRY_COMPARE_WITH_TIMEOUT(r.studio.rollState(), QString("ready"), 10000);
        QCOMPARE(r.studio.waveformChannels(), 2);
        QCOMPARE(r.studio.waveform().size(), int(900 * 2 * sizeof(float)));
        r.studio.setRepeat(true);
        r.studio.play();
        QVERIFY(r.studio.seekable());
        QVERIFY(qAbs(r.studio.duration() - 0.5) < 1e-6);
        QTRY_VERIFY_WITH_TIMEOUT(r.studio.position() > 0.02, 5000);
        r.studio.seek(0.4);
        QVERIFY(r.studio.position() >= 0.4 - 1e-9);
        // a looping stream goes back to its loop point (0.125 s) and keeps playing
        QTRY_VERIFY_WITH_TIMEOUT(r.studio.position() < 0.4, 5000);
        QVERIFY(r.studio.active());
        r.studio.stop();
        r.studio.setRepeat(false);
        r.studio.select("stream:1");
        QTRY_COMPARE_WITH_TIMEOUT(r.studio.rollState(), QString("ready"), 10000);
        QCOMPARE(r.studio.waveformChannels(), 1);
    }

    void exportsASequenceEverywhere()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:0");
        QVERIFY(r.studio.canExportWav() && r.studio.canExportMidi() && r.studio.canExportSoundFont());
        QVERIFY(r.studio.midiNote().isEmpty());
        const auto wav = r.dir.filePath("song.wav"), mid = r.dir.filePath("song.mid"), sf2 = r.dir.filePath("bank.sf2");
        QVERIFY(exportTo(r.studio, &StudioController::exportWavTo, wav));
        QVERIFY(exportTo(r.studio, &StudioController::exportMidiTo, mid));
        QVERIFY(exportTo(r.studio, &StudioController::exportSoundFontTo, sf2));
        QCOMPARE(r.studio.lastExport(), sf2);
        QFile f(wav);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.read(4), QByteArray("RIFF"));
        QFile m(mid);
        QVERIFY(m.open(QIODevice::ReadOnly));
        QCOMPARE(m.read(4), QByteArray("MThd"));
        QFile s(sf2);
        QVERIFY(s.open(QIODevice::ReadOnly));
        QCOMPARE(s.read(4), QByteArray("RIFF"));
        QCOMPARE(s.read(8).mid(4), QByteArray("sfbk"));
    }

    void exportsAnEffect()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("effect:0:0");
        QVERIFY(r.studio.canExportMidi());
        QVERIFY(exportTo(r.studio, &StudioController::exportMidiTo, r.dir.filePath("fx.mid")));
        QVERIFY(exportTo(r.studio, &StudioController::exportWavTo, r.dir.filePath("fx.wav")));
    }

    void doesNotReplaceFilesUnlessAsked()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:0");
        const auto path = r.dir.filePath("keep.mid");
        QFile existing(path);
        QVERIFY(existing.open(QIODevice::WriteOnly));
        existing.write("precious");
        existing.close();
        QVERIFY(!r.studio.exportMidiTo(path));
        QVERIFY(r.studio.error().contains("already exists"));
        QFile check(path);
        QVERIFY(check.open(QIODevice::ReadOnly));
        QCOMPARE(check.readAll(), QByteArray("precious"));
        check.close();
        QVERIFY(exportTo(r.studio, &StudioController::exportMidiTo, path, true));
        QVERIFY(check.open(QIODevice::ReadOnly));
        QCOMPARE(check.read(4), QByteArray("MThd"));
        QVERIFY(!QFile::exists(path + ".part"));
    }

    void aStaleSidecarDoesNotReplaceANewExport()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("sequence:0");
        const auto path = r.dir.filePath("fresh.mid");
        QFile stale(path + ".part");
        QVERIFY(stale.open(QIODevice::WriteOnly));
        stale.write("stale");
        stale.close();
        QVERIFY(exportTo(r.studio, &StudioController::exportMidiTo, path));
        QFile out(path);
        QVERIFY(out.open(QIODevice::ReadOnly));
        QCOMPARE(out.read(4), QByteArray("MThd"));
    }

    void streamsExportToWavButNeverToMidiOrSoundFont()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.select("stream:0");
        QVERIFY(r.studio.canExportWav());
        QVERIFY(!r.studio.canExportMidi());
        QVERIFY(!r.studio.canExportSoundFont());
        QVERIFY(r.studio.midiNote().contains("Streams"));
        const auto mid = r.dir.filePath("no.mid"), sf2 = r.dir.filePath("no.sf2");
        QVERIFY(!r.studio.exportMidiTo(mid));
        QVERIFY(r.studio.error().contains("Streams"));
        r.studio.clearMessages();
        QVERIFY(!r.studio.exportSoundFontTo(sf2));
        QVERIFY(r.studio.error().contains("Streams"));
        QVERIFY(!QFile::exists(mid) && !QFile::exists(sf2));
        QVERIFY(!r.studio.exportBusy());
        QVERIFY(exportTo(r.studio, &StudioController::exportWavTo, r.dir.filePath("stream.wav")));
    }

    void aBankExportsOnlyAsSoundFont()
    {
        Rig r;
        r.studio.openArchive(fixture());
        r.studio.setTab("banks");
        r.studio.select(idOf(r.studio, 0));
        QCOMPARE(r.studio.kind(), QString("bank"));
        QVERIFY(!r.studio.canPlay());
        QVERIFY(!r.studio.canExportWav());
        QVERIFY(!r.studio.canExportMidi());
        QVERIFY(r.studio.canExportSoundFont());
        r.studio.play();
        QVERIFY(!r.studio.active());
        QVERIFY(!r.studio.error().isEmpty());
        QVERIFY(exportTo(r.studio, &StudioController::exportSoundFontTo, r.dir.filePath("only.sf2")));
    }

    void nothingExportsWithoutASelection()
    {
        Rig r;
        r.studio.openArchive(fixture());
        QVERIFY(!r.studio.exportWavTo(r.dir.filePath("a.wav")));
        QVERIFY(!r.studio.canExportWav() && !r.studio.canExportMidi() && !r.studio.canExportSoundFont());
    }

    // ---- song names: display only ---------------------------------------------------------------------------------

    QString fixtureSha() const
    {
        QFile f(fixture());
        return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex())
                                           : QString();
    }

    static void writeFile(const QString &path, const QByteArray &bytes)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    }

    static QVariantList factsNamed(StudioController &s, const QStringList &labels)
    {
        QVariantList out;
        for (const auto &d : s.details()) {
            if (labels.contains(d.toMap().value("label").toString())) out << d;
        }
        return out;
    }

    void songNamesTitleSequencesAndStreamsAndLeaveTheLinksAlone()
    {
        Rig r;
        QVERIFY(r.studio.openArchive(fixture()));
        const auto firstSeq = r.studio.entries().at(0).toMap();
        const auto secondSeq = r.studio.entries().at(1).toMap();
        r.studio.select(firstSeq.value("id").toString());
        const auto linksBefore = factsNamed(r.studio, {"Bank", "Waves"});
        QVERIFY(!linksBefore.isEmpty());
        r.studio.setTab("streams");
        const auto firstStream = r.studio.entries().at(0).toMap();
        r.studio.setTab("effects");
        const auto effectBefore = r.studio.entries().at(0).toMap();
        r.studio.setTab("sequences");
        QVERIFY(r.studio.songNames().isEmpty());

        const QString json = QString(R"({"game":"Test Game","match":{"sdatSha256":["%1"]},
            "sequences":[{"index":%2,"name":"Opening"},{"index":"junk","name":"Broken"},{"name":"No key"},{"index":99,"name":""}],
            "streams":[{"index":%3,"name":"Credits"}],
            "effects":[{"index":0,"name":"Must be ignored"}]})")
                                 .arg(fixtureSha().toUpper()).arg(firstSeq.value("index").toInt()).arg(firstStream.value("index").toInt());
        QTemporaryDir names;
        writeFile(names.filePath("test.json"), json.toUtf8());
        r.studio.loadSongNames({names.path()});

        QCOMPARE(r.studio.songNames(), QString("Test Game"));
        auto named = r.studio.entries().at(0).toMap();
        QCOMPARE(named.value("title").toString(), QString("Opening"));
        QCOMPARE(named.value("original").toString(), firstSeq.value("title").toString());
        QCOMPARE(named.value("id"), firstSeq.value("id"));          // same entry, same selection key
        QCOMPARE(named.value("subtitle"), firstSeq.value("subtitle"));  // the bank it links to is unchanged
        QCOMPARE(r.studio.entries().at(1).toMap().value("title"), secondSeq.value("title"));
        QVERIFY(r.studio.entries().at(1).toMap().value("original").toString().isEmpty());

        // The filter finds a song by either name; the bank and wave links read the same as before.
        r.studio.search("Opening");
        QCOMPARE(r.studio.entries().size(), 1);
        r.studio.search(firstSeq.value("title").toString());
        QCOMPARE(r.studio.entries().size(), 1);
        r.studio.search("");
        r.studio.select(firstSeq.value("id").toString());
        QCOMPARE(r.studio.title(), QString("Opening"));
        QCOMPARE(factsNamed(r.studio, {"Bank", "Waves"}), linksBefore);
        QCOMPARE(factsNamed(r.studio, {"Original name"}).size(), 1);

        r.studio.setTab("streams");
        QCOMPARE(r.studio.entries().at(0).toMap().value("title").toString(), QString("Credits"));
        QCOMPARE(r.studio.entries().at(0).toMap().value("id"), firstStream.value("id"));
        r.studio.setTab("effects");
        QCOMPARE(r.studio.entries().at(0).toMap(), effectBefore);
        r.studio.setTab("banks");
        QVERIFY(r.studio.entries().at(0).toMap().value("original").toString().isEmpty());

        // None restores every name; Auto brings the file back.
        r.studio.setTab("sequences");
        r.studio.setSongNames("none");
        QVERIFY(r.studio.songNames().isEmpty());
        QCOMPARE(r.studio.entries().at(0).toMap().value("title"), firstSeq.value("title"));
        QCOMPARE(r.studio.title(), firstSeq.value("title").toString());
        r.studio.setSongNames("auto");
        QCOMPARE(r.studio.entries().at(0).toMap().value("title").toString(), QString("Opening"));
        r.studio.setSongNames("No such game");
        QVERIFY(r.studio.songNames().isEmpty());
    }

    void aFileNameOnlySuggestsNames()
    {
        Rig r;
        QTemporaryDir names;
        const QString name = QFileInfo(fixture()).fileName().toLower();
        writeFile(names.filePath("guess.json"),
                  QString(R"({"game":"Guess","match":{"fileNames":["%1"]},"sequences":[{"index":0,"name":"Guessed"}]})")
                      .arg(name).toUtf8());
        r.studio.loadSongNames({names.path()});
        QVERIFY(r.studio.openArchive(fixture()));
        QVERIFY(r.studio.songNames().isEmpty());  // never applied by itself
        QCOMPARE(r.studio.songNamesSuggestion(), QString("Guess"));
        const auto before = r.studio.entries().at(0).toMap().value("title").toString();
        r.studio.useSuggestedSongNames();
        QCOMPARE(r.studio.songNames(), QString("Guess"));
        QVERIFY(r.studio.entries().at(0).toMap().value("title").toString() != before);
        QCOMPARE(r.studio.songNamesOptions().size(), 3);  // Auto, None, Guess
    }

    void builtInSongNamesAreLoadedFromTheResource()
    {
        // Every song-names/*.json of the source tree is compiled in; with none there is nothing to check.
        const auto compiled = QDir(":/song-names").entryList({"*.json"}).size();
        Rig r;
        QCOMPARE(r.studio.songNamesOptions().size(), 2 + compiled);  // Auto, None, then one per game
    }

    void theSongNamesChoiceIsRemembered()
    {
        QTemporaryDir dir;
        const auto file = dir.filePath("s.ini");
        {
            QSettings settings(file, QSettings::IniFormat);
            StudioController a(&settings, true);
            a.setSongNames("none");
        }
        QSettings settings(file, QSettings::IniFormat);
        StudioController b(&settings, true);
        QCOMPARE(b.songNamesChoice(), QString("none"));
    }

    void songNameFilesAreParsedStrictly()
    {
        QString why;
        QVERIFY(!ds_studio::parseSongNames("[1]", "a.json", why));
        QVERIFY(!ds_studio::parseSongNames("{\"game\":\"G\",\"version\":2}", "a.json", why));
        QVERIFY(why.contains("version 2"));
        QVERIFY(!ds_studio::parseSongNames("{\"sequences\":[]}", "a.json", why));
        QVERIFY(why.contains("no \"game\""));

        const auto n = ds_studio::parseSongNames(
            R"({"game":"G","sequences":[
                 {"index":"0005","symbol":"SEQ_A","name":"A"},{"symbol":"SEQ_B","name":"B"},
                 {"index":7,"name":"   "},{"index":70000,"name":"far"},{"symbol":"  ","name":"blank"},{"name":"x"}]})",
            "a.json", why);
        QVERIFY(n);
        QCOMPARE(n->skipped, 3);  // out of range, blank symbol, no key; the empty name is only a spot not filled in
        using ds_studio::NamedKind;
        QCOMPARE(ds_studio::songName(*n, NamedKind::sequence, 5, ""), QString("A"));
        QCOMPARE(ds_studio::songName(*n, NamedKind::sequence, 1, "SEQ_B"), QString("B"));
        QCOMPARE(ds_studio::songName(*n, NamedKind::sequence, 5, "SEQ_B"), QString("B"));  // a symbol hit wins
        QCOMPARE(ds_studio::songName(*n, NamedKind::sequence, 5, "SEQ_OTHER"), QString("A"));  // else the index
        QVERIFY(ds_studio::songName(*n, NamedKind::stream, 5, "SEQ_A").isEmpty());  // sequences and streams are apart
        QVERIFY(ds_studio::songName(*n, NamedKind::sequence, 6, "").isEmpty());

        // A later file of the same game replaces an earlier one.
        QTemporaryDir first, second;
        writeFile(first.filePath("a.json"), R"({"game":"G","sequences":[{"index":1,"name":"Old"}]})");
        writeFile(second.filePath("a.json"), R"({"game":"g","sequences":[{"index":1,"name":"New"}]})");
        writeFile(second.filePath("bad.json"), "nope");
        QStringList notes;
        const auto all = ds_studio::loadSongNames({first.path(), second.path(), "/no/such/folder"}, notes);
        QCOMPARE(all.size(), 1);
        QCOMPARE(ds_studio::songName(all.first(), NamedKind::sequence, 1, ""), QString("New"));
        QCOMPARE(notes.size(), 1);
    }

    void settingsPersist()
    {
        QTemporaryDir dir;
        const auto file = dir.filePath("s.ini");
        {
            QSettings settings(file, QSettings::IniFormat);
            StudioController a(&settings, true);
            a.setVolume(35);
            a.setRepeat(true);
            a.setWavSeconds(60);
            a.setLoopMarkers(false);
            a.openArchive(fixture());
        }
        QSettings settings(file, QSettings::IniFormat);
        StudioController b(&settings, true);
        QCOMPARE(b.volume(), 35);
        QVERIFY(b.repeat());
        QCOMPARE(b.wavSeconds(), 60);
        QVERIFY(!b.loopMarkers());
        QCOMPARE(b.recent().size(), 1);
    }

    void theWindowLoadsAndFollowsTheController()
    {
        QQuickWindow::setDefaultAlphaBuffer(false);
        qmlMessages().clear();
        const auto previous = qInstallMessageHandler(collectMessages);
        Rig r;
        QQmlApplicationEngine engine;
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError> &list) {
            for (const auto &e : list) warnings << e.toString();
        });
        engine.rootContext()->setContextProperty("studio", &r.studio);
        engine.loadFromModule("DSStudio", "Studio");
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        r.studio.openArchive(fixture());
        const auto scratch = qEnvironmentVariable("DS_STUDIO_SCRATCH");
        for (const char *id : {"sequence:0", "sequence:1", "effect:0:0", "stream:0", "stream:2", "bank:0"}) {
            r.studio.select(id);
            QTRY_VERIFY_WITH_TIMEOUT(r.studio.rollState() != "building", 10000);
            if (r.studio.canPlay()) {
                r.studio.play();
                QTest::qWait(250);
            }
            QTest::qWait(30);
            const auto picture = window->grabWindow();
            QVERIFY(!picture.isNull());
            if (!scratch.isEmpty() && qEnvironmentVariableIsSet("DS_STUDIO_SCREENSHOTS")) {
                picture.save(QDir(qEnvironmentVariable("DS_STUDIO_SCREENSHOTS")).filePath(QString(id).replace(':', '_') + ".png"));
            }
            r.studio.stop();
        }
        qInstallMessageHandler(previous);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QVERIFY2(qmlMessages().isEmpty(), qPrintable(qmlMessages().join('\n')));
    }
};

QTEST_MAIN(StudioTest)
#include "test_studio.moc"
