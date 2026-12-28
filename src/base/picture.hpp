// ORION App Tester - Pictures: reading, writing and comparing them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/files.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tester
{

struct Picture
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba; // 4 bytes a pixel, top row first
};

bool load_picture(const fs::path &path, Picture *picture, std::string *error);
bool save_picture(const fs::path &path, const Picture &picture, std::string *error);

// The picture as a JPEG file, with quality from 1 to 100.
std::string jpeg_of(const Picture &picture, int quality);

// Whether there is nothing to see: the same colour nearly everywhere.
bool is_blank(const Picture &picture);

// How much of the picture looks different, from 0 to 1. Both are looked at in a
// grid of small squares, so noise and the edges of letters do not count, and they
// may have different sizes. A square counts once its colour is visibly off.
double difference(const Picture &a, const Picture &b);

// The same picture, smaller: at most width pixels wide.
Picture smaller(const Picture &picture, int width);

} // namespace tester
