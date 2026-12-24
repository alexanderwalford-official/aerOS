CC = gcc
AS = nasm
LD = ld

# freestanding 32 bit kernel:
#   -fno-stack-protector / -fno-pie / -fcf-protection=none : Ubuntu's gcc turns these on by default, they need runtime support we don't have
#   -mno-sse / -mno-mmx : SSE is not enabled on the CPU, using it would crash
#   -fno-tree-loop-distribute-patterns : stops gcc turning our own memset/memcpy loops into calls to themselves
#   -ffunction-sections / --gc-sections : functions nothing calls are left out of the kernel
CFLAGS = -m32 -march=i686 -std=gnu99 -ffreestanding -fno-builtin -fno-stack-protector \
         -fno-pie -fno-pic -fcf-protection=none -fno-asynchronous-unwind-tables \
         -fno-tree-loop-distribute-patterns -mno-mmx -mno-sse -mno-sse2 \
         -ffunction-sections -fdata-sections -Os -Wall -Wextra -MMD -MP
LDFLAGS = -m elf_i386 -nostdlib -T linker.ld -z noexecstack --gc-sections

# every .c file is compiled on its own into obj/, then linked together
SOURCES = $(wildcard *.c lib/*.c sys/*.c sys/*/*.c drivers/*/*.c lang/*.c db/*.c)
# BearSSL (HTTPS, sys/tls.c) is a tree of folders, so it is listed on its own: every .c file
# in lib/bearssl/src, which holds only the files a TLS 1.2 client needs
BEARSSL_SOURCES = $(wildcard lib/bearssl/src/*.c lib/bearssl/src/*/*.c)
# mujs (JavaScript, sys/js.c) is a folder of its own too: its .c files, which are all it has
MUJS_SOURCES = $(wildcard lib/mujs/*.c)
# the built-in files: everything in disk/ is linked into the kernel as raw data, and sys/apps.c
# copies it to the same place in AerOS when it starts. disk/ is laid out just like AerOS's own
# folders, so disk/bin/hello.aer is /bin/hello.aer and disk/docs/index.md is /docs/index.md.
# Adding a file there is all it takes: obj/builtin_index.c (below) lists them for apps.c
BUILTIN_FILES = $(sort $(shell find disk -type f))

# AerOS's own source code is linked in too, the same way, and shows up as the read-only folder
# /src/ (see sys/source.h): every .c and .h file AerOS was built from, plus the files that
# build and boot it. Left out: other people's code (lib/minimp3, lib/pl_mpeg, lib/bearssl, which the
# wildcards don't reach) and four files that are only data (the two logos, the font, and the
# certificate authorities HTTPS trusts)
HEADERS = $(wildcard *.h lib/*.h lib/shim/*.h sys/*.h sys/*/*.h drivers/*/*.h lang/*.h db/*.h)
SOURCE_CODE = $(sort $(filter-out sys/splash_logo.c sys/splash_mark.c sys/tls_roots.c drivers/video/font8x16.c, \
                $(SOURCES) $(HEADERS)) entry.asm linker.ld Makefile iso/boot/grub/grub.cfg install/grub.cfg)
SOURCE_OBJECTS = $(patsubst %,obj/source/%.o,$(SOURCE_CODE)) obj/source_index.o

# what the installer writes on a disk (sys/install.h): GRUB's boot sector and core image, made
# below. (The disk's grub.cfg, install/grub.cfg, is built in already, as part of /src/)
INSTALL_OBJECTS = obj/install/boot.img.o obj/install/core.img.o

# the JavaScript a web page's scripts start with (sys/jsdom.c) is linked in as data, like the built-in files
JS_FILES = sys/dom_api.js

OBJECTS = obj/entry.o $(patsubst %.c,obj/%.o,$(SOURCES) $(BEARSSL_SOURCES) $(MUJS_SOURCES)) $(patsubst %,obj/%.o,$(BUILTIN_FILES) $(JS_FILES)) \
          obj/builtin_index.o $(SOURCE_OBJECTS) $(INSTALL_OBJECTS)

QEMU = qemu-system-i386

# the disk AerOS saves files to: a FAT32 image labelled AEROS (64MB)
# it is kept between builds, "make clean-disk" deletes it
DISK = disk.img
DISK_SECTORS = 131072
QEMU_DISK = -drive file=$(DISK),format=raw,if=ide,index=0

# an AC'97 sound card, heard through PulseAudio (WSLg and most Linux desktops have it)
# "make run AUDIO=none" keeps the card but plays nothing, if PulseAudio isn't there
AUDIO = pa
QEMU_AUDIO = -audiodev $(AUDIO),id=snd0 -device AC97,audiodev=snd0

# an Intel e1000 network card on QEMU's own little network, where this computer is 10.0.2.2.
# UDP port 5001 here is passed on to AerOS's port 5000, so tools/aernet.py can send to it, and
# TCP port 8080 here to AerOS's 8080, so a browser on this computer can reach a web server in
# AerOS (fw serve 8080, then bg webserve 8080): http://localhost:8080/
QEMU_NET = -nic user,model=e1000,hostfwd=udp::5001-:5000,hostfwd=tcp::8080-:8080

.PHONY: all clean clean-disk move run run-kernel run-img run-vfs run-uefi disk-ls disk-put setup-dev test check FORCE

all: main.iso

# compile ISO file (final)
main.iso: main.elf iso/boot/grub/grub.cfg
	cp '$<' iso/boot
	grub-mkrescue -o '$@' iso

# multiboot config
# Each time it is linked, main.elf gets a build stamp: the time it was built (UTC), and the
# version, "AEROS-BUILD:20261204183000 0.02 ALPHA". An update must have a later build number
# than the AerOS it replaces (sys/update.h), and tools/aerpkg.py publish-os reads it from there.
# It starts with a byte that is never in text (1, written \001 in C), so the examples of it in
# AerOS's own source (built in, as /src/) can't be taken for it
main.elf: $(OBJECTS) linker.ld
	@echo '/* written by the Makefile each time main.elf is linked: see sys/update.h */' > obj/build_stamp.c
	@echo '#include "../sys/boot.h"' >> obj/build_stamp.c
	@printf '%s\n' "const char aeros_build_stamp[] = \"\\001AEROS-BUILD:$$(date -u +%Y%m%d%H%M%S) \" AEROS_VERSION;" >> obj/build_stamp.c
	$(CC) $(CFLAGS) -c obj/build_stamp.c -o obj/build_stamp.o
	$(LD) $(LDFLAGS) -o '$@' $(OBJECTS) obj/build_stamp.o

# assembly entry point
obj/entry.o: entry.asm
	@mkdir -p obj
	$(AS) -f elf32 '$<' -o '$@'

# kernel
obj/%.o: %.c
	@mkdir -p '$(dir $@)'
	$(CC) $(CFLAGS) -c '$<' -o '$@'

# a JavaScript file for jsdom.c: the same way (the symbols are _binary_sys_dom_api_js_start / _end)
obj/sys/%.js.o: sys/%.js
	@mkdir -p '$(dir $@)'
	$(LD) -m elf_i386 -r -b binary -z noexecstack -o '$@' '$<'

# a built-in file: "ld -b binary" wraps the file's bytes in an object file, with the symbols
# _binary_disk_bin_hello_aer_start / _end marking where they are (see sys/apps.c)
obj/disk/%.o: disk/%
	@mkdir -p '$(dir $@)'
	$(LD) -m elf_i386 -r -b binary -z noexecstack -o '$@' '$<'

# a source file for /src/: obj/source/sys/fat.c.o holds sys/fat.c, between the symbols
# _binary_sys_fat_c_start and _end (ld turns every character that isn't a letter or digit into _)
obj/source/%.o: %
	@mkdir -p '$(dir $@)'
	@$(LD) -m elf_i386 -r -b binary -z noexecstack -o '$@' '$<'

# the table of them that sys/source.c looks through, one line per file:
#     { "sys/fat.c", _binary_sys_fat_c_start, _binary_sys_fat_c_end },
# It is written fresh every time, but only replaces the old one when something is different
# (a file was added or removed), so it is only compiled again when it needs to be
source_symbol = _binary_$(subst /,_,$(subst .,_,$(subst -,_,$(1))))

obj/source_index.c: FORCE
	@mkdir -p obj
	@{ \
	  echo '/* written by the Makefile: the source files built into AerOS, see sys/source.h */'; \
	  echo '#include "../sys/source.h"'; \
	  echo; \
	  $(foreach f,$(SOURCE_CODE),echo 'extern const char $(call source_symbol,$(f))_start[], $(call source_symbol,$(f))_end[];';) \
	  echo; \
	  echo 'const source_file_t source_files[] = {'; \
	  $(foreach f,$(SOURCE_CODE),echo '    { "$(f)", $(call source_symbol,$(f))_start, $(call source_symbol,$(f))_end },';) \
	  echo '};'; \
	  echo 'const int source_file_count = sizeof(source_files) / sizeof(source_files[0]);'; \
	} > '$@.new'
	@if cmp -s '$@.new' '$@'; then rm -f '$@.new'; else mv '$@.new' '$@'; fi

obj/source_index.o: obj/source_index.c
	$(CC) $(CFLAGS) -c '$<' -o '$@'

# the table of built-in files that sys/apps.c installs, one line per file in disk/:
#     { "/bin/games/", "snake.aer", _binary_disk_bin_games_snake_aer_start, ..._end, false },
# the folder is the file's own folder with disk/ taken off, and refresh is true for the manual
# (disk/docs/). Like source_index.c it is only replaced when a file was added or removed
builtin_dir = /$(patsubst disk/%,%,$(dir $(1)))

obj/builtin_index.c: FORCE
	@mkdir -p obj
	@{ \
	  echo '/* written by the Makefile: the files in src/disk/, built into AerOS, see sys/apps.h */'; \
	  echo '#include "../sys/apps.h"'; \
	  echo; \
	  $(foreach f,$(BUILTIN_FILES),echo 'extern const char $(call source_symbol,$(f))_start[], $(call source_symbol,$(f))_end[];';) \
	  echo; \
	  echo 'const builtin_file_t builtin_files[] = {'; \
	  $(foreach f,$(BUILTIN_FILES),echo '    { "$(call builtin_dir,$(f))", "$(notdir $(f))", $(call source_symbol,$(f))_start, $(call source_symbol,$(f))_end, $(if $(filter disk/docs/%,$(f)),true,false) },';) \
	  echo '};'; \
	  echo 'const int builtin_file_count = sizeof(builtin_files) / sizeof(builtin_files[0]);'; \
	} > '$@.new'
	@if cmp -s '$@.new' '$@'; then rm -f '$@.new'; else mv '$@.new' '$@'; fi

obj/builtin_index.o: obj/builtin_index.c
	$(CC) $(CFLAGS) -c '$<' -o '$@'

FORCE:

# ---- GRUB for the installer (sys/install.h) ----
# GRUB's own files for BIOS PCs, which grub-mkrescue uses for the ISO too
GRUB_PC = /usr/lib/grub/i386-pc
# what the core image can do, built into it, as the disk has no /boot/grub/i386-pc/ to load more
# from: read the BIOS's disks, MBR partitions and FAT, run grub.cfg (normal, configfile, test for
# its "[ ]", loadenv, echo), start a multiboot kernel, and the screen modes all_video gives
GRUB_MODULES = biosdisk part_msdos fat normal configfile test loadenv echo multiboot all_video

# the core image: it looks for grub.cfg in /boot/grub/ on the first partition of the disk it
# started from, "(,msdos1)", whichever disk the BIOS thinks that is
obj/install/core.img: Makefile
	@mkdir -p obj/install
	grub-mkimage -O i386-pc -o '$@' -p '(,msdos1)/boot/grub' $(GRUB_MODULES)

# the boot sector (512 bytes: sys/install.c takes its code, and adds the partition table)
obj/install/boot.img: $(GRUB_PC)/boot.img
	@mkdir -p obj/install
	cp '$<' '$@'

# each built in the way the files in disk/ are, giving _binary_obj_install_core_img_start / _end
obj/install/%.img.o: obj/install/%.img
	$(LD) -m elf_i386 -r -b binary -z noexecstack -o '$@' '$<'

# the MP3 and MPEG decoders include <string.h> and <stdlib.h>: point those at AerOS's own
# versions (lib/shim), for these two files only
obj/lib/mp3.o: CFLAGS += -Ilib/shim
obj/lib/mpg.o: CFLAGS += -Ilib/shim

# BearSSL too: its <string.h> is AerOS's, and its warnings are left alone (it is not our code).
# The two files of AerOS's that include BearSSL's headers (which include <string.h>) get that too
obj/sys/tls.o: CFLAGS += -Ilib/shim
obj/sys/tls_roots.o: CFLAGS += -Ilib/shim
obj/lib/bearssl/%.o: CFLAGS += -Ilib/shim -Ilib/bearssl/src -Ilib/bearssl/inc -w

# mujs is the same: its C library is lib/shim's (and AerOS's), and its limits are made to fit the kernel's
# one 256 KB stack, which every script's calls (a C function inside a C function, one for each JavaScript
# one) use: 64 calls deep, 100 brackets deep, and a stack of 2048 values
obj/lib/mujs/%.o: CFLAGS += -Ilib/shim -w -fexcess-precision=standard -DJS_STACKSIZE=2048 -DJS_ENVLIMIT=64 -DJS_ASTLIMIT=100
obj/sys/js.o: CFLAGS += -Ilib/shim
obj/sys/jsdom.o: CFLAGS += -Ilib/shim

# header dependencies written by -MMD
-include $(OBJECTS:.o=.d)

# delete old compiled files
clean:
	rm -rf obj *.elf *.o *.iso iso/boot/*.elf

# copy the file to the host
move:
	#sudo rm /home/vboxuser/share/main.iso
	sudo cp main.iso /home/vboxuser/share/

# create the disk (mtools formats it, no root needed)
$(DISK):
	truncate -s $$(( $(DISK_SECTORS) * 512 )) '$@'
	mformat -i '$@' -T $(DISK_SECTORS) -h 16 -s 63 -F -v AEROS ::

clean-disk:
	rm -f $(DISK)

# list every file on the disk
disk-ls: $(DISK)
	mdir -i $(DISK) -/ ::

# copy a file onto the disk, e.g. "make disk-put FILE=hello.aer" (DIR=/bin to put it in a folder)
disk-put: $(DISK)
	mcopy -i $(DISK) -o '$(FILE)' ::$(DIR)/

# check the C code keeps the conventions WHY and SRC rely on: a comment right above every
# function, definitions on one line, closing braces at column 0 (see tools/check.py)
check:
	python3 ../tools/check.py

# boot AerOS in QEMU and check it does what it should (see docs/TESTING.md). "make test T=why"
# runs only the tests with "why" in their name. They run on every processor core at once: J=1
# runs one at a time
test: main.iso
	QEMU=$(QEMU) python3 ../tools/test/run.py --kernel main.elf --iso main.iso $(if $(J),-j $(J)) $(T)

# boot the ISO through GRUB with the disk attached (terminal output is mirrored to this console via the serial port)
# -boot d starts from the CD, otherwise the BIOS would try the (non bootable) disk first
run: main.iso $(DISK)
	$(QEMU) -cdrom main.iso $(QEMU_DISK) -boot d -smp 1 -serial stdio $(QEMU_AUDIO) $(QEMU_NET)

# boot the kernel directly with the disk attached, skipping GRUB
run-kernel: main.elf $(DISK)
	$(QEMU) -kernel main.elf $(QEMU_DISK) -serial stdio $(QEMU_AUDIO) $(QEMU_NET)

# boot without a disk (temporary VFS mode)
run-vfs: main.iso
	$(QEMU) -cdrom main.iso -smp 1 -serial stdio $(QEMU_AUDIO) $(QEMU_NET)

# boot the ISO like a modern UEFI PC (OVMF firmware). The ISO only contains UEFI boot files when
# grub-efi-amd64-bin is installed (make setup-dev), and the 64 bit firmware needs the 64 bit QEMU
run-uefi: main.iso $(DISK)
	qemu-system-x86_64 -bios /usr/share/ovmf/OVMF.fd -cdrom main.iso $(QEMU_DISK) -m 256 -serial stdio $(QEMU_AUDIO) $(QEMU_NET)

# boot the ISO as a hard drive image
run-img: main.iso
	$(QEMU) -hda main.iso

# install the relevant packages
setup-dev:
	sudo apt install build-essential gcc-multilib nasm xorriso mtools grub-pc-bin grub-efi-amd64-bin grub-common qemu-system-x86 ovmf
