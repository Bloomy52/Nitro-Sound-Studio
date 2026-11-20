// The controller and the window against the synthetic archive written by tests/gui_fixture.py (DS_STUDIO_FIXTURE).
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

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
    void initTestCase() { QVERIFY2(QFile::exists(fixture()), "run through tests/run_with_fixture.py"); }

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
        engine.load(QUrl::fromLocalFile(QStringLiteral(DS_STUDIO_QML)));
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
