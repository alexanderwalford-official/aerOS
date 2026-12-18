"""The page reader in C (sys/dom.c and dom_read.c, through AerLang's domload and domread) against
the one the browsers had in AerLang (read_html), which is kept as it was in files/aer_reader.aer.

They are meant to read a page the same way: the same atoms (words, breaks, links, pictures...), the same
links, pictures, forms and boxes. A program made of the AerLang reader's code and a driver reads each page
both ways at the prompt and says whether the two agree, and how long each took on a big page."""

import re

# the pages: each is HTML that is well formed (the AerLang reader doesn't try to mend a mess, and the C
# one does, so only on a page that is in order are the two bound to agree)
PAGES = {
    'basics': (
        '<!DOCTYPE html><html lang="en"><head><title>My &amp; page</title><meta charset="utf-8">'
        '<style>p { color: red } /* <b> */</style><script>var x = "<b>"; if (a < b) { x = 1 }</script></head>\n'
        '<body class="x"><h1>Main heading</h1><p>Some <b>bold</b> and <i>italic</i> text with&nbsp;a non-breaking '
        'space, &lt;tags&gt; &amp; &#65;&#x42; &eacute;&hellip; &unknown; done.</p>\n'
        '<h2>Second</h2><h3>Third</h3><h6>Sixth</h6>\n'
        '<p>A<br>line<br/>break and <code>code</code> and <tt>tt</tt> and <kbd>Ctrl</kbd>.</p><hr>\n'
        '<blockquote>Quoted <b>text</b> <blockquote>and again</blockquote></blockquote></body></html>'),
    'lists': (
        '<ul><li>one<li>two with <a href="/two">a link</a><ul><li>inner</li><li>inner two</li></ul></li>'
        '<li>three</li></ul>\n<ol><li>first</li><li>second<ol><li>nested</li></ol></li><li>third</li></ol>\n'
        '<p>after</p><dl><dt>Term</dt><dd>Meaning of it</dd></dl>'),
    'links': (
        '<main id="top"><p><a href="/rooted.html">rooted</a> <a href="rel.html">relative</a> '
        '<a href="http://other.org/abs">absolute</a> <a href="//cdn.example.com/x">protocol</a> '
        '<a href="?q=1">query</a> <a href="#part">same page</a> <a href="#">hash only</a> '
        '<a href="mailto:me@example.com">mail</a> <a href="javascript:void(0)">script</a> '
        '<a href="">empty</a> <a name="target">anchor</a> <a href="visited.html">visited</a> '
        '<a href="/dir2/other.html#frag">with fragment</a> '
        '<a href="https://duckduckgo.com/l/?uddg=https%3A%2F%2Fexample.com%2Fa%3Fb%3D1&amp;rut=abc">search result</a>'
        '</a></p><h2 id="part">A part</h2><div id="end">end</div></main>'),
    'base': (
        '<html><head><base href="http://elsewhere.org/folder/page.html"><title>Based</title></head>'
        '<body><a href="next.html">next</a> <a href="/root.html">root</a></body></html>'),
    'hidden': (
        '<p>shown</p><div hidden>no <b>no</b></div><p style="display:none">no <a href="/x">no</a></p>'
        '<div style="color: red; display: none"><div>nested <div>deeper</div></div> still hidden</div>'
        '<noscript>no script</noscript><svg width="10"><g><text>no</text></g></svg><template><p>t</p></template>'
        '<p>a<!-- a comment -->b <!-- another\nover two lines --> c</p><P CLASS=Up>Upper <B>case</B></P>'
        '<a HREF=/unquoted target=_blank>unquoted</a><p>end</p>'),
    'forms': (
        '<form action="/search" method="GET"><input type="text" name="q" size="30" placeholder="Search here">'
        '<input type=password name=pw><input type=hidden name=h value="secret">'
        '<input type=checkbox name=c value=yes checked> <input type=checkbox name=d>'
        '<input type=radio name=r value=1> <input type=radio name=r value=2 checked>'
        '<input type=submit value="Go"><input type=submit><input type=button value="Nothing">'
        '<input type=reset value="Reset"><input type=image alt="Image button" name=im>'
        '<input type=search name=s><input type=email name=e size=abc><input type=file name=f>'
        '<textarea name=t cols=40>Some  text\nin it</textarea>'
        '<select name=pick><option value=a>Alpha</option><option>Beta  words</option><option value=c selected>Gamma</option></select>'
        '<select name=bare><option>One<option>Two<option selected>Three</select>'
        '<button type=submit name=b value=1>Press <b>me</b></button><button type=button>Does nothing</button>'
        '</form><input name=outside><form action="/post" method="POST"><input name=x><button>Send</button></form>'
        '<input type=checkbox name=loose>'),
    'pre': (
        '<p>before</p><pre>  indented line\n    more &lt;b&gt;\n\tTabbed\n\nafter a blank   line</pre>'
        '<pre><b>bold</b> start\n second</pre><p>after</p>'),
    'table': (
        '<table><tr><th>Name</th><th>Age</th></tr><tr><td>Al</td><td>30</td></tr>'
        '<tr><td>Bo <a href="/bo">link</a></td><td><b>41</b></td></tr></table><p>below</p>'),
    'pictures': (
        '<p><img src="/a.png" alt="A  picture"> <img src=b.png width=2> <img src="data:image/png;base64,xx">'
        '<a href="/l"><img src="/c.jpg" alt="in link"></a><img src=d.gif height="100px"><img src="/e.png" width="200" height="100">'
        '<img alt="no source"><img src="/f.png" width="3"></p>'),
    'letters': (
        '<p>It\u2019s \u201cquoted\u201d \u2014 dash \u2026 caf\u00e9 \u00dcn\u00efcode \u65e5\u672c\u8a9e ok \u20ac \u2122 \u00a9 '
        '\u00bb \u2603 and a \U0001F600 face, and \u00e0\u00e9\u00ee\u00f5\u00fc</p>'
        '<pre>caf\u00e9 \u201cx\u201d\n\u65e5\u672c</pre><title>T\u00edtulo</title>'),
    'plain': 'Just some plain text\n  with an indent &amp; an entity\nand a third line',
    'layout': (
        '<center>Centred <span>span</span><span>two</span> text</center><div>a<div>b</div>c</div>'
        '<section><header>head</header><nav>nav</nav><article>article</article><footer>foot</footer></section>'
        '<figure><figcaption>caption</figcaption></figure><p>x<span> y</span></p><aside>aside</aside>'),
    'entities': (
        '<p>AT&T &amp;lt; &#8217;quote&#8217; &#x2019; &#8220;x&#8221; &copy; 2026 a & b &nbsp;&nbsp;x &#160;y '
        '&bull; &middot; &raquo; &laquo; &rarr; &euro; &pound; &frac12; &szlig; &#233; &#1234; &#xZZ; &#; &</p>'),
}

def literal(text):
    """An AerLang string for this text: UTF-8 letters are written as chr() of each byte, which is how a
    program can have them without depending on how the file is read."""
    parts = []
    current = ''
    for byte in text.encode('utf-8'):
        if byte >= 128:
            if current:
                parts.append('"' + current + '"')
                current = ''
            parts.append(f'chr({byte})')
            continue
        char = chr(byte)
        current += {'\\': '\\\\', '"': '\\"', '\n': '\\n', '\t': '\\t'}.get(char, char)
    if current or not parts:
        parts.append('"' + current + '"')
    return ' + '.join(parts)


def program(reader):
    """The AerLang program: the AerLang reader, and a driver that reads every page both ways."""
    driver = '''
# ---- the driver: read each page with read_html (AerLang) and with domload / domread (C), and compare
let failures = 0
let COLOURS = [1, 2, 3, 4, 5, 6]
C_TEXT = 1
C_LINK = 2
C_VISITED = 3
C_HEAD = 4
C_CODE = 5
C_QUOTE = 6
address = "http://site/dir/page.html"
visited = ["http://site/dir/visited.html"]

func first_difference(name, label, classic, fast)
    # the first place two lists differ
    let n = len(classic)
    if len(fast) < n then n = len(fast) end
    let k = 0
    while k < n and str(classic[k]) == str(fast[k]) do
        k = k + 1
    end
    print("FAIL " + name + ": " + label + " differ at " + str(k) + " (" + str(len(classic)) + " and " + str(len(fast)) + " long)")
    if k < len(classic) then print("  AerLang: " + str(classic[k])) end
    if k < len(fast) then print("  C:       " + str(fast[k])) end
end

func compare(name, html)
    read_html(html)
    let classic = [title, doc_base, atoms, links, imgs, forms, fields]
    domload(html)
    let fast = domread(address, visited, COLOURS)
    let labels = ["title", "base address", "atoms", "links", "pictures", "forms", "fields"]
    let same = true
    for i = 0 to 6 do
        if str(classic[i]) != str(fast[i]) then
            same = false
            if i >= 2 and i != 5 then
                first_difference(name, labels[i], classic[i], fast[i])
            else
                print("FAIL " + name + ": " + labels[i] + " differ: " + str(classic[i]) + " and " + str(fast[i]))
            end
        end
    end
    if same then
        print("PASS " + name + " (" + str(len(atoms)) + " atoms)")
    else
        failures = failures + 1
    end
end
'''
    for name, html in PAGES.items():
        driver += f'compare("{name}", {literal(html)})\n'
    driver += '''
# a big page: the same, and how long each takes
let big = "<html><head><title>Big</title></head><body>"
for i = 1 to 150 do
    big = big + "<p>Paragraph " + str(i) + " with <a href=\\"/page" + str(i) + ".html\\">a link</a>, <b>bold</b> and some more words in it.</p>\\n"
end
big = big + "</body></html>"
let started = time()
read_html(big)
let classic_ms = time() - started
let classic_atoms = atoms
started = time()
domload(big)
let page = domread(address, visited, COLOURS)
let fast_ms = time() - started
print("TIME " + str(len(big)) + " bytes: AerLang reader " + str(classic_ms) + " ms, C reader " + str(fast_ms) + " ms")
if str(classic_atoms) != str(page[2]) then
    print("FAIL the big page is read differently")
    failures = failures + 1
end
if fast_ms * 5 > classic_ms then
    print("FAIL the C reader is not at least 5 times faster")
    failures = failures + 1
end

# a mess: the C reader mends it (the AerLang one doesn't try), and nothing may stop it
let messy = [
    "<p>one<p>two<div>three</p></div></b></i>", "<b><i>x</b></i> y", "<a href=x>one <a href=y>two</a></a>",
    "<<<>>> a < b <c", "<!-- never ends", "<div class=\\"unterminated", "<script>var x = 1;",
    "<ul><li>a<li>b</ul><li>c", "<table><td>x<tr><td>y</table>", "</p></div></nope>text",
    "<select><option>a<optgroup><option>b</select>", "<textarea>never closes <b>", "<title>no end",
    "<input value='a' value=b x=1 y z=\\"2\\"/>", "<br></br></br>text", "<form><form><input></form></form>"
]
for each in messy do
    domload(each)
    let r = domread(address, visited, COLOURS)
    if r == nil then
        print("FAIL a messy page gave nothing: " + each)
        failures = failures + 1
    end
end
domload("<p>one<p>two<div>three</p></div>")
let words = ""
for atom in domread(address, visited, COLOURS)[2] do
    if atom[0] == "w" then words = words + atom[1] + " " end
end
if words != "one two three " then
    print("FAIL a mended page lost words: " + words)
    failures = failures + 1
end
let deep = ""
for i = 1 to 3000 do
    deep = deep + "<div><span>"
end
domload(deep + "bottom")
words = ""
for atom in domread(address, visited, COLOURS)[2] do
    if atom[0] == "w" then words = words + atom[1] end
end
if words != "bottom" then
    print("FAIL a page 6000 deep: " + words)
    failures = failures + 1
end
print("PASS messy pages")

# a page as big as the browsers read (400 KB)
let huge = big
for i = 1 to 5 do
    huge = huge + huge
end
started = time()
domload(huge)
let all = domread(address, visited, COLOURS)
print("TIME " + str(len(huge)) + " bytes: C reader " + str(time() - started) + " ms, " + str(len(all[2])) + " atoms")
domfree()

# bits and pieces: nothing loaded gives nil, and what is loaded can be read again, and forgotten
domfree()
if domread(address, visited, COLOURS) != nil then
    print("FAIL domread with nothing loaded")
    failures = failures + 1
end
if domload("<p>hello <b>there</b></p>") != 5 then
    print("FAIL domload counted the wrong number of nodes: " + str(domload("<p>hello <b>there</b></p>")))
    failures = failures + 1
end
let again = domread(address, visited, COLOURS)
if str(again[2]) != str(domread(address, visited, COLOURS)[2]) then
    print("FAIL reading twice gave two answers")
    failures = failures + 1
end
domfree()

if failures == 0 then
    print("ALL PASSED")
end
'''
    return '# made by tools/test/tests/test_dom.py: the AerLang reader, and a driver\n' + reader + driver


def test_dom(t):
    with open(t.repo('tools', 'test', 'files', 'aer_reader.aer'), encoding='utf-8') as f:
        source = f.read()
    path = t.path('domcmp.aer')
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(program(source))

    disk = t.disk(files={'/bin/domcmp.aer': path})
    aeros = t.boot(disk=disk, memory=512)
    aeros.first_login()
    aeros.cls()
    aeros.run('domcmp', timeout=900)
    printed = aeros.serial()
    failures = [line for line in printed.split('\n') if line.startswith('FAIL') or line.startswith('  AerLang') or line.startswith('  C:')]
    if failures or 'ALL PASSED' not in printed:
        aeros.fail('the readers disagree, or the program stopped:\n' + '\n'.join(failures) + '\n' + printed[-1500:])
    for timing in re.findall(r'TIME [^\n]*', printed):
        print('   ' + timing.strip())
