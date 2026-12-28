// ORION App Tester - Memory, text, numbers and mathematics for helper programs.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/text.hpp"
#include "helper/world.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <vector>

#if defined(__GLIBC__) && defined(__x86_64__)
// The newest glibc has new versions of these. The old ones do the same but for errno, and with
// them a program that is built here also starts on systems that are some years old.
__asm__(".symver acosf, acosf@GLIBC_2.2.5");
__asm__(".symver asinf, asinf@GLIBC_2.2.5");
__asm__(".symver atan2f, atan2f@GLIBC_2.2.5");
__asm__(".symver log10f, log10f@GLIBC_2.2.5");
__asm__(".symver sqrtf, sqrtf@GLIBC_2.2.5");
__asm__(".symver fmod, fmod@GLIBC_2.2.5");
__asm__(".symver fmodf, fmodf@GLIBC_2.2.5");
__asm__(".symver hypot, hypot@GLIBC_2.2.5");
#endif

namespace tester::helper
{
namespace
{

using namespace bsd;
using u64 = std::uint64_t;
using i64 = std::int64_t;

// In front of every block a helper has: enough to tell a wrong free() from a right one.
struct Block
{
    u64 mark;
    void *start;
    u64 size;
    u64 spare;
};
static_assert(sizeof(Block) == 32);
constexpr u64 kInUse = 0x5053355445535421ULL;
constexpr u64 kFreed = 0x4652454544202121ULL;

Block *block_of(void *memory)
{
    return reinterpret_cast<Block *>(static_cast<char *>(memory) - sizeof(Block));
}

CONSOLE void *c_malloc(u64 size)
{
    void *memory = allocate(size);
    if (memory == nullptr)
        fail(kEnomem);
    return memory;
}

CONSOLE void *c_calloc(u64 count, u64 size)
{
    if (size != 0 && count > ~u64{0} / size)
    {
        fail(kEnomem);
        return nullptr;
    }
    void *memory = c_malloc(count * size);
    if (memory != nullptr)
        std::memset(memory, 0, count * size);
    return memory;
}

CONSOLE void c_free(void *memory)
{
    release(memory);
}

CONSOLE void *c_realloc(void *memory, u64 size)
{
    if (memory == nullptr)
        return c_malloc(size);
    void *moved = c_malloc(size);
    if (moved == nullptr)
        return nullptr;
    if (block_of(memory)->mark == kInUse)
        std::memcpy(moved, memory, std::min(size, block_of(memory)->size));
    release(memory);
    return moved;
}

CONSOLE void *c_reallocf(void *memory, u64 size)
{
    return c_realloc(memory, size);
}

CONSOLE void *c_aligned_alloc(u64 align, u64 size)
{
    return allocate(size, align);
}

CONSOLE int c_posix_memalign(void **out, u64 align, u64 size)
{
    *out = allocate(size, align);
    return *out != nullptr ? 0 : kEnomem;
}

CONSOLE u64 c_malloc_usable_size(void *memory)
{
    return memory != nullptr && block_of(memory)->mark == kInUse ? block_of(memory)->size : 0;
}

// ---- Text ----

CONSOLE void *c_memcpy(void *to, const void *from, u64 size)
{
    return std::memcpy(to, from, size);
}
CONSOLE void *c_memmove(void *to, const void *from, u64 size)
{
    return std::memmove(to, from, size);
}
CONSOLE void *c_memset(void *to, int value, u64 size)
{
    return std::memset(to, value, size);
}
CONSOLE int c_memcmp(const void *a, const void *b, u64 size)
{
    return std::memcmp(a, b, size);
}
CONSOLE const void *c_memchr(const void *in, int value, u64 size)
{
    return std::memchr(in, value, size);
}
CONSOLE const void *c_memmem(const void *in, u64 in_size, const void *what, u64 what_size)
{
    const std::string_view text(static_cast<const char *>(in), in_size);
    const std::size_t at = text.find(std::string_view(static_cast<const char *>(what), what_size));
    return at == std::string_view::npos ? nullptr : text.data() + at;
}
CONSOLE void c_bzero(void *to, u64 size)
{
    std::memset(to, 0, size);
}
CONSOLE void c_bcopy(const void *from, void *to, u64 size)
{
    std::memmove(to, from, size);
}
CONSOLE u64 c_strlen(const char *text)
{
    return std::strlen(text);
}
CONSOLE u64 c_strnlen(const char *text, u64 most)
{
    const void *end = std::memchr(text, 0, most);
    return end != nullptr ? static_cast<u64>(static_cast<const char *>(end) - text) : most;
}
CONSOLE int c_strcmp(const char *a, const char *b)
{
    return std::strcmp(a, b);
}
CONSOLE int c_strncmp(const char *a, const char *b, u64 size)
{
    return std::strncmp(a, b, size);
}

int compare_folded(const char *a, const char *b, u64 size)
{
    for (u64 i = 0; i < size; ++i)
    {
        const int left = std::tolower(static_cast<unsigned char>(a[i]));
        const int right = std::tolower(static_cast<unsigned char>(b[i]));
        if (left != right || left == 0)
            return left - right;
    }
    return 0;
}

CONSOLE int c_strcasecmp(const char *a, const char *b)
{
    return compare_folded(a, b, ~u64{0});
}
CONSOLE int c_strncasecmp(const char *a, const char *b, u64 size)
{
    return compare_folded(a, b, size);
}
CONSOLE const char *c_strchr(const char *text, int c)
{
    return std::strchr(text, c);
}
CONSOLE const char *c_strrchr(const char *text, int c)
{
    return std::strrchr(text, c);
}
CONSOLE const char *c_strstr(const char *text, const char *part)
{
    return std::strstr(text, part);
}
CONSOLE const char *c_strcasestr(const char *text, const char *part)
{
    const u64 size = std::strlen(part);
    for (; *text != '\0'; ++text)
        if (compare_folded(text, part, size) == 0)
            return text;
    return size == 0 ? text : nullptr;
}
CONSOLE const char *c_strpbrk(const char *text, const char *any)
{
    return std::strpbrk(text, any);
}
CONSOLE u64 c_strspn(const char *text, const char *any)
{
    return std::strspn(text, any);
}
CONSOLE u64 c_strcspn(const char *text, const char *any)
{
    return std::strcspn(text, any);
}
CONSOLE char *c_strcpy(char *to, const char *from)
{
    return static_cast<char *>(std::memcpy(to, from, std::strlen(from) + 1));
}
CONSOLE char *c_stpcpy(char *to, const char *from)
{
    const std::size_t size = std::strlen(from);
    std::memcpy(to, from, size + 1);
    return to + size;
}
CONSOLE char *c_strncpy(char *to, const char *from, u64 size)
{
    return std::strncpy(to, from, size);
}
CONSOLE char *c_strcat(char *to, const char *from)
{
    std::memcpy(to + std::strlen(to), from, std::strlen(from) + 1);
    return to;
}
CONSOLE char *c_strncat(char *to, const char *from, u64 size)
{
    return std::strncat(to, from, size);
}
CONSOLE u64 c_strlcpy(char *to, const char *from, u64 size)
{
    const u64 length = std::strlen(from);
    if (size != 0)
    {
        const u64 fits = std::min(length, size - 1);
        std::memcpy(to, from, fits);
        to[fits] = '\0';
    }
    return length;
}
CONSOLE u64 c_strlcat(char *to, const char *from, u64 size)
{
    const u64 used = c_strnlen(to, size);
    return used == size ? size + std::strlen(from) : used + c_strlcpy(to + used, from, size - used);
}
CONSOLE char *c_strndup(const char *text, u64 most)
{
    const u64 size = c_strnlen(text, most);
    auto *copy = static_cast<char *>(c_malloc(size + 1));
    if (copy != nullptr)
    {
        std::memcpy(copy, text, size);
        copy[size] = '\0';
    }
    return copy;
}
CONSOLE char *c_strdup(const char *text)
{
    return c_strndup(text, std::strlen(text));
}
CONSOLE char *c_strtok_r(char *text, const char *separators, char **rest)
{
    if (text == nullptr)
        text = *rest;
    if (text == nullptr)
        return nullptr;
    text += std::strspn(text, separators);
    if (*text == '\0')
    {
        *rest = nullptr;
        return nullptr;
    }
    char *end = text + std::strcspn(text, separators);
    *rest = *end != '\0' ? end + 1 : nullptr;
    *end = '\0';
    return text;
}
CONSOLE char *c_strtok(char *text, const char *separators)
{
    static thread_local char *rest = nullptr;
    return c_strtok_r(text, separators, &rest);
}
CONSOLE char *c_strsep(char **text, const char *separators)
{
    char *start = *text;
    if (start == nullptr)
        return nullptr;
    char *end = start + std::strcspn(start, separators);
    *text = *end != '\0' ? end + 1 : nullptr;
    *end = '\0';
    return start;
}
CONSOLE const char *c_basename(const char *path)
{
    const char *slash = std::strrchr(path, '/');
    return slash != nullptr ? slash + 1 : path;
}

// ---- Letters. The console's are those of the C locale. ----

template <int (*Function)(int)> CONSOLE int letter(int c)
{
    return c >= 0 && c < 256 ? Function(c) : 0;
}
CONSOLE int c_tolower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
CONSOLE int c_toupper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

// ---- Numbers. A "long" has 64 bits on the console. ----

CONSOLE i64 c_strtoll(const char *text, char **end, int base)
{
    errno = 0;
    const i64 value = std::strtoll(text, end, base);
    if (errno == ERANGE)
        fail(kErange);
    return value;
}
CONSOLE u64 c_strtoull(const char *text, char **end, int base)
{
    errno = 0;
    const u64 value = std::strtoull(text, end, base);
    if (errno == ERANGE)
        fail(kErange);
    return value;
}
CONSOLE double c_strtod(const char *text, char **end)
{
    return std::strtod(text, end);
}
CONSOLE float c_strtof(const char *text, char **end)
{
    return std::strtof(text, end);
}
CONSOLE int c_atoi(const char *text)
{
    return static_cast<int>(std::strtoll(text, nullptr, 10));
}
CONSOLE i64 c_atoll(const char *text)
{
    return std::strtoll(text, nullptr, 10);
}
CONSOLE double c_atof(const char *text)
{
    return std::strtod(text, nullptr);
}
CONSOLE int c_abs(int value)
{
    return value < 0 ? static_cast<int>(0u - static_cast<unsigned>(value)) : value;
}
CONSOLE i64 c_llabs(i64 value)
{
    return value < 0 ? static_cast<i64>(0u - static_cast<u64>(value)) : value;
}
CONSOLE i64 c_llround(double value)
{
    return std::llround(value);
}

// ---- Sorting ----

using Compare = CONSOLE int (*)(const void *, const void *);

CONSOLE void c_qsort(void *base, u64 count, u64 size, Compare compare)
{
    if (count < 2 || size == 0)
        return;
    auto *bytes = static_cast<char *>(base);
    const std::vector<char> copy(bytes, bytes + count * size);
    std::vector<u64> order(count);
    std::iota(order.begin(), order.end(), u64{0});
    std::stable_sort(order.begin(), order.end(), [&](u64 a, u64 b)
                     { return compare(copy.data() + a * size, copy.data() + b * size) < 0; });
    for (u64 i = 0; i < count; ++i)
        std::memcpy(bytes + i * size, copy.data() + order[i] * size, size);
}

CONSOLE const void *c_bsearch(const void *key, const void *base, u64 count, u64 size,
                              Compare compare)
{
    const char *bytes = static_cast<const char *>(base);
    u64 low = 0;
    while (low < count)
    {
        const u64 middle = low + (count - low) / 2;
        const int order = compare(key, bytes + middle * size);
        if (order == 0)
            return bytes + middle * size;
        if (order < 0)
            count = middle;
        else
            low = middle + 1;
    }
    return nullptr;
}

// The same numbers in every run of a test.
u64 next_random()
{
    static std::atomic<u64> state{0x9E3779B97F4A7C15ULL};
    u64 value = state.fetch_add(0x9E3779B97F4A7C15ULL);
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31);
}
CONSOLE int c_rand()
{
    return static_cast<int>(next_random() & 0x7FFFFFFF);
}
CONSOLE void c_srand(unsigned)
{
}
CONSOLE unsigned c_arc4random()
{
    return static_cast<unsigned>(next_random());
}
CONSOLE void c_arc4random_buf(void *out, u64 size)
{
    for (u64 i = 0; i < size; ++i)
        static_cast<unsigned char *>(out)[i] = static_cast<unsigned char>(next_random());
}
CONSOLE unsigned c_arc4random_uniform(unsigned limit)
{
    return limit < 2 ? 0 : static_cast<unsigned>(next_random() % limit);
}

} // namespace

void *allocate(std::size_t size, std::size_t align)
{
    align = std::max<std::size_t>(align, 16);
    if ((align & (align - 1)) != 0 || size > ~std::size_t{0} - align - sizeof(Block))
        return nullptr;
    void *start = std::malloc(size + align + sizeof(Block));
    if (start == nullptr)
        return nullptr;
    const auto first = reinterpret_cast<std::uintptr_t>(start) + sizeof(Block);
    void *memory = reinterpret_cast<void *>((first + align - 1) & ~(align - 1));
    *block_of(memory) = {kInUse, start, size, 0};
    return memory;
}

void release(void *memory)
{
    if (memory == nullptr)
        return;
    Block *block = block_of(memory);
    if (block->mark != kInUse)
    {
        world().note(Kind::warning,
                     world().name +
                         (block->mark == kFreed
                              ? " gives the same memory to free() twice"
                              : " gives free() an address that malloc() did not hand out"));
        return;
    }
    block->mark = kFreed;
    std::free(block->start);
}

int *errno_place()
{
    static thread_local int code = 0;
    return &code;
}

const char *error_text(int code)
{
    switch (code)
    {
    case 0:
        return "No error: 0";
    case kEperm:
        return "Operation not permitted";
    case kEnoent:
        return "No such file or directory";
    case kEintr:
        return "Interrupted system call";
    case kEio:
        return "Input/output error";
    case kEbadf:
        return "Bad file descriptor";
    case kEnomem:
        return "Cannot allocate memory";
    case kEacces:
        return "Permission denied";
    case kEfault:
        return "Bad address";
    case kEexist:
        return "File exists";
    case kExdev:
        return "Cross-device link";
    case kEnotdir:
        return "Not a directory";
    case kEisdir:
        return "Is a directory";
    case kEinval:
        return "Invalid argument";
    case kEnospc:
        return "No space left on device";
    case kEpipe:
        return "Broken pipe";
    case kErange:
        return "Result too large";
    case kEagain:
        return "Resource temporarily unavailable";
    case kEinprogress:
        return "Operation now in progress";
    case kEaddrinuse:
        return "Address already in use";
    case kEconnreset:
        return "Connection reset by peer";
    case kEtimedout:
        return "Operation timed out";
    case kEconnrefused:
        return "Connection refused";
    case kEhostunreach:
        return "No route to host";
    case kEnotempty:
        return "Directory not empty";
    case kEnosys:
        return "Function not implemented";
    default:
        return "Unknown error";
    }
}

namespace
{

CONSOLE const char *c_strerror(int code)
{
    return error_text(code);
}

CONSOLE int c_strerror_r(int code, char *out, u64 size)
{
    c_strlcpy(out, error_text(code), size);
    return 0;
}

} // namespace

#define SAME1(name) table->add(#name, Same<static_cast<double (*)(double)>(std::name)>::call)
#define SAME1F(name) table->add(#name "f", Same<static_cast<float (*)(float)>(std::name)>::call)
#define SAME2(name)                                                                                \
    table->add(#name, Same<static_cast<double (*)(double, double)>(std::name)>::call)
#define SAME2F(name)                                                                               \
    table->add(#name "f", Same<static_cast<float (*)(float, float)>(std::name)>::call)
#define LETTER(name) table->add(#name, letter<static_cast<int (*)(int)>(std::name)>)

void add_basics(Table *table)
{
    table->add("malloc", c_malloc);
    table->add("calloc", c_calloc);
    table->add("realloc", c_realloc);
    table->add("reallocf", c_reallocf);
    table->add("free", c_free);
    table->add("cfree", c_free);
    table->add("aligned_alloc", c_aligned_alloc);
    table->add("memalign", c_aligned_alloc);
    table->add("posix_memalign", c_posix_memalign);
    table->add("malloc_usable_size", c_malloc_usable_size);

    table->add("memcpy", c_memcpy);
    table->add("memmove", c_memmove);
    table->add("memset", c_memset);
    table->add("memcmp", c_memcmp);
    table->add("bcmp", c_memcmp);
    table->add("memchr", c_memchr);
    table->add("memmem", c_memmem);
    table->add("bzero", c_bzero);
    table->add("explicit_bzero", c_bzero);
    table->add("bcopy", c_bcopy);
    table->add("strlen", c_strlen);
    table->add("strnlen", c_strnlen);
    table->add("strcmp", c_strcmp);
    table->add("strcoll", c_strcmp);
    table->add("strncmp", c_strncmp);
    table->add("strcasecmp", c_strcasecmp);
    table->add("strncasecmp", c_strncasecmp);
    table->add("strchr", c_strchr);
    table->add("index", c_strchr);
    table->add("strrchr", c_strrchr);
    table->add("rindex", c_strrchr);
    table->add("strstr", c_strstr);
    table->add("strcasestr", c_strcasestr);
    table->add("strpbrk", c_strpbrk);
    table->add("strspn", c_strspn);
    table->add("strcspn", c_strcspn);
    table->add("strcpy", c_strcpy);
    table->add("stpcpy", c_stpcpy);
    table->add("strncpy", c_strncpy);
    table->add("strcat", c_strcat);
    table->add("strncat", c_strncat);
    table->add("strlcpy", c_strlcpy);
    table->add("strlcat", c_strlcat);
    table->add("strdup", c_strdup);
    table->add("strndup", c_strndup);
    table->add("strtok", c_strtok);
    table->add("strtok_r", c_strtok_r);
    table->add("strsep", c_strsep);
    table->add("basename", c_basename);
    table->add("strerror", c_strerror);
    table->add("strerror_r", c_strerror_r);
    table->add("__error", Same<errno_place>::call);

    LETTER(isalnum);
    LETTER(isalpha);
    LETTER(iscntrl);
    LETTER(isdigit);
    LETTER(isgraph);
    LETTER(islower);
    LETTER(isprint);
    LETTER(ispunct);
    LETTER(isspace);
    LETTER(isupper);
    LETTER(isxdigit);
    table->add("tolower", c_tolower);
    table->add("toupper", c_toupper);

    table->add("strtol", c_strtoll);
    table->add("strtoll", c_strtoll);
    table->add("strtoimax", c_strtoll);
    table->add("strtoul", c_strtoull);
    table->add("strtoull", c_strtoull);
    table->add("strtoumax", c_strtoull);
    table->add("strtod", c_strtod);
    table->add("strtof", c_strtof);
    table->add("atoi", c_atoi);
    table->add("atol", c_atoll);
    table->add("atoll", c_atoll);
    table->add("atof", c_atof);
    table->add("abs", c_abs);
    table->add("labs", c_llabs);
    table->add("llabs", c_llabs);
    table->add("qsort", c_qsort);
    table->add("bsearch", c_bsearch);
    table->add("rand", c_rand);
    table->add("srand", c_srand);
    table->add("random", c_rand);
    table->add("srandom", c_srand);
    table->add("arc4random", c_arc4random);
    table->add("arc4random_buf", c_arc4random_buf);
    table->add("arc4random_uniform", c_arc4random_uniform);

    SAME1(acos);
    SAME1(acosh);
    SAME1(asin);
    SAME1(asinh);
    SAME1(atan);
    SAME1(atanh);
    SAME1(cbrt);
    SAME1(ceil);
    SAME1(cos);
    SAME1(cosh);
    SAME1(exp);
    SAME1(exp2);
    SAME1(expm1);
    SAME1(fabs);
    SAME1(floor);
    SAME1(log);
    SAME1(log10);
    SAME1(log1p);
    SAME1(log2);
    SAME1(rint);
    SAME1(round);
    SAME1(sin);
    SAME1(sinh);
    SAME1(sqrt);
    SAME1(tan);
    SAME1(tanh);
    SAME1(trunc);
    SAME2(atan2);
    SAME2(fmax);
    SAME2(fmin);
    SAME2(fmod);
    SAME2(hypot);
    SAME2(pow);
    SAME1F(acos);
    SAME1F(asin);
    SAME1F(atan);
    SAME1F(ceil);
    SAME1F(cos);
    SAME1F(exp);
    SAME1F(fabs);
    SAME1F(floor);
    SAME1F(log);
    SAME1F(log10);
    SAME1F(log2);
    SAME1F(round);
    SAME1F(sin);
    SAME1F(sqrt);
    SAME1F(tan);
    SAME1F(trunc);
    SAME2F(atan2);
    SAME2F(fmod);
    SAME2F(pow);
    table->add("lround", c_llround);
    table->add("llround", c_llround);
}

} // namespace tester::helper
