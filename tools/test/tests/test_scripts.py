"""A page's scripts in the graphical browser (packages/browsgui.aer, with sys/jsdom.c under it), and in the desktop's Browser.

A page with a script written in it, one with an address, a deferred one and an async one, a link that a script makes open a
menu, a form a script can stop, and a timer. Pages are only sent the scripts when they are switched on (Ctrl+E, for the page's
site: the choice is kept), so the test shows that first: nothing runs. Then the page's scripts tell the web server on this
computer what they do (a script can fetch a page, and the server writes down what it was asked for), and the picture in the menu
is seen on the screen when the menu opens. The console (Ctrl+K) shows what the scripts said."""

import http.server
import struct
import threading
import time
import zlib

from aeros import free_port

RED = (200, 30, 30)
ERROR_INK = (255, 130, 120)     # a console line that is a mistake (C_ERROR)
QUESTION = (0xFF, 0xD0, 0x80)   # the colour of aerOS's own question box

PAGE = b"""<html><head><title>Script test</title></head><body>
<script defer src="/defer.js"></script>
<script async src="/async.js"></script>
<form id="f" action="/search"><input id="q" name="q" size="20"><input type="submit" value="Go"></form>
<p><a href="#" id="t">Open menu</a></p>
<ul id="menu" style="display:none"><li><img src="/red.png" alt="red"></li></ul>
<script src="/app.js"></script>
<script>
var last = "";
var q = document.getElementById("q");
q.addEventListener("input", function () { last = q.value; });
document.getElementById("f").addEventListener("submit", function (e) {
    fetch("/ping/submit-" + last + "-" + q.value);
    if (q.value === "stop") { e.preventDefault(); }
});
document.getElementById("t").addEventListener("click", function (e) {
    e.preventDefault();
    var m = document.getElementById("menu");
    m.style.display = m.style.display === "none" ? "block" : "none";
    fetch("/ping/clicked");
});
console.log("hello from the page");
console.error("something went wrong");
fetch("/ping/inline-ran");
setTimeout(function () { fetch("/ping/timer"); }, 300);
</script></body></html>"""
SCRIPTS = {
    '/app.js': b'fetch("/ping/external-ran");',
    '/defer.js': b'fetch("/ping/defer-ran");',
    '/async.js': b'fetch("/ping/async-ran");',
}
SEARCH = b'<html><head><title>Searched</title></head><body><h1>Results</h1><script>fetch("/ping/second-page");</script></body></html>'


def make_png(width, height, colour):
    """A plain PNG of one colour."""
    rows = b''.join(b'\x00' + bytes(colour) * width for _ in range(height))

    def chunk(kind, data):
        body = kind + data
        return struct.pack('>I', len(data)) + body + struct.pack('>I', zlib.crc32(body))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def count_colour(shot, colour):
    """How many pixels of the screenshot are exactly this colour."""
    width, height, pixels = shot
    wanted = bytes(colour)
    return sum(1 for i in range(0, len(pixels), 3) if pixels[i:i + 3] == wanted)


def serve(asked):
    """A web server on this computer, for the page above: it writes down what it is asked for. Returns (server, port)."""
    picture = make_png(120, 60, RED)

    class Pages(http.server.BaseHTTPRequestHandler):
        protocol_version = 'HTTP/1.1'

        def do_GET(self):
            asked.append(self.path)
            kind = 'text/html'
            if self.path == '/red.png':
                body, kind = picture, 'image/png'
            elif self.path in SCRIPTS:
                body, kind = SCRIPTS[self.path], 'text/javascript'
            elif self.path.startswith('/search'):
                body = SEARCH
            elif self.path.startswith('/ping/'):
                body, kind = b'ok', 'text/plain'
            else:
                body = PAGE
            self.send_response(200)
            self.send_header('Content-Type', kind)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Connection', 'close')
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    port = free_port()
    server = http.server.ThreadingHTTPServer(('127.0.0.1', port), Pages)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, port


def test_browsgui_scripts(t):
    asked = []

    def wait(condition, what, seconds=40):
        for _ in range(int(seconds * 5)):
            if condition():
                return
            time.sleep(0.2)
        aeros.fail(what + f' (the server was asked for {asked})')

    def move_pointer(dx, dy):
        while dx or dy:
            step_x = max(-100, min(100, dx))
            step_y = max(-100, min(100, dy))
            aeros.mouse_move(step_x, step_y)
            dx -= step_x
            dy -= step_y
            time.sleep(0.05)
        time.sleep(0.4)

    def click():
        aeros.mouse_buttons(1)
        time.sleep(0.2)
        aeros.mouse_buttons(0)
        time.sleep(0.6)

    def answer_questions():
        # aerOS asks before a program changes files (to make the folder, then to write the file): yes to each
        wait(lambda: count_colour(aeros.screenshot('question'), QUESTION) > 0, "aerOS's question did not come up")
        for _ in range(4):
            if count_colour(aeros.screenshot('question'), QUESTION) == 0:
                break
            aeros.key('y')
            time.sleep(1.5)
        wait(lambda: count_colour(aeros.screenshot('question'), QUESTION) == 0, 'the question stayed')

    server, port = serve(asked)
    try:
        disk = t.disk(files=t.package('browsgui'))
        aeros = t.boot(graphics=True, network='user,model=e1000', disk=disk)
        aeros.first_login()
        aeros.run(f'fw web 10.0.2.2 {port}')
        before = aeros.prompts()
        aeros.ask(f'browsgui http://10.0.2.2:{port}/')
        wait(lambda: asked, 'the browser never asked for the page')
        time.sleep(3)

        # scripts are off to start with: nothing ran, and nothing was fetched for them
        if any(path.startswith('/ping') or path.endswith('.js') for path in asked):
            aeros.fail(f'a page\'s scripts ran with scripts switched off: {asked}')

        # Ctrl+E switches them on for this site (kept in a file, so aerOS asks) and the page is fetched again: its scripts run
        # (the ones with an address are fetched first), and the timer fires after a moment
        aeros.key('ctrl-e')
        answer_questions()
        wait(lambda: '/ping/external-ran' in asked, 'the script with an address did not run')
        wait(lambda: '/ping/inline-ran' in asked, 'the script in the page did not run')
        wait(lambda: '/ping/defer-ran' in asked, 'the deferred script did not run')
        wait(lambda: '/ping/async-ran' in asked, 'the async script did not run')
        wait(lambda: '/ping/timer' in asked, 'the timer did not fire')
        if '/red.png' in asked:
            aeros.fail('the picture in the hidden menu was fetched')

        # the order: the scripts in the page as they come, then the deferred one, then the async one (and the timer after all)
        order = [path for path in asked if path.startswith('/ping/')]
        wanted = ['/ping/external-ran', '/ping/inline-ran', '/ping/defer-ran', '/ping/async-ran', '/ping/timer']
        if [path for path in order if path in wanted] != wanted:
            aeros.fail(f'the scripts did not run in the order of a browser: {order}')

        # Ctrl+K: the console, with what the page said (the mistake is in its own colour); and shut again
        if count_colour(aeros.screenshot('console'), ERROR_INK) != 0:
            aeros.fail('the console was showing before it was asked for')
        aeros.key('ctrl-k')
        wait(lambda: count_colour(aeros.screenshot('console'), ERROR_INK) > 50, 'the console did not show the page\'s mistake')
        aeros.key('ctrl-k')
        wait(lambda: count_colour(aeros.screenshot('console'), ERROR_INK) == 0, 'the console did not close')

        # a click on the link: its script opens the menu (the picture in it is fetched and shown) and says so
        time.sleep(1)
        move_pointer(40 - 512, 100 - 384)
        click()
        wait(lambda: '/ping/clicked' in asked, 'the click did not reach the page\'s script')
        wait(lambda: '/red.png' in asked, 'the menu the script opened was not read again, with its picture')
        time.sleep(2)
        if count_colour(aeros.screenshot('menu'), RED) < 120 * 60 // 2:
            aeros.fail('the picture in the menu the script opened is not on the screen')

        # a box in the form: typing is told to the page (input), and Enter makes a submit that a script stops
        move_pointer(68 - 40, 66 - 100)
        click()
        aeros.type('stop\n')
        wait(lambda: '/ping/submit-stop-stop' in asked, 'the page was not told what was typed, or the form being sent')
        time.sleep(2)
        if any(path.startswith('/search') for path in asked):
            aeros.fail(f'the form was sent although its script stopped it: {asked}')

        # take that back, type something else: this time it goes
        aeros.type('\b\b\b\bok\n')
        wait(lambda: '/search?q=ok' in asked, 'the form was not sent when its script let it')
        wait(lambda: '/ping/second-page' in asked, 'the next page\'s scripts did not run')

        # the choice was kept for the site: leave the browser, and the next time it runs the scripts straight away
        aeros.key('esc')
        aeros.wait_prompt(before, 30, what='browsgui')
        aeros.cls()
        aeros.run('print(rdf("/apps/browsgui/scripts.txt"))')
        aeros.expect(f'10.0.2.2:{port}')
        before = aeros.prompts()
        ran = asked.count('/ping/inline-ran')
        aeros.ask(f'browsgui http://10.0.2.2:{port}/')
        wait(lambda: asked.count('/ping/inline-ran') > ran, 'the scripts did not run in a later session, though they were kept on')

        # Ctrl+E again: off for the site, kept as that
        ran = asked.count('/ping/inline-ran')
        time.sleep(2)
        aeros.key('ctrl-e')
        answer_questions()
        time.sleep(4)
        if asked.count('/ping/inline-ran') != ran:
            aeros.fail('the scripts ran after they were switched off')
        aeros.key('esc')
        aeros.wait_prompt(before, 30, what='browsgui')
        aeros.cls()
        aeros.run('print(len(rdf("/apps/browsgui/scripts.txt")))')
        aeros.expect('0')
    finally:
        server.shutdown()


def test_desktop_browser_scripts(t):
    asked = []

    def wait(condition, what, seconds=60):
        for _ in range(int(seconds * 5)):
            if condition():
                return
            time.sleep(0.2)
        aeros.fail(what + f' (the server was asked for {asked})')

    def move_pointer(dx, dy):
        while dx or dy:
            step_x = max(-100, min(100, dx))
            step_y = max(-100, min(100, dy))
            aeros.mouse_move(step_x, step_y)
            dx -= step_x
            dy -= step_y
            time.sleep(0.05)
        time.sleep(0.4)

    def click():
        aeros.mouse_buttons(1)
        time.sleep(0.2)
        aeros.mouse_buttons(0)
        time.sleep(0.6)

    def answer_questions():
        # aerOS asks before a program changes files: yes to each (A, always, once the desktop has been told it)
        for _ in range(6):
            if count_colour(aeros.screenshot('question'), QUESTION) == 0:
                time.sleep(1)
                if count_colour(aeros.screenshot('question'), QUESTION) == 0:
                    break
            aeros.key('y')
            time.sleep(1.5)

    server, port = serve(asked)
    try:
        disk = t.disk(files=t.package('desktop'))
        aeros = t.boot(graphics=True, network='user,model=e1000', disk=disk)
        aeros.first_login()
        aeros.run(f'fw web 10.0.2.2 {port}')
        aeros.ask('desktop')
        wait(lambda: count_colour(aeros.screenshot('desk'), QUESTION) > 0, "aerOS's question did not come up", 90)
        aeros.key('a')
        wait(lambda: count_colour(aeros.screenshot('desk'), QUESTION) == 0, 'the question stayed')
        time.sleep(1)
        aeros.key('tab')
        time.sleep(0.5)
        for _ in range(7):
            aeros.key('down')
        time.sleep(0.5)
        aeros.key('ret')
        time.sleep(1.5)
        aeros.type(f'http://10.0.2.2:{port}/\n')
        wait(lambda: asked, 'the Browser never fetched the page')
        time.sleep(3)
        if any(path.startswith('/ping') or path.endswith('.js') for path in asked):
            aeros.fail(f'a page\'s scripts ran in the Browser with scripts switched off: {asked}')

        # Ctrl+E: the scripts of the site run (the page is fetched again), in the order a browser has
        aeros.key('ctrl-e')
        answer_questions()
        wait(lambda: '/ping/timer' in asked, 'the page\'s scripts did not run in the desktop\'s Browser')
        order = [path for path in asked if path.startswith('/ping/')]
        wanted = ['/ping/external-ran', '/ping/inline-ran', '/ping/defer-ran', '/ping/async-ran', '/ping/timer']
        if [path for path in order if path in wanted] != wanted:
            aeros.fail(f'the scripts did not run in the order of a browser: {order}')

        # the console in the window
        aeros.key('ctrl-k')
        wait(lambda: count_colour(aeros.screenshot('console'), ERROR_INK) > 50, 'the console did not show the page\'s mistake')
        aeros.key('ctrl-k')
        wait(lambda: count_colour(aeros.screenshot('console'), ERROR_INK) == 0, 'the console did not close')

        # the window is at 150, 58: its inside starts 24 down, then a 40 high toolbar, and the link is a line down
        # (24 across, 8 down in the page, then the form's line and the link under it): a click on it opens the menu
        time.sleep(1)
        move_pointer(-512 + 150 + 40, -384 + 58 + 24 + 40 + 56)
        click()
        wait(lambda: '/ping/clicked' in asked, 'the click did not reach the page\'s script in the Browser')
        wait(lambda: '/red.png' in asked, 'the menu the script opened was not read again, with its picture')
    finally:
        server.shutdown()
