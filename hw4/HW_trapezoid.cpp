#include "IP.h"
#include <QPolygonF>
#include <QTransform>
using namespace IP;

void HW_perspectiveFant(ImagePtr, ImagePtr, ImagePtr);

void HW_trapezoid(ImagePtr input, ImagePtr corners, ImagePtr output)
{
    if (input.isNull() || corners.isNull() || corners->width() != 2 || corners->height() != 4) return;
    const int w = input->width(), h = input->height();
    QPolygonF source, target;
    source << QPointF(0,0) << QPointF(w,0) << QPointF(w,h) << QPointF(0,h);
    ChannelPtr<float> p = corners[0];
    for (int i = 0; i < 4; ++i) target << QPointF(p[2*i], p[2*i+1]);

    QTransform m;
    if (!QTransform::quadToQuad(source, target, m)) return;
    ImagePtr matrix = IP_allocImage(3, 3, FLOATCH_TYPE);
    ChannelPtr<float> a = matrix[0];
    a[0] = m.m11(); a[1] = m.m12(); a[2] = m.m13();
    a[3] = m.m21(); a[4] = m.m22(); a[5] = m.m23();
    a[6] = m.dx();  a[7] = m.dy();  a[8] = m.m33();
    HW_perspectiveFant(input, matrix, output);
}
