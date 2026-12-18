# aerOS
Official repo for AerOS, written entirely in C and assembly language.
 
 ![alt text](media/thumb.png)
 
## What is AerOS?
It's an opensource operating system and its design is remarkably simple considering the feature set. That's one of the major selling points.

Like many other operating systems, apps that shape the user experience can be edited in realtime. If you don't like how the text editor works, change it using said editor and save your changes. Then reload the app to test said changes immediately. No recompiling needed.

## What makes it different
- **It explains itself.** Type `why` after anything goes wrong and AerOS tells you what happened, why, and what to do. `why del` explains a command from the comments in its own source code, `src del` shows that code, and the whole source is built in as the read-only `/src/` folder. `show del notes.txt` runs a command and then tells you, step by step, what AerOS did inside to carry it out.
- **The prompt is a programming language.** Anything that isn't a command runs as AerLang: `let x = 2`, `x * 10`, `for f in la() do print(f) end`. `cmd("la")` turns a command's output into data.
- **Apps ask before they touch your files.** Programs read AerOS's own files freely, but ask before reading yours or changing anything (yes, always, or no).
- **Files remember their past.** Changing or deleting a file in your home folder keeps the old version: `vers notes.txt`, `rd notes.txt@2`, `undo notes.txt`.
- **The network sends nothing readable.** Every message is sealed (AES-256 and an HMAC tag) with a password both ends know, and the firewall blocks everything until you allow an address (or name) and port yourself: `fw allow 10.0.2.2 5000`, then `msg 10.0.2.2 5000 hello`.
It's an opensource operating system and its design is remarkably simple considering the feature set. That's one of the major selling points. 

## Documentation
AerOS is written to be read. Every source file starts with an explanation of what it does and how, and these guides tie it all together:

- [What makes AerOS different](docs/DIFFERENT.md): how WHY and SRC, AerLang at the prompt, permissions and file versions work inside
- [The network](docs/NETWORK.md): the e1000 driver, the firewall, sealed messages, TCP both ways (with `webserve`, a web server in AerLang), and `tools/aernet.py` for the other end
- [How AerOS works](docs/ARCHITECTURE.md): the source tree, the boot sequence, memory, interrupts, files, and recipes for adding commands, functions and drivers
- [AerLang](docs/AERLANG.md): the built-in programming language
- [Security](docs/SECURITY.md): user accounts, password hashing and file encryption, with every algorithm explained
- [Sound](docs/AUDIO.md): the AC'97 driver and WAV / MP3 playback
- [The screen](docs/SCREEN.md): how the resolution is chosen, `RES`, which graphics cards can change it, and the VirtualBox settings that work
- [Threads](docs/THREADS.md): several things taking turns on the processor, switching only at safe points (so only the network needs a lock), and `bg` to run a program in the background
- [The disk cache](docs/DISK_CACHE.md): recently used parts of the disk kept in memory, changes written in batches, and what that costs if the power goes
- [The log](docs/LOGS.md): every boot, warning and shutdown kept in a database, how a crash is noticed, and why only AerOS can write to it
- [Installing AerOS](docs/INSTALLING.md): putting AerOS on a disk from demo mode, so a PC starts it without the CD: GRUB, a FAT32 volume and the kernel, all written by AerOS itself
- [Updating AerOS](docs/UPDATING.md): a newer AerOS from the package server, signed and checked by AerOS itself, and GRUB going back to the one before if it doesn't start
- [Packages](docs/PACKAGES.md): extra apps (the games, a picture viewer, a web server...) from a package server, with any pictures or video they come with, all signed by their maker and checked before they are installed. They are in `packages/`
- [Testing](docs/TESTING.md): `make test` boots AerOS in QEMU and checks it works, and how to write a test

## But why basic C?
It offers a programming interface that is more convient than assembly language. However, assembly language will be used to implement lower level functionality as that is the only way this can be accomplished. 

## Why not just use the Linux kernel?
Building an operating system from the ground up that can run on bare metal is quite the accomplishment. By using a custom codebase, AerOS can be made far more versitile and even faster than Linux. AerOS is supposed to be the prime example of what a perfectly balanced platform should look like; with the implementation of only running RenGets that meet our specifications. 

## Where's the assembly?
I've decided to use inline assmembly in C with the GCC GNU99 standard for the most part when developing this operating system to keep things a little bit cleaner. Also, this allows me to break into assembly whenever I may need to do so without having to compile external files. 

## Tools Used
- Visual Studio Code IDE
- Ubuntu 22.04 LTS
- GCC GNU99
- NASM X86 ASM
- Qemu i386 & Virtual Box
- GNU GRUB
- Makefile
- OS Dev Wiki: https://wiki.osdev.org/Main_Page 

## To-Do List
- [x] Successful build for printing text.
- [x] Implement boot process that calls the main methods.
- [x] Implement a memory pool and a way to assign / un-assign memory. (kernel heap: malloc / free / realloc, a 4MB pool plus the free RAM found at boot)
- [x] Basic memory protection. (paging as an identity map: a NULL pointer, a write to the kernel's code, a stack overflow or a wild pointer stops AerOS with a clear error screen. Not separate address spaces or user mode yet)
- [x] Hardware drivers for user input. (PS/2 keyboard on IRQ1, and a PS/2 mouse on IRQ12 for AerLang programs)
- [x] Switch to interrupt instead of maths for delays. (PIT timer at 1000Hz)
- [x] Sound driver for error reporting. (PC speaker beep)
- [x] Implement local filesystem. (FAT16 / FAT32 on IDE disks labelled AEROS, temporary VFS without one)
- [x] Process management.
- [x] Programming interface. (AerLang: an interpreter, a prompt and a text editor, see docs/AERLANG.md)
- [x] Graphics driver. (framebuffer console, pixels, shapes, text and pictures for apps: BMP, and PNG, GIF and JPEG with decoders of AerOS's own)
- [x] User accounts. (login screen, passwords stored as salted PBKDF2 hashes)
- [x] File encryption. (ENC / DEC, AES-256 with an HMAC tag)
- [x] Audio. (AC'97 sound card, PLY for WAV and MP3 files using minimp3, and a startup sound in /sys/startup.wav that you can replace)
- [x] A manual inside the OS. (DOC opens /docs/ in a Markdown / HTML / text reader written in AerLang)
- [x] System information. (SYSINFO shows the processor, memory, screen, disks, sound card and every PCI device)
- [x] Animations. (progress bars and spinners for long jobs like DEL, ENC and PLY, and progress / spinner / frame in AerLang)
- [x] A program queue. (QUE lines programs up on the process stack and GO runs them one after another)
- [x] Scrollback. (Page Up / Page Down in the terminal look back through the last 400 lines of output)
- [x] Games groundwork. (a back buffer for smooth drawing, held keys, and a mixer playing up to 8 sounds at once)
- [x] Video. (PLY plays MPEG-1 .mpg videos full screen with their sound in step, using pl_mpeg; see docs/VIDEO.md)
- [x] HTTPS. (GET, httpget and the browser fetch https:// pages over TLS 1.2 using BearSSL, with the site's certificate checked against a built-in list of root authorities; see docs/NETWORK.md)
- [x] An OS that explains itself. (WHY explains problems, commands and functions, SRC shows the code, /src/ holds it all, and SHOW narrates what a command did inside)
- [x] AerLang at the prompt. (variables, sums and code right in the terminal, "did you mean", and cmd() for a command's output)
- [x] Programs ask first. (apps ask before reading your files or changing any, PERM remembers the answers)
- [x] File versions. (the last 10 versions of every file in a home folder: VERS, file@N and UNDO)
- [x] RT mode, experimental. (boot option 6: real-time tasks from the timer, a schedulability check and a watchdog; RT lists them)
- [x] Decimal numbers in AerLang. (3.14, 7 / 2.0, sqrt, sin, cos, atan2, floor, round, PI, on the x87 FPU)
- [x] A 3D game demo. (MAZE3D, a first-person maze drawn with ray casting, with mouse look, a pitch black dungeon of textured stone walls, flagstone floors and cobbled ceilings seen by the beam of your flashlight, ghosts that chase you, made-up mazes up to 55 x 55, and its own chiptune music and sound effects, written in AerLang to show what it can do)
- [x] A horror game. (FOUR KNOCKS, a story told in a pitch black observatory over a borehole: a thing that hunts you by ear, heard on your left or right as it moves (stereo panning), seen only in your flashlight's beam, pre-rendered 3D models, lightning, static and fades drawn by new AerLang built-ins, and every sound, voice and picture made by scripts in tools/; `pkg install knocks`)
- [x] A procedural adventure. (LANTERN, a top-down pixel art adventure in a new valley every game, made from a seed: noise for the land, Dijkstra's shortest paths for its roads and bridges, rooms and corridors for its caves, and a story made from parts, with day and night lit by your lantern, raids, rescues, theft that is noticed and five endings; every tile, sprite and note made by scripts in tools/; `pkg install lantern`)
- [x] A database. (AerDB: tables of rows in one file, a little SQL, the SQL command and dbopen / dbrun / dbquery in AerLang)
- [x] Ethernet network driver. (Intel e1000, sealed messages only, and a firewall that blocks everything until FW ALLOW; see docs/NETWORK.md)
- [ ] More in the pipeline coming soon..
