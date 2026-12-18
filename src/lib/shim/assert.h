// assert, for the JavaScript engine (lib/mujs): checks nothing (it is only used to catch mistakes in the engine's own
// code, and a failed check would have nothing sensible to do in a kernel)
#ifndef SHIM_ASSERT_H
#define SHIM_ASSERT_H

#define assert(condition) ((void)0)

#endif
