#include "IP.h"
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>
using namespace IP;

namespace {
QPointF project(const QTransform &m, double u, double v)
{
    const double d = m.m13()*u + m.m23()*v + m.m33();
    return QPointF((m.m11()*u + m.m21()*v + m.dx()) / d,
                   (m.m12()*u + m.m22()*v + m.dy()) / d);
}

uchar bilinear(ChannelPtr<uchar> src, int w, int h, QPointF p)
{
    if (!(p.x() >= 0 && p.x() < w && p.y() >= 0 && p.y() < h)) return 0;
    const double u = std::max(0.0, p.x() - 0.5), v = std::max(0.0, p.y() - 0.5);
    const int x = int(u), y = int(v);
    const int right = std::min(x + 1, w - 1), bottom = std::min(y + 1, h - 1);
    const double fx = u - x, fy = v - y;
    const double top = (1-fx)*src[y*w + x] + fx*src[y*w + right];
    const double bot = (1-fx)*src[bottom*w + x] + fx*src[bottom*w + right];
    return std::lround((1-fy)*top + fy*bot);
}

// Distribute a constant source sample across destination bins by covered length.
// Reversed intervals occur under rotations and reflections.
void resample(double a, double b, double value, double *bins, int count, int stride)
{
    if (a > b) std::swap(a, b);
    a = std::max(0.0, a);
    b = std::min(double(count), b);
    if (!(a < b)) return;
    for (int i = int(a); i < b; ++i)
        bins[i*stride] += value * (std::min(b, i+1.0) - std::max(a, double(i)));
}

double lineY(QPointF left, QPointF right, double x)
{
    return left.y() + (x-left.x()) * (right.y()-left.y()) / (right.x()-left.x());
}

// Catmull-Smith decomposition. Stream one horizontal intermediate row at a
// time into the vertical accumulators so only one intermediate row is needed.
void fant(ChannelPtr<uchar> src, int w, int h, const QTransform &m,
          int ox, int oy, int ww, int hh, ChannelPtr<uchar> dst)
{
    const QPointF tl = project(m, 0, 0), tr = project(m, w, 0);
    const QPointF bl = project(m, 0, h), br = project(m, w, h);
    // Choose the scanline family with the larger minimum horizontal span.
    auto span = [](double first, double last) {
        return first*last <= 0 ? 0.0 : std::min(std::abs(first), std::abs(last));
    };
    const bool transpose = span(bl.x()-tl.x(), br.x()-tr.x())
                         > span(tr.x()-tl.x(), br.x()-bl.x());
    const int len = transpose ? h : w, lines = transpose ? w : h;
    auto point = [&](double i, double j) {
        return transpose ? project(m, j, i) : project(m, i, j);
    };
    std::vector<double> row(ww), output(size_t(ww)*hh);
    for (int j = 0; j < lines; ++j) {
        std::fill(row.begin(), row.end(), 0);
        double left = point(0, j+0.5).x() - ox;
        for (int i = 0; i < len; ++i) {
            const double right = point(i+1, j+0.5).x() - ox;
            resample(left, right, src[transpose ? i*w+j : j*w+i], row.data(), ww, 1);
            left = right;
        }
        // The projection of a source row boundary is a straight line in (x,y).
        const QPointF a = point(0, j), b = point(len, j);
        const QPointF c = point(0, j+1), d = point(len, j+1);
        if (a.x() == b.x() || c.x() == d.x()) continue;
        for (int x = 0; x < ww; ++x) {
            if (row[x] == 0) continue;
            const double center = double(ox) + x + 0.5;
            resample(lineY(a,b,center)-oy, lineY(c,d,center)-oy,
                     row[x], &output[x], hh, ww);
        }
    }
    for (size_t i = 0; i < output.size(); ++i)
        dst[i] = std::lround(std::min(255.0, output[i]));
}

// Corner coordinates from a float homography can miss an integer by a few ulps.
double snap(double x)
{
    const double n = std::round(x);
    return std::abs(x-n) <= 4*std::numeric_limits<float>::epsilon() * std::max(1.0,std::abs(x)) ? n : x;
}

void warp(ImagePtr input, ImagePtr matrix, ImagePtr output, bool antialias)
{
    if (input.isNull() || matrix.isNull()) return;
    ChannelPtr<float> a = matrix[0];
    QTransform m(a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7],a[8]);
    bool valid;
    const QTransform inverse = m.inverted(&valid);
    if (!valid) return;
    const int w = input->width(), h = input->height();
    double xmin = INFINITY, ymin = INFINITY, xmax = -INFINITY, ymax = -INFINITY;
    for (int u : {0,w}) for (int v : {0,h}) {
        const double denominator = a[2]*double(u) + a[5]*double(v) + a[8];
        if (!(denominator*a[8] > 0)) return; // horizon crosses the source
        const QPointF p = project(m,u,v);
        xmin = std::min(xmin, snap(p.x())); xmax = std::max(xmax, snap(p.x()));
        ymin = std::min(ymin, snap(p.y())); ymax = std::max(ymax, snap(p.y()));
    }
    const double left = std::floor(xmin), top = std::floor(ymin);
    const double width = std::ceil(xmax)-left, height = std::ceil(ymax)-top;
    const int limit = std::numeric_limits<int>::max();
    if (!(width >= 1 && height >= 1 && width*height <= limit &&
          std::abs(left) <= limit && std::abs(top) <= limit)) return;
    const int ww = int(width), hh = int(height);
    ImagePtr result;
    IP_copyImageHeaderOnly(input, result);
    result->setWidth(ww);
    result->setHeight(hh);
    result->initChannels(input->channelTypes());
    int type;
    ChannelPtr<uchar> src;
    for (int ch = 0; IP_getChannel(input, ch, src, type); ++ch) {
        ChannelPtr<uchar> dst = result[ch];
        if (antialias) fant(src,w,h,m,int(left),int(top),ww,hh,dst);
        else {
            for (int y = 0; y < hh; ++y) for (int x = 0; x < ww; ++x)
                dst[y*ww+x] = bilinear(src,w,h,project(inverse,left+x+0.5,top+y+0.5));
        }
    }
    IP_copyImage(result, output);
}
} // namespace

void HW_perspective(ImagePtr input, ImagePtr matrix, ImagePtr output)
{
    warp(input, matrix, output, false);
}

void HW_perspectiveFant(ImagePtr input, ImagePtr matrix, ImagePtr output)
{
    warp(input, matrix, output, true);
}
