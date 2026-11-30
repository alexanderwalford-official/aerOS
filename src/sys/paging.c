/*
    paging.c
    The identity-mapped page table that gives AerOS basic memory protection (see paging.h for
    what it does and why).

    The 32 bit page table in one picture. An address is cut into three parts:

        bits 31-22         bits 21-12          bits 11-0
        directory index    table index         offset in the page
        (which 4MB)        (which 4KB in it)

    The CPU finds the page directory through control register CR3 and reads entry number
    (address >> 22). That entry is one of:
        0                    nothing is mapped in these 4MB: any access faults
        base | PS | flags    a large page: these 4MB are mapped as a whole, to `base`
        table | flags        the address of a page table, whose entry number (address >> 12) & 1023
                             says the same for one 4KB page (0 = not mapped, or base | flags)

    The flag bits used here (the same in both kinds of entry):
        bit 0  P    present: the entry is in use
        bit 1  RW   writable. Without it the page is read-only (ring 0 too, once CR0.WP is set)
        bit 3  PWT  write-through, and
        bit 4  PCD  cache disabled: together "uncached", for device registers
        bit 7  PS   (directory entries only) this entry is a 4MB large page

    Because every page maps to its own address (an "identity map"), switching paging on changes
    no pointer. What changes is that the CPU now checks each access against these flags.

    Changing an entry later (a guard page, a new device) needs the CPU's cached copy of it (the
    TLB) forgotten too: "invlpg" for one page, or reloading CR3 for everything.

    https://wiki.osdev.org/Paging
*/

#include "paging.h"
#include "boot.h"
#include "thread.h"
#include "interrupts.h"
#include "../drivers/input/GIO.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdio.h"

// the flag bits of an entry (see the top of this file)
#define PG_PRESENT  0x001u
#define PG_WRITE    0x002u
#define PG_PWT      0x008u
#define PG_PCD      0x010u
#define PG_LARGE    0x080u
// the address part of an entry (the low 12 bits are flags)
#define PG_ADDRESS  0xFFFFF000u

// what each kind of memory is mapped as
#define MAP_RAM     (PG_PRESENT | PG_WRITE)
#define MAP_DEVICE  (PG_PRESENT | PG_WRITE | PG_PWT | PG_PCD)
// The framebuffer is mapped like RAM, cache bits clear: the processor then uses whatever the
// firmware's MTRRs say for that memory (usually "write-combining" or "uncached"), exactly as it
// did before paging. Forcing PCD here would make drawing much slower on real hardware
#define MAP_SCREEN  (PG_PRESENT | PG_WRITE)

// control register bits
#define CR0_WP      (1u << 16) // ring 0 can't write to read-only pages either
#define CR0_PG      (1u << 31) // paging on
#define CR4_PSE     (1u << 4)  // 4MB large pages allowed

// page tables for the 4MB blocks that need 4KB detail (see paging.h). Each is one 4KB page.
// 32 of them is plenty: the first 4MB, the edges of RAM and the framebuffer, a device or two,
// and the blocks the 16 threads' stacks are in. If they ever run out, a new thread just goes
// without its guard page (thread.c still notices an overflow afterwards, as it did before)
#define TABLES_MAX  32

// the page directory, and the pool of page tables. The CPU wants each 4KB aligned
static uint32_t directory[1024] __attribute__((aligned(4096)));
static uint32_t tables[TABLES_MAX][1024] __attribute__((aligned(4096)));
static int tables_used = 0;

bool paging_on = false;

// from linker.ld: the kernel's read-only part (multiboot header, code, constants), and the
// guard page below the boot stack (entry.asm)
extern char kernel_ro_start[], kernel_ro_end[];
extern char stack_guard[];

// forget the CPU's cached copy of one page's entry, after changing it
static inline void forget_page (uint32_t address) {
    __asm__ volatile ("invlpg (%0)" : : "r"(address) : "memory");
}

// forget every cached entry (reloading CR3 does that), after a directory entry has changed
static inline void forget_all (void) {
    uint32_t cr3;
    __asm__ volatile ("mov %%cr3, %0\n\tmov %0, %%cr3" : "=r"(cr3) : : "memory");
}

// does the processor have 4MB large pages? CPUID leaf 1, EDX bit 3 ("PSE"). Every processor
// AerOS can run on has CPUID (it is built for the i686, see the Makefile)
static bool cpu_has_large_pages (void) {
    uint32_t a = 1, b, c = 0, d;
    __asm__ volatile ("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    return (d & (1u << 3)) != 0;
}

// The page table for the 4MB block `index`, made if it hasn't one yet. A block that was a large
// page is split: its new table maps the same 4MB with the same flags, 4KB at a time, so nothing
// changes until a single entry is. NULL if every table in the pool is in use
static uint32_t* table_for (uint32_t index) {
    uint32_t entry = directory[index];
    if ((entry & PG_PRESENT) && !(entry & PG_LARGE)) {
        return (uint32_t*)(uintptr_t)(entry & PG_ADDRESS);
    }
    if (tables_used >= TABLES_MAX) {
        return NULL;
    }
    uint32_t* table = tables[tables_used++];
    for (uint32_t i = 0; i < 1024; i++) {
        // a large page's flags are the same bits, minus PS; an empty block stays empty
        table[i] = (entry & PG_PRESENT) ? ((entry & PG_ADDRESS) + i * PAGE_SIZE) | (entry & 0xFFFu & ~PG_LARGE) : 0;
    }
    // the directory entry itself is always present and writable: the table's own entries
    // decide what each page may do (the CPU obeys the stricter of the two)
    directory[index] = (uint32_t)(uintptr_t)table | PG_PRESENT | PG_WRITE;
    if (paging_on) {
        forget_all();
    }
    return table;
}

// Map [start, end) to itself with these flags: whole 4MB blocks as large pages where they fit
// (and nothing is mapped there yet), 4KB pages otherwise. 64 bit so a range can end at 4GB.
// A part already mapped as a large page is left as it is
static void map_range (uint64_t start, uint64_t end, uint32_t flags) {
    if (end > 0x100000000ULL) {
        end = 0x100000000ULL;
    }
    // whole pages: the start rounded down, the end up
    start &= ~(uint64_t)(PAGE_SIZE - 1);
    end = (end + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1);
    uint64_t address = start;
    while (address < end) {
        uint32_t index = (uint32_t)(address >> 22);
        uint64_t block_end = ((uint64_t)index + 1) * LARGE_PAGE_SIZE;
        uint32_t entry = directory[index];
        if (address % LARGE_PAGE_SIZE == 0 && block_end <= end && entry == 0) {
            directory[index] = (uint32_t)address | PG_LARGE | flags;
            address = block_end;
        } else if (entry & PG_LARGE) {
            address = block_end; // already mapped as a whole
        } else {
            uint32_t* table = table_for(index);
            if (table == NULL) {
                return; // out of page tables: nothing sensible left to do
            }
            uint32_t slot = (uint32_t)(address >> 12) & 1023;
            table[slot] = (uint32_t)address | flags;
            if (paging_on) {
                forget_page((uint32_t)address);
            }
            address += PAGE_SIZE;
        }
    }
}

// Set one 4KB page's entry to `entry` (0 = not mapped). False if it needed a new page table
// and there were none left
static bool set_page (uint32_t address, uint32_t entry) {
    uint32_t* table = table_for(address >> 22);
    if (table == NULL) {
        return false;
    }
    table[(address >> 12) & 1023] = entry;
    if (paging_on) {
        forget_page(address);
    }
    return true;
}

// build the map and switch paging on (see paging.h)
bool paging_init (void) {
    if (!cpu_has_large_pages()) {
        return false;
    }

    // 1. the low 1MB, all but page 0: the BIOS data area and EBDA (nothing reads them after boot,
    //    but they are harmless to leave visible), VGA memory (the text screen at 0xB8000, and the
    //    font, reached through 0xA0000) and the BIOS ROMs
    map_range(PAGE_SIZE, 0x100000, MAP_RAM);
    // 2. every stretch of RAM GRUB's memory map lists (the kernel and the heap are in them)
    for (int i = 0; i < boot_ram_count; i++) {
        map_range(boot_ram[i].start < PAGE_SIZE ? PAGE_SIZE : boot_ram[i].start, boot_ram[i].end, MAP_RAM);
    }
    // without a memory map, the old "mem_upper" count: that much RAM from 1MB
    if (boot_ram_count == 0) {
        map_range(0x100000, 0x100000 + (uint64_t)sys_mem_upper_kb * 1024, MAP_RAM);
    }
    // the kernel itself, in case the map somehow left it out (it can't run without it)
    extern char end[];
    map_range(0x100000, (uintptr_t)end, MAP_RAM);
    // 3. the framebuffer GRUB set up, if it did (see paging_map_screen)
    if (boot_framebuffer_valid) {
        paging_map_screen(boot_framebuffer.address, boot_framebuffer.pitch * boot_framebuffer.height);
    }

    // 4. the kernel's code and constants become read-only. linker.ld puts them first, from 1MB,
    //    and starts the writable data on a fresh page, so no page holds both
    for (uintptr_t page = (uintptr_t)kernel_ro_start; page < (uintptr_t)kernel_ro_end; page += PAGE_SIZE) {
        set_page((uint32_t)page, (uint32_t)page | PG_PRESENT);
    }
    // 5. the guard page below the boot stack, and page 0, are not mapped at all
    set_page((uint32_t)(uintptr_t)stack_guard, 0);
    set_page(0, 0);

    // 6. switch it on: CR3 = the directory, CR4.PSE so large pages are understood, then CR0.PG
    //    (paging) and CR0.WP (read-only pages bind ring 0 too). The identity map means the
    //    very next instruction is at the same address with paging on as it was with it off
    interrupts_set_page_directory((uint32_t)(uintptr_t)directory);
    uint32_t cr0, cr4;
    __asm__ volatile ("mov %0, %%cr3" : : "r"((uint32_t)(uintptr_t)directory) : "memory");
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    __asm__ volatile ("mov %0, %%cr4" : : "r"(cr4 | CR4_PSE));
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0 | CR0_PG | CR0_WP) : "memory");
    paging_on = true;
    return true;
}

// map a device's registers, uncached (see paging.h)
void paging_map_device (uint32_t address, uint32_t size) {
    map_range(address, (uint64_t)address + size, MAP_DEVICE);
}

// map the framebuffer (see paging.h). One page more than the screen: some drawing code writes
// a whole 32 bit word for the last 24 bit pixel, one byte past the end
void paging_map_screen (uint32_t address, uint32_t size) {
    map_range(address, (uint64_t)address + size + PAGE_SIZE, MAP_SCREEN);
}

// turn a page into a guard page (see paging.h)
bool paging_guard (void* page) {
    if (!paging_on) {
        return false;
    }
    // no interrupt may find the directory half changed
    bool were_on = interrupts_enabled();
    interrupts_disable();
    bool done = set_page((uint32_t)(uintptr_t)page, 0);
    if (were_on) {
        interrupts_enable();
    }
    return done;
}

// map a guard page again (see paging.h)
void paging_unguard (void* page) {
    if (!paging_on) {
        return;
    }
    bool were_on = interrupts_enabled();
    interrupts_disable();
    uint32_t address = (uint32_t)(uintptr_t)page;
    set_page(address, address | MAP_RAM);
    if (were_on) {
        interrupts_enable();
    }
}

// is this address mapped at all right now? (walks the directory the way the CPU does)
static bool is_mapped (uint32_t address) {
    uint32_t entry = directory[address >> 22];
    if (!(entry & PG_PRESENT)) {
        return false;
    }
    if (entry & PG_LARGE) {
        return true;
    }
    const uint32_t* table = (const uint32_t*)(uintptr_t)(entry & PG_ADDRESS);
    return (table[(address >> 12) & 1023] & PG_PRESENT) != 0;
}

// explain a page fault in plain words (see paging.h)
//
// The CPU's error code for a page fault:
//   bit 0  0 = the page isn't mapped, 1 = it is, but the access wasn't allowed (read-only)
//   bit 1  0 = a read, 1 = a write
// Running code from an unmapped page faults as a read, with CR2 = EIP (32 bit paging has no
// separate "no execute" bit to tell it apart), so that is how a jump into nowhere shows up
void paging_explain_fault (uint32_t address, uint32_t error, uint32_t eip, char* reason, int reason_size, char* access, int access_size) {
    bool protection = (error & 1) != 0;
    bool write = (error & 2) != 0;
    bool fetch = !write && address == eip;
    sfmt(access, access_size, "%s, %s", fetch ? "running code" : (write ? "write" : "read"),
         protection ? "page is read-only" : "page not mapped");

    const char* overflowed = thread_guard_owner(address);
    if (address < PAGE_SIZE) {
        sfmt(reason, reason_size, "NULL pointer (address %u, near 0)", address);
    } else if (overflowed != NULL) {
        sfmt(reason, reason_size, "stack overflow in thread \"%s\"", overflowed);
    } else if (write && address >= (uintptr_t)kernel_ro_start && address < (uintptr_t)kernel_ro_end) {
        sfmt(reason, reason_size, "write to read-only kernel code");
    } else if (fetch) {
        sfmt(reason, reason_size, "jump to an address with no code");
    } else if (!is_mapped(address)) {
        sfmt(reason, reason_size, "address not mapped");
    } else {
        sfmt(reason, reason_size, "write to a read-only page");
    }
}

// ---- tests only -----------------------------------------------------------------------------

// recurse with 256 bytes of stack a call until the stack runs out (it always does well before
// the count ends: that is only there so the compiler doesn't see an endless loop). The addition
// after the call stops the compiler turning it into a loop that uses no stack at all
static int use_up_stack (int depth) {
    volatile char room[256];
    room[0] = (char)depth;
    if (depth > 10000000) {
        return 0;
    }
    return use_up_stack(depth + 1) + room[0];
}

// a thread whose only job is to overflow its stack
static void overflow_thread (void* arg) {
    (void)arg;
    use_up_stack(0);
}

// cause a fault on purpose (see paging.h). Each of these stops AerOS with the error screen
void paging_fault_test (const char* what) {
    if (!paging_on) {
        prtf("Paging is off, so nothing would be caught.\n");
    } else if (strcasecmp(what, "null") == 0) {
        volatile uint32_t* nothing = (volatile uint32_t*)0;
        prtf("%u\n", *nothing);
    } else if (strcasecmp(what, "code") == 0) {
        // the first byte of this very function
        *(volatile uint8_t*)(uintptr_t)paging_fault_test = 0xC3;
    } else if (strcasecmp(what, "stack") == 0) {
        int id = thread_create("overflow", overflow_thread, NULL, THREAD_STACK_SIZE);
        thread_join(id);
    } else if (strcasecmp(what, "mainstack") == 0) {
        use_up_stack(0);
    } else if (strcasecmp(what, "wild") == 0) {
        volatile uint32_t* nowhere = (volatile uint32_t*)0xC0000000u;
        prtf("%u\n", *nowhere);
    } else {
        prtf("FAULTTEST null, code, stack, mainstack or wild\n");
    }
}
