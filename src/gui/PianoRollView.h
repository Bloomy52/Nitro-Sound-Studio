// The piano roll's picture, drawn on the scene graph: every lane, note and key is a fan of coloured triangles in one
// geometry node, rebuilt on the GUI thread each frame and drawn by the GPU. (A Canvas rasterises on the CPU.)
// Edges are antialiased by a one-device-pixel fringe that fades to transparent, so it looks as a Canvas does.
// Two of these are stacked: the background (lanes, beat lines, the loop) and the foreground (notes and keyboard),
// with the time labels between them. PianoRoll.qml owns the state and the text; this item only draws what it is told.
#pragma once

#include <QByteArray>
#include <QColor>
#include <QQuickItem>
#include <QSGGeometry>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <vector>

class PianoRollView : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    // Input
    Q_PROPERTY(QByteArray noteData READ noteData WRITE setNoteData NOTIFY noteDataChanged)  // float32 sextuples
    Q_PROPERTY(int keyLow READ keyLow WRITE setKeyLow NOTIFY inputChanged)
    Q_PROPERTY(int keyHigh READ keyHigh WRITE setKeyHigh NOTIFY inputChanged)
    Q_PROPERTY(double now READ now WRITE setNow NOTIFY inputChanged)  // seconds at the keyboard
    Q_PROPERTY(double viewSeconds READ viewSeconds WRITE setViewSeconds NOTIFY inputChanged)
    Q_PROPERTY(bool drumsOnPiano READ drumsOnPiano WRITE setDrumsOnPiano NOTIFY inputChanged)
    Q_PROPERTY(int hiddenParts READ hiddenParts WRITE setHiddenParts NOTIFY inputChanged)
    Q_PROPERTY(double loopStart READ loopStart WRITE setLoopStart NOTIFY inputChanged)  // -1 without a loop
    Q_PROPERTY(double loopEnd READ loopEnd WRITE setLoopEnd NOTIFY inputChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY inputChanged)
    Q_PROPERTY(bool foreground READ foreground WRITE setForeground NOTIFY inputChanged)  // notes and keys, or what is under them
    // Output
    Q_PROPERTY(int activeParts READ activeParts NOTIFY activeChanged)  // bit k: track k has a note sounding
    Q_PROPERTY(bool hasDrums READ drumBox NOTIFY inputChanged)  // the drum box is showing
    Q_PROPERTY(bool drumsLit READ drumsLit NOTIFY activeChanged)
    Q_PROPERTY(double keyTop READ keyTop NOTIFY layoutChanged)  // y of the line the notes land on
    Q_PROPERTY(double keysWidth READ keysWidth NOTIFY layoutChanged)
    Q_PROPERTY(double pixelsPerSecond READ pixelsPerSecond NOTIFY layoutChanged)
    Q_PROPERTY(QVariantList octaveLabels READ octaveLabels NOTIFY layoutChanged)  // [{x, text, lit}] for each C

public:
    explicit PianoRollView(QQuickItem *parent = nullptr);

    QByteArray noteData() const { return m_data; }
    void setNoteData(const QByteArray &d);
    int keyLow() const { return m_keyLow; }
    void setKeyLow(int v) { if (v != m_keyLow) { m_keyLow = v; invalidate(); } }
    int keyHigh() const { return m_keyHigh; }
    void setKeyHigh(int v) { if (v != m_keyHigh) { m_keyHigh = v; invalidate(); } }
    double now() const { return m_now; }
    void setNow(double v) { if (v != m_now) { m_now = v; invalidate(); } }
    double viewSeconds() const { return m_view; }
    void setViewSeconds(double v) { if (v != m_view) { m_view = v; invalidate(); } }
    bool drumsOnPiano() const { return m_drumsOnPiano; }
    void setDrumsOnPiano(bool v) { if (v != m_drumsOnPiano) { m_drumsOnPiano = v; invalidate(); } }
    bool drumBox() const { return m_hasDrums && !m_drumsOnPiano; }
    int hiddenParts() const { return m_hidden; }
    void setHiddenParts(int v) { if (v != m_hidden) { m_hidden = v; invalidate(); } }
    double loopStart() const { return m_loopStart; }
    void setLoopStart(double v) { if (v != m_loopStart) { m_loopStart = v; invalidate(); } }
    double loopEnd() const { return m_loopEnd; }
    void setLoopEnd(double v) { if (v != m_loopEnd) { m_loopEnd = v; invalidate(); } }
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &c) { if (c != m_accent) { m_accent = c; invalidate(); } }
    bool foreground() const { return m_foreground; }
    void setForeground(bool v) { if (v != m_foreground) { m_foreground = v; invalidate(); } }

    int activeParts() const { return m_active; }
    bool drumsLit() const { return m_drumsLit; }
    double keyTop() const { return m_keyTop; }
    double keysWidth() const { return m_keysW; }
    double pixelsPerSecond() const { return m_pps; }
    QVariantList octaveLabels() const { return m_labels; }

Q_SIGNALS:
    void noteDataChanged();
    void inputChanged();
    void activeChanged();
    void layoutChanged();

protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &n, const QRectF &o) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;

private:
    void invalidate() { polish(); update(); Q_EMIT inputChanged(); }
    int noteCount() const { return static_cast<int>(m_data.size() / 24); }
    const float *notes() const { return reinterpret_cast<const float *>(m_data.constData()); }
    int firstFrom(double time) const;

    QByteArray m_data;
    bool m_hasDrums = false, m_drumsLit = false, m_drumsOnPiano = true, m_foreground = true;
    double m_longest = 0;
    int m_keyLow = 48, m_keyHigh = 72, m_hidden = 0, m_active = 0;
    double m_now = 0, m_view = 1, m_loopStart = -1, m_loopEnd = -1;
    QColor m_accent = QColor(QStringLiteral("#46e0b0"));
    double m_keyTop = 0, m_keysW = 0, m_pps = 1;
    QVariantList m_labels;
    std::vector<QSGGeometry::ColoredPoint2D> m_verts;
};
