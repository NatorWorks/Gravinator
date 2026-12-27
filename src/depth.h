// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
// Estimates how near every part of a photo is. Runs Depth Anything V2 Small (Apache-2.0) on the processor, without internet.
#pragma once
#include <QImage>
#include <atomic>
#include <functional>
#include <vector>
QString depthModelFile(); // empty if the model is not installed
// 1 = nearest, 0 = farthest; empty on error or cancel. step gets 0..100.
std::vector<float> estimateDepth(const QImage &photo, int *w, int *h, QString *err, std::function<void(int)> step = {},
                                 const std::atomic<bool> *cancel = nullptr);
// Height map for carving (white = high): the estimated depth plus the fine detail of the photo, detail 0..1
QImage reliefFromPhoto(const QImage &photo, double detail, QString *err, std::function<void(int)> step = {},
                       const std::atomic<bool> *cancel = nullptr);
