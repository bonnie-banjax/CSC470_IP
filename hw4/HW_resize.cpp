#include "IP.h"
#include <algorithm>
#include <cmath>
#include <vector>
using namespace IP;

namespace {
// ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// boxFilter:
//
// Box (nearest neighbor) filter.
//
double
boxFilter(double t, double /*param*/)
{
	if((t > -.5) && (t <= .5)) return(1.0);
	return(0.0);
}



// ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// triFilter:
//
// Triangle filter (used for linear interpolation).
//
double
triFilter(double t, double /*param*/)
{
	if(t < 0) t = -t;
	if(t < 1.0) return(1.0 - t);
	return(0.0);
}



// ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// cubicConv:
//
// Cubic convolution filter.
//
double
cubicConv(double t, double param = -1)
{
	float	A; 
	double t2, t3;

	if(t < 0) t = -t;
	t2 = t  * t;
	t3 = t2 * t;

	A = param;
	if(t < 1.0) return((A + 2)*t3 - (A + 3)*t2 + 1);
	if(t < 2.0) return(A * (t3 - 5 * t2 + 8 * t - 4));
	return(0.0);
}



// ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// sinc:
//
// Sinc function.
//
double
sinc(double t)
{
	t *= PI;
	if(t != 0) return(sin(t) / t);
	return(1.0);
}



// ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// lanczos:
//
// Lanczos filter.
//
double
lanczos(double t, double param=3)
{
	double N;

	N = param;
	if(t < 0) t = -t;
	if(t < N) return(sinc(t) * sinc(t / N));
	return(0.0);
}



// ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// hann:
//
// Hann windowed sinc function.
//
double
hann(double t, double param=3)
{
	double N;

	N = param;
	if(t < 0) t = -t;
	if(t < N) return(sinc(t) * (.5 + .5*cos(PI*t / N)));
	return(0.0);
}


// ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
// hamming:
//
// hamming windowed sinc function.
//
double
hamming(double t, double param=3)
{
	double N;

	N = param;
	if(t < 0) t = -t;
	if(t < N) return(sinc(t) * (.54 + .46*cos(PI*t / N)));
	return(0.0);
}



// The handout orders the windows as Hann, Hamming, Lanczos.
using Kernel = double (*)(double, double);
const Kernel filters[] = {boxFilter, triFilter, cubicConv, hann, hamming, lanczos};
} // namespace

void HW_resize1D(float *in, float *out, int len, int newLen, int method, double param)
{
    if (!in || !out || len <= 0 || newLen <= 0 || method < 0 || method > 5) return;
    if (len == newLen) {
        if (in != out) std::copy(in, in + len, out);
        return;
    }
    if (method >= 3 && param < 1) param = 2;
    const double radii[] = {0.5, 1, 2, param, param, param};
    const double scale = double(newLen) / len;
    const double squeeze = std::min(1.0, scale);
    const double radius = radii[method] / squeeze;
    for (int x = 0; x < newLen; ++x) {
        const double u = x / scale;
        double sum = 0, weights = 0;
        for (int i = std::ceil(u - radius); i <= std::floor(u + radius); ++i) {
            const double weight = filters[method]((u - i) * squeeze, param);
            sum += in[std::max(0, std::min(i, len - 1))] * weight;
            weights += weight;
        }
        out[x] = sum / weights;
    }
}

static void resizeImage(ImagePtr input, int ww, int hh, int method, double param, ImagePtr output)
{
    if (input.isNull() || ww <= 0 || hh <= 0 || method < 0 || method > 5) return;
    const int w = input->width(), h = input->height();
    if (ww == w && hh == h) {
        if (input != output) IP_copyImage(input, output);
        return;
    }

    ImagePtr result;
    IP_copyImageHeaderOnly(input, result);
    result->setWidth(ww);
    result->setHeight(hh);
    result->initChannels(input->channelTypes());
    std::vector<float> rows(size_t(ww) * h);
    std::vector<float> line(std::max(w, h)), column(hh);
    int type;
    ChannelPtr<uchar> src;
    for (int ch = 0; IP_getChannel(input, ch, src, type); ++ch) {
        ChannelPtr<uchar> dst = result[ch];
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) line[x] = src[y*w + x];
            HW_resize1D(line.data(), &rows[y*ww], w, ww, method, param);
        }
        for (int x = 0; x < ww; ++x) {
            for (int y = 0; y < h; ++y) line[y] = rows[y*ww + x];
            HW_resize1D(line.data(), column.data(), h, hh, method, param);
            for (int y = 0; y < hh; ++y)
                dst[y*ww + x] = CLIP(ROUND(column[y]), 0, MaxGray);
        }
    }
    IP_copyImage(result, output);
}

// Handout API takes height first. The Qt widget takes width first.
void HW_resize2D(ImagePtr input, int new_h, int new_w, int method, int param, ImagePtr output)
{
    resizeImage(input, new_w, new_h, method, param, output);
}

void HW_resize(ImagePtr input, int ww, int hh, int kernelID, double param, ImagePtr output)
{
    const int guiToHandout[] = {0, 1, 2, 5, 3, 4};
    if (kernelID >= 0 && kernelID < 6)
        resizeImage(input, ww, hh, guiToHandout[kernelID], param, output);
}
