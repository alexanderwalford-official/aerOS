/*
    aer_builtins.c
    The table of every function an AerLang program can call (aer_builtins[] below), and what
    goes with it: the constants every program has (KEY_UP, BLACK, PI...), which built-ins need
    which part of AerOS (for app mode), and the tidying up when a program ends.

    The built-ins themselves are in the bi_*.c files next to this one, one file for each topic:
    builtins.h says which file holds what, and how to add one. The table stays here in one
    piece, as the index of everything AerLang can call.
*/

#include "aer_internal.h"
#include "builtins.h"
#include "../lib/aer_string.h"
#include "../lib/aer_stdlib.h"
#include "../lib/aer_math.h"
#include "../drivers/video/VGA_linear.h"
#include "../drivers/video/gfx.h"
#include "../drivers/input/IO.h"
#include "../drivers/input/mouse.h"
#include "../sys/sys_clck.h"
#include "../sys/mixer.h"
#include "../sys/appmode.h"
#include "../sys/dom.h"
#include "../sys/jsdom.h"

// One row of the table: the name programs call it by, the C function that does it, and how
// many arguments it takes (fewest, most). #fn turns the function into its name as a string,
// "bi_print", so WHY and SRC can find the C code behind an AerLang function
#define BUILTIN(name, fn, min_args, max_args) { name, fn, min_args, max_args, #fn }

// every built-in AerLang knows. When a program starts, the interpreter makes each name a global
// variable holding the row's position in this table (a V_NATIVE value), so a call finds its row
// straight away and checks the number of arguments before calling the function
const aer_builtin_t aer_builtins[] = {
    // console
    BUILTIN("print", bi_print, 0, AER_MAX_ARGS),
    BUILTIN("write", bi_write, 0, AER_MAX_ARGS),
    BUILTIN("input", bi_input, 0, 1),
    BUILTIN("inpw", bi_input_secret, 0, 1),
    BUILTIN("clip", bi_clip, 0, 0),
    BUILTIN("setclip", bi_setclip, 1, 1),
    BUILTIN("cls", bi_cls, 0, 0),
    BUILTIN("color", bi_color, 1, 2),
    BUILTIN("at", bi_at, 2, 2),
    BUILTIN("key", bi_key, 0, 0),
    BUILTIN("haskey", bi_haskey, 0, 0),
    // strings, conversions and maths
    BUILTIN("len", bi_len, 1, 1),
    BUILTIN("str", bi_str, 1, 1),
    BUILTIN("int", bi_int, 1, 1),
    BUILTIN("float", bi_float, 1, 1),
    BUILTIN("sqrt", bi_sqrt, 1, 1),
    BUILTIN("sin", bi_sin, 1, 1),
    BUILTIN("cos", bi_cos, 1, 1),
    BUILTIN("atan2", bi_atan2, 2, 2),
    BUILTIN("floor", bi_floor, 1, 1),
    BUILTIN("round", bi_round, 1, 1),
    BUILTIN("abs", bi_abs, 1, 1),
    BUILTIN("chr", bi_chr, 1, 1),
    BUILTIN("ord", bi_ord, 1, 1),
    BUILTIN("sub", bi_sub, 2, 3),
    BUILTIN("find", bi_find, 2, 2),
    BUILTIN("upper", bi_upper, 1, 1),
    BUILTIN("lower", bi_lower, 1, 1),
    BUILTIN("split", bi_split, 1, 2),
    BUILTIN("join", bi_join, 1, 2),
    // lists and bytes
    BUILTIN("list", bi_list, 1, 2),
    BUILTIN("push", bi_push, 2, 2),
    BUILTIN("pop", bi_pop, 1, 1),
    BUILTIN("insert", bi_insert, 3, 3),
    BUILTIN("remove", bi_remove, 2, 2),
    BUILTIN("bytes", bi_bytes, 1, 1),
    // files and encrypted files
    BUILTIN("rdf", bi_read_file, 1, 1),
    BUILTIN("rdb", bi_read_bytes, 1, 1),
    BUILTIN("wrf", bi_write_file, 2, 2),
    BUILTIN("apf", bi_append_file, 2, 2),
    BUILTIN("rdat", bi_read_at, 3, 3),
    BUILTIN("wrat", bi_write_at, 3, 3),
    BUILTIN("trunc", bi_truncate, 2, 2),
    BUILTIN("isf", bi_file_exists, 1, 1),
    BUILTIN("delf", bi_delete_file, 1, 1),
    BUILTIN("mkd", bi_make_folder, 1, 1),
    BUILTIN("deld", bi_delete_folder, 1, 1),
    BUILTIN("disks", bi_disks, 0, 0),
    BUILTIN("install", bi_install, 1, 1),
    BUILTIN("osbuild", bi_osbuild, 0, 0),
    BUILTIN("osversion", bi_osversion, 0, 0),
    BUILTIN("osupdatable", bi_osupdatable, 0, 1),
    BUILTIN("osupdate", bi_osupdate, 2, 2),
    BUILTIN("sync", bi_sync, 0, 0),
    BUILTIN("enc", bi_encrypt_file, 2, 2),
    BUILTIN("dec", bi_decrypt_file, 2, 2),
    BUILTIN("isenc", bi_is_encrypted, 1, 1),
    BUILTIN("rdenc", bi_read_encrypted, 2, 2),
    BUILTIN("la", bi_list_files, 0, 1),
    BUILTIN("cwd", bi_cwd, 0, 0),
    // system, text screen animation, network and sound
    BUILTIN("sleep", bi_sleep, 1, 1),
    BUILTIN("time", bi_time, 0, 0),
    BUILTIN("sysinfo", bi_system_info, 0, 0),
    BUILTIN("telemetry", bi_telemetry, 0, 0),
    BUILTIN("big", bi_big_text, 3, 5),
    BUILTIN("progress", bi_progress, 5, 6),
    BUILTIN("spinner", bi_spinner, 2, 4),
    BUILTIN("frame", bi_frame, 1, 1),
    BUILTIN("queue", bi_queue, 1, 1),
    BUILTIN("cmd", bi_cmd, 1, 1),
    BUILTIN("launch", bi_launch, 1, 2),
    BUILTIN("power", bi_power, 1, 1),
    BUILTIN("nsend", bi_net_send, 3, 3),
    BUILTIN("nrecv", bi_net_receive, 2, 2),
    BUILTIN("httpget", bi_http_get, 1, 1),
    BUILTIN("httpwhy", bi_http_why, 0, 0),
    BUILTIN("jsrun", bi_jsrun, 1, 1),
    BUILTIN("domload", bi_domload, 1, 2),
    BUILTIN("domread", bi_domread, 3, 4),
    BUILTIN("domfree", bi_domfree, 0, 0),
    BUILTIN("domversion", bi_domversion, 0, 0),
    BUILTIN("domhtml", bi_domhtml, 1, 1),
    BUILTIN("jsopen", bi_jsopen, 1, 3),
    BUILTIN("jsscripts", bi_jsscripts, 0, 0),
    BUILTIN("jsexec", bi_jsexec, 1, 3),
    BUILTIN("jseval", bi_jseval, 1, 1),
    BUILTIN("jsfire", bi_jsfire, 2, 3),
    BUILTIN("jstick", bi_jstick, 0, 0),
    BUILTIN("jsready", bi_jsready, 0, 0),
    BUILTIN("jspending", bi_jspending, 0, 0),
    BUILTIN("jssync", bi_jssync, 3, 3),
    BUILTIN("jsclose", bi_jsclose, 0, 0),
    BUILTIN("httpbody", bi_http_body, 0, 0),
    BUILTIN("fwallowed", bi_fw_allowed, 2, 2),
    BUILTIN("fwallow", bi_fw_allow, 2, 2),
    BUILTIN("tcplisten", bi_tcp_listen, 1, 1),
    BUILTIN("tcpaccept", bi_tcp_accept, 2, 2),
    BUILTIN("tcpconnect", bi_tcp_connect, 2, 2),
    BUILTIN("tcprecv", bi_tcp_receive, 2, 2),
    BUILTIN("tcpsend", bi_tcp_send, 2, 2),
    BUILTIN("tcpclose", bi_tcp_close, 1, 1),
    BUILTIN("tcpunlisten", bi_tcp_unlisten, 1, 1),
    BUILTIN("verify", bi_verify, 3, 3),
    BUILTIN("packagekey", bi_package_key, 0, 0),
    BUILTIN("scan", bi_scan, 1, 1),
    BUILTIN("dbopen", bi_dbopen, 1, 2),
    BUILTIN("dbrun", bi_dbrun, 2, 3),
    BUILTIN("dbquery", bi_dbquery, 2, 3),
    BUILTIN("dbclose", bi_dbclose, 1, 1),
    BUILTIN("appmode", bi_appmode, 0, 0),
    BUILTIN("random", bi_random, 1, 1),
    BUILTIN("beep", bi_beep, 0, 1),
    BUILTIN("play", bi_play, 1, 1),
    BUILTIN("logadd", bi_logadd, 1, 1),
    BUILTIN("logclear", bi_logclear, 0, 0),
    BUILTIN("setlogging", bi_setlogging, 1, 1),
    BUILTIN("islogging", bi_islogging, 0, 0),
    BUILTIN("exit", bi_exit, 0, 0),
    // graphics
    BUILTIN("gopen", bi_gfx_open, 0, 0),
    BUILTIN("gclose", bi_gfx_close, 0, 0),
    BUILTIN("gw", bi_gfx_width, 0, 0),
    BUILTIN("gh", bi_gfx_height, 0, 0),
    BUILTIN("gclear", bi_gfx_clear, 0, 1),
    BUILTIN("rgb", bi_rgb, 3, 3),
    BUILTIN("pixel", bi_pixel, 3, 3),
    BUILTIN("rect", bi_rect, 5, 5),
    BUILTIN("line", bi_line, 5, 5),
    BUILTIN("text", bi_text, 4, 5),
    BUILTIN("image", bi_image, 3, 5),
    BUILTIN("imgsz", bi_image_size, 1, 1),
    BUILTIN("imgcol", bi_image_column, 8, 9),
    BUILTIN("imgrow", bi_image_row, 10, 10),
    BUILTIN("imglight", bi_image_light, 0, 4),
    BUILTIN("gtint", bi_gtint, 6, 6),
    BUILTIN("gnoise", bi_gnoise, 5, 5),
    // for games, and video
    BUILTIN("gbuf", bi_gbuf, 1, 1),
    BUILTIN("gshow", bi_gshow, 0, 0),
    BUILTIN("keydown", bi_keydown, 1, 1),
    BUILTIN("mouse", bi_mouse, 0, 0),
    BUILTIN("mousemove", bi_mousemove, 0, 0),
    BUILTIN("mousewheel", bi_mousewheel, 0, 0),
    BUILTIN("mousedown", bi_mousedown, 1, 1),
    BUILTIN("sload", bi_sload, 1, 1),
    BUILTIN("splay", bi_splay, 1, 4),
    BUILTIN("svol", bi_svol, 2, 3),
    BUILTIN("sstop", bi_sstop, 0, 1),
    BUILTIN("isply", bi_isply, 1, 1),
    BUILTIN("video", bi_video, 1, 1),
};

const int aer_builtin_count = sizeof(aer_builtins) / sizeof(aer_builtins[0]);

// ---- app mode: which built-ins belong to which part of AerOS (sys/appmode.h) ---------------------

// for each part of AerOS that app mode can put away, the built-ins that need it. While a program
// that names none of a part's built-ins runs, that part can be put away. The longest list (files) has
// 26 names, so 28 leaves room for the NULL and one more
static const struct {
    uint32_t part;
    const char* names[28];   // ends with NULL
} parts[] = {
    { APP_GRAPHICS, { "gopen", "gclose", "gw", "gh", "gclear", "rgb", "pixel", "rect", "line",
                      "text", "image", "imgsz", "imgcol", "imgrow", "imglight", "gtint", "gnoise", "gbuf",
                      "gshow", NULL } },
    { APP_SOUND,    { "beep", "play", "sload", "splay", "svol", "sstop", "isply", NULL } },
    { APP_VIDEO,    { "video", NULL } },
    { APP_FILES,    { "rdf", "rdb", "wrf", "apf", "isf", "delf", "la", "cwd", "enc", "dec",
                      "isenc", "rdenc", "rdat", "wrat", "trunc", "dbopen", "dbrun", "dbquery",
                      "dbclose", "sync", "mkd", "deld", "disks", "install", "osupdatable",
                      "osupdate", NULL } },
    { APP_NETWORK,  { "nsend", "nrecv", "httpget", "tcplisten", "tcpaccept", "tcpconnect",
                      "tcprecv", "tcpsend", "tcpclose", "tcpunlisten", "httpwhy", "httpbody", "fwallowed", "fwallow", NULL } },
};

// the part a built-in's name belongs to, 0 for the ones every program has (print, len...)
static uint32_t part_of (const char* name) {
    for (size_t p = 0; p < sizeof(parts) / sizeof(parts[0]); p++) {
        for (int i = 0; parts[p].names[i] != NULL; i++) {
            if (scmp(parts[p].names[i], name) == 0) {
                return parts[p].part;
            }
        }
    }
    return 0;
}

// which parts of AerOS (APP_ bits) a program's tokens name, see aer_internal.h
uint32_t aer_profile (const token_t* tokens, int count) {
    // every name in the program, called or not: "let f = play" then "f(...)" still names play.
    // (A variable that happens to share a built-in's name counts too, which only means a part
    // is kept that could have been put away: never the other way round)
    uint32_t uses = 0;
    for (int i = 0; i < count; i++) {
        if (tokens[i].type == T_NAME) {
            // each part is its own bit, so |= adds this one's part to the set (0 adds nothing)
            uses |= part_of(tokens[i].text);
        }
    }
    return uses;
}

// The built-ins only the program in front can use, as well as the graphics, sound and video
// parts above: they read the keyboard or the mouse, draw on the screen, or ask a question, and
// the keyboard and the screen belong to whoever is in front. A program running in the
// background (BG, sys/jobs.c) can't use them: it shares the computer with the prompt
static const char* const front_only[] = {
    "input", "inpw", "key", "haskey", "keydown", "mouse", "mousemove", "mousewheel", "mousedown",
    "cls", "color", "at", "progress", "spinner", "frame", "big", "clip", "setclip",
    "logclear", "setlogging", "cmd", "queue", "launch", "power", "install", "osupdate", "fwallow", NULL
};

// the first built-in a program's tokens name that only the program in front can use (see
// aer_internal.h). Like aer_profile, any name counts, called or not
const char* aer_front_only (const token_t* tokens, int count) {
    for (int i = 0; i < count; i++) {
        if (tokens[i].type != T_NAME) {
            continue;
        }
        if (part_of(tokens[i].text) & (APP_GRAPHICS | APP_SOUND | APP_VIDEO)) {
            return tokens[i].text;
        }
        for (int f = 0; front_only[f] != NULL; f++) {
            if (scmp(front_only[f], tokens[i].text) == 0) {
                return tokens[i].text;
            }
        }
    }
    return NULL;
}

// the C function's name behind a built-in, "gopen" -> "bi_gfx_open" (see aerlang.h)
const char* aer_builtin_function (const char* name) {
    // strcasecmp ignores capitals, so WHY GOPEN finds gopen
    for (int i = 0; i < aer_builtin_count; i++) {
        if (strcasecmp(aer_builtins[i].name, name) == 0) {
            return aer_builtins[i].function;
        }
    }
    return NULL;
}

// make KEY_UP, BLACK, PI and the other constants global variables, and seed random()
void aer_define_constants (void) {
    // the key codes are what key() gives back, and the colours are the 16 text colours (0 to 15).
    // Enter, Backspace, Tab and Space are plain characters, so they are written as such
    static const struct { const char* name; int32_t value; } constants[] = {
        { "KEY_UP", KEY_UP }, { "KEY_DOWN", KEY_DOWN }, { "KEY_LEFT", KEY_LEFT },
        { "KEY_RIGHT", KEY_RIGHT }, { "KEY_HOME", KEY_HOME }, { "KEY_END", KEY_END },
        { "KEY_DELETE", KEY_DELETE }, { "KEY_ESCAPE", KEY_ESCAPE }, { "KEY_ENTER", '\n' },
        { "KEY_BACKSPACE", '\b' }, { "KEY_TAB", '\t' }, { "KEY_PGUP", KEY_PGUP }, { "KEY_PGDN", KEY_PGDN },
        { "KEY_SHIFT", KEY_SHIFT }, { "KEY_CTRL", KEY_CTRL }, { "KEY_ALT", KEY_ALT }, { "KEY_SPACE", ' ' },
        { "MOUSE_LEFT", MOUSE_LEFT }, { "MOUSE_RIGHT", MOUSE_RIGHT }, { "MOUSE_MIDDLE", MOUSE_MIDDLE },
        { "BLACK", BLACK }, { "DARK_BLUE", DARK_BLUE }, { "GREEN", GREEN }, { "CYAN", CYAN },
        { "RED", RED }, { "PURPLE", PURPLE }, { "ORANGE", ORANGE }, { "BROWN", BROWN }, { "BRIGHT", BRIGHT },
        { "DARK_GRAY", DARK_GRAY }, { "LIGHT_BLUE", LIGHT_BLUE }, { "LIGHT_GREEN", LIGHT_GREEN },
        { "LIGHT_CYAN", LIGHT_CYAN }, { "LIGHT_RED", LIGHT_RED }, { "LIGHT_PURPLE", LIGHT_PURPLE },
        { "YELLOW", YELLOW }, { "WHITE", WHITE },
    };
    for (size_t i = 0; i < sizeof(constants) / sizeof(constants[0]); i++) {
        aer_define_global(constants[i].name, aer_int(constants[i].value));
    }
    aer_define_global("PI", aer_float(AER_PI)); // half a turn, in radians
    srand(clkuptms()); // a different random() sequence every run
}

// code that switched to graphics (gopen) and didn't switch back gives the screen back
void aer_give_screen_back (void) {
    if (aer->graphics) {
        gfx_end();
        aer->graphics = false;
    }
}

// a program that ends (or crashes) in graphics mode gets the terminal back automatically
void aer_builtins_finish (void) {
    database_finish(); // databases the program left open are closed
    network_finish();  // ...and its TCP connections, and the ports it listened on
    jsdom_close();     // ...and the scripts of the page it read with domload
    dom_free();        // ...and the page itself
    // a program in the background never had the sound, the mouse or the screen (aer_front_only),
    // and they may be the program in front's right now: leave them be
    if (aer->background) {
        return;
    }
    mixer_stop_all(); // sounds from splay() stop with the program (their memory is about to go)
    mouse_stop();     // the mouse was the program's: the terminal's pointer takes it back at the prompt
    aer_give_screen_back();
}
