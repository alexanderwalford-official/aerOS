/*
    boot.c - the boot sequence

    Two jobs live here:

    1. Reading the multiboot information. When GRUB starts a multiboot kernel it leaves the
       magic number 0x2BADB002 in eax and the address of a "multiboot information" structure
       in ebx. That structure describes the machine: how much memory there is, the boot
       device, the kernel command line, modules, a full memory map and more. Bit N of its
       flags field says whether the Nth group of fields is filled in. We use five of them:
       the memory sizes, the command line, the modules (GRUB loads a second copy of main.elf
       as one, so the installer can put AerOS on a disk: sys/install.h), the memory map (the
       biggest free stretch of RAM becomes extra heap) and the framebuffer GRUB switched the
       screen to (entry.asm asks for a 1024 x 768 x 32 graphics mode in the multiboot header).
       https://www.gnu.org/software/grub/manual/multiboot/multiboot.html#Boot-information-format
       https://wiki.osdev.org/Multiboot

    2. init_boot(), run as the "init_boot" process after the splash screen. It prints the boot
       log: one status line per piece of hardware set up in kernel.c, using
           [ OK ]  it worked
           [FAIL]  it was not set up (the matching *_ready flag is still false)
           [WARN]  it is missing but we can carry on without it
           [INFO]  just so you know (printed by the file system)
       then checks the cryptography against its test vectors, looks for a sound card, starts
       the file system, copies the built-in apps and files onto it and gives the user a moment
       to read it all.
*/

#include "paging.h"
#include "boot.h"
#include "../drivers/video/VGA_linear.h"
#include "../drivers/video/bga.h"
#include "../drivers/pci/pci.h"
#include "../drivers/input/IO.h"
#include "../lib/aer_stdlib.h"
#include "../lib/aer_stdio.h"
#include "../lib/aer_string.h"
#include "interrupts.h"
#include "sys_clck.h"
#include "f_sys.h"
#include "apps.h"
#include "../lib/crypto.h"
#include "../drivers/audio/ac97.h"
#include "net.h"
#include "rt.h"
#include "thread.h"
#include "syslog.h"
#include "grubenv.h"
#include "update.h"
#include "../lib/primary_definitions.h"
#include <stdarg.h>

// the value a multiboot bootloader leaves in eax (not the same as the 0x1BADB002 in our header)
#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002
// bit 0 of the info flags: mem_lower and mem_upper are valid
#define MULTIBOOT_INFO_MEMORY      0x00000001
#define BOOT_LOG_DELAY             2000 // how long the boot log stays on screen (ms)

// the start of the information structure GRUB hands to the kernel
// the real structure carries on with many more fields (boot_device, cmdline, mods, mmap ...),
// we only read through a pointer, so declaring just the start is fine
typedef struct __attribute__((packed)) multiboot_info {
    uint32_t flags; // which of the fields below are valid
    uint32_t mem_lower; // KB of memory below 1MB
    uint32_t mem_upper; // KB of memory above 1MB
    uint32_t boot_device;
    uint32_t cmdline; // the command line (flags bit 2): the address of a '\0' terminated string
    uint32_t mods_count; // the modules (flags bit 3): how many
    uint32_t mods_addr;  // and where the list of them is (multiboot_module_t each)
    uint32_t unused1[4]; // symbols
    uint32_t mmap_length; // the memory map (flags bit 6): its size in bytes
    uint32_t mmap_addr;   // and where it is
    uint32_t unused2[9];  // drives, config table, bootloader name, APM, VBE
    uint64_t framebuffer_addr; // from here on: the screen GRUB set up (flags bit 12)
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint8_t framebuffer_bpp;
    uint8_t framebuffer_type; // 0 = palette, 1 = RGB pixels, 2 = VGA text mode
    // gotcha: the multiboot spec says the colour layout starts at offset 110, but GRUB declares it
    // in a union with a 32 bit field, so the compiler aligned it to 112 and that is where GRUB writes it
    uint8_t padding[2];
    uint8_t red_pos, red_size, green_pos, green_size, blue_pos, blue_size;
} multiboot_info_t;

// bit 2 of the info flags: the command line field is valid
#define MULTIBOOT_INFO_CMDLINE     0x00000004
// bit 3 of the info flags: the module fields are valid
#define MULTIBOOT_INFO_MODULES     0x00000008

// one module: a file GRUB loaded into memory for us ("module /boot/main.elf" in grub.cfg)
typedef struct __attribute__((packed)) {
    uint32_t start;    // its first byte
    uint32_t end;      // one past its last byte
    uint32_t string;   // what grub.cfg said after the file's name (a '\0' terminated string)
    uint32_t reserved;
} multiboot_module_t;
// bit 6 of the info flags: the memory map fields are valid
#define MULTIBOOT_INFO_MEMORY_MAP  0x00000040
#define MULTIBOOT_MEMORY_AVAILABLE 1

// one entry of the memory map. "size" doesn't count itself, the next entry starts size + 4 later
typedef struct __attribute__((packed)) {
    uint32_t size;
    uint64_t base;
    uint64_t length;
    uint32_t type; // 1 = free RAM, anything else is reserved, ACPI tables, broken ...
} multiboot_mmap_entry_t;

extern char end[]; // the first byte after the kernel (linker.ld)

uint32_t boot_heap_extra_kb = 0;

boot_ram_t boot_ram[BOOT_RAM_MAX];
int boot_ram_count = 0;
bool boot_fault_tests = false;

// a copy of AerOS's own kernel file, main.elf, if GRUB loaded one as a module (see boot.h)
const void* boot_kernel_file = NULL;
uint32_t boot_kernel_file_size = 0;
// the memory the modules are in, from the first byte of the lowest to the end of the highest
// (0 and 0 with none): the heap is kept out of it, so it never hands their memory out
static uint64_t modules_start = 0, modules_end = 0;

// Outside demo mode nothing can use the copy of main.elf (only the installer does, and only
// in demo mode: sys/install.h), so its memory joins the heap. Called once the boot options
// have been chosen. (QEMU, or the computer, still had to hold it while GRUB loaded it: this
// makes the room usable, it can't make that undone)
static void give_back_kernel_file (void) {
    if (boot_kernel_file == NULL || boot_option == BOOT_OPT_DEMO || modules_end <= modules_start) {
        return;
    }
    heap_add_region((void*)(uintptr_t)modules_start, (size_t)(modules_end - modules_start));
    boot_heap_extra_kb += (uint32_t)((modules_end - modules_start) / 1024);
    boot_kernel_file = NULL;
    boot_kernel_file_size = 0;
}

// Find the module GRUB loaded (the first one: grub.cfg only loads main.elf). It stays where GRUB
// put it, usually just after the kernel, which is memory the heap would otherwise take: so only
// its address is kept here, and boot_add_memory leaves its memory out of the heap
static void boot_find_modules (const multiboot_info_t* info) {
    const multiboot_module_t* modules = (const multiboot_module_t*)(uintptr_t)info->mods_addr;
    for (uint32_t i = 0; i < info->mods_count; i++) {
        if (modules_end == 0 || modules[i].start < modules_start) {
            modules_start = modules[i].start;
        }
        if (modules[i].end > modules_end) {
            modules_end = modules[i].end;
        }
    }
    if (info->mods_count > 0 && modules[0].end > modules[0].start) {
        boot_kernel_file = (const void*)(uintptr_t)modules[0].start;
        boot_kernel_file_size = modules[0].end - modules[0].start;
    }
}

// give the heap the biggest stretch of free RAM above the kernel (the built-in 4MB is only enough
// to get going: pictures, programs and their data need far more)
static void boot_add_memory (const multiboot_info_t* info) {
    // the biggest usable stretch found so far (64 bit, as the map can describe memory past 4GB)
    uint64_t best_start = 0, best_end = 0;
    // walk the entries one by one. They are stepped over by their own size field rather than
    // sizeof, because a bootloader is allowed to make the entries bigger than this struct
    uint32_t offset = 0;
    while (offset + sizeof(multiboot_mmap_entry_t) <= info->mmap_length) {
        const multiboot_mmap_entry_t* e = (const multiboot_mmap_entry_t*)(uintptr_t)(info->mmap_addr + offset);
        offset += e->size + 4;
        if (e->type != MULTIBOOT_MEMORY_AVAILABLE) {
            continue;
        }
        // all of it, untrimmed, for the page table (only what lies below 4GB can be reached)
        if (boot_ram_count < BOOT_RAM_MAX && e->base < 0x100000000ULL) {
            boot_ram[boot_ram_count].start = e->base;
            boot_ram[boot_ram_count].end = e->base + e->length;
            boot_ram_count++;
        }
        // only the part above the kernel and below 4GB (no paging, so nothing higher can be reached)
        uint64_t start = e->base;
        uint64_t stop = e->base + e->length;
        if (start < (uintptr_t)end) {
            start = (uintptr_t)end;
        }
        // if the modules are in it, the bigger of the two parts either side of them
        if (modules_end > modules_start && start < modules_end && stop > modules_start) {
            uint64_t before = modules_start > start ? modules_start - start : 0;
            uint64_t after = stop > modules_end ? stop - modules_end : 0;
            if (after >= before) {
                start = modules_end;
            } else {
                stop = modules_start;
            }
        }
        if (stop > 0x100000000ULL) {
            stop = 0x100000000ULL;
        }
        // keep it if anything is left after the trimming and it beats the best so far
        if (stop > start && stop - start > best_end - best_start) {
            best_start = start;
            best_end = stop;
        }
    }
    // only worth adding if it is at least 1MB (on a tiny machine there may be nothing past the kernel)
    if (best_end - best_start >= 1024 * 1024) {
        heap_add_region((void*)(uintptr_t)best_start, (size_t)(best_end - best_start));
        boot_heap_extra_kb = (uint32_t)((best_end - best_start) / 1024);
    }
}

// bit 12 of the info flags: the framebuffer fields are valid
#define MULTIBOOT_INFO_FRAMEBUFFER 0x00001000
#define MULTIBOOT_FRAMEBUFFER_RGB  1

// the boot options menu (sys/recovery.c) can change this before init_boot() runs
int boot_option = BOOT_OPT_NORMAL;
// set by the splash screen if X is pressed during its 4 second window
bool boot_options_requested = false;

// filled in by boot_parse_multiboot(), all stay false / 0 if we were not started by multiboot
bool boot_multiboot_valid = false;
uint32_t sys_mem_lower_kb = 0; // conventional memory, at most 640 KB
uint32_t sys_mem_upper_kb = 0; // memory from 1MB up to the first hole in the memory map
bool boot_framebuffer_valid = false; // GRUB gave us a graphics framebuffer instead of text mode
vga_framebuffer_t boot_framebuffer;

// Is `word` one of the words (split by spaces) in the bootloader's command line? The command line
// is whatever follows the kernel in the bootloader's settings: QEMU passes "-append fast" on, which
// is how the tests in tools/test/ skip the splash screen's wait and the boot log's pause. It
// usually starts with the kernel's own path, which can never match a word like "fast"
static bool boot_has_word (const char* line, const char* word) {
    size_t length = slen(word);
    while (*line != '\0') {
        // skip the spaces before a word, then measure it
        while (*line == ' ') {
            line++;
        }
        size_t size = 0;
        while (line[size] != '\0' && line[size] != ' ') {
            size++;
        }
        if (size == length && strncmp(line, word, length) == 0) {
            return true;
        }
        line += size;
    }
    return false;
}

// read what the bootloader told us about the machine
// magic = eax from GRUB, info_addr = ebx from GRUB (the physical address of the structure)
// called very early in kernel.c, before anything else could reuse the memory GRUB put the structure in
void boot_parse_multiboot (uint32_t magic, uint32_t info_addr) {
    // without the right magic number, ebx could hold anything, so don't touch it
    if (magic != MULTIBOOT_BOOTLOADER_MAGIC || info_addr == 0) {
        return;
    }
    // there is no paging, so the physical address GRUB gave us can be used as a pointer directly
    const multiboot_info_t* info = (const multiboot_info_t*)(uintptr_t)info_addr;
    boot_multiboot_valid = true;
    // only trust the memory sizes if GRUB says it filled them in
    if (info->flags & MULTIBOOT_INFO_MEMORY) {
        sys_mem_lower_kb = info->mem_lower;
        sys_mem_upper_kb = info->mem_upper;
    }
    // the word "fast" on the command line boots straight to the prompt (see boot_has_word)
    if ((info->flags & MULTIBOOT_INFO_CMDLINE) && info->cmdline != 0 &&
        boot_has_word((const char*)(uintptr_t)info->cmdline, "fast")) {
        boot_option = BOOT_OPT_FAST;
    }
    // ...and "demo" boots in demo mode, as if it was picked in the boot options (the installer's
    // test boots this way: tools/test/tests/test_install.py)
    if ((info->flags & MULTIBOOT_INFO_CMDLINE) && info->cmdline != 0 &&
        boot_has_word((const char*)(uintptr_t)info->cmdline, "demo")) {
        boot_option = BOOT_OPT_DEMO;
    }
    // ...and the disk's GRUB menu says "trial" when it starts a new AerOS for the first time, or
    // "fallback" when it starts the one from before instead, as the new one didn't start
    // (sys/update.h, src/install/grub.cfg)
    // "faulttest": the tests' way in to the hidden FAULTTEST command (sys/paging.h)
    if ((info->flags & MULTIBOOT_INFO_CMDLINE) && info->cmdline != 0 &&
        boot_has_word((const char*)(uintptr_t)info->cmdline, "faulttest")) {
        boot_fault_tests = true;
    }
    if ((info->flags & MULTIBOOT_INFO_CMDLINE) && info->cmdline != 0) {
        if (boot_has_word((const char*)(uintptr_t)info->cmdline, "trial")) {
            update_start = UPDATE_START_TRIAL;
        } else if (boot_has_word((const char*)(uintptr_t)info->cmdline, "fallback")) {
            update_start = UPDATE_START_FALLBACK;
        }
    }
    // the copy of main.elf GRUB loaded for the installer, before the heap is given any memory
    if (info->flags & MULTIBOOT_INFO_MODULES) {
        boot_find_modules(info);
    }
    // a graphics framebuffer (UEFI PCs). Without paging we can only reach the first 4GB, so a
    // framebuffer above that can't be used and we stay with VGA text mode
    if ((info->flags & MULTIBOOT_INFO_FRAMEBUFFER) && info->framebuffer_type == MULTIBOOT_FRAMEBUFFER_RGB &&
        info->framebuffer_addr < 0x100000000ULL) {
        // copy it all out, since GRUB's structure may be written over later. The *_pos and
        // *_size pairs say which bits of a pixel hold each colour (e.g. red at bit 16, 8 bits)
        boot_framebuffer.address = (uint32_t)info->framebuffer_addr;
        boot_framebuffer.pitch = info->framebuffer_pitch;
        boot_framebuffer.width = info->framebuffer_width;
        boot_framebuffer.height = info->framebuffer_height;
        boot_framebuffer.bpp = info->framebuffer_bpp;
        boot_framebuffer.red_pos = info->red_pos;
        boot_framebuffer.red_size = info->red_size;
        boot_framebuffer.green_pos = info->green_pos;
        boot_framebuffer.green_size = info->green_size;
        boot_framebuffer.blue_pos = info->blue_pos;
        boot_framebuffer.blue_size = info->blue_size;
        boot_framebuffer_valid = true;
    }
    // last, because the heap may hand out the memory the multiboot information sits in
    if (info->flags & MULTIBOOT_INFO_MEMORY_MAP) {
        boot_add_memory(info);
    }
}

// One line of the boot log: its tag ("[ OK ]", "[WARN]", "[FAIL]" or "[INFO]"), then the message,
// written like prtf. It also goes in AerOS's log (sys/syslog.h): a [WARN] as a warning, a [FAIL]
// as an error, and the rest as boot entries. source says what it is about ("sound", "disk")
static void boot_report (const char* tag, const char* source, const char* format, ...) {
    char message[128];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);

    prtf("%s %s\n", tag, message);

    const char* kind = "boot";
    if (seq(tag, "[WARN]")) {
        kind = "warning";
    } else if (seq(tag, "[FAIL]")) {
        kind = "error";
    }
    syslog_add(kind, source, "%s", message);
}

// Put the resolution chosen with RES (saved as /grubenv, see cli_resolution) back, if GRUB
// couldn't. GRUB sets modes through the firmware (VBE), which only knows a fixed list of sizes:
// VirtualBox's has no 1920x1080, for one, so GRUB falls back to 1024x768 (grub.cfg). The Bochs
// Graphics Adapter, which VirtualBox has too, can do any size, so it is asked for the saved one
static void restore_resolution (void) {
    vga_framebuffer_t screen;
    char mode[32];
    if (!bga_available() || !vga_framebuffer_info(&screen) || !grubenv_get("aeros_mode", mode, sizeof(mode))) {
        return;
    }
    // RES saves it as "1920x1080x32": the number before the first x is the width, and the one
    // after it the height
    unsigned long width = 0, height = 0;
    char* end;
    width = strtoul(mode, &end, 10);
    if (*end == 'x') {
        height = strtoul(end + 1, NULL, 10);
    }

    // nothing to do if it is already that size (GRUB managed it), or the line made no sense
    if (width == 0 || height == 0 || (width == screen.width && height == screen.height)) {
        return;
    }
    // the card may round the size (QEMU's makes the width a multiple of 8), so the line says
    // what it really is now
    vga_framebuffer_t now;
    if (bga_set_mode((uint32_t)width, (uint32_t)height) && vga_framebuffer_info(&now)) {
        boot_report("[ OK ]", "screen", "Screen: %ux%u, the size saved with RES (the firmware started at %ux%u)",
                    now.width, now.height, screen.width, screen.height);
    } else {
        boot_report("[WARN]", "screen", "Screen: couldn't change to the %lux%lu saved with RES, staying at %ux%u",
                    width, height, screen.width, screen.height);
    }
}

// The boot log line when there is no network card AerOS can use. If there is a network card
// AerOS has no driver for, it says which, and for VirtualBox's usual one (an AMD PCnet) what to
// change instead
static void report_no_network (void) {
    pci_device_t card;
    // PCI class 2, subclass 0: an Ethernet card
    if (!pci_find_class(0x02, 0x00, &card)) {
        boot_report("[INFO]", "network", "No network card found (AerOS supports the Intel e1000)");
    } else if (card.vendor == 0x1022 && card.device == 0x2000) {
        // 0x1022 is AMD, and 0x2000 its PCnet cards (VirtualBox's PCnet-PCI II and PCnet-FAST III)
        boot_report("[INFO]", "network", "AMD PCnet network card: no driver. In VirtualBox, pick Intel PRO/1000 MT Desktop");
    } else {
        boot_report("[INFO]", "network", "Network card %04x:%04x has no driver (AerOS supports the Intel e1000)",
                    card.vendor, card.device);
    }
}

// the boot log
// shows whether each part of kernel.c's hardware setup worked, starts the file system and waits
// BOOT_LOG_DELAY ms so it can be read (skipped on fast boot). Each line also goes in AerOS's
// log, which is written once the file system is up (syslog_start, near the end). Returns 0
int init_boot (void) {
    // black text on a light grey screen, same as the splash screen
    colour(BLACK, BRIGHT);
    console_clear();

    prtf("[E:b1f1] AerOS boot sequence started\n\n");
    // the boot options are chosen by now: the installer's copy of AerOS is only kept for demo mode
    give_back_kernel_file();
    syslog_add("boot", "aeros", "AerOS %s started", AEROS_VERSION);

    // each driver sets its *_ready flag at the end of its init function in kernel.c, so a [FAIL]
    // here means that step never ran (handy if someone reorders or removes a line in main())
    if (vga_framebuffer_active()) {
        boot_report("[ OK ]", "screen", "Screen: %ux%u framebuffer, %u bits per pixel", boot_framebuffer.width,
                    boot_framebuffer.height, (unsigned int)boot_framebuffer.bpp);
    } else {
        boot_report("[ OK ]", "screen", "Screen: VGA text mode");
    }
    boot_report(interrupts_ready ? "[ OK ]" : "[FAIL]", "interrupts", "Descriptor tables & interrupts (GDT / IDT / PIC)");
    if (paging_on) {
        boot_report("[ OK ]", "memory", "Memory protection: paging on (NULL page, read-only kernel code, stack guards)");
    } else {
        boot_report("[WARN]", "memory", "Memory protection off: the processor has no 4MB pages (PSE)");
    }
    if (clck_ready) {
        boot_report("[ OK ]", "timer", "System timer at %u Hz", (unsigned int)PIT_HZ);
    } else {
        boot_report("[WARN]", "timer", "System timer is not ticking, using busy waits instead");
    }
    boot_report(keyboard_ready ? "[ OK ]" : "[FAIL]", "keyboard", "PS/2 keyboard");
    // only a warning, nothing needs the memory size yet (the heap is a fixed size array)
    if (boot_multiboot_valid) {
        boot_report("[ OK ]", "memory", "Memory: %u KB lower, %u KB upper", sys_mem_lower_kb, sys_mem_upper_kb);
    } else {
        boot_report("[WARN]", "memory", "No memory information from the bootloader");
    }
    boot_report("[ OK ]", "memory", "Kernel heap: %u KB", (unsigned int)(heap_total() / 1024));

    // rtc_datetime() fills in now and returns it, so it can go straight into the line
    char now[FS_DATETIME_MAX];
    boot_report("[ OK ]", "clock", "Real time clock: %s", rtc_datetime(now, sizeof(now)));
    // check SHA-256, HMAC, PBKDF2 and AES against published test vectors before trusting them with passwords
    boot_report(crypto_selftest() ? "[ OK ]" : "[FAIL]", "crypto", "Crypto self-test (SHA-256, SHA-512, HMAC, PBKDF2, AES-256, Ed25519)");
    // two threads take turns, sleep and finish, and main waits for them (sys/thread.h)
    boot_report(thread_selftest() ? "[ OK ]" : "[FAIL]", "threads", "Threads self-test (taking turns, sleeping, waiting)");
    // a missing sound card isn't a problem, only PLY needs one
    if (ac97_init()) {
        boot_report("[ OK ]", "sound", "Sound: %s", ac97_name());
    } else {
        boot_report("[WARN]", "sound", "No sound card found (AerOS supports AC'97), PLY won't work");
    }
    // the firewall is always on: nothing is sent or let in that a rule (FW ALLOW) doesn't allow
    if (net_init()) {
        boot_report("[ OK ]", "network", "Network: %s, firewall on", net_card_name());
    } else {
        report_no_network();
    }
    prtf("\n");
    // RT mode (picked in the boot options): the real-time tasks start ticking from here
    if (boot_option == BOOT_OPT_RT) {
        rt_start();
        boot_report("[INFO]", "rt", "RT mode (experimental): %d real-time task(s), RT lists them", rt_count());
        prtf("\n");
    }

    // initialise the file system (the disk, or the temporary one if there is no disk)
    // "n" = normal: mount a FAT disk labelled AEROS if there is one, otherwise use the VFS
    // "d" = demo: go straight to the VFS without probing the disks at all
    fs_init(boot_option == BOOT_OPT_DEMO ? "d" : "n");
    if (fs_mode == FS_MODE_DISK) {
        syslog_add("boot", "disk", "AEROS disk found: files are saved on it");
    } else if (boot_option == BOOT_OPT_DEMO) {
        syslog_add("boot", "disk", "demo mode: the disks aren't used, files are kept in memory");
    } else {
        syslog_add("boot", "disk", "no AEROS disk found: files only last until the computer is turned off");
    }
    // the resolution saved with RES is on the disk, so this has to wait for the file system
    restore_resolution();
    // the first start after an update: it worked, or (if this is the AerOS from before) it didn't
    char said[128];
    int update = update_after_boot(said, sizeof(said));
    if (update == UPDATE_WORKED) {
        boot_report("[ OK ]", "update", "%s", said);
    } else if (update == UPDATE_WENT_BACK) {
        boot_report("[WARN]", "update", "%s", said);
    }

    // the apps that come with AerOS, copied into /bin/ unless they are already there
    int installed = apps_install();
    if (installed > 0) {
        prtf("< APPS .. > %d built-in file(s) added or updated\n", installed);
        syslog_add("boot", "apps", "%d built-in file(s) added or updated", installed);
    }
    if (apps_retired() > 0) {
        prtf("< APPS .. > %d old built-in file(s) removed: they are packages now (PKG LIST)\n", apps_retired());
    }
    // a file that couldn't be written is tried again next boot, but say so rather than nothing
    if (apps_failed() > 0) {
        prtf("[ ! ] %d built-in file(s) couldn't be written to the disk (full, or a drive error): "
             "they will be tried again next time\n", apps_failed());
        syslog_add("error", "apps", "%d built-in file(s) couldn't be written to the disk", apps_failed());
    }

    // AerOS's log: start this boot's entry, and write everything above into it
    syslog_start();

    // beep once
    //beep(0);

    // the file system is up (on disk or in memory), the terminal can use it from here on
    prtf("\n[VFS:UP]\n");

    // give the user time to read the log, unless fast boot was chosen
    if (boot_option != BOOT_OPT_FAST) {
        clck_hang(BOOT_LOG_DELAY);
    }

    return 0;
}
