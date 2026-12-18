# Testing AerOS

AerOS's tests boot it in QEMU and use it the way a person would: they type commands, press
keys, move the mouse, and read what comes back on the screen. Nothing inside AerOS knows it is
being tested, so a test passing means AerOS really does that.

## Running them

You need QEMU, Python 3 and mtools (which makes the FAT disk images), on Linux or WSL:

```
sudo apt install qemu-system-x86 mtools
```

Then, from `src/`:

| Type | To |
| --- | --- |
| `make test` | build AerOS, then run every test, as many at once as you have processor cores |
| `make test T=why` | only the tests with `why` in their name |
| `make test J=1` | one at a time (or `J=4` for four), if running them all at once is too much |
| `python3 ../tools/test/run.py -l` | list the tests |

Each test prints `PASS`, `FAIL` or `SKIP` with how long it took, and a summary comes at the
end. `make test` fails (exit code 1) if any test failed, so it can be used before a commit,
along with `make check`, which checks the code keeps the conventions WHY and SRC rely on.

On a computer with plenty of cores the whole suite takes under a minute, which is about as long
as its slowest test (the file versions test waits out an 11 second gap on purpose). One at a time
it takes about six minutes.

**Faster still, with KVM.** QEMU normally imitates the processor in software. If your Linux
user may use `/dev/kvm`, the tests switch KVM on by themselves and AerOS runs on the real
processor. Most Linux computers have it, and so does WSL 2 on Windows 11. If `ls -l /dev/kvm`
shows it but you aren't in its group: `sudo usermod -aG kvm $USER`, then log in again (in WSL,
`wsl --shutdown` from Windows and open it again). `AEROS_TEST_KVM=0` turns it off.

When a test fails, the report says what it expected and shows the screen as it was. Its folder
is kept in `tools/test/out/<test name>/`, with AerOS's serial log (everything AerOS printed)
and any screenshots, so you can see what happened.

The network test, the package tests and the test of the decryptor in `docs/SECURITY.md` need Python's
`cryptography` package (`pip install cryptography`), like `tools/aernet.py`. Without it, they
are skipped rather than failed.

## What is tested

| File | Tests |
| --- | --- |
| `test_basics.py` | booting, commands, files without a disk, "did you mean" |
| `test_terminal.py` | usage messages, Tab completion, Page Up / Page Down, the editor (save, run, quit), a line exactly as wide as the screen, and the big title moving up whole as the screen scrolls |
| `test_desktop.py` | the desktop package: its wallpaper and clock window, the start menu opened with a click of the mouse and with Tab, Notes reading and saving `notes.txt` (aerOS's question answered in its box over the graphics), and leaving it with Esc; an installed package found and listed in the start menu, opened with `launch()` and the desktop coming back after it; Sleep, and Shut down asking first (no, then yes turns QEMU off); Settings saving a theme, the taskbar's side and a background picture in `desktop.cfg` and reading them back after a reboot |
| `test_install.py` | installing AerOS on a blank disk from demo mode (`disks()`, `install()`, saying no first) and then starting QEMU from that disk alone; the same from the real CD, picking demo mode in the boot options; and `install()` refusing outside demo mode. `AerOS(words=, module=, from_disk=)` give the kernel's command line, a module as GRUB gives one, and a start from the disk with its own GRUB ([installing](INSTALLING.md)) |
| `test_aerlang.py` | the language (`files/langtest.aer` checks every statement and expression), and AerLang at the prompt |
| `test_explain.py` | WHY, SRC, SHOW and the read-only `/src/` folder |
| `test_processes.py` | RUN, and the queue: QUE, GO, Ctrl+C, `queue()` |
| `test_disk.py` | a real FAT disk: accounts and logging in, file versions, encryption, DEL on big files and folders, the wipe after three wrong passwords, a full disk reported rather than ignored, permissions, and changing files in place (`files/pages.aer`, on FAT16, FAT32 and in memory) |
| `test_apps.py` | the DOC reader, the animation demo, how built-in apps are installed and kept up to date on a disk, and how the ones AerOS no longer comes with are taken away (unless you changed them) |
| `test_crypto.py` | the boot's crypto self-test, and the decryptor printed in `docs/SECURITY.md` run on a file AerOS encrypted |
| `test_media.py` | WAV files in three formats and an MP3 (recorded and checked for the right notes), the startup sound, and video |
| `test_input.py` | the mouse in AerLang; at the prompt, the pointer (text and graphics mode), selecting and copying, double clicks, pasting (right click and Ctrl+V), clicking to move the cursor and the wheel; and held keys |
| `test_pictures.py` | PNG, GIF and JPEG drawn with `image()`, checked pixel by pixel against Pillow: 30 pictures (every PNG colour type and filter, 16 bit and interlaced ones written by hand, see-through parts, GIFs with long codes and interlacing, JPEGs baseline and progressive with every subsampling and restart markers), a 1920 x 1080 progressive JPEG, and 42 damaged pictures that must not harm AerOS. Needs Pillow |
| `test_games.py` | Maze 3D, Snake (and its high scores) and `move.aer`, booted from the ISO in graphics mode. They are packages: `t.package('snake')` puts one on the test's disk the way `pkg install` would |
| `test_database.py` | AerDB from AerLang (`files/aerdb.aer`: every statement, many pages, reopening, COMPACT), the SQL command, and SHOW on a query |
| `test_scan.py` | SCAN on Snake, on a program full of tricks (`files/phish.aer`, only ever scanned) and on one that only mentions a built-in in a comment and a string (`files/clean.aer`) |
| `test_update.py` | updating an installed AerOS: `publish-os` on a test server, then in QEMU a disk installed with one build updated to the next over the network by the update app, `update.aer` (a program refused, a wrong signature and the same build again refused, and `update check` quiet with no network or once up to date, and one line when there is a newer build), and a third that never starts, which GRUB goes back from. `update check` is also quiet on a disk AerOS wasn't installed on. `t.boot(kernel=)` starts a changed copy of the kernel ([updating](UPDATING.md)) |
| `test_startup.py` | `startup.txt`: a new account's example (all comments), the lines of a real one shown and run at each login, `rbt` skipped, and a program refused (without being asked) when it tries to change it |
| `test_logs.py` | AerOS's log: boots, the boot log's entries, OFF, noticing a boot that didn't end properly, reading it from a program (`files/logs.aer`), that only AerOS can change it, and clearing it or turning it off (the question and password) |
| `test_network.py` | the firewall and sealed messages, against `tools/aernet.py` |
| `test_screen.py` | a resolution saved with RES that the firmware has (GRUB sets it) and one it hasn't (GRUB falls back to 1024x768 and AerOS changes to it), the 82545EM network card, and the boot log naming a PCnet card ([the screen](SCREEN.md), [network cards](NETWORK.md#network-cards)) |
| `test_web.py` | TCP and HTTP: GET and httpget() against a web server started by the test (a page, a 216 KB file checked line by line, chunked, a redirect, a 404), web rules, and HTTPS turned away |
| `test_https.py` | HTTPS: a good certificate (a page and a big one), and expired, wrong-name, self-signed and untrusted ones refused with a clear message, and http/https redirects, against test websites with a certificate authority of the test's own (in a copy of the kernel that trusts only it) |
| `test_browsgui.py` | the graphical browser: a page and its pictures drawn, a link clicked, Backspace, the address bar, and the strip that offers to allow a blocked site (aerOS asks, a yes makes the rule, a no doesn't), the Browser window in the desktop (opened from the start menu, an address typed, a link clicked), the boxes and buttons on pages (a search box typed in and sent, a tick box, a list and a named button, in both), hidden things, JavaScript-only buttons, a long menu before `<main>`, `#` links and UTF-8 addresses on a modern-style page, the wheel, Find, View source, a bookmark, a DuckDuckGo result link taken to the real address, Back and Forward and a gzipped page in one run, a 403 whose own page is shown (text browser and browsgui), a page that moves to a blocked site (the browser suggests the site it moved to), and the picture menu (right-click, close it with a click elsewhere, Save picture and check the file on the disk, in both) |
| `test_packages.py` | the package server (`tools/pkgserver/server.py`) and `aerpkg.py publish`/`unpublish`, with a test key: what is served, and every upload it must refuse (wrong token, an old serial, a changed program, a stranger's key); then AerOS in QEMU running `pkg list` and `pkg install` from it, a new version, and an old index sent again being refused; a package with a file (binary, zeros and all), refused files (a program among them, one the index doesn't list), and `pkg remove` taking its folder; and the repository's own `packages/` published with `publish-all` and the viewer installed from it, its pictures checked byte for byte |
| `test_javascript.py` | `jsrun()`, the JavaScript engine (mujs): the language, the maths and number printing it needs, Date from the clock, and the limits that stop a script (a loop that never ends, recursion, memory) |
| `test_jsdom.py` | a page's scripts at the prompt: the document and elements, selectors, events (capture, bubbling, handlers written in the page, stopping them), promises, timers, `fetch` and `XMLHttpRequest` against a server started by the test, what scripts ask of the browser, the page read again from the changed tree, a box the person typed in, and the limits (a loop, memory, recursion) |
| `test_scripts.py` | the graphical browser and the desktop's Browser with scripts on (Ctrl+E): nothing runs while they are off; then a script written in the page, one with an address, a deferred one, an async one and a timer run in a browser's order (the server is told), Ctrl+K shows what the page said (a mistake is in its own colour), a click opens a menu a script made (its picture is fetched and drawn), typing is reported to the page, a script stops a form being sent, the next page's scripts run, and the choice is kept for the site (`scripts.txt`): in the next session the scripts run at once, until they are switched off |
| `test_dom.py` | the page reader in C (`domload`, `domread`) against the AerLang reader the browsers had (kept in `files/aer_reader.aer`): thirteen pages (headings, lists, links and `<base>`, hidden parts, forms and their boxes, `<pre>`, tables, pictures, UTF-8, entities...) must give the same atoms, links, pictures, forms and fields; a mess of broken HTML and a page 6000 deep must still be read; and how much faster it is |
| `test_trust.py` | verify() against signatures made by Python's cryptography package and by `tools/aersign.py` (and four wrong ones), packagekey(), scan(), and the boot self-test line |

Every test that writes to a disk finishes by checking the disk is still a consistent FAT volume:
`tools/test/fatcheck.py` walks every folder and checks the FAT copies agree, each file's
clusters match its size, and no cluster is lost or used twice. It also runs on its own:
`python3 tools/test/fatcheck.py disk.img`.

## How it works

`tools/test/aeros.py` starts QEMU with no window and talks to it through QEMU's **monitor**, a
command line for QEMU itself, over a local network socket:

- `sendkey` presses keys, and `mouse_move` / `mouse_button` work the mouse.
- `pmemsave` copies the VGA text screen (memory at `0xB8000`, two bytes a character) to a file,
  which is how the screen is read.
- `screendump` saves the screen's pixels, for graphics.
- Everything AerOS prints also goes to its serial port, which QEMU writes to `serial.log`.

Most tests boot `main.elf` straight away (`-kernel`), which leaves the screen in VGA text mode
so it can be read. QEMU also gives the kernel the command line `fast` (`-append fast`), which
AerOS reads from the multiboot information (`boot_has_word` in `src/sys/boot.c`): it skips the
splash screen's 4 second wait and the boot log's pause, so a test reaches the prompt in about a
second. The graphics tests boot `main.iso` instead, where GRUB sets up a graphics screen: they
read the serial log and check the pixels of screenshots.

The tests never sleep for a guessed time after typing a line. Every prompt AerOS shows also goes
to the serial log, so `run()` waits until a new one appears: a quick command moves on straight
away, and a slow one is waited for. Keys go to QEMU all at once and QEMU presses them in order,
10 ms each.

Every test runs in a folder of its own with its own QEMU on a free port, so tests can run side
by side without getting in each other's way. Disks are made fresh for each test with
`make_disk()`, so they never touch your own disk image or files.

## Writing a test

A test is a function whose name starts with `test_`, in a file in `tools/test/tests/` whose
name starts with `test_`. It is given `t`, and boots AerOS with `t.boot()`:

```python
from aeros import GUEST_PROMPT

def test_sums(t):
    aeros = t.boot()                      # the kernel, in text mode, with no disk
    aeros.wait_for(GUEST_PROMPT)          # wait for the prompt
    aeros.cls()                           # clear the screen, so only the answer is checked
    aeros.run('6 * 7')                    # type it and press Enter
    aeros.expect_line('42')               # a line that is exactly "42"
```

The machine (`aeros.py` explains each one):

| Use | For |
| --- | --- |
| `t.boot(graphics=True)` | the ISO, in graphics mode |
| `t.boot(disk=t.disk())` | with a new, empty AEROS disk (`files={'/bin/x.aer': path}` copies files onto it) |
| `aeros.first_login()` | make the first account on a new disk, and wait for its prompt |
| `aeros.run(line)` | type a line, press Enter, and wait for the next prompt |
| `t.boot(sound='out.wav')` | with a sound card, recording everything AerOS plays (`sound=True` plays nowhere) |
| `aeros.ask(line)`, `aeros.answer(text)` | a line that asks a question or keeps running (an app), and each answer: `answer()` waits for AerOS to ask ("Password: "...) before it types |
| `aeros.wait_prompt(since)` | wait for the next prompt after a key ends a program (`since = aeros.prompts()` first) |
| `aeros.wait_gone(text)` | wait until text is no longer showing |
| `aeros.type(text)` | just type |
| `aeros.login(name, password)` | log in at the login screen |
| `aeros.key('esc')`, `aeros.key('up', 800)` | press a key, or hold it for 800 ms |
| `aeros.mouse_move(dx, dy)`, `aeros.mouse_buttons(1)` | the mouse |
| `aeros.wait_for(text)` | wait until text is showing (up to a minute) |
| `aeros.expect(text, ...)`, `aeros.expect_not(...)` | text must (or must not) be showing |
| `aeros.expect_line(line, ...)` | a whole line must say exactly this |
| `aeros.expect_printed(text, ...)` | printed at some point, even if it has scrolled off the screen |
| `aeros.expect_order(a, b, ...)` | these must show, in this order |
| `aeros.screen()`, `aeros.serial()` | the text screen, or everything printed so far |
| `aeros.screenshot()` | `(width, height, pixels)`, three bytes a pixel |
| `aeros.fail(message)` | stop the test, showing the screen |
| `t.check_disk(disk)` | fail unless the disk is a consistent FAT volume (stop the machine first) |
| `read_disk_file(disk, path)`, `write_disk_file(...)`, `delete_disk_file(...)` | a file on a disk image, between boots |
| `t.path(name)`, `t.repo('src', ...)`, `t.files` | a file in the test's folder, in the repository, or in `tools/test/files/` |

`run()` only waits for a prompt, so a line that asks something (a password, Y / N) or keeps
running (a game, `lsn`) never gives one: use `ask()`. Then wait for what should happen with
`wait_for()` rather than sleeping: it carries on as soon as the text appears, and fails clearly
if it never does. Fixed sleeps are what make tests fail when the computer is busy, because
everything takes longer than the sleep allowed for.

Raise `Skip('why')` (from `aeros`) when a test can't run on this computer, as the network test
does without the `cryptography` package.
