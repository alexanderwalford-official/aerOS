// The JavaScript engine's Date (lib/mujs) asks for the time: AerOS's clock (sys/sys_clck.h) has no time
// zones, so local time is UTC. sys/js.c has these
#ifndef SHIM_TIME_H
#define SHIM_TIME_H

typedef long time_t;

struct tm {
    int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
};

time_t time(time_t* where);
struct tm* gmtime(const time_t* when);
struct tm* localtime(const time_t* when);
time_t mktime(struct tm* parts);

#endif
