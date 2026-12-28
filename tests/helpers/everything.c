// ORION App Tester - A helper that checks the console functions it is given.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Writes a line for each check into /data/everything.txt ("ok ..." or "BAD ...") and ends with
// the number of bad ones.

#include "console.h"

static FILE *g_out;
static int g_bad;
static int g_constructed;

__attribute__((constructor)) static void before_main(void)
{
    g_constructed = 1;
}

static void note(int good, int line, const char *what)
{
    fprintf(g_out, "%s line %d: %s\n", good ? "ok" : "BAD", line, what);
    if (!good)
        ++g_bad;
}

static void same(const char *is, const char *wanted, int line)
{
    char text[600];
    const int good = strcmp(is, wanted) == 0;
    snprintf(text, sizeof(text), good ? "\"%s\"" : "\"%s\" should be \"%s\"", is, wanted);
    note(good, line, text);
}

#define CHECK(condition) note((condition) != 0, __LINE__, #condition)
#define SAME(is, wanted) same((is), (wanted), __LINE__)

static int through_list(char *out, size_t size, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    const int length = vsnprintf(out, size, format, arguments);
    va_end(arguments);
    return length;
}

static void printing(void)
{
    char b[400];
    snprintf(b, sizeof(b), "%d|%5d|%-5d|%05d|%+d|% d", -7, 42, 42, 42, 5, 5);
    SAME(b, "-7|   42|42   |00042|+5| 5");
    snprintf(b, sizeof(b), "%x|%#X|%o|%u|%08x", 255, 255, 8, 4000000000u, 0xBEEFu);
    SAME(b, "ff|0XFF|10|4000000000|0000beef");
    snprintf(b, sizeof(b), "%ld|%lu|%lld|%zu|%lx", -5000000000L, 18000000000000000000UL,
             9000000000000000000LL, (size_t)1 << 40, 0x123456789ABCDEFL);
    SAME(b, "-5000000000|18000000000000000000|9000000000000000000|1099511627776|123456789abcdef");
    snprintf(b, sizeof(b), "%hhd|%hd|%hhu", 300, 70000, 511);
    SAME(b, "44|4464|255");
    snprintf(b, sizeof(b), "%s|%8s|%-8s|%.2s|%c%c|%%", "text", "right", "left", "cut", 'o', 'k');
    SAME(b, "text|   right|left    |cu|ok|%");
    snprintf(b, sizeof(b), "%.3f|%8.2f|%e|%g|%g|%G", 3.14159, 2.5, 12345.678, 0.0001, 1e10, 1e-10);
    SAME(b, "3.142|    2.50|1.234568e+04|0.0001|1e+10|1E-10");
    snprintf(b, sizeof(b), "%*d|%-*d|%.*s|%.*f", 6, 42, 6, 42, 3, "abcdef", 1, 2.25);
    SAME(b, "    42|42    |abc|2.2");
    snprintf(b, sizeof(b), "%p", (void *)0x1234);
    SAME(b, "0x1234");
    snprintf(b, sizeof(b), "%Lf|%.2Lf", 1.5L, -1234.5L);
    SAME(b, "1.500000|-1234.50");
    // More arguments than there are registers, both kinds mixed.
    snprintf(b, sizeof(b),
             "%d %d %d %d %d %d %d %d|%.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f|%s", 1, 2,
             3, 4, 5, 6, 7, 8, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, "end");
    SAME(b, "1 2 3 4 5 6 7 8|0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8 0.9 1.0|end");
    memset(b, 'z', sizeof(b));
    CHECK(snprintf(b, 4, "%s", "abcdef") == 6);
    SAME(b, "abc");
    CHECK(b[4] == 'z');
    CHECK(through_list(b, sizeof(b), "%s=%d;%.1f", "list", 12, 0.5) == 11);
    SAME(b, "list=12;0.5");
}

static void reading(void)
{
    int number = 0;
    int second = 0;
    unsigned hex = 0;
    long wide = 0;
    double real = 0;
    char word[16] = "";
    CHECK(sscanf("12 abc 3.5 ff", "%d %15s %lf %x", &number, word, &real, &hex) == 4);
    CHECK(number == 12 && real == 3.5 && hex == 255);
    SAME(word, "abc");
    CHECK(sscanf("a=1;b=-2", "a=%d;b=%d", &number, &second) == 2 && number == 1 && second == -2);
    CHECK(sscanf("-9000000000", "%ld", &wide) == 1 && wide == -9000000000L);
    CHECK(sscanf("word", "%d", &number) == 0);
    CHECK(sscanf("", "%d", &number) == -1);
    CHECK(sscanf("key,7", "%15[^,],%d", word, &number) == 2 && number == 7);
    SAME(word, "key");
    char *end = NULL;
    CHECK(strtol("0x20 rest", &end, 0) == 32 && *end == ' ');
    CHECK(strtod("2.5e3x", &end) == 2500.0 && *end == 'x');
}

static int by_size(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

static void memory(void)
{
    char joined[16];
    CHECK(strcpy(joined, "one") == joined && strcat(joined, " two") == joined);
    SAME(joined, "one two");
    CHECK(g_constructed == 1);
    char *text = malloc(8);
    memcpy(text, "abcdefg", 8);
    text = realloc(text, 100000);
    SAME(text, "abcdefg");
    free(text);
    const int *zeros = calloc(100, sizeof(int));
    int sum = 0;
    for (int i = 0; i < 100; ++i)
        sum |= zeros[i];
    CHECK(sum == 0);
    free((void *)zeros);
    int numbers[] = {5, 3, 9, 1, 7};
    qsort(numbers, 5, sizeof(int), by_size);
    CHECK(numbers[0] == 1 && numbers[2] == 5 && numbers[4] == 9);
    CHECK(strstr("one two", "two") != NULL && strchr("one", 'x') == NULL &&
          strrchr("a/b/c", '/')[1] == 'c');
    CHECK(sqrt(2.25) == 1.5);
}

static void files(void)
{
    char buffer[64] = "";
    struct stat info;
    CHECK(mkdir("/data/t", 0777) == 0);
    CHECK(mkdir("/data/t", 0777) == -1 && errno == EEXIST);
    int fd = open("/data/t/a.txt", O_RDWR | O_CREAT | O_TRUNC, 0666);
    CHECK(fd > 2);
    CHECK(write(fd, "hello world", 11) == 11);
    CHECK(lseek(fd, 6, 0) == 6);
    CHECK(read(fd, buffer, sizeof(buffer) - 1) == 5);
    SAME(buffer, "world");
    CHECK(fstat(fd, &info) == 0 && info.st_size == 11 && (info.st_mode & 0170000) == 0100000);
    CHECK(close(fd) == 0);
    CHECK(read(fd, buffer, 1) == -1 && errno == EBADF);
    CHECK(open("/data/t/a.txt", O_WRONLY | O_CREAT | O_EXCL, 0666) == -1 && errno == EEXIST);
    CHECK(open("/data/t/none.txt", O_RDONLY) == -1 && errno == ENOENT);
    // A console tells capitals apart; Windows would find this file.
    CHECK(open("/data/t/A.TXT", O_RDONLY) == -1 && errno == ENOENT);
    // Helpers are outside the app's sandbox and do not see its folders.
    CHECK(open("/app0/eboot.bin", O_RDONLY) == -1 && errno == ENOENT);
    fd = open("/data/t/a.txt", O_WRONLY | O_APPEND);
    CHECK(write(fd, "!\n", 2) == 2 && close(fd) == 0);
    CHECK(stat("/data/t/a.txt", &info) == 0 && info.st_size == 13 &&
          info.st_mtim.tv_sec > 1700000000);

    FILE *file = fopen("/data/t/lines.txt", "w");
    CHECK(file != NULL);
    CHECK(fprintf(file, "first %d\nsecond\n", 1) == 15);
    CHECK(fclose(file) == 0);
    file = fopen("/data/t/lines.txt", "r");
    CHECK(fgets(buffer, sizeof(buffer), file) != NULL);
    SAME(buffer, "first 1\n");
    CHECK(ftell(file) == 8 && fseek(file, 0, 2) == 0 && ftell(file) == 15);
    CHECK(fgets(buffer, sizeof(buffer), file) == NULL);
    CHECK(fclose(file) == 0);
    CHECK(fopen("/data/t/none.txt", "r") == NULL && errno == ENOENT);

    char *names = malloc(65536);
    int found = 0;
    fd = open("/data/t", O_RDONLY | O_DIRECTORY);
    for (int got = getdents(fd, names, 65536); got > 0; got = getdents(fd, names, 65536))
        for (int at = 0; at < got; at += ((struct dirent *)(names + at))->d_reclen)
        {
            const struct dirent *entry = (struct dirent *)(names + at);
            found += strcmp(entry->d_name, "a.txt") == 0 && entry->d_type == 8 ? 1 : 0;
            found += strcmp(entry->d_name, "lines.txt") == 0 && entry->d_namlen == 9 ? 10 : 0;
        }
    CHECK(found == 11);
    close(fd);
    free(names);
    DIR *folder = opendir("/data/t");
    int count = 0;
    for (const struct dirent *entry = folder != NULL ? readdir(folder) : NULL; entry != NULL;
         entry = readdir(folder))
        count += entry->d_name[0] != '.' ? 1 : 0;
    CHECK(count == 2 && closedir(folder) == 0);

    CHECK(rename("/data/t/a.txt", "/data/t/b.txt") == 0);
    CHECK(stat("/data/t/a.txt", &info) == -1 && errno == ENOENT);
    CHECK(rmdir("/data/t") == -1 && errno == 66); // not empty
    CHECK(unlink("/data/t/b.txt") == 0 && unlink("/data/t/lines.txt") == 0);
    CHECK(rmdir("/data/t") == 0 && stat("/data/t", &info) == -1);
    CHECK(stat("/data", &info) == 0 && (info.st_mode & 0170000) == 0040000);

    // Where the app is installed. The app itself finds the same folder at /app0.
    CHECK(mkdir("/data/homebrew/TEST00001/made", 0777) == 0);
    file = fopen("/data/homebrew/TEST00001/made/new.txt", "w");
    CHECK(file != NULL && fprintf(file, "for the app") == 11 && fclose(file) == 0);
    CHECK(stat("/mnt/sandbox/TEST00001_000/app0/made/new.txt", &info) == 0 && info.st_size == 11);
}

static pthread_mutex_t g_mutex;
static pthread_cond_t g_cond;
static int g_count;
static int g_ready;

static void *adds(void *rounds)
{
    for (long i = 0; i < (long)rounds; ++i)
    {
        pthread_mutex_lock(&g_mutex);
        ++g_count;
        pthread_mutex_unlock(&g_mutex);
    }
    // Deep into its stack at once, as code without stack probes goes.
    volatile char deep[200000];
    deep[0] = 1;
    errno = 1234; // each thread has one of its own
    return (void *)((long)rounds + deep[0]);
}

static void *signals(void *unused)
{
    usleep(20000);
    pthread_mutex_lock(&g_mutex);
    g_ready = 1;
    pthread_cond_signal(&g_cond);
    pthread_mutex_unlock(&g_mutex);
    return unused;
}

static void threads(void)
{
    pthread_t thread[4];
    void *result = NULL;
    CHECK(pthread_mutex_init(&g_mutex, NULL) == 0 && pthread_cond_init(&g_cond, NULL) == 0);
    errno = 5;
    for (int i = 0; i < 4; ++i)
        CHECK(pthread_create(&thread[i], NULL, adds, (void *)5000L) == 0);
    for (int i = 0; i < 4; ++i)
        CHECK(pthread_join(thread[i], &result) == 0 && result == (void *)5001L);
    CHECK(g_count == 20000);
    CHECK(errno == 5);
    CHECK(pthread_create(&thread[0], NULL, signals, NULL) == 0);
    pthread_mutex_lock(&g_mutex);
    while (!g_ready)
        pthread_cond_wait(&g_cond, &g_mutex);
    pthread_mutex_unlock(&g_mutex);
    CHECK(g_ready == 1 && pthread_join(thread[0], NULL) == 0);
}

static uint16_t swapped(uint16_t value)
{
    return (uint16_t)(value << 8 | value >> 8);
}

static struct sockaddr_in here(uint16_t port_as_sent)
{
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_len = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_port = port_as_sent;
    address.sin_addr = 0x0100007F;
    return address;
}

static void *answers(void *listening)
{
    char buffer[32];
    const int peer = accept((int)(long)listening, NULL, NULL);
    const ssize_t got = recv(peer, buffer, sizeof(buffer), 0);
    if (got > 0)
        send(peer, buffer, (size_t)got, 0);
    close(peer);
    return NULL;
}

static void network(void)
{
    struct sockaddr_in address = here(0);
    uint32_t size = sizeof(address);
    const int listening = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(listening > 2);
    CHECK(bind(listening, &address, size) == 0 && listen(listening, 4) == 0);
    CHECK(getsockname(listening, &address, &size) == 0 && address.sin_port != 0 &&
          address.sin_family == AF_INET && address.sin_addr == 0x0100007F);
    pthread_t thread;
    CHECK(pthread_create(&thread, NULL, answers, (void *)(long)listening) == 0);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    const struct sockaddr_in server = here(address.sin_port);
    char buffer[32] = "";
    CHECK(connect(fd, &server, sizeof(server)) == 0);
    CHECK(send(fd, "echo", 4, 0) == 4 && shutdown(fd, 1) == 0);
    CHECK(recv(fd, buffer, sizeof(buffer), 0) == 4);
    SAME(buffer, "echo");
    CHECK(recv(fd, buffer, sizeof(buffer), 0) == 0);
    close(fd);
    pthread_join(thread, NULL);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(bind(fd, &server, sizeof(server)) == -1 && errno == EADDRINUSE);
    close(fd);
    close(listening);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(connect(fd, &server, sizeof(server)) == -1 && errno == ECONNREFUSED);
    close(fd);
    fd = socket(AF_INET, SOCK_STREAM, 0);
    const int on = 1;
    CHECK(setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on)) == 0);
    CHECK(setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, 1) == -1 && errno == EINVAL);
    CHECK(setsockopt(fd, SOL_SOCKET, SO_LINGER, NULL, 8) == -1 && errno == EFAULT);
    close(fd);
    CHECK(swapped(0x1234) == 0x3412);
    // A server of the console that is no helper, when the test has one.
    FILE *in = fopen("/data/server-port.txt", "r");
    if (in != NULL)
    {
        CHECK(fgets(buffer, sizeof(buffer), in) != NULL && fclose(in) == 0);
        const struct sockaddr_in other = here(swapped((uint16_t)strtol(buffer, NULL, 10)));
        fd = socket(AF_INET, SOCK_STREAM, 0);
        CHECK(connect(fd, &other, sizeof(other)) == 0);
        close(fd);
    }
}

static void times(void)
{
    const time_t moment = 1000000000; // 2001-09-09 01:46:40
    struct tm parts;
    struct timespec before;
    struct timespec after;
    CHECK(gmtime_r(&moment, &parts) == &parts);
    CHECK(parts.tm_year == 101 && parts.tm_mon == 8 && parts.tm_mday == 9 && parts.tm_hour == 1 &&
          parts.tm_min == 46 && parts.tm_sec == 40 && parts.tm_wday == 0 && parts.tm_yday == 251);
    CHECK(time(NULL) > 1700000000);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &before) == 0);
    usleep(30000);
    CHECK(clock_gettime(CLOCK_MONOTONIC, &after) == 0);
    const long took =
        (after.tv_sec - before.tv_sec) * 1000 + (after.tv_nsec - before.tv_nsec) / 1000000;
    CHECK(took >= 29 && took < 5000);
}

int main(int argc, char **argv)
{
    g_out = fopen("/data/everything.txt", "w");
    CHECK(argc == 1 && argv[0] != NULL && argv[1] == NULL);
    printing();
    reading();
    memory();
    files();
    threads();
    network();
    times();
    fprintf(g_out, "%d bad\n", g_bad);
    fclose(g_out);
    printf("everything was checked\n");
    return g_bad;
}
