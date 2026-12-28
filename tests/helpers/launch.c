// ORION App Tester - A helper as launchers have one: it starts a title and brings the app back.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// /data/launch.txt has the title to start and, on a second line, the one to come back to.
// What the console answered goes to /data/launched.txt.

#include "console.h"

struct notification
{
    char head[45];
    char message[3075];
};

static void say(const char *what, int code)
{
    FILE *out = fopen("/data/launched.txt", "a");
    fprintf(out, "%s 0x%08x\n", what, (unsigned)code);
    fclose(out);
}

static int in_front(void)
{
    return sceSystemServiceGetAppIdOfRunningBigApp() > 0;
}

int main(void)
{
    char title[64] = "";
    char back[64] = "";
    char argument[] = "level=3";
    char *arguments[] = {argument, NULL};
    static struct notification notification;
    FILE *in = fopen("/data/launch.txt", "r");
    if (in == NULL)
        return 2;
    if (fgets(title, sizeof(title), in) != NULL)
        title[9] = '\0';
    if (fgets(back, sizeof(back), in) != NULL)
        back[9] = '\0';
    fclose(in);
    sceUserServiceInitialize(NULL);
    // While the app is in front, the console refuses to start another. One that closes itself right
    // after the question makes room for this first try.
    int started = -1;
    if (in_front())
    {
        started = sceSystemServiceLaunchApp(title, arguments, NULL);
        say("with the app in front", started);
    }
    while (started < 0 && in_front())
        usleep(20000);
    if (started < 0)
    {
        started = sceSystemServiceLaunchApp(title, arguments, NULL);
        say(title, started);
    }
    if (started < 0)
        return 1;
    snprintf(notification.message, sizeof(notification.message), "%s is starting", title);
    sceKernelSendNotificationRequest(0, &notification, sizeof(notification), 0);
    while (!in_front())
        usleep(20000);
    while (in_front())
        usleep(20000);
    if (back[0] != '\0')
        say(back, sceSystemServiceLaunchApp(back, NULL, NULL));
    return 0;
}
