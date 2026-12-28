// ORION App Tester - Declarations for the vendored stb libraries (built in stb.c).
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

extern "C"
{
    unsigned char *stbi_load_from_memory(const unsigned char *bytes, int length, int *width,
                                         int *height, int *channels, int wanted_channels);
    void stbi_image_free(void *pixels);
    // Raw deflate data, as a ZIP file holds it, into a buffer of the size it says.
    int stbi_zlib_decode_noheader_buffer(char *out, int out_size, const char *in, int in_size);
    // A PNG file in memory, to be given to free().
    unsigned char *stbi_write_png_to_mem(const unsigned char *pixels, int stride_bytes, int width,
                                         int height, int channels, int *size);
    using stbi_write_func = void(void *context, void *data, int size);
    int stbi_write_jpg_to_func(stbi_write_func *write, void *context, int width, int height,
                               int channels, const void *pixels, int quality);
}
