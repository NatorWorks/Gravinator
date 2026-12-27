// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#include "depth.h"
#include <QMutex>
#include "common.h"
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <thread>
#if defined(__x86_64__)
#include <immintrin.h>
#endif

namespace {
using V = std::vector<float>;
struct T {
    std::vector<int> d;
    V v;
};
struct Map { // feature map: channels, height, width
    int c = 0, h = 0, w = 0;
    V v;
    Map() = default;
    Map(int c, int h, int w) : c(c), h(h), w(w), v(size_t(c) * h * w) {}
};

template <class F> void parallel(int n, F f) { // f(from, to)
    int t = std::min<int>(n, std::max(1u, std::thread::hardware_concurrency()));
    if (t < 2)
        return f(0, n);
    std::vector<std::thread> th;
    for (int i = 0; i < t; ++i)
        th.emplace_back([=] { f(int(int64_t(n) * i / t), int(int64_t(n) * (i + 1) / t)); });
    for (auto &x : th)
        x.join();
}

// ---- matrix product C += A * B, B packed into panels of 16 columns ----
constexpr int NR = 16, MR = 6;
void pack(const float *b, int ldb, int k, int n, V &out) {
    out.resize(size_t(k) * ((n + NR - 1) / NR) * NR);
    float *o = out.data();
    for (int j = 0; j < n; j += NR) {
        int m = std::min(NR, n - j);
        for (int p = 0; p < k; ++p, o += NR) {
            std::memcpy(o, b + size_t(p) * ldb + j, m * sizeof(float));
            std::fill(o + m, o + NR, 0.f);
        }
    }
}
void kernelPlain(int mr, int k, const float *a, int lda, const float *b, float *acc) {
    for (int i = 0; i < mr; ++i) {
        float s[NR] = {};
        const float *x = a + size_t(i) * lda;
        for (int p = 0; p < k; ++p)
            for (int j = 0; j < NR; ++j)
                s[j] += x[p] * b[size_t(p) * NR + j];
        std::memcpy(acc + i * NR, s, sizeof s);
    }
}
#if defined(__x86_64__)
template <int M> __attribute__((target("avx2,fma"))) void kernelN(int k, const float *a, int lda, const float *b, float *acc) {
    __m256 s0[M], s1[M];
#pragma GCC unroll 6
    for (int i = 0; i < M; ++i)
        s0[i] = s1[i] = _mm256_setzero_ps();
    for (int p = 0; p < k; ++p, b += NR) {
        __m256 y0 = _mm256_loadu_ps(b), y1 = _mm256_loadu_ps(b + 8);
#pragma GCC unroll 6
        for (int i = 0; i < M; ++i) {
            __m256 x = _mm256_broadcast_ss(a + size_t(i) * lda + p);
            s0[i] = _mm256_fmadd_ps(x, y0, s0[i]);
            s1[i] = _mm256_fmadd_ps(x, y1, s1[i]);
        }
    }
#pragma GCC unroll 6
    for (int i = 0; i < M; ++i) {
        _mm256_storeu_ps(acc + i * NR, s0[i]);
        _mm256_storeu_ps(acc + i * NR + 8, s1[i]);
    }
}
#endif
void kernel(int mr, int k, const float *a, int lda, const float *b, float *acc) {
#if defined(__x86_64__)
    static const bool fast = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma");
    if (fast) {
        switch (mr) {
        case 1: return kernelN<1>(k, a, lda, b, acc);
        case 2: return kernelN<2>(k, a, lda, b, acc);
        case 3: return kernelN<3>(k, a, lda, b, acc);
        case 4: return kernelN<4>(k, a, lda, b, acc);
        case 5: return kernelN<5>(k, a, lda, b, acc);
        default: return kernelN<6>(k, a, lda, b, acc);
        }
    }
#endif
    kernelPlain(mr, k, a, lda, b, acc);
}
void mul(int m, int n, int k, const float *a, int lda, const float *pb, float *c, int ldc) { // C = A * packed B
    const int KC = 384;
    float acc[MR * NR];
    for (int k0 = 0; k0 < k; k0 += KC) {
        int kc = std::min(KC, k - k0);
        for (int j = 0; j < n; j += NR) {
            int nr = std::min(NR, n - j);
            const float *b = pb + size_t(j) * k + size_t(k0) * NR;
            for (int i = 0; i < m; i += MR) {
                int mr = std::min(MR, m - i);
                kernel(mr, kc, a + size_t(i) * lda + k0, lda, b, acc);
                for (int q = 0; q < mr; ++q) {
                    float *o = c + size_t(i + q) * ldc + j;
                    if (k0)
                        for (int x = 0; x < nr; ++x)
                            o[x] += acc[q * NR + x];
                    else
                        std::memcpy(o, acc + q * NR, nr * sizeof(float));
                }
            }
        }
    }
}

struct Net {
    QHash<QByteArray, T> t;
    const T &operator()(const QByteArray &n) const {
        auto i = t.constFind(n);
        if (i == t.constEnd())
            throw std::runtime_error("missing part of the depth model");
        return *i;
    }
    bool load(const QString &file) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly) || f.read(8) != "GVDEPTH1")
            return false;
        auto rd = [&](auto &x) { return f.read(reinterpret_cast<char *>(&x), sizeof x) == sizeof x; };
        quint32 n = 0;
        if (!rd(n) || n > 5000)
            return false;
        for (quint32 i = 0; i < n; ++i) {
            quint16 l;
            quint8 q, nd;
            if (!rd(l) || !rd(q) || !rd(nd) || nd > 4)
                return false;
            QByteArray name = f.read(l);
            T x;
            size_t s = 1;
            for (int k = 0; k < nd; ++k) {
                quint32 d;
                if (!rd(d) || d > 100000)
                    return false;
                x.d.push_back(int(d));
                s *= d;
            }
            if (s > 50000000)
                return false;
            x.v.resize(s);
            if (q) {
                int r = x.d[0];
                size_t w = s / r;
                V sc(r);
                std::vector<qint8> b(s);
                if (f.read(reinterpret_cast<char *>(sc.data()), r * 4) != r * 4 ||
                    f.read(reinterpret_cast<char *>(b.data()), s) != qint64(s))
                    return false;
                for (size_t k = 0; k < s; ++k)
                    x.v[k] = b[k] * sc[k / w];
            } else if (f.read(reinterpret_cast<char *>(x.v.data()), s * 4) != qint64(s * 4))
                return false;
            t[name] = x;
        }
        return true;
    }

    // rows of x (n x in) -> rows (n x out)
    V linear(const V &x, int n, const QByteArray &name) const {
        const T &w = (*this)(name + ".weight"), &b = (*this)(name + ".bias");
        int o = w.d[0], in = w.d[1];
        V wt(w.v.size()), pb, y(size_t(n) * o);
        for (int i = 0; i < o; ++i)
            for (int j = 0; j < in; ++j)
                wt[size_t(j) * o + i] = w.v[size_t(i) * in + j];
        pack(wt.data(), o, in, o, pb);
        parallel((n + 47) / 48, [&](int a, int e) {
            for (int q = a; q < e; ++q) {
                int r0 = q * 48, r = std::min(48, n - r0);
                mul(r, o, in, x.data() + size_t(r0) * in, in, pb.data(), y.data() + size_t(r0) * o, o);
                for (int i = r0; i < r0 + r; ++i)
                    for (int j = 0; j < o; ++j)
                        y[size_t(i) * o + j] += b.v[j];
            }
        });
        return y;
    }
    void norm(V &x, int n, int c, const QByteArray &name) const {
        const V &w = (*this)(name + ".weight").v, &b = (*this)(name + ".bias").v;
        for (int i = 0; i < n; ++i) {
            float *p = x.data() + size_t(i) * c;
            double m = 0, s = 0;
            for (int j = 0; j < c; ++j)
                m += p[j];
            m /= c;
            for (int j = 0; j < c; ++j)
                s += (p[j] - m) * (p[j] - m);
            float k = float(1 / std::sqrt(s / c + 1e-6));
            for (int j = 0; j < c; ++j)
                p[j] = (p[j] - float(m)) * k * w[j] + b[j];
        }
    }
    Map conv(const Map &x, const QByteArray &name, int stride = 1) const {
        const T &w = (*this)(name + ".weight");
        const V *b = t.contains(name + ".bias") ? &(*this)(name + ".bias").v : nullptr;
        int oc = w.d[0], ic = w.d[1], ks = w.d[2], pad = ks == 3 ? 1 : 0;
        int oh = (x.h + 2 * pad - ks) / stride + 1, ow = (x.w + 2 * pad - ks) / stride + 1, k = ic * ks * ks;
        Map y(oc, oh, ow);
        int rows = std::max(1, 768 / ow), blocks = (oh + rows - 1) / rows;
        parallel(blocks, [&](int from, int to) {
            V col, pb, out;
            for (int q = from; q < to; ++q) {
                int r0 = q * rows, r = std::min(rows, oh - r0), n = r * ow;
                col.assign(size_t(k) * n, 0);
                float *c = col.data();
                for (int ch = 0; ch < ic; ++ch)
                    for (int ky = 0; ky < ks; ++ky)
                        for (int kx = 0; kx < ks; ++kx, c += n)
                            for (int j = 0; j < r; ++j) {
                                int sy = (r0 + j) * stride + ky - pad;
                                if (sy < 0 || sy >= x.h)
                                    continue;
                                const float *s = x.v.data() + (size_t(ch) * x.h + sy) * x.w;
                                float *o = c + j * ow;
                                for (int i = 0; i < ow; ++i) {
                                    int sx = i * stride + kx - pad;
                                    if (sx >= 0 && sx < x.w)
                                        o[i] = s[sx];
                                }
                            }
                pack(col.data(), n, k, n, pb);
                out.resize(size_t(oc) * n);
                mul(oc, n, k, w.v.data(), k, pb.data(), out.data(), n);
                for (int ch = 0; ch < oc; ++ch) {
                    float *o = y.v.data() + (size_t(ch) * oh + r0) * ow, a = b ? (*b)[ch] : 0;
                    for (int i = 0; i < n; ++i)
                        o[i] = out[size_t(ch) * n + i] + a;
                }
            }
        });
        return y;
    }
    Map deconv(const Map &x, const QByteArray &name) const { // kernel = stride
        const T &w = (*this)(name + ".weight");
        const V &b = (*this)(name + ".bias").v;
        int ic = w.d[0], oc = w.d[1], s = w.d[2];
        Map y(oc, x.h * s, x.w * s);
        parallel(oc, [&](int from, int to) {
            for (int o = from; o < to; ++o) {
                float *d = y.v.data() + size_t(o) * y.h * y.w;
                std::fill(d, d + size_t(y.h) * y.w, b[o]);
                for (int i = 0; i < ic; ++i) {
                    const float *k = w.v.data() + (size_t(i) * oc + o) * s * s, *q = x.v.data() + size_t(i) * x.h * x.w;
                    for (int r = 0; r < y.h; ++r)
                        for (int c = 0; c < y.w; ++c)
                            d[size_t(r) * y.w + c] += q[size_t(r / s) * x.w + c / s] * k[(r % s) * s + c % s];
                }
            }
        });
        return y;
    }
};

void relu(V &v) {
    for (auto &x : v)
        x = std::max(x, 0.f);
}
Map resize(const Map &x, int h, int w) { // bilinear, corners aligned
    Map y(x.c, h, w);
    parallel(x.c, [&](int a, int e) {
        for (int c = a; c < e; ++c)
            for (int j = 0; j < h; ++j) {
                double sy = h > 1 ? double(j) * (x.h - 1) / (h - 1) : 0;
                int y0 = std::min(int(sy), x.h - 1), y1 = std::min(y0 + 1, x.h - 1);
                float fy = float(sy - y0);
                const float *p = x.v.data() + (size_t(c) * x.h + y0) * x.w, *q = x.v.data() + (size_t(c) * x.h + y1) * x.w;
                float *o = y.v.data() + (size_t(c) * h + j) * w;
                for (int i = 0; i < w; ++i) {
                    double sx = w > 1 ? double(i) * (x.w - 1) / (w - 1) : 0;
                    int x0 = std::min(int(sx), x.w - 1), x1 = std::min(x0 + 1, x.w - 1);
                    float fx = float(sx - x0);
                    o[i] = (p[x0] * (1 - fx) + p[x1] * fx) * (1 - fy) + (q[x0] * (1 - fx) + q[x1] * fx) * fy;
                }
            }
    });
    return y;
}
float cubic(float t) {
    const float a = -0.75f;
    t = std::fabs(t);
    return t <= 1 ? ((a + 2) * t - (a + 3)) * t * t + 1 : t < 2 ? ((a * t - 5 * a) * t + 8 * a) * t - 4 * a : 0;
}
struct Cancelled {};
} // namespace

QString depthModelFile() {
    const QString a = QCoreApplication::applicationDirPath();
    for (const QString &p : {a + "/../models/depth.bin", a + "/depth.bin", a + "/models/depth.bin"})
        if (QFile::exists(p))
            return p;
    return {};
}

std::vector<float> estimateDepth(const QImage &photo, int *W, int *H, QString *err, std::function<void(int)> step,
                                 const std::atomic<bool> *cancel) {
    static std::unique_ptr<Net> net;
    auto tell = [&](int p) {
        if (cancel && *cancel)
            throw Cancelled{};
        if (step)
            step(p);
    };
    try {
        if (!net) {
            auto n = std::make_unique<Net>();
            if (depthModelFile().isEmpty() || !n->load(depthModelFile())) {
                *err = L("Das KI-Modell fehlt oder ist beschädigt. Bitte Gravinator neu installieren.",
                         "The AI model is missing or damaged. Please reinstall Gravinator.");
                return {};
            }
            net = std::move(n);
        }
        const Net &N = *net;
        tell(3);
        const int C = 384;
        double asp = qBound(0.34, double(photo.width()) / qMax(1, photo.height()), 3.0);
        int gw = qMax(8, int(std::lround(37 * std::sqrt(asp)))), gh = qMax(8, int(std::lround(37 / std::sqrt(asp))));
        QImage im = photo.convertToFormat(QImage::Format_RGB888)
                        .scaled(gw * 14, gh * 14, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                        .convertToFormat(QImage::Format_RGB888);
        const float mean[3] = {0.485f, 0.456f, 0.406f}, sd[3] = {0.229f, 0.224f, 0.225f};
        const int n = gw * gh + 1;
        // patches and position code
        V x(size_t(n) * C);
        {
            V p(size_t(n - 1) * 588);
            for (int r = 0; r < gh * 14; ++r) {
                const uchar *l = im.constScanLine(r);
                for (int c = 0; c < gw * 14; ++c)
                    for (int k = 0; k < 3; ++k)
                        p[size_t((r / 14) * gw + c / 14) * 588 + k * 196 + (r % 14) * 14 + c % 14] =
                            (l[c * 3 + k] / 255.f - mean[k]) / sd[k];
            }
            const T &w = N("pretrained.patch_embed.proj.weight"), &b = N("pretrained.patch_embed.proj.bias"),
                    &pos = N("pretrained.pos_embed"), &cls = N("pretrained.cls_token");
            V wt(w.v.size()), pb;
            for (int i = 0; i < C; ++i)
                for (int j = 0; j < 588; ++j)
                    wt[size_t(j) * C + i] = w.v[size_t(i) * 588 + j];
            pack(wt.data(), C, 588, C, pb);
            mul(n - 1, C, 588, p.data(), 588, pb.data(), x.data() + C, C);
            for (int j = 0; j < C; ++j)
                x[j] = cls.v[j] + pos.v[j];
            for (int r = 0; r < gh; ++r)
                for (int c = 0; c < gw; ++c) {
                    float *o = x.data() + size_t(1 + r * gw + c) * C;
                    for (int j = 0; j < C; ++j)
                        o[j] += b.v[j];
                    double sy = (r + 0.5) * 37 / gh - 0.5, sx = (c + 0.5) * 37 / gw - 0.5;
                    int y0 = int(std::floor(sy)), x0 = int(std::floor(sx));
                    for (int a = -1; a < 3; ++a)
                        for (int e = -1; e < 3; ++e) {
                            float k = cubic(float(sy - y0 - a)) * cubic(float(sx - x0 - e));
                            if (k == 0)
                                continue;
                            const float *q = pos.v.data() + size_t(1 + qBound(0, y0 + a, 36) * 37 + qBound(0, x0 + e, 36)) * C;
                            for (int j = 0; j < C; ++j)
                                o[j] += k * q[j];
                        }
                }
        }
        std::vector<V> feat;
        for (int l = 0; l < 12; ++l) {
            tell(5 + l * 5);
            const QByteArray B = "pretrained.blocks." + QByteArray::number(l) + ".";
            V a = x;
            N.norm(a, n, C, B + "norm1");
            V qkv = N.linear(a, n, B + "attn.qkv");
            const int hd = 6, ds = 64;
            V z(size_t(n) * C);
            parallel(hd, [&](int from, int to) {
                V kt(size_t(ds) * n), vv(size_t(n) * ds), pk, pv, s(size_t(48) * n), o(size_t(48) * ds), q(size_t(48) * ds);
                for (int g = from; g < to; ++g) {
                    for (int i = 0; i < n; ++i)
                        for (int j = 0; j < ds; ++j) {
                            kt[size_t(j) * n + i] = qkv[size_t(i) * 3 * C + C + g * ds + j] * 0.125f; // 1/sqrt(64)
                            vv[size_t(i) * ds + j] = qkv[size_t(i) * 3 * C + 2 * C + g * ds + j];
                        }
                    pack(kt.data(), n, ds, n, pk);
                    pack(vv.data(), ds, n, ds, pv);
                    for (int r0 = 0; r0 < n; r0 += 48) {
                        int r = std::min(48, n - r0);
                        for (int i = 0; i < r; ++i)
                            std::memcpy(q.data() + size_t(i) * ds, qkv.data() + size_t(r0 + i) * 3 * C + g * ds, ds * 4);
                        mul(r, n, ds, q.data(), ds, pk.data(), s.data(), n);
                        for (int i = 0; i < r; ++i) {
                            float *p = s.data() + size_t(i) * n, m = *std::max_element(p, p + n);
                            double sum = 0;
                            for (int j = 0; j < n; ++j)
                                sum += p[j] = std::exp(p[j] - m);
                            float k = float(1 / sum);
                            for (int j = 0; j < n; ++j)
                                p[j] *= k;
                        }
                        mul(r, ds, n, s.data(), n, pv.data(), o.data(), ds);
                        for (int i = 0; i < r; ++i)
                            std::memcpy(z.data() + size_t(r0 + i) * C + g * ds, o.data() + size_t(i) * ds, ds * 4);
                    }
                }
            });
            auto add = [&](const V &y, const QByteArray &g) {
                const V &k = N(B + g).v;
                for (int i = 0; i < n; ++i)
                    for (int j = 0; j < C; ++j)
                        x[size_t(i) * C + j] += y[size_t(i) * C + j] * k[j];
            };
            add(N.linear(z, n, B + "attn.proj"), "ls1.gamma");
            a = x;
            N.norm(a, n, C, B + "norm2");
            a = N.linear(a, n, B + "mlp.fc1");
            parallel(n, [&](int f, int e) {
                for (size_t i = size_t(f) * 1536; i < size_t(e) * 1536; ++i)
                    a[i] = 0.5f * a[i] * (1 + std::erf(a[i] * 0.70710678f));
            });
            add(N.linear(a, n, B + "mlp.fc2"), "ls2.gamma");
            if (l % 3 == 2) {
                a = x;
                N.norm(a, n, C, "pretrained.norm");
                feat.push_back(std::move(a));
            }
        }
        const QByteArray D = "depth_head.", S = D + "scratch.";
        Map ly[4];
        for (int i = 0; i < 4; ++i) {
            tell(66 + i * 3);
            Map m(C, gh, gw);
            for (int c = 0; c < C; ++c)
                for (int q = 0; q < n - 1; ++q)
                    m.v[size_t(c) * (n - 1) + q] = feat[i][size_t(q + 1) * C + c];
            const QByteArray k = QByteArray::number(i);
            m = N.conv(m, D + "projects." + k);
            if (i < 2)
                m = N.deconv(m, D + "resize_layers." + k);
            else if (i == 3)
                m = N.conv(m, D + "resize_layers.3", 2);
            ly[i] = N.conv(m, S + "layer" + QByteArray::number(i + 1) + "_rn");
        }
        auto unit = [&](const Map &x, const QByteArray &u) {
            Map y = x;
            relu(y.v);
            y = N.conv(y, u + ".conv1");
            relu(y.v);
            y = N.conv(y, u + ".conv2");
            for (size_t i = 0; i < y.v.size(); ++i)
                y.v[i] += x.v[i];
            return y;
        };
        Map p;
        for (int i = 3; i >= 0; --i) {
            tell(78 + (3 - i) * 4);
            const QByteArray R = S + "refinenet" + QByteArray::number(i + 1);
            if (i == 3)
                p = ly[3];
            else {
                Map u = unit(ly[i], R + ".resConfUnit1");
                for (size_t q = 0; q < p.v.size(); ++q)
                    p.v[q] += u.v[q];
            }
            p = unit(p, R + ".resConfUnit2");
            p = i ? resize(p, ly[i - 1].h, ly[i - 1].w) : resize(p, p.h * 2, p.w * 2);
            p = N.conv(p, R + ".out_conv");
        }
        tell(94);
        p = resize(N.conv(p, S + "output_conv1"), gh * 14, gw * 14);
        p = N.conv(p, S + "output_conv2.0");
        relu(p.v);
        p = N.conv(p, S + "output_conv2.2");
        relu(p.v);
        auto [lo, hi] = std::minmax_element(p.v.begin(), p.v.end());
        float a = *lo, k = *hi > a ? 1 / (*hi - a) : 0;
        for (auto &q : p.v)
            q = (q - a) * k;
        *W = p.w;
        *H = p.h;
        tell(100);
        return p.v;
    } catch (const Cancelled &) {
        err->clear();
    } catch (const std::exception &e) {
        *err = L("Das Foto ließ sich nicht umrechnen (%1).", "The photo could not be converted (%1).").arg(e.what());
    }
    return {};
}

static void blur(V &v, int w, int h, int r) { // three box passes come close to a Gaussian
    V t(v.size());
    for (int pass = 0; pass < 3; ++pass)
        for (int dir = 0; dir < 2; ++dir) {
            int n = dir ? h : w, m = dir ? w : h;
            auto at = [&](V &a, int i, int j) -> float & { return dir ? a[size_t(i) * w + j] : a[size_t(j) * w + i]; };
            for (int j = 0; j < m; ++j) {
                double s = 0;
                for (int i = -r; i <= r; ++i)
                    s += at(v, qBound(0, i, n - 1), j);
                for (int i = 0; i < n; ++i) {
                    at(t, i, j) = float(s / (2 * r + 1));
                    s += at(v, qMin(i + r + 1, n - 1), j) - at(v, qMax(i - r, 0), j);
                }
            }
            v.swap(t);
        }
}
QImage reliefFromPhoto(const QImage &src, double detail, QString *err, std::function<void(int)> step,
                       const std::atomic<bool> *cancel) {
    QImage flat(src.size(), QImage::Format_RGB888); // transparent parts count as background
    flat.fill(Qt::white);
    {
        QImage a = src.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < a.height(); ++y) {
            auto s = reinterpret_cast<const QRgb *>(a.constScanLine(y));
            uchar *d = flat.scanLine(y);
            for (int x = 0; x < a.width(); ++x) {
                int al = qAlpha(s[x]);
                d[x * 3] = (qRed(s[x]) * al + 255 * (255 - al)) / 255;
                d[x * 3 + 1] = (qGreen(s[x]) * al + 255 * (255 - al)) / 255;
                d[x * 3 + 2] = (qBlue(s[x]) * al + 255 * (255 - al)) / 255;
            }
        }
    }
    // the detail slider asks again for the same photo: estimate only once
    static QMutex mx;
    static qint64 key = 0;
    static V last;
    static int dw, dh;
    QMutexLocker lock(&mx);
    if (key != src.cacheKey() || last.empty()) {
        last = estimateDepth(flat, &dw, &dh, err, step, cancel);
        key = src.cacheKey();
    }
    const V d = last;
    if (d.empty())
        return {};
    QSize sz = src.size();
    if (qMax(sz.width(), sz.height()) > 1600)
        sz.scale(1600, 1600, Qt::KeepAspectRatio);
    const int w = qMax(2, sz.width()), h = qMax(2, sz.height());
    Map m(1, dh, dw);
    m.v = d;
    m = resize(m, h, w);
    QImage g = flat.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    V lum(size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            lum[size_t(y) * w + x] = g.constScanLine(y)[x] / 255.f;
    V soft = lum;
    blur(soft, w, h, qMax(1, qMax(w, h) / 90));
    QImage out(w, h, QImage::Format_Grayscale8);
    V o(lum.size());
    for (size_t i = 0; i < o.size(); ++i)
        o[i] = std::pow(qBound(0.f, m.v[i], 1.f), 0.65f) + float(detail) * 0.6f * qBound(-0.35f, lum[i] - soft[i], 0.35f);
    auto [lo, hi] = std::minmax_element(o.begin(), o.end());
    float a = *lo, k = *hi > a ? 255 / (*hi - a) : 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out.scanLine(y)[x] = uchar(qBound(0.f, (o[size_t(y) * w + x] - a) * k + 0.5f, 255.f));
    return out;
}
