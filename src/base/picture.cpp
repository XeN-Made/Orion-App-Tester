// ORION App Tester - Pictures: reading, writing and comparing them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/picture.hpp"

#include "base/stb.hpp"
#include "base/text.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace tester
{
namespace
{

constexpr int kColumns = 240;
constexpr int kRows = 135;
constexpr int kVisible = 14; // of 255: what an eye notices on an even surface

using Cell = std::array<int, 3>;

// The average colour of every square of a kColumns x kRows grid.
std::vector<Cell> grid(const Picture &picture)
{
    std::vector<Cell> cells(static_cast<std::size_t>(kColumns) * kRows);
    for (int row = 0; row < kRows; ++row)
    {
        const int top = row * picture.height / kRows;
        const int bottom = std::max(top + 1, (row + 1) * picture.height / kRows);
        for (int column = 0; column < kColumns; ++column)
        {
            const int left = column * picture.width / kColumns;
            const int right = std::max(left + 1, (column + 1) * picture.width / kColumns);
            std::array<long long, 3> sum{};
            for (int y = top; y < bottom; ++y)
            {
                const std::uint8_t *pixel =
                    picture.rgba.data() +
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) +
                     static_cast<std::size_t>(left)) *
                        4;
                for (int x = left; x < right; ++x, pixel += 4)
                    for (std::size_t channel = 0; channel < 3; ++channel)
                        sum[channel] += pixel[channel];
            }
            const long long count = static_cast<long long>(bottom - top) * (right - left);
            Cell &cell =
                cells[static_cast<std::size_t>(row) * kColumns + static_cast<std::size_t>(column)];
            for (std::size_t channel = 0; channel < 3; ++channel)
                cell[channel] = static_cast<int>(sum[channel] / count);
        }
    }
    return cells;
}

int apart(const Cell &a, const Cell &b)
{
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}

} // namespace

bool load_picture(const fs::path &path, Picture *picture, std::string *error)
{
    std::string bytes;
    if (!read_file(path, &bytes, error))
        return false;
    int channels = 0;
    unsigned char *pixels = stbi_load_from_memory(
        reinterpret_cast<const unsigned char *>(bytes.data()), static_cast<int>(bytes.size()),
        &picture->width, &picture->height, &channels, 4);
    if (pixels == nullptr)
    {
        *error = text_of(path) + " is not a picture this program can read";
        return false;
    }
    picture->rgba.assign(pixels, pixels + static_cast<std::size_t>(picture->width) *
                                              static_cast<std::size_t>(picture->height) * 4);
    stbi_image_free(pixels);
    return true;
}

bool save_picture(const fs::path &path, const Picture &picture, std::string *error)
{
    int size = 0;
    unsigned char *png = stbi_write_png_to_mem(picture.rgba.data(), picture.width * 4,
                                               picture.width, picture.height, 4, &size);
    if (png == nullptr)
    {
        *error = "cannot make a picture of " + text_of(path);
        return false;
    }
    const bool ok = write_file(
        path, std::string_view(reinterpret_cast<const char *>(png), static_cast<std::size_t>(size)),
        error);
    std::free(png);
    return ok;
}

std::string jpeg_of(const Picture &picture, int quality)
{
    std::string out;
    stbi_write_jpg_to_func(
        [](void *context, void *data, int size)
        {
            static_cast<std::string *>(context)->append(static_cast<const char *>(data),
                                                        static_cast<std::size_t>(size));
        },
        &out, picture.width, picture.height, 4, picture.rgba.data(), quality);
    return out;
}

bool is_blank(const Picture &picture)
{
    if (picture.width <= 0 || picture.height <= 0)
        return true;
    std::vector<Cell> cells = grid(picture);
    // The usual colour is the middle one; a real screen has more than a few
    // squares that are not it.
    Cell usual{};
    for (std::size_t channel = 0; channel < 3; ++channel)
    {
        std::vector<int> values;
        values.reserve(cells.size());
        for (const Cell &cell : cells)
            values.push_back(cell[channel]);
        std::nth_element(values.begin(),
                         values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2),
                         values.end());
        usual[channel] = values[values.size() / 2];
    }
    const auto other = std::count_if(cells.begin(), cells.end(),
                                     [&](const Cell &cell) { return apart(cell, usual) > 4; });
    return static_cast<std::size_t>(other) * 1000 < cells.size(); // under a tenth of a percent
}

double difference(const Picture &a, const Picture &b)
{
    if (a.width <= 0 || b.width <= 0)
        return 1.0;
    const std::vector<Cell> left = grid(a);
    const std::vector<Cell> right = grid(b);
    std::size_t different = 0;
    for (std::size_t i = 0; i < left.size(); ++i)
        different += apart(left[i], right[i]) > kVisible ? 1 : 0;
    return static_cast<double>(different) / static_cast<double>(left.size());
}

Picture smaller(const Picture &picture, int width)
{
    if (picture.width <= width || width <= 0)
        return picture;
    Picture out;
    out.width = width;
    out.height = std::max(
        1, static_cast<int>(static_cast<long long>(picture.height) * width / picture.width));
    out.rgba.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    for (int y = 0; y < out.height; ++y)
    {
        const int top = static_cast<int>(static_cast<long long>(y) * picture.height / out.height);
        const int bottom = std::max(
            top + 1, static_cast<int>(static_cast<long long>(y + 1) * picture.height / out.height));
        for (int x = 0; x < out.width; ++x)
        {
            const int left =
                static_cast<int>(static_cast<long long>(x) * picture.width / out.width);
            const int right = std::max(left + 1, static_cast<int>(static_cast<long long>(x + 1) *
                                                                  picture.width / out.width));
            std::array<unsigned, 4> sum{};
            for (int row = top; row < bottom; ++row)
            {
                const std::uint8_t *pixel =
                    picture.rgba.data() +
                    (static_cast<std::size_t>(row) * static_cast<std::size_t>(picture.width) +
                     static_cast<std::size_t>(left)) *
                        4;
                for (int column = left; column < right; ++column, pixel += 4)
                    for (std::size_t channel = 0; channel < 4; ++channel)
                        sum[channel] += pixel[channel];
            }
            const unsigned count = static_cast<unsigned>((bottom - top) * (right - left));
            std::uint8_t *target = out.rgba.data() + (static_cast<std::size_t>(y) *
                                                          static_cast<std::size_t>(out.width) +
                                                      static_cast<std::size_t>(x)) *
                                                         4;
            for (std::size_t channel = 0; channel < 4; ++channel)
                target[channel] = static_cast<std::uint8_t>(sum[channel] / count);
        }
    }
    return out;
}

} // namespace tester
