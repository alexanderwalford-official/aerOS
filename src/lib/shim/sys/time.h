// gettimeofday for the JavaScript engine's Date.now (sys/js.c)
#ifndef SHIM_SYS_TIME_H
#define SHIM_SYS_TIME_H

#include "../time.h"

struct timeval {
    long tv_sec;
    long tv_usec;
};

int gettimeofday(struct timeval* now, void* zone);

#endif
