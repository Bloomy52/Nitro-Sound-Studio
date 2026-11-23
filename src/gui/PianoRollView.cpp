#include "PianoRollView.h"

#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace {

using Vertex = QSGGeometry::ColoredPoint2D;

bool isBlack(int k)
{
    const int m = k % 12;
    return m == 1 || m == 3 || m == 6 || m == 8 || m == 10;
}

int whitesBelow(int k)
{
    static const int below[12] = {0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6};
    return (k / 12) * 7 + below[k % 12];
}

double hueOf(int part) { return std::fmod(part * 137.508 + 160, 360.0) / 360.0; }

QColor hsl(double h, double s, double l, double a = 1)
{
    return QColor::fromHslF(static_cast<float>(h), static_cast<float>(s), static_cast<float>(l), static_cast<float>(a));
}

QColor rgba(int r, int g, int b, double a) { return QColor::fromRgbF(r / 255.f, g / 255.f, b / 255.f, static_cast<float>(a)); }

// A fill: one colour, or a linear gradient between two along x or y, clamped at its ends as a Canvas gradient is.
struct Paint {
    std::array<float, 4> c0{}, c1{};  // premultiplied
    double from = 0, to = 0;
    bool vertical = false;

    Paint(const QColor &c) : Paint(c, c, 0, 1, false) {}
    Paint(const QColor &a, const QColor &b, double from, double to, bool vertical)
        : c0(premultiply(a)), c1(premultiply(b)), from(from), to(to), vertical(vertical) {}

    static std::array<float, 4> premultiply(const QColor &c)
    {
        const float a = c.alphaF();
        return {c.redF() * a, c.greenF() * a, c.blueF() * a, a};
    }
    // the vertex at (x, y), its colour scaled by how much of the shape covers it (0 on the outside of the fringe)
    Vertex at(double x, double y, float cover) const
    {
        const double v = vertical ? y : x;
        const float t = to > from ? static_cast<float>(std::clamp((v - from) / (to - from), 0.0, 1.0)) : 0.f;
        auto ch = [&](int i) { return static_cast<unsigned char>(std::lround((c0[i] + (c1[i] - c0[i]) * t) * cover * 255)); };
        Vertex p;
        p.set(static_cast<float>(x), static_cast<float>(y), ch(0), ch(1), ch(2), ch(3));
        return p;
    }
};

// The outline of a rounded rectangle, grown by d (shrunk when d < 0): points clockwise from the top right corner.
constexpr int maxSeg = 4;
struct Ring {
    std::array<double, 4 * (maxSeg + 1)> x{}, y{};
    int n = 0;
};

// directions round each corner, for each number of segments per quarter turn
const std::array<std::array<double, 2 * 4 * (maxSeg + 1)>, maxSeg + 1> &cornerTable()
{
    static const auto table = [] {
        std::array<std::array<double, 2 * 4 * (maxSeg + 1)>, maxSeg + 1> t{};
        constexpr double pi = 3.14159265358979323846;
        for (int seg = 1; seg <= maxSeg; ++seg)
            for (int corner = 0, j = 0; corner < 4; ++corner)
                for (int i = 0; i <= seg; ++i, ++j) {
                    const double ang = -pi / 2 + (corner + static_cast<double>(i) / seg) * (pi / 2);
                    t[seg][2 * j] = std::cos(ang);
                    t[seg][2 * j + 1] = std::sin(ang);
                }
        return t;
    }();
    return table;
}

int segmentsFor(double r) { return r < 1.5 ? 1 : r < 6 ? 3 : 4; }

void ring(double x0, double y0, double x1, double y1, double r, int seg, double d, Ring &out)
{
    d = std::max(d, -std::min(x1 - x0, y1 - y0) / 2);
    x0 -= d; y0 -= d; x1 += d; y1 += d;
    const double rr = std::max(0.0, r + d);
    // corners in the order the angle sweeps them (y points down): top right, bottom right, bottom left, top left
    const double cx[4] = {x1 - rr, x1 - rr, x0 + rr, x0 + rr}, cy[4] = {y0 + rr, y1 - rr, y1 - rr, y0 + rr};
    const auto &dir = cornerTable()[seg];
    out.n = 0;
    for (int corner = 0; corner < 4; ++corner)
        for (int i = 0; i <= seg; ++i, ++out.n) {
            out.x[out.n] = cx[corner] + rr * dir[2 * out.n];
            out.y[out.n] = cy[corner] + rr * dir[2 * out.n + 1];
        }
}

// Shapes as Canvas fills and 1 px strokes, with edges antialiased over one device pixel (px logical pixels).
struct Brush {
    std::vector<Vertex> &out;
    double px;

    void strip(const Ring &a, float coverA, const Ring &b, float coverB, const Paint &p)
    {
        for (int i = 0; i < a.n; ++i) {
            const int j = (i + 1) % a.n;
            const Vertex ai = p.at(a.x[i], a.y[i], coverA), aj = p.at(a.x[j], a.y[j], coverA);
            const Vertex bi = p.at(b.x[i], b.y[i], coverB), bj = p.at(b.x[j], b.y[j], coverB);
            out.insert(out.end(), {ai, bi, bj, ai, bj, aj});
        }
    }
    void fill(double x0, double y0, double x1, double y1, double r, const Paint &p)
    {
        if (x1 <= x0 || y1 <= y0) return;
        r = std::clamp(r, 0.0, std::min(x1 - x0, y1 - y0) / 2);
        const int seg = segmentsFor(r);
        Ring in, edge;
        ring(x0, y0, x1, y1, r, seg, -px / 2, in);
        ring(x0, y0, x1, y1, r, seg, px / 2, edge);
        const Vertex mid = p.at((x0 + x1) / 2, (y0 + y1) / 2, 1);
        for (int i = 0; i < in.n; ++i) {
            const int j = (i + 1) % in.n;
            out.insert(out.end(), {mid, p.at(in.x[i], in.y[i], 1), p.at(in.x[j], in.y[j], 1)});
        }
        strip(in, 1, edge, 0, p);
    }
    void rect(double x0, double y0, double x1, double y1, const Paint &p) { fill(x0, y0, x1, y1, 0, p); }
    // a line 1 px wide centred on the outline, as ctx.stroke() with lineWidth 1
    void stroke(double x0, double y0, double x1, double y1, double r, const Paint &p)
    {
        if (x1 <= x0 || y1 <= y0) return;
        r = std::clamp(r, 0.0, std::min(x1 - x0, y1 - y0) / 2);
        const int seg = segmentsFor(r + 0.5);
        const double h = std::min(px, 1.0) / 2;
        Ring a, b, c, d;
        ring(x0, y0, x1, y1, r, seg, -0.5 - h, a);
        ring(x0, y0, x1, y1, r, seg, -0.5 + h, b);
        ring(x0, y0, x1, y1, r, seg, 0.5 - h, c);
        ring(x0, y0, x1, y1, r, seg, 0.5 + h, d);
        strip(a, 0, b, 1, p);
        if (h < 0.5) strip(b, 1, c, 1, p);
        strip(c, 1, d, 0, p);
    }
};

}  // namespace

PianoRollView::PianoRollView(QQuickItem *parent) : QQuickItem(parent) { setFlag(ItemHasContents); }

void PianoRollView::setNoteData(const QByteArray &d)
{
    m_data = d;
    m_longest = 0;
    m_hasDrums = false;
    const float *f = notes();
    for (int i = 0, n = noteCount(); i < n; ++i) {
        m_longest = std::max(m_longest, static_cast<double>(f[i * 6 + 1] - f[i * 6]));
        if (f[i * 6 + 5] > 0) m_hasDrums = true;
    }
    Q_EMIT noteDataChanged();
    invalidate();
}

void PianoRollView::geometryChange(const QRectF &n, const QRectF &o)
{
    QQuickItem::geometryChange(n, o);
    invalidate();
}

void PianoRollView::itemChange(ItemChange change, const ItemChangeData &data)
{
    QQuickItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) invalidate();
}

int PianoRollView::firstFrom(double time) const
{
    const float *f = notes();
    int lo = 0, hi = noteCount();
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (f[mid * 6] < time) lo = mid + 1; else hi = mid;
    }
    return lo;
}

// Draws what the Canvas piano roll drew, shape for shape: the same coordinates, colours and gradients.
void PianoRollView::updatePolish()
{
    m_verts.clear();
    const double W = width(), H = height();
    const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    Brush brush{m_verts, 1.0 / std::max(1.0, dpr)};
    int active = 0, drumLit = 0;

    if (noteCount() > 0 && W > 0 && H > 0) {
        QVariantList labels;
        int lo = m_keyLow, hi = m_keyHigh;
        while (lo > 0 && isBlack(lo)) --lo;
        while (hi < 127 && isBlack(hi)) ++hi;
        const double drumW = drumBox() ? std::max(44.0, W * 0.07) : 0;
        const double keysW = W - drumW;
        const int firstWhite = whitesBelow(lo);
        const int whites = whitesBelow(hi) - firstWhite + 1;
        const double ww = keysW / whites;
        const double keyH = std::max(56.0, std::min(120.0, H * 0.2));
        const double keyTop = H - keyH;
        const double span = m_view, now = m_now, end = now + span;
        const double pps = keyTop / span;
        auto xWhite = [&](int k) { return (whitesBelow(k) - firstWhite) * ww; };
        auto keyX = [&](int k) { return isBlack(k) ? xWhite(k) - ww * 0.3 : xWhite(k); };
        auto keyW = [&](int k) { return isBlack(k) ? ww * 0.6 : ww; };
        auto yOf = [&](double t) { return keyTop - (t - now) * pps; };

        if (!m_foreground) {
            // lanes: black-key columns a touch darker, brighter lines at each C and F
            for (int k = lo; k <= hi; ++k) {
                if (isBlack(k)) {
                    brush.rect(keyX(k), 0, keyX(k) + keyW(k), keyTop, rgba(0, 0, 0, 0.28));
                } else if (k % 12 == 0 || k % 12 == 5) {
                    const double x = std::round(xWhite(k));
                    brush.rect(x, 0, x + 1, keyTop, rgba(255, 255, 255, k % 12 == 0 ? 0.10 : 0.045));
                }
            }
            // beat lines (their time labels are Text items in the QML, over this layer and under the notes)
            const double step = span > 20 ? 10 : span > 8 ? 4 : span > 4 ? 2 : span > 1.5 ? 1 : 0.5;
            for (double s = std::ceil(now / step) * step; s <= end; s += step) {
                const double y = std::round(yOf(s)) + 0.5;
                brush.rect(0, y, keysW, y + 1, rgba(255, 255, 255, 0.06));
            }
            if (drumBox()) {
                brush.rect(keysW, 0, W, keyTop, rgba(255, 255, 255, 0.035));
                brush.rect(keysW, 0, keysW + 1, H, rgba(255, 255, 255, 0.12));
            }
            // the loop: a tint between its edges and a line at each
            if (m_loopStart >= 0 && m_loopEnd > m_loopStart) {
                brush.rect(0, std::max(0.0, yOf(m_loopEnd)), W, std::min(keyTop, yOf(m_loopStart)), rgba(255, 200, 87, 0.06));
                const QColor edge = rgba(255, 200, 87, 0.85);
                if (m_loopStart >= now && m_loopStart <= end) brush.rect(0, yOf(m_loopStart) - 1, W, yOf(m_loopStart) + 1, edge);
                if (m_loopEnd >= now && m_loopEnd <= end) brush.rect(0, yOf(m_loopEnd) - 1, W, yOf(m_loopEnd) + 1, edge);
            }
        } else {
            // falling notes: a gradient across each, a thin border, and a glow while it sounds
            std::array<int, 128> lit;  // key -> part of the note sounding on it, or -1
            lit.fill(-1);
            const float *f = notes();
            const int n = noteCount();
            for (int i = firstFrom(now - m_longest); i < n; ++i) {
                const double s = f[i * 6];
                if (s > end) break;
                const double e = f[i * 6 + 1];
                const int key = static_cast<int>(f[i * 6 + 2]), part = static_cast<int>(f[i * 6 + 3]);
                const double vel = f[i * 6 + 4];
                const bool drum = f[i * 6 + 5] > 0 && !m_drumsOnPiano;  // otherwise it is a key like any other
                if (part < 31 && ((m_hidden >> part) & 1)) continue;
                const double yb = yOf(s), yt = yOf(e);
                if (yb < 0 || yt > keyTop) continue;
                const bool on = s <= now && now < e;
                double x, w;
                if (drum) {
                    w = std::max(6.0, drumW * 0.18);
                    x = keysW + 6 + ((key % 8) / 8.0) * (drumW - 12 - w);
                } else {
                    if (key < lo || key > hi) continue;
                    x = keyX(key) + 1;
                    w = keyW(key) - 2;
                }
                const double y0 = std::max(-4.0, yt), y1 = std::min(keyTop, yb);
                const double h = std::max(drum ? 4.0 : 3.0, y1 - y0 - 1);
                const double hue = hueOf(part);
                const double a = std::round((0.62 + 0.38 * vel / 127) * 100) / 100;
                if (on) brush.fill(x - 4, y1 - h - 4, x + w + 4, y1 + 4, std::min(8.0, w / 2 + 4), hsl(hue, 1.0, 0.65, 0.22));
                brush.fill(x, y1 - h, x + w, y1, std::min(5.0, w / 2),
                           Paint(hsl(hue, 0.85, on ? 0.72 : 0.52, a), hsl(hue, 0.85, on ? 0.60 : 0.40, a), x, x + w, false));
                brush.stroke(x, y1 - h, x + w, y1, std::min(5.0, w / 2), hsl(hue, 0.9, 0.8, on ? 0.95 : 0.35));
                if (on) {
                    if (part < 31) active |= 1 << part;
                    if (drum) ++drumLit; else if (key >= 0 && key < 128) lit[key] = part;
                }
            }

            // keyboard: white keys, then the black ones over them; sounding keys take the track's colour
            for (int k = lo; k <= hi; ++k) {
                if (isBlack(k)) continue;
                const int a = lit[k];
                brush.fill(xWhite(k) + 0.5, keyTop, xWhite(k) + ww - 0.5, H - 1, 3,
                           a >= 0 ? Paint(hsl(hueOf(a), 0.85, 0.62), hsl(hueOf(a), 0.85, 0.78), keyTop, H, true)
                                  : Paint(QColor(0xf4, 0xf6, 0xf8), QColor(0xc9, 0xcf, 0xd6), keyTop, H, true));
                if (k % 12 == 0 && ww > 11)
                    labels.append(QVariantMap{{QStringLiteral("x"), xWhite(k) + 3},
                                              {QStringLiteral("text"), QStringLiteral("C%1").arg(k / 12 - 1)},
                                              {QStringLiteral("lit"), a >= 0}});
            }
            for (int k = lo; k <= hi; ++k) {
                if (!isBlack(k)) continue;
                const int a = lit[k];
                const double bottom = keyTop + keyH * 0.62;
                brush.fill(keyX(k), keyTop, keyX(k) + keyW(k), bottom, 2,
                           a >= 0 ? Paint(hsl(hueOf(a), 0.85, 0.45), hsl(hueOf(a), 0.85, 0.58), keyTop, bottom, true)
                                  : Paint(QColor(0x23, 0x27, 0x2e), QColor(0x0a, 0x0b, 0x0e), keyTop, bottom, true));
            }
            brush.rect(0, keyTop - 1, keysW, keyTop + 1, m_accent);  // the line the notes land on
            if (drumBox()) brush.rect(keysW + 1, keyTop, W, H - 1, drumLit ? m_accent : QColor(0x1a, 0x1e, 0x26));
        }

        if (m_keyTop != keyTop || m_keysW != keysW || m_pps != pps || m_labels != labels) {
            m_keyTop = keyTop; m_keysW = keysW; m_pps = pps; m_labels = labels;
            Q_EMIT layoutChanged();
        }
    }
    const bool drumsLit = drumLit > 0;
    if (active != m_active || drumsLit != m_drumsLit) {
        m_active = active; m_drumsLit = drumsLit;
        Q_EMIT activeChanged();
    }
}

QSGNode *PianoRollView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGGeometryNode *>(old);
    if (!node) {
        node = new QSGGeometryNode;
        auto *g = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
        g->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(g);
        node->setFlag(QSGNode::OwnsGeometry);
        auto *m = new QSGVertexColorMaterial;
        m->setFlag(QSGMaterial::Blending);
        node->setMaterial(m);
        node->setFlag(QSGNode::OwnsMaterial);
    }
    QSGGeometry *g = node->geometry();
    g->allocate(static_cast<int>(m_verts.size()));
    if (!m_verts.empty()) std::memcpy(g->vertexData(), m_verts.data(), m_verts.size() * sizeof(Vertex));
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}
