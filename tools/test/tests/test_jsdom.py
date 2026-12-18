"""A web page's scripts (sys/jsdom.c and dom_api.js: jsopen, jsexec, jsfire, jstick...), at the prompt.

A program loads a page with domload(), starts its engine, runs its scripts and checks what they did to the page:
the document and its elements, events (capture, bubbling, handlers written in the page, stopping them), timers, promises,
fetch and XMLHttpRequest against a web server on this computer, what the scripts ask of the browser (an address to go to,
a form to send), the page read again from the changed tree, a box the person typed in, and the limits that hold a
script in. The same document is tried on the computer this runs on, with the same C and JavaScript files and the address
sanitizer, while writing it: this checks it works in AerOS (32 bits, its own maths and memory)."""

import http.server
import threading

from aeros import free_port

PAGE = '''<!DOCTYPE html>
<html><head><title>Test &amp; page</title>
<script>
var ready = [];
document.addEventListener("DOMContentLoaded", function () { ready.push("dom " + document.readyState); });
window.addEventListener("load", function () { ready.push("load " + document.readyState); });
</script></head>
<body class="main">
<h1 id="title">Hello</h1>
<div id="outer" onclick="window.attr = (window.attr || 0) + 1"><p id="inner">Some <b id="bold">bold</b> text</p></div>
<ul id="list"><li>one</li><li class="x">two</li><li>three</li></ul>
<form id="f" action="/go" method="get"><input id="q" name="q" value="abc"><input type="checkbox" id="c" name="c">
<select id="s" name="s"><option value="a">A</option><option value="b" selected>B</option></select><button id="b">Go</button></form>
<a id="link" href="/other.html">a link</a>
<script>
document.getElementById("title").textContent = "Changed by script";
var li = document.createElement("li");
li.textContent = "four & more";
li.className = "x new";
document.getElementById("list").appendChild(li);
</script>
<script type="application/json">{"not": "javascript"}</script>
<script src="/external.js"></script>
</body></html>'''


def literal(text):
    """An AerLang string for this text."""
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def program(port):
    checks = [
        # (name, a JavaScript expression, what it comes to as text)
        ('title from the page', 'document.title', 'Test & page'),
        ('a script changed text', 'document.getElementById("title").textContent', 'Changed by script'),
        ('a script made an element', 'document.getElementById("list").innerHTML', '<li>one</li><li class="x">two</li><li>three</li><li class="x new">four &amp; more</li>'),
        ('the scripts that are JavaScript', 'document.scripts.length + " " + (window.ready === undefined)', '4 false'),
        ('ready state events', 'ready.join(", ")', 'dom interactive, load complete'),
        ('selectors', 'document.querySelectorAll("li.x").length + " " + document.querySelector("ul > li:last-child").textContent + " " + document.querySelectorAll("li:not(.x)").length', '2 four & more 2'),
        ('form values', 'document.getElementById("q").value + document.getElementById("c").checked + document.getElementById("s").value + document.forms[0].elements.length', 'abcfalseb4'),
        ('location', 'location.pathname + " " + location.hostname', '/dir/page.html example.test'),
        ('classList and style',
         'var t = document.getElementById("title"); t.classList.add("a", "b"); t.classList.toggle("a"); t.style.color = "red"; t.className + "|" + t.getAttribute("style")', 'b|color: red;'),
        ('events: capture, target, bubble, handler written in the page, stopping',
         'var o = []; var outer = document.getElementById("outer"); outer.addEventListener("click", function () { o.push("capture"); }, true);'
         ' outer.addEventListener("click", function () { o.push("bubble"); }); document.getElementById("bold").addEventListener("click", function (e) { o.push("target"); });'
         ' document.getElementById("bold").click(); o.join(",") + " " + window.attr', 'capture,target,bubble 1'),
        ('stopPropagation and preventDefault',
         'var n = 0; var p = document.getElementById("inner"); p.addEventListener("click", function (e) { e.stopPropagation(); e.preventDefault(); n++; });'
         ' var e = new Event("click", { bubbles: true, cancelable: true }); var result = p.dispatchEvent(e); n + " " + result + " " + window.attr', '1 false 1'),
        ('promises run after, in order',
         'var seen = []; Promise.resolve(1).then(function (v) { seen.push("a" + v); return v + 1; }).then(function (v) { seen.push("b" + v); }); seen.push("sync"); seen.join()', 'sync'),
        ('promises done', 'seen.join()', 'sync,a1,b2'),
        ('a node not in the page can be built and searched',
         'var d = document.createElement("div"); d.innerHTML = "<p class=\'a\'>x</p><p>y</p>"; d.children.length + d.querySelector(".a").outerHTML', '2<p class="a">x</p>'),
        ('URL and its dots', 'new URL("../up?a=1#h", "http://e.com/x/y/z").href', 'http://e.com/x/up?a=1#h'),
    ]
    lines = ['''# made by tools/test/tests/test_jsdom.py
let failures = 0

func check(name, got, wanted)
    if got == wanted then
        print("PASS " + name)
    else
        print("FAIL " + name + ": got " + got + ", wanted " + wanted)
        failures = failures + 1
    end
end

func has(requests, kind, first)
    # is there a request of this kind, with this first part, in the list
    for each in requests do
        if each[0] == kind and each[1] == first then return true end
    end
    return false
end

let colours = [1, 2, 3, 4, 5, 6]
let address = "http://example.test/dir/page.html"
domload(%s)
check("the engine starts", str(jsopen(address, 1000, 700)), "true")
let scripts = jsscripts()
check("scripts found", str(len(scripts)), "3")
for script in scripts do
    if script[1] == nil then
        let said = jsexec(script[2], "page script", script[0])
        if said != "" then
            print("FAIL a page script: " + said)
            failures = failures + 1
        end
    end
end
check("an external script is listed", scripts[2][1], "/external.js")
jsready()
let before = domversion()
''' % literal(PAGE)]
    for name, expression, wanted in checks:
        lines.append(f'check({literal(name)}, jseval({literal(expression)}), {literal(wanted)})')

    lines.append('''
# the page, read again from the changed tree
let page = domread(address, [], colours, true)
let words = ""
for atom in page[2] do
    if atom[0] == "w" then words = words + atom[1] + " " end
end
check("the page read from the changed tree", words, "Changed by script Some bold text one two three four & more a link ")
check("a word has the number of its element", str(page[2][2][7] > 0), "true")
check("links have element numbers", str(len(page[7])) + " " + str(page[7][0] > 0), "1 true")
check("fields have element numbers", str(len(page[6])) + " " + str(page[6][0][9] > 0), "4 true")
let version = domversion()
check("the tree changed", str(version != before), "true")

# hiding something with a script takes it off the page
jseval("document.getElementById('list').style.display = 'none'")
words = ""
for atom in domread(address, [], colours)[2] do
    if atom[0] == "w" then words = words + atom[1] + " " end
end
check("what a script hid is gone", words, "Changed by script Some bold text a link ")

# a click the browser passes on: the word's element, a script changes the page
jseval("document.getElementById('link').addEventListener('click', function (e) { e.preventDefault(); document.getElementById('title').textContent = 'clicked'; })")
let link_node = page[7][0]
check("a click is stopped by a script", str(jsfire(link_node, "click", "{\\"clientX\\": 5}")), "false")
check("and it changed the page", jseval("document.getElementById('title').textContent"), "clicked")

# a box the person typed in
let box = page[6][0][9]
jssync(box, "typed by hand", nil)
check("typed text reaches the page", jseval("document.getElementById('q').value"), "typed by hand")
let tick_box = page[6][1][9]
jssync(tick_box, nil, true)
check("a tick reaches the page", jseval("document.getElementById('c').checked"), "true")
jssync(page[6][2][9], "a", nil)
check("a choice reaches the page", jseval("document.getElementById('s').value"), "a")

# what the page asks of the browser
jseval("location.href = 'http://example.test/elsewhere'; document.getElementById('f').submit(); console.log('hello', 1 + 1); console.error('bad')")
let asked = jspending()
check("it asked to go somewhere", str(has(asked, "navigate", "http://example.test/elsewhere")), "true")
check("it asked to send the form", str(has(asked, "submit", str(jseval("document.getElementById('f').__id")))), "true")
check("the console is said", str(has(asked, "log", "log")) + str(has(asked, "log", "error")), "truetrue")

# timers
jseval("var fired = []; setTimeout(function () { fired.push('late'); }, 80); setTimeout(function () { fired.push('soon'); }, 0); var every = setInterval(function () { fired.push('tick'); if (fired.length > 4) clearInterval(every); }, 10);")
let next = jstick()
sleep(300)
next = jstick()
sleep(100)
jstick()
check("timers fire in order", jseval("fired.slice(0, 2).join() + ' ' + (fired.indexOf('late') > 1)"), "soon,tick true")

# the limits: a script that never ends, and one that takes all the memory
let said = jsexec("while (true) { }", "forever", 0)
check("a loop that never ends is stopped", str(find(said, "too long") >= 0), "true")
said = jsexec("var s = 'x'; for (;;) { s += s; }", "memory", 0)
check("a script that takes all the memory is stopped", str(find(said, "memory") >= 0), "true")
said = jsexec("function f() { return f() } f()", "recursion", 0)
check("recursion is stopped", str(find(said, "stack") >= 0), "true")
check("and the page still works", jseval("document.getElementById('title').textContent"), "clicked")
said = jsexec("this is not javascript", "mistake", 0)
check("a mistake in a script is said", str(len(said) > 0), "true")
said = jsexec("nothere()", "missing", 0)
check("and the next script runs", jsexec("window.after = 5", "next", 0) + jseval("after"), "5")

jsclose()
domfree()
if failures == 0 then
    print("ALL PASSED")
end
''')
    return '\n'.join(lines)


def test_jsdom(t):
    asked = []

    class Pages(http.server.BaseHTTPRequestHandler):
        protocol_version = 'HTTP/1.1'

        def do_GET(self):
            asked.append(self.path)
            body = b'{"answer": 42, "list": [1, 2, 3]}'
            self.send_response(200)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Connection', 'close')
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    port = free_port()
    server = http.server.ThreadingHTTPServer(('127.0.0.1', port), Pages)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        source = program(port)
        # fetch and XMLHttpRequest: a page's scripts get pages from a site the firewall allows, and the answer comes after
        source = source.replace('jsclose()\ndomfree()', f'''jseval("var got = []; fetch('http://10.0.2.2:{port}/data.json').then(function (r) {{ return r.json(); }}).then(function (j) {{ got.push('fetch ' + j.answer + ' ' + j.list.length); }}); var x = new XMLHttpRequest(); x.open('GET', 'http://10.0.2.2:{port}/data.json'); x.onload = function () {{ got.push('xhr ' + x.status + ' ' + x.responseText.length); }}; x.send();")
sleep(200)
jstick()
sleep(100)
jstick()
check("fetch and XMLHttpRequest", jseval("got.join(', ')"), "fetch 42 3, xhr 200 33")
jseval("fetch('http://10.0.2.2:1/nothing').then(null, function (e) {{ got.push('refused'); }})")
jstick()
check("a site the firewall blocks is refused, and asked for", jseval("got[got.length - 1]") + str(has(jspending(), "blocked", "10.0.2.2")), "refusedtrue")
jsclose()
domfree()''')
        path = t.path('jsdom.aer')
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(source)
        disk = t.disk(files={'/bin/jsdom.aer': path})
        aeros = t.boot(disk=disk, network='user,model=e1000')
        aeros.first_login()
        aeros.run(f'fw web 10.0.2.2 {port}')
        aeros.cls()
        aeros.run('jsdom', timeout=300)
        printed = aeros.serial()
        failures = [line for line in printed.split('\n') if line.startswith('FAIL')]
        if failures or 'ALL PASSED' not in printed:
            aeros.fail('the page engine did not do what it should:\n' + '\n'.join(failures) + '\n' + printed[-1800:])
        if '/data.json' not in asked:
            aeros.fail(f'the page never fetched from the server: {asked}')
    finally:
        server.shutdown()
