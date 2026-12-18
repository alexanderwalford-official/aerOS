# The network

AerOS can send short messages to other computers, and get them back, but only to computers
you have allowed, and never in a form anyone else can read. It can also fetch web pages
(plain `http://`), again only from computers you have allowed.

## The firewall blocks everything

The firewall is always on, and starts with nothing allowed: AerOS sends nothing, and throws
away everything that arrives. You open it one computer and one port at a time:

```
fw allow 10.0.2.2 5000       allow 10.0.2.2 on port 5000
fw allow example.com 5000    or a computer by its name
fw                           what is allowed
fw del 1                     block the first one again
fw reset                     remove them all (it asks first)
```

`fw allow` asks for a password. The other computer must use the same one: every message is
sealed with it (AES-256 encryption, and a tag that proves who sealed it and that it wasn't
changed). A message that arrives from an allowed computer but isn't sealed with the right
password is thrown away unread.

## Sending and receiving

```
msg 10.0.2.2 5000 hello      send a message
lsn 5000                     show messages as they arrive, until Esc
net                          the card, the address, and what was sent and kept out
```

`net` also says where the last blocked packet came from, which helps when working out what to
allow. In AerLang:

```
nsend("10.0.2.2", 5000, "hello")      # true if it was sent
let reply = nrecv(5000, 2000)         # wait up to 2 seconds: the message, or nil
```

## The other end

On another computer, `tools/aernet.py` from the AerOS source talks the same way:

```
python3 aernet.py listen 5000 --echo
python3 aernet.py send 127.0.0.1 5001 hello
```

In QEMU (`make run`), the computer QEMU runs on is `10.0.2.2`, and its port 5001 is passed on
to AerOS's port 5000.

## The address

AerOS doesn't ask the network for an address (that would mean sending something before
anything is allowed). It uses QEMU's usual one, 10.0.2.15, until you set another:

```
net ip 192.168.1.50/24 192.168.1.1 192.168.1.1     address, gateway, DNS server
```

## What isn't sealed

- **Finding a neighbour (ARP):** before sending, AerOS asks which network card has an address.
  That carries addresses only, never a message.
- **Looking up a name (DNS):** `fw allow example.com 5000` (or `fw web example.com`) asks the DNS server for the address
  once, when the rule is made, because DNS can't be encrypted. Nothing else uses DNS.
- **Web pages:** everything `get` and `httpget` send and receive is plain text, as the web is
  without HTTPS.

## Web pages

A web server knows nothing of seals, so it gets a different kind of rule, a web rule, with no
password:

```
fw web example.com                     allow fetching pages from example.com (port 80)
fw web example.com 443                and https:// pages from it (port 443)
fw web 10.0.2.2 8080                   or from an address, on another port
get http://example.com/                show a page
get https://example.com/               show an https page (encrypted)
get http://example.com/notes.txt n.txt save one in a file
```

`get` says how it went first: `200 OK, 1256 bytes, text/html` (200 is "here it is", 404 "no
such page"). A page that has moved is followed to its new address, if a web rule allows that
too. From a program, `httpget(url)` gives back the page's text, or nil.

`https://` pages are encrypted, and AerOS checks the site's certificate: it must come from one of
the authorities AerOS has built in, be in date (so the clock must be right), and be for that
name. If not, you get no page, and `get` says why. (TLS 1.2 only; see NETWORK.md.) Each of
`http://` and `https://` needs its own web rule, as they use different ports, and a redirect
from one to the other needs the rule for where it goes.

`http://` pages aren't sealed: anything fetched can be read, or changed, on the way. That's fine for
public pages, and for files that are checked once they arrive, but don't fetch anything private
that way: use https. A web rule only allows fetching pages, never sealed messages, and a rule with a
password never allows web pages: the two kinds don't stand in for each other.

### Browsing

The `browser` package (`pkg install browser`) shows web pages as text, a screen at a time:

```
fw web frogfind.com                    once, to allow it
browser frogfind.com                   open a page
```

Under each page, type a link's number to follow it, Enter for more of the page, `u` to go
back up, `b` for the page before, `g` and an address to go there, `s` and some words to search
the web, and `q` to quit. Pictures are numbered too: typing one's number shows it on the
graphics screen (BMP, PNG, GIF and JPEG). It opens `http://` and `https://` pages (the web
rule needs port 443 for https: `fw web example.com 443`), and each site needs its own web rule.
FrogFind is a good start: it turns modern sites into simple pages on its own `http://` address,
so they need no rules of their own.

On a graphics screen (start AerOS from its CD), `browsgui` (`pkg install browsgui`) is the
same browser with a mouse, a dark toolbar like the desktop's, and more besides: Back and Forward,
a padlock for https, a star to bookmark a page (the start page lists them), larger text, Find
(Ctrl+F), the page's source (Ctrl+U) and the mouse wheel. Words typed in the address bar are searched
for with DuckDuckGo (start them with `ff` to use FrogFind), and its results go straight to the real
sites. Right-click a link to open it, copy it or download it. It is the same browser with a mouse: pages are drawn with big headings, bold words, blue underlined links,
bullet lists and their pictures in place among the words. Click a link, the Back, Reload and Home
buttons, or the address bar (type an address, or some words to search for, and press Enter);
scroll with the arrow keys, Page Up and Down, or the bar down the right edge; Backspace goes back
and Esc quits. The boxes and buttons on a page work: click a search box, type, and press Enter (or
click its button); tick boxes and round choices are clicked, and a list shows its next choice each
click. A form is sent as a GET (the answers go on the end of the address, `?q=hello+world`), which is
what search boxes use; a form that needs POST says so and isn't sent.

Right-click a picture for a menu: **Save picture** (to the folder you started the browser from, named
after the picture, like `cat3fa2.jpg`; AerOS asks first, as it does before any program changes
files), **Open picture** (on a page of its own) and **Copy address**. A click anywhere else, or Esc,
closes the menu. There is no JavaScript or style sheets, and the pictures (the first 8 on a page)
come from sites that need their own web rules too. When a page or its pictures are blocked, a
yellow strip along the bottom offers to allow the site: click it (or press A), and AerOS asks
you (Y or N) before it makes the rule, the same as `fw web <site> <port>` would. Say N, and
nothing changes.

## A web server

AerOS can serve web pages too: other computers connect to it. Nothing can, until you allow it
with a serve rule, for one of AerOS's own ports:

```
pkg install webserve                   once, to get it
fw serve 8080                          anyone may connect to AerOS's port 8080
fw serve 8080 10.0.2.2                 or only that computer may
bg webserve 8080 /docs/                serve the manual, in the background
```

Then `http://<AerOS's address>:8080/` in a browser shows it. In QEMU started with `make run`,
port 8080 on your computer is passed through to AerOS's, so it is `http://localhost:8080/`
there. Each visit
shows up at the prompt: `[webserve] GET /index.md 200`. `/` shows `index.html`, or a list of the
files if there isn't one. `stop` stops it, and `fw del` shuts the port again at once.

`webserve` is an ordinary AerLang program, a package (`pkg install webserve` gets it):
read `/apps/webserve.aer` to see how a web server
works, or make your own with `tcplisten`, `tcpaccept`, `tcprecv`, `tcpsend` and `tcpclose`. It
reads the folder like any program: AerOS's own folders freely, yours only where you allow it.
What it sends isn't sealed, so don't serve anything private.

## What it can't do (yet)

No HTTPS (so `https://` addresses don't work: try the `http://` one), no IPv6, and a sealed
message must fit in one packet: 1428 bytes. The
biggest page `get` will fetch is 16 MB. The card is an Intel e1000 (QEMU's own). In
VirtualBox, set the network adapter type to Intel PRO/1000 MT Desktop: its usual PCnet-FAST
III has no driver in AerOS.

See also: [Accounts and encryption](security.md), [Ask AerOS why](why.md).
