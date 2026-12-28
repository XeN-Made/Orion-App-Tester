// ORION App Tester - printf, fopen and their family, as a helper program calls them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/text.hpp"
#include "helper/format.hpp"
#include "helper/host.hpp"
#include "helper/world.hpp"

#include <algorithm>
#include <cstring>

namespace tester::helper
{

CONSOLE std::int64_t c_read(int number, void *buffer, std::uint64_t size);
CONSOLE std::int64_t c_write(int number, const void *buffer, std::uint64_t size);
CONSOLE std::int64_t c_lseek(int number, std::int64_t offset, int from);

namespace
{

using namespace bsd;

using OpenFunction = CONSOLE int (*)(const char *, int, int);
using CloseFunction = CONSOLE int (*)(int);

// A FILE. Reading goes through a buffer; writing goes straight out, so that what a
// helper wrote is there even when it is stopped half way.
struct File
{
    int number = -1;
    bool ended = false;
    bool broken = false;
    std::string ahead; // read, not yet taken
    std::size_t taken = 0;
};

File *standard(int number)
{
    static File files[3] = {
        {0, false, false, {}, 0}, {1, false, false, {}, 0}, {2, false, false, {}, 0}};
    return &files[number];
}

bool more(File *file)
{
    if (file->taken < file->ahead.size())
        return true;
    char buffer[8192];
    const std::int64_t got = c_read(file->number, buffer, sizeof(buffer));
    file->ahead.assign(buffer, got > 0 ? static_cast<std::size_t>(got) : 0);
    file->taken = 0;
    file->ended = got == 0;
    file->broken = file->broken || got < 0;
    return got > 0;
}

// Before writing or moving in a file that was read from: what was read ahead does not count.
void drop_ahead(File *file)
{
    if (file->taken < file->ahead.size())
        c_lseek(file->number, -static_cast<std::int64_t>(file->ahead.size() - file->taken), 1);
    file->ahead.clear();
    file->taken = 0;
}

bool put(File *file, const char *bytes, std::size_t size)
{
    drop_ahead(file);
    while (size != 0)
    {
        const std::int64_t wrote = c_write(file->number, bytes, size);
        if (wrote <= 0)
        {
            file->broken = true;
            return false;
        }
        bytes += wrote;
        size -= static_cast<std::size_t>(wrote);
    }
    return true;
}

CONSOLE File *c_fopen(const char *path, const char *mode)
{
    int flags = 0;
    const bool both = std::strchr(mode, '+') != nullptr;
    if (*mode == 'r')
        flags = both ? kReadWrite : kReadOnly;
    else if (*mode == 'w')
        flags = (both ? kReadWrite : kWriteOnly) | kCreate | kTruncate;
    else if (*mode == 'a')
        flags = (both ? kReadWrite : kWriteOnly) | kCreate | kAppend;
    else
    {
        fail(kEinval);
        return nullptr;
    }
    if (std::strchr(mode, 'x') != nullptr)
        flags |= kExclusive;
    const auto open = reinterpret_cast<OpenFunction>(all_functions().find("open"));
    const int number = open(path, flags, 0666);
    return number >= 0 ? new File{number, false, false, {}, 0} : nullptr;
}

CONSOLE File *c_fdopen(int number, const char *)
{
    if (descriptor(number) == nullptr)
    {
        fail(kEbadf);
        return nullptr;
    }
    return new File{number, false, false, {}, 0};
}

CONSOLE int c_fclose(File *file)
{
    if (file == nullptr)
        return fail(kEbadf);
    const auto close = reinterpret_cast<CloseFunction>(all_functions().find("close"));
    const int result = close(file->number);
    if (file->number > 2)
        delete file;
    return result;
}

CONSOLE std::uint64_t c_fread(void *out, std::uint64_t size, std::uint64_t count, File *file)
{
    const std::uint64_t wanted = size * count;
    std::uint64_t done = 0;
    while (done < wanted && more(file))
    {
        const std::uint64_t piece =
            std::min<std::uint64_t>(wanted - done, file->ahead.size() - file->taken);
        std::memcpy(static_cast<char *>(out) + done, file->ahead.data() + file->taken, piece);
        file->taken += piece;
        done += piece;
    }
    return size != 0 ? done / size : 0;
}

CONSOLE std::uint64_t c_fwrite(const void *bytes, std::uint64_t size, std::uint64_t count,
                               File *file)
{
    return put(file, static_cast<const char *>(bytes), size * count) ? count : 0;
}

CONSOLE char *c_fgets(char *out, int size, File *file)
{
    int length = 0;
    while (length + 1 < size && more(file))
    {
        const char c = file->ahead[file->taken++];
        out[length++] = c;
        if (c == '\n')
            break;
    }
    if (length == 0)
        return nullptr;
    out[length] = '\0';
    return out;
}

CONSOLE int c_fgetc(File *file)
{
    return more(file) ? static_cast<unsigned char>(file->ahead[file->taken++]) : -1;
}

CONSOLE int c_ungetc(int c, File *file)
{
    if (c < 0)
        return -1;
    file->ahead.erase(0, file->taken);
    file->ahead.insert(file->ahead.begin(), static_cast<char>(c));
    file->taken = 0;
    file->ended = false;
    return c;
}

CONSOLE int c_fputs(const char *text, File *file)
{
    return put(file, text, std::strlen(text)) ? 0 : -1;
}

CONSOLE int c_fputc(int c, File *file)
{
    const char byte = static_cast<char>(c);
    return put(file, &byte, 1) ? static_cast<unsigned char>(byte) : -1;
}

CONSOLE int c_putchar(int c)
{
    return c_fputc(c, standard(1));
}

CONSOLE int c_puts(const char *text)
{
    return put(standard(1), (std::string(text) + "\n").c_str(), std::strlen(text) + 1) ? 0 : -1;
}

CONSOLE int c_fseeko(File *file, std::int64_t offset, int from)
{
    drop_ahead(file);
    file->ended = false;
    return c_lseek(file->number, offset, from) < 0 ? -1 : 0;
}

CONSOLE std::int64_t c_ftello(File *file)
{
    const std::int64_t at = c_lseek(file->number, 0, 1);
    return at < 0 ? at : at - static_cast<std::int64_t>(file->ahead.size() - file->taken);
}

CONSOLE void c_rewind(File *file)
{
    c_fseeko(file, 0, 0);
    file->broken = false;
}

CONSOLE int c_feof(const File *file)
{
    return file->ended ? 1 : 0;
}

CONSOLE int c_ferror(const File *file)
{
    return file->broken ? 1 : 0;
}

CONSOLE void c_clearerr(File *file)
{
    file->ended = false;
    file->broken = false;
}

CONSOLE int c_fileno(const File *file)
{
    return file->number;
}

CONSOLE int c_fflush(File *)
{
    return 0; // nothing is held back
}

CONSOLE int c_setvbuf(File *, char *, int, std::uint64_t)
{
    return 0;
}

// ---- printf and its family ----

int into(char *out, std::uint64_t size, const std::string &text)
{
    if (size != 0)
    {
        const std::size_t length = std::min<std::size_t>(text.size(), size - 1);
        std::memcpy(out, text.data(), length);
        out[length] = '\0';
    }
    return static_cast<int>(text.size());
}

template <typename T> T parameter(std::uint64_t value)
{
    return reinterpret_cast<T>(static_cast<std::uintptr_t>(value));
}

int to_file(File *file, const std::string &text)
{
    return put(file, text.data(), text.size()) ? static_cast<int>(text.size()) : -1;
}

CONSOLE int v_printf(const std::uint64_t *named, Arguments *rest)
{
    return to_file(standard(1), print(parameter<const char *>(named[0]), *rest));
}

CONSOLE int v_fprintf(const std::uint64_t *named, Arguments *rest)
{
    return to_file(parameter<File *>(named[0]), print(parameter<const char *>(named[1]), *rest));
}

CONSOLE int v_dprintf(const std::uint64_t *named, Arguments *rest)
{
    const std::string text = print(parameter<const char *>(named[1]), *rest);
    return static_cast<int>(c_write(static_cast<int>(named[0]), text.data(), text.size()));
}

CONSOLE int v_sprintf(const std::uint64_t *named, Arguments *rest)
{
    return into(parameter<char *>(named[0]), ~std::uint64_t{0},
                print(parameter<const char *>(named[1]), *rest));
}

CONSOLE int v_snprintf(const std::uint64_t *named, Arguments *rest)
{
    return into(parameter<char *>(named[0]), named[1],
                print(parameter<const char *>(named[2]), *rest));
}

CONSOLE int v_asprintf(const std::uint64_t *named, Arguments *rest)
{
    const std::string text = print(parameter<const char *>(named[1]), *rest);
    auto *copy = static_cast<char *>(allocate(text.size() + 1));
    *parameter<char **>(named[0]) = copy;
    return into(copy, text.size() + 1, text);
}

CONSOLE int v_sscanf(const std::uint64_t *named, Arguments *rest)
{
    return scan(parameter<const char *>(named[0]), parameter<const char *>(named[1]), *rest);
}

CONSOLE int c_vprintf(const char *format, Arguments *arguments)
{
    return to_file(standard(1), print(format, *arguments));
}

CONSOLE int c_vfprintf(File *file, const char *format, Arguments *arguments)
{
    return to_file(file, print(format, *arguments));
}

CONSOLE int c_vsprintf(char *out, const char *format, Arguments *arguments)
{
    return into(out, ~std::uint64_t{0}, print(format, *arguments));
}

CONSOLE int c_vsnprintf(char *out, std::uint64_t size, const char *format, Arguments *arguments)
{
    return into(out, size, print(format, *arguments));
}

CONSOLE int c_vasprintf(char **out, const char *format, Arguments *arguments)
{
    const std::string text = print(format, *arguments);
    *out = static_cast<char *>(allocate(text.size() + 1));
    return into(*out, text.size() + 1, text);
}

CONSOLE int c_vsscanf(const char *text, const char *format, Arguments *arguments)
{
    return scan(text, format, *arguments);
}

// The console's log, which a PC reads on its klog port.
CONSOLE int v_debug_print(const std::uint64_t *named, Arguments *rest)
{
    return to_file(standard(2), print(parameter<const char *>(named[1]), *rest));
}

} // namespace

const char *error_text(int code);

namespace
{

CONSOLE void c_perror(const char *what)
{
    const std::string start =
        what != nullptr && *what != '\0' ? std::string(what) + ": " : std::string();
    to_file(standard(2), start + error_text(*errno_place()) + "\n");
}

} // namespace

void add_stdio(Table *table)
{
    // What the console's stdio.h calls stdin, stdout and stderr.
    static File *in = standard(0);
    static File *out = standard(1);
    static File *errors = standard(2);
    table->add_data("__stdinp", &in);
    table->add_data("__stdoutp", &out);
    table->add_data("__stderrp", &errors);

    table->add("fopen", c_fopen);
    table->add("fdopen", c_fdopen);
    table->add("fclose", c_fclose);
    table->add("fread", c_fread);
    table->add("fwrite", c_fwrite);
    table->add("fgets", c_fgets);
    table->add("fgetc", c_fgetc);
    table->add("getc", c_fgetc);
    table->add("ungetc", c_ungetc);
    table->add("fputs", c_fputs);
    table->add("fputc", c_fputc);
    table->add("putc", c_fputc);
    table->add("putchar", c_putchar);
    table->add("puts", c_puts);
    table->add("fseek", c_fseeko);
    table->add("fseeko", c_fseeko);
    table->add("ftell", c_ftello);
    table->add("ftello", c_ftello);
    table->add("rewind", c_rewind);
    table->add("feof", c_feof);
    table->add("ferror", c_ferror);
    table->add("clearerr", c_clearerr);
    table->add("fileno", c_fileno);
    table->add("fflush", c_fflush);
    table->add("setvbuf", c_setvbuf);
    table->add("perror", c_perror);

    table->add("printf", variadic<int, 1, v_printf>);
    table->add("fprintf", variadic<int, 2, v_fprintf>);
    table->add("dprintf", variadic<int, 2, v_dprintf>);
    table->add("sprintf", variadic<int, 2, v_sprintf>);
    table->add("snprintf", variadic<int, 3, v_snprintf>);
    table->add("asprintf", variadic<int, 2, v_asprintf>);
    table->add("sscanf", variadic<int, 2, v_sscanf>);
    table->add("sceKernelDebugOutText", c_fputs);
    table->add("syslog", variadic<int, 2, v_debug_print>);
    table->add("vprintf", c_vprintf);
    table->add("vfprintf", c_vfprintf);
    table->add("vsprintf", c_vsprintf);
    table->add("vsnprintf", c_vsnprintf);
    table->add("vasprintf", c_vasprintf);
    table->add("vsscanf", c_vsscanf);
}

} // namespace tester::helper
