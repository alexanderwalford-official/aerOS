/*
    paging.h
    Basic memory protection with the processor's paging hardware.

    What paging is
        With paging switched on, every address the CPU uses is looked up in a table before it
        reaches memory. The table says, for each 4KB "page" of the 4GB address space, whether it
        is there at all ("present"), whether it may be written, and which physical memory it is.
        Anything the table doesn't allow raises a "page fault" (CPU exception 14) instead of
        quietly happening.

    What AerOS uses it for
        Only protection. The table is an "identity map": every page is mapped to the very same
        physical address, so a pointer means exactly what it meant without paging, and no other
        code, DMA or driver has to change. There is still one address space for everything, all
        in ring 0 (no user mode, no separate address space per program: those are later steps).
        What it buys is that the commonest bugs stop the machine with a clear message instead of
        silently damaging something:

          page 0 (0 - 4KB)          not mapped, so a NULL pointer (or NULL plus a small offset)
                                    faults, instead of reading or writing the BIOS's old table
          the kernel's code and     read-only (with CR0.WP, which makes ring 0 obey it too), so a
          constants                 stray write can't change the code that is running
          a page below every stack  not mapped (a "guard page"), so a stack that grows too deep
                                    faults, instead of running into the heap below it
          everything else that      not mapped, so a wild pointer into nowhere faults
          isn't RAM or a device

        That matters more now that AerOS runs untrusted web content through C code inside the
        kernel (the TLS library, the picture decoders, the HTML reader, the JavaScript engine).

    How the table is built (see paging.c for the details)
        The two-level 32 bit table: a "page directory" of 1024 entries, each covering 4MB. An
        entry either maps its whole 4MB at once (a "large page", which needs the PSE feature that
        every processor since the Pentium has), or points to a "page table" of 1024 entries of
        4KB each. Most of RAM is large pages (one entry per 4MB, nothing more to set up); a 4MB
        block only gets a page table where something inside it needs 4KB detail: the first 4MB
        (page 0 and the kernel), a guard page, or the edge of RAM or of a device.

        What is mapped: the low 1MB except page 0 (the VGA memory and the BIOS areas live there),
        every stretch of RAM in GRUB's memory map, the screen's framebuffer, and each device's
        memory-mapped registers as its driver finds them (paging_map_device, uncached).

    When
        paging_init runs in kernel.c straight after the IDT is ready (so a page fault already has
        somewhere to go) and after the multiboot information and the screen have been read, so
        before anything else runs: before any file, network packet or web page is touched.
        If the processor has no large pages (only before the Pentium) paging stays off, and the
        boot log says so.

    What a fault looks like
        The red exception screen (sys/interrupts.c), with a plain reason: "NULL pointer",
        "stack overflow in thread X", "write to read-only kernel code" or "address not mapped",
        the address, whether it was a read, a write or running code there, EIP and the thread. It
        goes to the serial port as well. A stack overflow is caught by a separate "double fault"
        task with its own stack (the faulting thread's stack is full, so nothing more could be
        pushed on it), see "The double fault task" in sys/interrupts.c.

    https://wiki.osdev.org/Paging
    https://wiki.osdev.org/Identity_Paging
    https://wiki.osdev.org/Page_Fault
    Intel 64 and IA-32 Software Developer's Manual, volume 3, chapter 4 (paging)
*/
#ifndef PAGING_H
#define PAGING_H

#include <stdint.h>
#include <stdbool.h>

// the size of one page, and of the memory one page directory entry covers
#define PAGE_SIZE       4096u
#define LARGE_PAGE_SIZE (4u * 1024u * 1024u)

// true once paging is switched on (the boot log reports it)
extern bool paging_on;

// Build the identity map and switch paging on. Call once, after idt_init (see "When" above).
// False if the processor can't do it (no PSE): AerOS then runs without protection, as before
bool paging_init (void);

// Map a device's memory-mapped registers (size bytes from address), uncached, so the CPU
// really reads and writes the device each time. Called by drivers as they find their device
void paging_map_device (uint32_t address, uint32_t size);
// Map the screen's framebuffer (size bytes from address). Called when the resolution changes
void paging_map_screen (uint32_t address, uint32_t size);

// Make the 4KB page at `page` (4KB aligned) a guard page: not mapped, so touching it faults.
// False if paging is off or there is no room for another page table
bool paging_guard (void* page);
// Map a guard page again (before its memory goes back to the heap)
void paging_unguard (void* page);

// What a page fault was, in plain words, for the error screen. address is CR2 (the address it
// tried to use), error the CPU's error code, eip where it happened. reason gets "NULL pointer",
// "stack overflow in thread X", ..., and access "read, page not mapped" and the like
void paging_explain_fault (uint32_t address, uint32_t error, uint32_t eip, char* reason, int reason_size, char* access, int access_size);

// Tests only: cause a fault on purpose, to check the error screen ("null", "code", "stack",
// "mainstack" or "wild"). The hidden FAULTTEST command calls it, and only exists when the kernel's
// command line has the word "faulttest" (the tests boot it that way)
void paging_fault_test (const char* what);

#endif /* PAGING_H */
