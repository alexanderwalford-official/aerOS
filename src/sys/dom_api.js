/*
    dom_api.js - what a web page's scripts see: window, document, elements, events, timers, fetch...

    The engine (mujs, ES5) starts each page with this file, linked into the kernel as data (see sys/jsdom.h). It is
    written in JavaScript so that what a script is given can be read as what it is: a node is an object holding a
    number (its id), and everything it can do is a call to a function on __d (sys/jsdom.c, which reads and changes the
    page's tree). What the page asks of the browser (an address to go to) is put in a queue with __d.request.

    Left out, because there is nothing to do it with: layout (sizes are 0), style sheets (an element's style is its
    style="..." setting only), cookies that are sent, POST, workers, WebSockets, local files.
*/
(function (global) {
var D = global.__d;
delete global.__d;

// ---- a few things ES5 doesn't have, that scripts use ----------------------------------------------------

function def (obj, name, getter, setter) {
    Object.defineProperty(obj, name, { get: getter, set: setter, configurable: true, enumerable: false });
}
function hide (obj, name, value) {
    Object.defineProperty(obj, name, { value: value, configurable: true, writable: true, enumerable: false });
}
function patch (obj, name, fn) {
    if (!obj[name]) { hide(obj, name, fn); }
}
function isArrayLike (x) {
    return x && typeof x === "object" && typeof x.length === "number";
}
function toArray (list) {
    var out = [];
    for (var i = 0; i < list.length; i++) { out.push(list[i]); }
    return out;
}

patch(Object, "assign", function (target) {
    for (var i = 1; i < arguments.length; i++) {
        var from = arguments[i];
        if (from != null) { for (var k in from) { if (Object.prototype.hasOwnProperty.call(from, k)) { target[k] = from[k]; } } }
    }
    return target;
});
patch(Object, "values", function (o) { return Object.keys(o).map(function (k) { return o[k]; }); });
patch(Object, "entries", function (o) { return Object.keys(o).map(function (k) { return [k, o[k]]; }); });
patch(Array, "from", function (x, map) {
    var out = isArrayLike(x) ? toArray(x) : [];
    return map ? out.map(map) : out;
});
patch(Array, "of", function () { return toArray(arguments); });
patch(Array.prototype, "includes", function (x) { return this.indexOf(x) !== -1; });
patch(Array.prototype, "find", function (f, t) { for (var i = 0; i < this.length; i++) { if (f.call(t, this[i], i, this)) { return this[i]; } } return undefined; });
patch(Array.prototype, "findIndex", function (f, t) { for (var i = 0; i < this.length; i++) { if (f.call(t, this[i], i, this)) { return i; } } return -1; });
patch(Array.prototype, "fill", function (v, a, b) {
    var n = this.length; a = a === undefined ? 0 : (a < 0 ? Math.max(n + a, 0) : a); b = b === undefined ? n : (b < 0 ? n + b : b);
    for (var i = a; i < b && i < n; i++) { this[i] = v; }
    return this;
});
patch(Array.prototype, "flat", function (depth) {
    var d = depth === undefined ? 1 : depth, out = [];
    (function walk (list, level) {
        for (var i = 0; i < list.length; i++) {
            if (Array.isArray(list[i]) && level < d) { walk(list[i], level + 1); } else { out.push(list[i]); }
        }
    })(this, 0);
    return out;
});
patch(String.prototype, "includes", function (s, i) { return this.indexOf(s, i || 0) !== -1; });
patch(String.prototype, "startsWith", function (s, i) { i = i || 0; return this.substr(i, s.length) === s; });
patch(String.prototype, "endsWith", function (s, end) { var e = end === undefined ? this.length : end; return e - s.length >= 0 && this.substr(e - s.length, s.length) === s; });
patch(String.prototype, "repeat", function (n) { var out = ""; for (var i = 0; i < n; i++) { out += this; } return out; });
patch(String.prototype, "padStart", function (n, p) { var s = String(this); p = p === undefined ? " " : String(p); while (s.length < n && p) { s = p + s; } return s.length > n ? s.slice(s.length - n) : s; });
patch(String.prototype, "padEnd", function (n, p) { var s = String(this); p = p === undefined ? " " : String(p); while (s.length < n && p) { s = s + p; } return s.slice(0, Math.max(n, 0) || s.length); });
patch(String.prototype, "trimStart", function () { return this.replace(/^\s+/, ""); });
patch(String.prototype, "trimEnd", function () { return this.replace(/\s+$/, ""); });
patch(String.prototype, "normalize", function () { return String(this); });
patch(String.prototype, "localeCompare", function (o) { return this < o ? -1 : (this > o ? 1 : 0); });
patch(Number, "isInteger", function (n) { return typeof n === "number" && isFinite(n) && Math.floor(n) === n; });
patch(Number, "isFinite", function (n) { return typeof n === "number" && isFinite(n); });
patch(Number, "isNaN", function (n) { return typeof n === "number" && n !== n; });
patch(Number, "parseFloat", parseFloat);
patch(Number, "parseInt", parseInt);
patch(Math, "sign", function (x) { return x > 0 ? 1 : (x < 0 ? -1 : 0); });
patch(Math, "trunc", function (x) { return x < 0 ? Math.ceil(x) : Math.floor(x); });
patch(Math, "log2", function (x) { return Math.log(x) / Math.LN2; });
patch(Math, "log10", function (x) { return Math.log(x) / Math.LN10; });
patch(Math, "hypot", function () { var s = 0; for (var i = 0; i < arguments.length; i++) { s += arguments[i] * arguments[i]; } return Math.sqrt(s); });
patch(Date, "now", function () { return new Date().getTime(); });

// Map and Set (by identity, with arrays: fine for the sizes a page uses)
function Map (init) {
    this._k = []; this._v = [];
    if (init) { for (var i = 0; i < init.length; i++) { this.set(init[i][0], init[i][1]); } }
}
Map.prototype.get = function (k) { var i = this._k.indexOf(k); return i < 0 ? undefined : this._v[i]; };
Map.prototype.set = function (k, v) { var i = this._k.indexOf(k); if (i < 0) { this._k.push(k); this._v.push(v); } else { this._v[i] = v; } return this; };
Map.prototype.has = function (k) { return this._k.indexOf(k) >= 0; };
Map.prototype["delete"] = function (k) { var i = this._k.indexOf(k); if (i < 0) { return false; } this._k.splice(i, 1); this._v.splice(i, 1); return true; };
Map.prototype.clear = function () { this._k = []; this._v = []; };
Map.prototype.forEach = function (f, t) { for (var i = 0; i < this._k.length; i++) { f.call(t, this._v[i], this._k[i], this); } };
Map.prototype.keys = function () { return this._k.slice(); };
Map.prototype.values = function () { return this._v.slice(); };
Map.prototype.entries = function () { return this._k.map(function (k, i) { return [k, this._v[i]]; }, this); };
def(Map.prototype, "size", function () { return this._k.length; });
function Set (init) { this._m = new Map(); if (init) { for (var i = 0; i < init.length; i++) { this.add(init[i]); } } }
Set.prototype.add = function (v) { this._m.set(v, v); return this; };
Set.prototype.has = function (v) { return this._m.has(v); };
Set.prototype["delete"] = function (v) { return this._m["delete"](v); };
Set.prototype.clear = function () { this._m.clear(); };
Set.prototype.forEach = function (f, t) { this._m.forEach(function (v) { f.call(t, v, v, this); }, this); };
Set.prototype.values = Set.prototype.keys = function () { return this._m.keys(); };
def(Set.prototype, "size", function () { return this._m.size; });
patch(global, "Map", Map);
patch(global, "Set", Set);
patch(global, "WeakMap", Map);
patch(global, "WeakSet", Set);

// ---- the console, and mistakes -----------------------------------------------------------------------

function show (v) {
    if (typeof v === "string") { return v; }
    if (v instanceof Error) { return String(v); }
    if (v && typeof v === "object") {
        try { return JSON.stringify(v); } catch (e) { return String(v); }
    }
    return String(v);
}
function say (level, args) {
    D.log(level, toArray(args).map(show).join(" "));
}
var counts = {}, clocks = {};
var consoleObject = {
    log: function () { say("log", arguments); },
    info: function () { say("info", arguments); },
    debug: function () { say("debug", arguments); },
    warn: function () { say("warn", arguments); },
    error: function () { say("error", arguments); },
    trace: function () { say("log", arguments); },
    dir: function () { say("log", arguments); },
    table: function () { say("log", arguments); },
    assert: function (c) { if (!c) { say("error", ["Assertion failed:"].concat(toArray(arguments).slice(1))); } },
    count: function (l) { l = l || "default"; counts[l] = (counts[l] || 0) + 1; say("log", [l + ": " + counts[l]]); },
    time: function (l) { clocks[l || "default"] = D.now(); },
    timeEnd: function (l) { l = l || "default"; say("log", [l + ": " + (D.now() - (clocks[l] || D.now())) + "ms"]); },
    group: function () {}, groupEnd: function () {}, groupCollapsed: function () {}, clear: function () {}
};
global.console = consoleObject;

// a mistake in something a script gave the page to run (a handler, a timer): said, and the page goes on
function report (e) {
    var words = e && e.stack ? String(e.stack).split("\n")[0] : String(e);
    D.log("error", "Uncaught " + (e && e.name && e.message !== undefined ? e.name + ": " + e.message : words));
}

// ---- promises and what runs after a script ---------------------------------------------------------------

var microtasks = [];
function later (f) { microtasks.push(f); }

function Promise (executor) {
    if (!(this instanceof Promise)) { throw new TypeError("Promise must be called with new"); }
    var self = this;
    hide(this, "_state", 0);       // 0 waiting, 1 kept, 2 broken
    hide(this, "_value", undefined);
    hide(this, "_then", []);
    function settle (state, value) {
        if (self._state !== 0) { return; }
        self._state = state; self._value = value;
        var waiting = self._then; self._then = [];
        for (var i = 0; i < waiting.length; i++) { run(waiting[i]); }
    }
    function resolve (x) {
        if (self._state !== 0) { return; }
        if (x === self) { return settle(2, new TypeError("A promise can't be kept with itself")); }
        if (x && (typeof x === "object" || typeof x === "function")) {
            var then;
            try { then = x.then; } catch (e) { return settle(2, e); }
            if (typeof then === "function") {
                var used = false;
                try {
                    then.call(x, function (y) { if (!used) { used = true; self._state = 0; resolve(y); } },
                                 function (r) { if (!used) { used = true; settle(2, r); } });
                } catch (e2) { if (!used) { used = true; settle(2, e2); } }
                return;
            }
        }
        settle(1, x);
    }
    function run (w) {
        later(function () {
            var callback = self._state === 1 ? w.ok : w.no;
            if (typeof callback !== "function") {
                if (self._state === 1) { w.resolve(self._value); } else { w.reject(self._value); }
                return;
            }
            var result;
            try { result = callback(self._value); } catch (e) { w.reject(e); return; }
            w.resolve(result);
        });
    }
    hide(this, "_run", run);
    try { executor(resolve, function (r) { settle(2, r); }); } catch (e) { settle(2, e); }
}
Promise.prototype.then = function (ok, no) {
    var self = this;
    return new Promise(function (resolve, reject) {
        var w = { ok: ok, no: no, resolve: resolve, reject: reject };
        if (self._state === 0) { self._then.push(w); } else { self._run(w); }
    });
};
Promise.prototype["catch"] = function (no) { return this.then(undefined, no); };
Promise.prototype["finally"] = function (f) {
    return this.then(function (v) { return Promise.resolve(f()).then(function () { return v; }); },
                     function (r) { return Promise.resolve(f()).then(function () { throw r; }); });
};
Promise.resolve = function (v) { return v instanceof Promise ? v : new Promise(function (r) { r(v); }); };
Promise.reject = function (r) { return new Promise(function (ok, no) { no(r); }); };
Promise.all = function (list) {
    return new Promise(function (resolve, reject) {
        var out = [], left = list.length;
        if (left === 0) { resolve(out); }
        list.forEach(function (p, i) {
            Promise.resolve(p).then(function (v) { out[i] = v; if (--left === 0) { resolve(out); } }, reject);
        });
    });
};
Promise.allSettled = function (list) {
    return Promise.all(list.map(function (p) {
        return Promise.resolve(p).then(function (v) { return { status: "fulfilled", value: v }; },
                                       function (r) { return { status: "rejected", reason: r }; });
    }));
};
Promise.race = function (list) {
    return new Promise(function (resolve, reject) { list.forEach(function (p) { Promise.resolve(p).then(resolve, reject); }); });
};
Promise.any = function (list) {
    return new Promise(function (resolve, reject) {
        var left = list.length;
        if (left === 0) { reject(new Error("All promises were rejected")); }
        list.forEach(function (p) { Promise.resolve(p).then(resolve, function () { if (--left === 0) { reject(new Error("All promises were rejected")); } }); });
    });
};
global.Promise = Promise;

// the engine calls this after anything runs: the promises that are ready, and what they started
global.__after = function () {
    var guard = 0;
    while (microtasks.length > 0 && guard++ < 20000) {
        var f = microtasks.shift();
        try { f(); } catch (e) { report(e); }
    }
};

// ---- addresses --------------------------------------------------------------------------------------

// the pieces of an address, or null
function splitURL (text) {
    var m = /^([A-Za-z][A-Za-z0-9+.\-]*:)(?:\/\/([^\/?#]*))?([^?#]*)(\?[^#]*)?(#.*)?$/.exec(text);
    if (!m) { return null; }
    var host = m[2] || "", userless = host.indexOf("@") >= 0 ? host.slice(host.indexOf("@") + 1) : host;
    var colon = userless.lastIndexOf(":");
    var hostname = colon >= 0 && userless.indexOf("]") < colon ? userless.slice(0, colon) : userless;
    var port = colon >= 0 && userless.indexOf("]") < colon ? userless.slice(colon + 1) : "";
    return { protocol: m[1].toLowerCase(), host: userless, hostname: hostname.toLowerCase(), port: port, pathname: m[3] || (m[2] !== undefined ? "/" : ""), search: m[4] || "", hash: m[5] || "" };
}

// the dots out of a path: /a/b/../c is /a/c
function cleanPath (path) {
    var out = [], parts = path.split("/");
    for (var i = 0; i < parts.length; i++) {
        if (parts[i] === "..") { if (out.length > 1) { out.pop(); } }
        else if (parts[i] !== ".") { out.push(parts[i]); }
    }
    var last = parts[parts.length - 1];
    if (last === "." || last === "..") { out.push(""); }
    return out.join("/");
}

// an address as a whole one, from where the page is: "a.html" on http://site/dir/b.html is http://site/dir/a.html
function resolveURL (text, base) {
    text = String(text).replace(/^\s+|\s+$/g, "");
    if (/^[A-Za-z][A-Za-z0-9+.\-]*:/.test(text)) {
        var p = splitURL(text);
        if (p && (p.protocol === "http:" || p.protocol === "https:")) { return p.protocol + "//" + p.host + cleanPath(p.pathname) + p.search + p.hash; }
        return text;
    }
    var b = splitURL(base || "");
    if (!b || !b.host) { return text; }
    var root = b.protocol + "//" + b.host;
    if (text.indexOf("//") === 0) { return b.protocol + text; }
    if (text.charAt(0) === "/") { return root + cleanPath(text); }
    if (text.charAt(0) === "?") { return root + b.pathname + text; }
    if (text.charAt(0) === "#") { return root + b.pathname + b.search + text; }
    if (text === "") { return root + b.pathname + b.search; }
    var dir = b.pathname.slice(0, b.pathname.lastIndexOf("/") + 1);
    return root + cleanPath(dir + text);
}

function URLSearchParams (init) {
    var list = [];
    hide(this, "_list", list);
    var self = this;
    if (typeof init === "string") {
        init.replace(/^\?/, "").split("&").forEach(function (pair) {
            if (!pair) { return; }
            var i = pair.indexOf("=");
            var k = i < 0 ? pair : pair.slice(0, i), v = i < 0 ? "" : pair.slice(i + 1);
            list.push([decodeURIComponent(k.replace(/\+/g, " ")), decodeURIComponent(v.replace(/\+/g, " "))]);
        });
    } else if (init && typeof init === "object") {
        Object.keys(init).forEach(function (k) { list.push([k, String(init[k])]); });
    }
    hide(this, "_owner", null);
    hide(this, "_changed", function () { if (self._owner) { self._owner._searchChanged(self.toString()); } });
}
URLSearchParams.prototype.append = function (k, v) { this._list.push([String(k), String(v)]); this._changed(); };
URLSearchParams.prototype.get = function (k) { for (var i = 0; i < this._list.length; i++) { if (this._list[i][0] === k) { return this._list[i][1]; } } return null; };
URLSearchParams.prototype.getAll = function (k) { return this._list.filter(function (p) { return p[0] === k; }).map(function (p) { return p[1]; }); };
URLSearchParams.prototype.has = function (k) { return this.get(k) !== null; };
URLSearchParams.prototype.set = function (k, v) {
    var done = false;
    this._list = this._list.filter(function (p) { if (p[0] !== k) { return true; } if (done) { return false; } p[1] = String(v); done = true; return true; });
    if (!done) { this._list.push([String(k), String(v)]); }
    this._changed();
};
URLSearchParams.prototype["delete"] = function (k) { this._list = this._list.filter(function (p) { return p[0] !== k; }); this._changed(); };
URLSearchParams.prototype.forEach = function (f, t) { this._list.forEach(function (p) { f.call(t, p[1], p[0], this); }, this); };
URLSearchParams.prototype.keys = function () { return this._list.map(function (p) { return p[0]; }); };
URLSearchParams.prototype.values = function () { return this._list.map(function (p) { return p[1]; }); };
URLSearchParams.prototype.entries = function () { return this._list.map(function (p) { return [p[0], p[1]]; }); };
URLSearchParams.prototype.toString = function () {
    return this._list.map(function (p) { return encodeURIComponent(p[0]) + "=" + encodeURIComponent(p[1]); }).join("&");
};
global.URLSearchParams = URLSearchParams;

function URL (text, base) {
    var whole = resolveURL(text, base);
    var p = splitURL(whole);
    if (!p || !p.host && /^https?:/.test(p.protocol)) { throw new TypeError("Invalid URL: " + text); }
    this.protocol = p.protocol; this.host = p.host; this.hostname = p.hostname; this.port = p.port;
    this.pathname = p.pathname; this.search = p.search; this.hash = p.hash;
    this.username = ""; this.password = "";
    var self = this;
    var params = new URLSearchParams(p.search);
    params._owner = { _searchChanged: function (s) { self.search = s ? "?" + s : ""; } };
    hide(this, "searchParams", params);
}
def(URL.prototype, "origin", function () { return this.protocol + "//" + this.host; });
def(URL.prototype, "href", function () { return this.protocol + "//" + this.host + this.pathname + this.search + this.hash; });
URL.prototype.toString = function () { return this.href; };
URL.prototype.toJSON = URL.prototype.toString;
global.URL = URL;

// ---- nodes ------------------------------------------------------------------------------------------

var nodes = {};                // id -> the object a script holds for it (so a node is always the same object)
var documentObject, windowListeners = {};

function Node () { throw new TypeError("Illegal constructor"); }
function Element () { throw new TypeError("Illegal constructor"); }
function Text () { throw new TypeError("Illegal constructor"); }
function Document () { throw new TypeError("Illegal constructor"); }
function DocumentFragment () { throw new TypeError("Illegal constructor"); }
Element.prototype = Object.create(Node.prototype);
Text.prototype = Object.create(Node.prototype);
Document.prototype = Object.create(Node.prototype);
DocumentFragment.prototype = Object.create(Element.prototype);
Node.prototype.constructor = Node; Element.prototype.constructor = Element; Text.prototype.constructor = Text;
Document.prototype.constructor = Document; DocumentFragment.prototype.constructor = DocumentFragment;

// the object for a node's number (null for 0)
function wrap (id) {
    if (!id) { return null; }
    var n = nodes[id];
    if (n) { return n; }
    var type = D.type(id);
    var proto = type === 1 ? (D.tag(id) === "x-fragment" ? DocumentFragment.prototype : Element.prototype) : (type === 3 ? Text.prototype : Document.prototype);
    n = Object.create(proto);
    hide(n, "__id", id);
    nodes[id] = n;
    return n;
}
function idOf (node) {
    if (!node || typeof node.__id !== "number") { throw new TypeError("Not a node"); }
    return node.__id;
}
function nodeList (ids) {
    var out = [];
    for (var i = 0; i < ids.length; i++) { out.push(wrap(ids[i])); }
    hide(out, "item", function (i) { return this[i] || null; });
    return out;
}
function children (id) {
    var out = [];
    for (var c = D.first(id); c; c = D.next(c)) { out.push(c); }
    return out;
}
function elementChildren (id) {
    return children(id).filter(function (c) { return D.type(c) === 1; });
}

var NODE_TYPE = { 1: "ELEMENT", 3: "TEXT", 9: "DOCUMENT" };
def(Node.prototype, "nodeType", function () { var t = D.type(this.__id); return this instanceof DocumentFragment ? 11 : t; });
def(Node.prototype, "nodeName", function () {
    var t = D.type(this.__id);
    if (this instanceof DocumentFragment) { return "#document-fragment"; }
    return t === 1 ? D.tag(this.__id).toUpperCase() : (t === 3 ? "#text" : "#document");
});
def(Node.prototype, "nodeValue", function () { return D.type(this.__id) === 3 ? D.text(this.__id) : null; },
    function (v) { if (D.type(this.__id) === 3) { D.settext(this.__id, String(v)); } });
def(Node.prototype, "parentNode", function () { return wrap(D.parent(this.__id)); });
def(Node.prototype, "parentElement", function () { var p = D.parent(this.__id); return p && D.type(p) === 1 ? wrap(p) : null; });
def(Node.prototype, "childNodes", function () { return nodeList(children(this.__id)); });
def(Node.prototype, "firstChild", function () { return wrap(D.first(this.__id)); });
def(Node.prototype, "lastChild", function () { return wrap(D.last(this.__id)); });
def(Node.prototype, "nextSibling", function () { return wrap(D.next(this.__id)); });
def(Node.prototype, "previousSibling", function () { return wrap(D.prev(this.__id)); });
def(Node.prototype, "children", function () { return nodeList(elementChildren(this.__id)); });
def(Node.prototype, "childElementCount", function () { return elementChildren(this.__id).length; });
def(Node.prototype, "firstElementChild", function () { return wrap(elementChildren(this.__id)[0]); });
def(Node.prototype, "lastElementChild", function () { var c = elementChildren(this.__id); return wrap(c[c.length - 1]); });
def(Node.prototype, "nextElementSibling", function () { var s = D.next(this.__id); while (s && D.type(s) !== 1) { s = D.next(s); } return wrap(s); });
def(Node.prototype, "previousElementSibling", function () { var s = D.prev(this.__id); while (s && D.type(s) !== 1) { s = D.prev(s); } return wrap(s); });
def(Node.prototype, "ownerDocument", function () { return this.__id === 1 ? null : documentObject; });
def(Node.prototype, "isConnected", function () { var n = this.__id; while (D.parent(n)) { n = D.parent(n); } return n === 1; });
def(Node.prototype, "baseURI", function () { return location.href; });
def(Node.prototype, "textContent", function () { return this.__id === 1 ? null : D.textcontent(this.__id); },
    function (v) { if (D.type(this.__id) === 3) { D.settext(this.__id, String(v)); } else { D.settextcontent(this.__id, v == null ? "" : String(v)); } });
def(Node.prototype, "data", function () { return this.nodeValue; }, function (v) { this.nodeValue = v; });
def(Node.prototype, "length", function () { return D.type(this.__id) === 3 ? D.text(this.__id).length : undefined; });

// a fragment's children are what goes in when it is put in: so it is emptied into the place
function takeIn (parentId, node, beforeId) {
    if (node instanceof DocumentFragment) {
        var kids = children(node.__id);
        for (var i = 0; i < kids.length; i++) { D.insert(parentId, kids[i], beforeId); }
        return;
    }
    if (typeof node === "string") { node = document.createTextNode(node); }
    if (!D.insert(parentId, idOf(node), beforeId)) { throw new Error("HierarchyRequestError: the node can't go there"); }
}
Node.prototype.appendChild = function (c) { takeIn(this.__id, c, 0); return c; };
Node.prototype.insertBefore = function (c, ref) {
    if (ref && D.parent(ref.__id) !== this.__id) { throw new Error("NotFoundError: the node before which the new node is to be inserted is not a child of this node"); }
    takeIn(this.__id, c, ref ? ref.__id : 0);
    return c;
};
Node.prototype.removeChild = function (c) {
    if (D.parent(idOf(c)) !== this.__id) { throw new Error("NotFoundError: the node to be removed is not a child of this node"); }
    D.remove(c.__id);
    return c;
};
Node.prototype.replaceChild = function (c, old) {
    this.insertBefore(c, old);
    this.removeChild(old);
    return old;
};
Node.prototype.cloneNode = function (deep) { return wrap(D.clone(this.__id, !!deep)); };
Node.prototype.hasChildNodes = function () { return D.first(this.__id) !== 0; };
Node.prototype.contains = function (other) {
    for (var n = other && other.__id; n; n = D.parent(n)) { if (n === this.__id) { return true; } }
    return false;
};
Node.prototype.isSameNode = function (o) { return this === o; };
Node.prototype.isEqualNode = function (o) { return this === o || (!!o && D.outer(this.__id) === D.outer(o.__id)); };
Node.prototype.getRootNode = function () { var n = this.__id; while (D.parent(n)) { n = D.parent(n); } return wrap(n); };
Node.prototype.normalize = function () {};
Node.prototype.compareDocumentPosition = function (o) {
    if (this === o) { return 0; }
    if (this.contains(o)) { return 20; }
    if (o.contains(this)) { return 10; }
    var all = documentObject.querySelectorAll("*"), a = all.indexOf(this), b = all.indexOf(o);
    return a < b ? 4 : 2;
};
Node.prototype.remove = function () { if (D.parent(this.__id)) { D.remove(this.__id); } };
function nodesFrom (args) {
    return toArray(args).map(function (x) { return typeof x === "object" && x !== null ? x : document.createTextNode(String(x)); });
}
Node.prototype.append = function () { var list = nodesFrom(arguments); for (var i = 0; i < list.length; i++) { this.appendChild(list[i]); } };
Node.prototype.prepend = function () {
    var list = nodesFrom(arguments), first = D.first(this.__id);
    for (var i = 0; i < list.length; i++) { takeIn(this.__id, list[i], first); }
};
Node.prototype.before = function () {
    var p = D.parent(this.__id), list = nodesFrom(arguments);
    if (p) { for (var i = 0; i < list.length; i++) { takeIn(p, list[i], this.__id); } }
};
Node.prototype.after = function () {
    var p = D.parent(this.__id), list = nodesFrom(arguments), next = D.next(this.__id);
    if (p) { for (var i = 0; i < list.length; i++) { takeIn(p, list[i], next); } }
};
Node.prototype.replaceWith = function () { this.before.apply(this, arguments); this.remove(); };
Node.prototype.replaceChildren = function () {
    D.settextcontent(this.__id, "");
    this.append.apply(this, arguments);
};
Node.ELEMENT_NODE = 1; Node.TEXT_NODE = 3; Node.COMMENT_NODE = 8; Node.DOCUMENT_NODE = 9; Node.DOCUMENT_FRAGMENT_NODE = 11;
Node.prototype.ELEMENT_NODE = 1; Node.prototype.TEXT_NODE = 3; Node.prototype.DOCUMENT_NODE = 9;

// ---- events -------------------------------------------------------------------------------------------

function Event (type, init) {
    hide(this, "_stop", false);
    hide(this, "_stopNow", false);
    this.type = String(type);
    this.target = null; this.currentTarget = null; this.srcElement = null;
    this.bubbles = !!(init && init.bubbles); this.cancelable = !!(init && init.cancelable);
    this.composed = false; this.defaultPrevented = false; this.isTrusted = false;
    this.eventPhase = 0; this.timeStamp = D.now();
    if (init) { for (var k in init) { this[k] = init[k]; } }
}
Event.prototype.preventDefault = function () { if (this.cancelable) { this.defaultPrevented = true; } this.returnValue = false; };
Event.prototype.stopPropagation = function () { this._stop = true; };
Event.prototype.stopImmediatePropagation = function () { this._stop = true; this._stopNow = true; };
Event.prototype.initEvent = function (type, bubbles, cancelable) { this.type = type; this.bubbles = !!bubbles; this.cancelable = !!cancelable; };
Event.prototype.composedPath = function () { return []; };
Event.NONE = 0; Event.CAPTURING_PHASE = 1; Event.AT_TARGET = 2; Event.BUBBLING_PHASE = 3;
function subEvent (name) {
    var C = function (type, init) { Event.call(this, type, init); };
    C.prototype = Object.create(Event.prototype);
    C.prototype.constructor = C;
    global[name] = C;
    return C;
}
["UIEvent", "MouseEvent", "KeyboardEvent", "FocusEvent", "InputEvent", "WheelEvent", "PointerEvent", "TouchEvent",
 "CustomEvent", "ErrorEvent", "HashChangeEvent", "PopStateEvent", "MessageEvent", "StorageEvent", "ProgressEvent"].forEach(subEvent);
global.Event = Event;
CustomEvent.prototype.initCustomEvent = function (type, bubbles, cancelable, detail) { this.initEvent(type, bubbles, cancelable); this.detail = detail; };

// listeners: kept on the thing they are for (hidden), by event type
function listenersOf (target, type, make) {
    if (!target.__ls) { if (!make) { return null; } hide(target, "__ls", {}); }
    var all = target.__ls;
    if (!all[type]) { if (!make) { return null; } all[type] = []; }
    return all[type];
}
function addListener (type, fn, options) {
    if (!fn) { return; }
    var capture = typeof options === "boolean" ? options : !!(options && options.capture);
    var once = !!(options && typeof options === "object" && options.once);
    var list = listenersOf(this, type, true);
    for (var i = 0; i < list.length; i++) { if (list[i].fn === fn && list[i].capture === capture) { return; } }
    list.push({ fn: fn, capture: capture, once: once });
}
function removeListener (type, fn, options) {
    var capture = typeof options === "boolean" ? options : !!(options && options.capture);
    var list = listenersOf(this, type, false);
    if (!list) { return; }
    for (var i = 0; i < list.length; i++) { if (list[i].fn === fn && list[i].capture === capture) { list.splice(i, 1); return; } }
}

// the code in an on... setting of an element (onclick="..."), made into a function once
function attributeHandler (node, type) {
    var code = D.attr(node.__id, "on" + type);
    if (code == null) { return null; }
    if (!node.__fns) { hide(node, "__fns", {}); }
    var cached = node.__fns[type];
    if (cached && cached.code === code) { return cached.fn; }
    var fn = null;
    try { fn = new Function("event", code); } catch (e) { report(e); }
    node.__fns[type] = { code: code, fn: fn };
    return fn;
}

// call what is listening on one thing, for one event, in one phase
function callOn (thing, event, capturing, atTarget) {
    event.currentTarget = thing;
    var list = listenersOf(thing, event.type, false);
    if (list) {
        list = list.slice();
        for (var i = 0; i < list.length && !event._stopNow; i++) {
            var l = list[i];
            if (capturing && !l.capture && !atTarget) { continue; }
            if (!capturing && l.capture && !atTarget) { continue; }
            if (l.once) { removeListener.call(thing, event.type, l.fn, l.capture); }
            try {
                if (typeof l.fn === "function") { l.fn.call(thing, event); }
                else if (l.fn && typeof l.fn.handleEvent === "function") { l.fn.handleEvent(event); }
            } catch (e) { report(e); }
        }
    }
    if (!capturing || atTarget) {
        var handler = thing === global ? global["on" + event.type] : (thing["on" + event.type] || (thing.__id ? attributeHandler(thing, event.type) : null));
        if (typeof handler === "function" && !event._stopNow) {
            try {
                var answer = handler.call(thing, event);
                if (answer === false) { event.preventDefault(); }
            } catch (e) { report(e); }
        }
    }
}

// do an event to a target: down the nodes it is in (for the listeners that asked to be first), then back up
function dispatch (target, event) {
    var path = [];
    for (var n = target; n; ) {
        path.push(n);
        var p = n.__id ? D.parent(n.__id) : 0;
        n = p ? wrap(p) : (n === documentObject ? global : null);
    }
    event.target = target; event.srcElement = target;
    event.eventPhase = 1;
    for (var i = path.length - 1; i > 0 && !event._stop; i--) { callOn(path[i], event, true, false); }
    event.eventPhase = 2;
    if (!event._stop) { callOn(target, event, false, true); }
    event.eventPhase = 3;
    for (var j = 1; j < path.length && event.bubbles && !event._stop; j++) { callOn(path[j], event, false, false); }
    event.eventPhase = 0; event.currentTarget = null;
    return !event.defaultPrevented;
}

Node.prototype.addEventListener = addListener;
Node.prototype.removeEventListener = removeListener;
Node.prototype.dispatchEvent = function (event) { return dispatch(this, event); };
global.addEventListener = addListener;
global.removeEventListener = removeListener;
global.dispatchEvent = function (event) { return dispatch(global, event); };

var NO_BUBBLE = { focus: 1, blur: 1, load: 1, unload: 1, mouseenter: 1, mouseleave: 1, scroll: 0, error: 1, DOMContentLoaded: 0 };
var KINDS = { click: "MouseEvent", dblclick: "MouseEvent", mousedown: "MouseEvent", mouseup: "MouseEvent", mousemove: "MouseEvent",
              mouseover: "MouseEvent", mouseout: "MouseEvent", contextmenu: "MouseEvent", keydown: "KeyboardEvent", keyup: "KeyboardEvent",
              keypress: "KeyboardEvent", focus: "FocusEvent", blur: "FocusEvent", focusin: "FocusEvent", focusout: "FocusEvent",
              input: "InputEvent", wheel: "WheelEvent" };

// what the browser calls when a person does something (jsdom_fire): the number of the node (0 for the window), the kind of
// event, and more about it as JSON. True unless a script stopped what would come of it
global.__fire = function (id, type, settings) {
    var target = id === 0 ? global : wrap(id);
    if (!target) { return true; }
    var C = global[KINDS[type] || "Event"] || Event;
    var event = new C(type, { bubbles: !NO_BUBBLE[type], cancelable: true });
    event.isTrusted = true;
    if (settings) { try { var more = JSON.parse(settings); for (var k in more) { event[k] = more[k]; } } catch (e) { report(e); } }
    if (event.key !== undefined && event.which === undefined) { event.which = event.keyCode = event.key.length === 1 ? event.key.charCodeAt(0) : 0; }
    return dispatch(target, event);
};

// ---- elements -----------------------------------------------------------------------------------------

function tagOf (el) { return D.tag(el.__id); }
function boolAttr (name) {
    return [function () { return D.attr(this.__id, name) !== null; },
            function (v) { if (v) { D.setattr(this.__id, name, ""); } else { D.rmattr(this.__id, name); } }];
}
function textAttr (name, dflt) {
    return [function () { var v = D.attr(this.__id, name); return v === null ? (dflt || "") : v; },
            function (v) { D.setattr(this.__id, name, String(v)); }];
}
function urlAttr (name) {
    return [function () { var v = D.attr(this.__id, name); return v === null ? "" : resolveURL(v, location.href); },
            function (v) { D.setattr(this.__id, name, String(v)); }];
}
function reflect (prototype, map) {
    for (var name in map) { def(prototype, name, map[name][0], map[name][1]); }
}
reflect(Element.prototype, {
    id: textAttr("id"), className: textAttr("class"), title: textAttr("title"), lang: textAttr("lang"), dir: textAttr("dir"),
    name: textAttr("name"), type: textAttr("type"), placeholder: textAttr("placeholder"), alt: textAttr("alt"),
    target: textAttr("target"), rel: textAttr("rel"), htmlFor: textAttr("for"), accept: textAttr("accept"),
    autocomplete: textAttr("autocomplete"), role: textAttr("role"), media: textAttr("media"), charset: textAttr("charset"),
    method: textAttr("method", "get"), enctype: textAttr("enctype"), content: textAttr("content"), label: textAttr("label"),
    href: urlAttr("href"), src: urlAttr("src"), action: urlAttr("action"),
    hidden: boolAttr("hidden"), disabled: boolAttr("disabled"), readOnly: boolAttr("readonly"), required: boolAttr("required"),
    multiple: boolAttr("multiple"), selected: boolAttr("selected"), autofocus: boolAttr("autofocus"), defer: boolAttr("defer"),
    async: boolAttr("async"), open: boolAttr("open"), defaultChecked: boolAttr("checked"), defaultSelected: boolAttr("selected")
});
def(Element.prototype, "tabIndex", function () { var v = D.attr(this.__id, "tabindex"); return v === null ? -1 : parseInt(v, 10); }, function (v) { D.setattr(this.__id, "tabindex", String(v)); });
def(Element.prototype, "width", function () { return parseInt(D.attr(this.__id, "width"), 10) || 0; }, function (v) { D.setattr(this.__id, "width", String(v)); });
def(Element.prototype, "height", function () { return parseInt(D.attr(this.__id, "height"), 10) || 0; }, function (v) { D.setattr(this.__id, "height", String(v)); });
def(Element.prototype, "tagName", function () { return tagOf(this).toUpperCase(); });
def(Element.prototype, "localName", function () { return tagOf(this); });
def(Element.prototype, "namespaceURI", function () { return "http://www.w3.org/1999/xhtml"; });
def(Element.prototype, "prefix", function () { return null; });
def(Element.prototype, "isContentEditable", function () { return false; });
def(Element.prototype, "innerHTML", function () { return D.inner(this.__id); }, function (v) { D.setinner(this.__id, v == null ? "" : String(v)); });
def(Element.prototype, "outerHTML", function () { return D.outer(this.__id); },
    function (v) { var holder = document.createElement("div"); holder.innerHTML = v; this.replaceWith.apply(this, toArray(holder.childNodes)); });
def(Element.prototype, "innerText", function () { return D.textcontent(this.__id); }, function (v) { D.settextcontent(this.__id, String(v)); });
def(Element.prototype, "outerText", function () { return D.textcontent(this.__id); });
def(Element.prototype, "text", function () { return D.textcontent(this.__id); }, function (v) { D.settextcontent(this.__id, String(v)); });
// sizes: there is no layout, so nothing has a size
["offsetWidth", "offsetHeight", "offsetTop", "offsetLeft", "clientWidth", "clientHeight", "clientTop", "clientLeft",
 "scrollWidth", "scrollHeight", "scrollTop", "scrollLeft"].forEach(function (name) {
    def(Element.prototype, name, function () { return 0; }, function () {});
});
def(Element.prototype, "offsetParent", function () { return null; });
Element.prototype.getBoundingClientRect = function () { return { x: 0, y: 0, top: 0, left: 0, right: 0, bottom: 0, width: 0, height: 0 }; };
Element.prototype.getClientRects = function () { return []; };
Element.prototype.scrollIntoView = Element.prototype.scrollTo = Element.prototype.scroll = Element.prototype.scrollBy = function () {};
Element.prototype.setPointerCapture = Element.prototype.releasePointerCapture = Element.prototype.animate = function () { return { cancel: function () {}, finished: Promise.resolve() }; };
Element.prototype.attachShadow = function () { return this; };

Element.prototype.getAttribute = function (name) { return D.attr(this.__id, String(name).toLowerCase()); };
Element.prototype.setAttribute = function (name, value) { D.setattr(this.__id, String(name), String(value)); };
Element.prototype.setAttributeNS = function (ns, name, value) { D.setattr(this.__id, String(name), String(value)); };
Element.prototype.getAttributeNS = function (ns, name) { return D.attr(this.__id, String(name).toLowerCase()); };
Element.prototype.removeAttribute = function (name) { D.rmattr(this.__id, String(name)); };
Element.prototype.hasAttribute = function (name) { return D.attr(this.__id, String(name).toLowerCase()) !== null; };
Element.prototype.hasAttributes = function () { return D.attrs(this.__id).length > 0; };
Element.prototype.getAttributeNames = function () { return D.attrs(this.__id); };
Element.prototype.toggleAttribute = function (name, force) {
    var has = this.hasAttribute(name), want = force === undefined ? !has : !!force;
    if (want && !has) { this.setAttribute(name, ""); } else if (!want && has) { this.removeAttribute(name); }
    return want;
};
def(Element.prototype, "attributes", function () {
    var el = this;
    return D.attrs(this.__id).map(function (n) { return { name: n, value: D.attr(el.__id, n), nodeName: n, nodeValue: D.attr(el.__id, n) }; });
});

Element.prototype.querySelector = function (s) { return wrap(D.query(this.__id, String(s), false)); };
Element.prototype.querySelectorAll = function (s) { return nodeList(D.query(this.__id, String(s), true)); };
Element.prototype.matches = Element.prototype.webkitMatchesSelector = Element.prototype.msMatchesSelector = function (s) { return D.matches(this.__id, String(s)); };
Element.prototype.closest = function (s) {
    for (var n = this.__id; n && D.type(n) === 1; n = D.parent(n)) { if (D.matches(n, String(s))) { return wrap(n); } }
    return null;
};
Element.prototype.getElementsByTagName = function (name) { return nodeList(D.query(this.__id, name === "*" ? "*" : String(name).toLowerCase(), true)); };
Element.prototype.getElementsByClassName = function (names) {
    var s = String(names).split(/\s+/).filter(function (x) { return x; }).map(function (x) { return "." + x; }).join("");
    return s ? nodeList(D.query(this.__id, s, true)) : nodeList([]);
};
Element.prototype.insertAdjacentHTML = function (where, html) {
    var holder = document.createElement(where === "afterbegin" || where === "beforeend" ? tagOf(this) : "div");
    holder.innerHTML = html;
    var kids = toArray(holder.childNodes);
    if (where === "beforebegin") { this.before.apply(this, kids); }
    else if (where === "afterbegin") { this.prepend.apply(this, kids); }
    else if (where === "beforeend") { this.append.apply(this, kids); }
    else if (where === "afterend") { this.after.apply(this, kids); }
};
Element.prototype.insertAdjacentElement = function (where, el) { if (where === "beforebegin") { this.before(el); } else if (where === "afterbegin") { this.prepend(el); } else if (where === "beforeend") { this.append(el); } else if (where === "afterend") { this.after(el); } return el; };
Element.prototype.insertAdjacentText = function (where, text) { this.insertAdjacentElement(where, document.createTextNode(text)); };

// classList
function ClassList (el) { hide(this, "_el", el); }
function classes (el) { return (D.attr(el.__id, "class") || "").split(/\s+/).filter(function (c) { return c; }); }
function saveClasses (el, list) { if (list.length || D.attr(el.__id, "class") !== null) { D.setattr(el.__id, "class", list.join(" ")); } }
ClassList.prototype.contains = function (c) { return classes(this._el).indexOf(c) >= 0; };
ClassList.prototype.add = function () {
    var list = classes(this._el);
    for (var i = 0; i < arguments.length; i++) { if (list.indexOf(arguments[i]) < 0) { list.push(String(arguments[i])); } }
    saveClasses(this._el, list);
};
ClassList.prototype.remove = function () {
    var list = classes(this._el), drop = toArray(arguments);
    saveClasses(this._el, list.filter(function (c) { return drop.indexOf(c) < 0; }));
};
ClassList.prototype.toggle = function (c, force) {
    var has = this.contains(c), want = force === undefined ? !has : !!force;
    if (want && !has) { this.add(c); } else if (!want && has) { this.remove(c); }
    return want;
};
ClassList.prototype.replace = function (a, b) { if (!this.contains(a)) { return false; } var l = classes(this._el); l[l.indexOf(a)] = b; saveClasses(this._el, l); return true; };
ClassList.prototype.item = function (i) { return classes(this._el)[i] || null; };
ClassList.prototype.forEach = function (f, t) { classes(this._el).forEach(f, t); };
ClassList.prototype.toString = function () { return classes(this._el).join(" "); };
def(ClassList.prototype, "length", function () { return classes(this._el).length; });
def(ClassList.prototype, "value", function () { return D.attr(this._el.__id, "class") || ""; }, function (v) { D.setattr(this._el.__id, "class", String(v)); });
def(Element.prototype, "classList", function () { return new ClassList(this); });

// dataset: what data-... settings there are, as properties (a new one is made with setAttribute("data-...")
def(Element.prototype, "dataset", function () {
    var el = this, out = {};
    D.attrs(this.__id).forEach(function (name) {
        if (name.indexOf("data-") !== 0) { return; }
        var key = name.slice(5).replace(/-([a-z])/g, function (m, c) { return c.toUpperCase(); });
        Object.defineProperty(out, key, { get: function () { return D.attr(el.__id, name); }, set: function (v) { D.setattr(el.__id, name, String(v)); }, enumerable: true });
    });
    return out;
});

// style: the style="..." setting, as an object
function parseStyle (text) {
    var out = [];
    String(text || "").split(";").forEach(function (part) {
        var i = part.indexOf(":");
        if (i > 0) { out.push([part.slice(0, i).replace(/^\s+|\s+$/g, "").toLowerCase(), part.slice(i + 1).replace(/^\s+|\s+$/g, "")]); }
    });
    return out;
}
function writeStyle (el, list) {
    var text = list.map(function (p) { return p[0] + ": " + p[1]; }).join("; ");
    if (text) { D.setattr(el.__id, "style", text + ";"); } else if (D.attr(el.__id, "style") !== null) { D.rmattr(el.__id, "style"); }
}
function Style (el) { hide(this, "_el", el); }
Style.prototype.getPropertyValue = function (name) {
    var list = parseStyle(D.attr(this._el.__id, "style")), key = String(name).toLowerCase();
    for (var i = list.length - 1; i >= 0; i--) { if (list[i][0] === key) { return list[i][1]; } }
    return "";
};
Style.prototype.setProperty = function (name, value) {
    var key = String(name).toLowerCase(), list = parseStyle(D.attr(this._el.__id, "style")), found = false;
    value = value == null ? "" : String(value);
    list = list.filter(function (p) { if (p[0] !== key) { return true; } if (found) { return false; } found = true; if (value === "") { return false; } p[1] = value; return true; });
    if (!found && value !== "") { list.push([key, value]); }
    writeStyle(this._el, list);
};
Style.prototype.removeProperty = function (name) { var old = this.getPropertyValue(name); this.setProperty(name, ""); return old; };
Style.prototype.item = function (i) { var l = parseStyle(D.attr(this._el.__id, "style")); return l[i] ? l[i][0] : ""; };
def(Style.prototype, "cssText", function () { var t = D.attr(this._el.__id, "style"); return t === null ? "" : t; },
    function (v) { if (String(v)) { D.setattr(this._el.__id, "style", String(v)); } else { D.rmattr(this._el.__id, "style"); } });
def(Style.prototype, "length", function () { return parseStyle(D.attr(this._el.__id, "style")).length; });
Style.prototype.toString = function () { return this.cssText; };
("display visibility color background-color background font-weight font-size font-style font-family text-align text-decoration width height " +
 "min-width min-height max-width max-height margin margin-top margin-right margin-bottom margin-left padding padding-top padding-right " +
 "padding-bottom padding-left border border-top border-right border-bottom border-left border-color border-width border-style border-radius " +
 "position top left right bottom z-index float overflow overflow-x overflow-y opacity cursor line-height white-space vertical-align transform " +
 "transition box-sizing flex align-items justify-content content list-style clear outline pointer-events text-transform letter-spacing " +
 "background-image background-position background-size background-repeat box-shadow text-shadow user-select word-break animation filter " +
 "flex-direction flex-wrap flex-grow flex-shrink gap grid grid-template-columns").split(" ").forEach(function (prop) {
    var camel = prop.replace(/-([a-z])/g, function (m, c) { return c.toUpperCase(); });
    def(Style.prototype, camel, function () { return this.getPropertyValue(prop); }, function (v) { this.setProperty(prop, v); });
    if (camel === "float") { def(Style.prototype, "cssFloat", function () { return this.getPropertyValue("float"); }, function (v) { this.setProperty("float", v); }); }
});
def(Element.prototype, "style", function () { return new Style(this); }, function (v) { new Style(this).cssText = v; });

// the elements, one kind at a time
function formOf (el) { var f = el.closest("form"); return f; }
def(Element.prototype, "form", function () { return formOf(this); });
def(Element.prototype, "value", function () {
    var tag = tagOf(this), id = this.__id;
    if (tag === "textarea") { return D.textcontent(id); }
    if (tag === "select") {
        var opts = this.options, i;
        for (i = 0; i < opts.length; i++) { if (opts[i].selected) { return opts[i].value; } }
        return opts.length && !this.multiple ? opts[0].value : "";
    }
    if (tag === "option") { var v = D.attr(id, "value"); return v === null ? D.textcontent(id).replace(/^\s+|\s+$/g, "").replace(/\s+/g, " ") : v; }
    var a = D.attr(id, "value");
    if (a === null && (D.attr(id, "type") === "checkbox" || D.attr(id, "type") === "radio")) { return "on"; }
    return a === null ? "" : a;
}, function (v) {
    var tag = tagOf(this), id = this.__id;
    v = v == null ? "" : String(v);
    if (tag === "textarea") { D.settextcontent(id, v); }
    else if (tag === "select") { var opts = this.options; for (var i = 0; i < opts.length; i++) { opts[i].selected = opts[i].value === v; } }
    else { D.setattr(id, "value", v); }
});
def(Element.prototype, "defaultValue", function () { return D.attr(this.__id, "value") || ""; }, function (v) { D.setattr(this.__id, "value", String(v)); });
def(Element.prototype, "checked", function () { return D.attr(this.__id, "checked") !== null; }, function (v) {
    if (v && D.attr(this.__id, "type") === "radio" && D.attr(this.__id, "name")) {
        var group = formOf(this) || documentObject, me = this;
        group.querySelectorAll('input[type="radio"]').forEach(function (r) { if (r !== me && r.name === me.name) { r.checked = false; } });
    }
    if (v) { D.setattr(this.__id, "checked", ""); } else { D.rmattr(this.__id, "checked"); }
});
def(Element.prototype, "options", function () { return this.querySelectorAll("option"); });
def(Element.prototype, "selectedIndex", function () { var o = this.options; for (var i = 0; i < o.length; i++) { if (o[i].selected) { return i; } } return o.length ? 0 : -1; },
    function (n) { var o = this.options; for (var i = 0; i < o.length; i++) { o[i].selected = i === n; } });
def(Element.prototype, "selectedOptions", function () { return nodeList(toArray(this.options).filter(function (o) { return o.selected; }).map(function (o) { return o.__id; })); });
def(Element.prototype, "index", function () { var s = this.closest("select"), o = s ? s.options : []; for (var i = 0; i < o.length; i++) { if (o[i] === this) { return i; } } return 0; });
def(Element.prototype, "elements", function () { return this.querySelectorAll("input,select,textarea,button"); });
def(Element.prototype, "valueAsNumber", function () { return parseFloat(this.value); });
def(Element.prototype, "files", function () { return []; });
def(Element.prototype, "complete", function () { return true; });
def(Element.prototype, "naturalWidth", function () { return 0; });
def(Element.prototype, "naturalHeight", function () { return 0; });
def(Element.prototype, "currentSrc", function () { return this.src; });
def(Element.prototype, "rows", function () { return this.querySelectorAll("tr"); });
def(Element.prototype, "cells", function () { return this.querySelectorAll("td,th"); });
def(Element.prototype, "content", function () {
    if (tagOf(this) !== "template") { return D.attr(this.__id, "content") || ""; }
    var fragment = document.createDocumentFragment(), kids = children(this.__id);
    for (var i = 0; i < kids.length; i++) { fragment.appendChild(wrap(D.clone(kids[i], true))); }
    return fragment;
}, function (v) { D.setattr(this.__id, "content", String(v)); });
Element.prototype.select = Element.prototype.setSelectionRange = Element.prototype.setCustomValidity = function () {};
Element.prototype.checkValidity = Element.prototype.reportValidity = function () { return true; };
def(Element.prototype, "validity", function () { return { valid: true }; });
def(Element.prototype, "selectionStart", function () { return this.value.length; }, function () {});
def(Element.prototype, "selectionEnd", function () { return this.value.length; }, function () {});
Element.prototype.add = function (option) { this.appendChild(option); };

// a person's actions, done by a script: click(), focus(), submit()...
Element.prototype.click = function () {
    if (this.disabled) { return; }
    var type = D.attr(this.__id, "type"), tag = tagOf(this), before = this.checked;
    if (tag === "input" && (type === "checkbox" || type === "radio")) { this.checked = type === "radio" ? true : !before; }
    var event = new MouseEvent("click", { bubbles: true, cancelable: true });
    if (!dispatch(this, event)) {
        if (tag === "input" && (type === "checkbox" || type === "radio")) { this.checked = before; }
        return;
    }
    if (tag === "input" && (type === "checkbox" || type === "radio")) {
        dispatch(this, new Event("input", { bubbles: true })); dispatch(this, new Event("change", { bubbles: true }));
    }
    var link = this.closest("a");
    if (link && D.attr(link.__id, "href") !== null) { D.request("navigate", link.href, ""); return; }
    if ((tag === "button" && type !== "button" && type !== "reset") || (tag === "input" && (type === "submit" || type === "image"))) {
        var form = formOf(this);
        if (form) { form.requestSubmit(); }
    }
};
Element.prototype.focus = function () {
    var old = documentObject.__active;
    if (old === this) { return; }
    if (old) { dispatch(old, new FocusEvent("blur", { bubbles: false })); }
    hide(documentObject, "__active", this);
    dispatch(this, new FocusEvent("focus", { bubbles: false }));
    dispatch(this, new FocusEvent("focusin", { bubbles: true }));
};
Element.prototype.blur = function () {
    if (documentObject.__active === this) { hide(documentObject, "__active", null); dispatch(this, new FocusEvent("blur", { bubbles: false })); dispatch(this, new FocusEvent("focusout", { bubbles: true })); }
};
Element.prototype.submit = function () { if (tagOf(this) === "form") { D.request("submit", String(this.__id), ""); } };
Element.prototype.requestSubmit = function () {
    if (tagOf(this) !== "form") { return; }
    var event = new Event("submit", { bubbles: true, cancelable: true });
    if (dispatch(this, event)) { D.request("submit", String(this.__id), ""); }
};
Element.prototype.reset = function () {
    this.querySelectorAll("input,textarea,select").forEach(function (el) { el.dispatchEvent(new Event("reset")); });
};
def(Element.prototype, "length", function () { return tagOf(this) === "select" ? this.options.length : (tagOf(this) === "form" ? this.elements.length : undefined); });

// ---- the document ------------------------------------------------------------------------------------

function makeDocument () {
    var d = wrap(1);
    var cookieJar = {};
    hide(d, "_cookies", cookieJar);
    return d;
}
var document;
function setupDocument () {
    document = documentObject = makeDocument();
    global.document = document;
    def(document, "documentElement", function () { return wrap(elementChildren(1).filter(function (c) { return D.tag(c) === "html"; })[0] || elementChildren(1)[0]); });
    def(document, "head", function () { return this.querySelector("head"); });
    def(document, "body", function () { return this.querySelector("body") || this.documentElement; },
        function (v) { var old = this.body; if (old) { old.replaceWith(v); } });
    def(document, "title", function () { var t = this.querySelector("title"); return t ? t.textContent.replace(/^\s+|\s+$/g, "").replace(/\s+/g, " ") : ""; },
        function (v) {
            var t = this.querySelector("title");
            if (!t) { t = this.createElement("title"); (this.head || this.documentElement).appendChild(t); }
            t.textContent = String(v);
        });
    def(document, "URL", function () { return location.href; });
    def(document, "documentURI", function () { return location.href; });
    def(document, "domain", function () { return location.hostname; });
    def(document, "referrer", function () { return ""; });
    def(document, "characterSet", function () { return "UTF-8"; });
    def(document, "contentType", function () { return "text/html"; });
    def(document, "compatMode", function () { return "CSS1Compat"; });
    def(document, "designMode", function () { return "off"; }, function () {});
    def(document, "visibilityState", function () { return "visible"; });
    def(document, "hidden", function () { return false; });
    def(document, "readyState", function () { return readyState; });
    def(document, "location", function () { return location; }, function (v) { location.href = v; });
    def(document, "defaultView", function () { return global; });
    def(document, "activeElement", function () { return this.__active || this.body; });
    def(document, "currentScript", function () { return global.__cur ? wrap(global.__cur) : null; });
    def(document, "forms", function () { return this.querySelectorAll("form"); });
    def(document, "images", function () { return this.querySelectorAll("img"); });
    def(document, "links", function () { return this.querySelectorAll("a[href],area[href]"); });
    def(document, "anchors", function () { return this.querySelectorAll("a[name]"); });
    def(document, "scripts", function () { return this.querySelectorAll("script"); });
    def(document, "styleSheets", function () { return []; });
    def(document, "fonts", function () { return { ready: Promise.resolve(), load: function () { return Promise.resolve([]); }, check: function () { return true; } }; });
    def(document, "cookie", function () {
        return Object.keys(this._cookies).map(function (k) { return k + "=" + this._cookies[k]; }, this).join("; ");
    }, function (v) {
        var first = String(v).split(";")[0], i = first.indexOf("=");
        if (i > 0) { this._cookies[first.slice(0, i).replace(/^\s+|\s+$/g, "")] = first.slice(i + 1).replace(/^\s+|\s+$/g, ""); }
    });
    document.createElement = function (name) { return wrap(D.create(String(name))); };
    document.createElementNS = function (ns, name) { return wrap(D.create(String(name))); };
    document.createTextNode = function (t) { return wrap(D.createtext(String(t))); };
    document.createComment = function () { return wrap(D.createtext("")); };
    document.createDocumentFragment = function () { return wrap(D.create("x-fragment")); };
    document.createEvent = function (kind) { var C = global[kind] || Event; return new C(""); };
    document.createRange = function () {
        return { setStart: function () {}, setEnd: function () {}, selectNodeContents: function () {}, collapse: function () {}, detach: function () {},
                 createContextualFragment: function (html) { var f = document.createDocumentFragment(), h = document.createElement("div"); h.innerHTML = html; f.append.apply(f, toArray(h.childNodes)); return f; },
                 getBoundingClientRect: function () { return { top: 0, left: 0, width: 0, height: 0, right: 0, bottom: 0 }; }, getClientRects: function () { return []; } };
    };
    document.getElementById = function (id) { return wrap(D.byid(String(id))); };
    document.getElementsByName = function (n) { return this.querySelectorAll('[name="' + String(n).replace(/"/g, "") + '"]'); };
    document.getElementsByTagName = Element.prototype.getElementsByTagName;
    document.getElementsByClassName = Element.prototype.getElementsByClassName;
    document.querySelector = Element.prototype.querySelector;
    document.querySelectorAll = Element.prototype.querySelectorAll;
    document.importNode = function (n, deep) { return n.cloneNode(deep); };
    document.adoptNode = function (n) { return n; };
    document.hasFocus = function () { return true; };
    document.execCommand = function () { return false; };
    document.elementFromPoint = function () { return null; };
    document.getSelection = function () { return { rangeCount: 0, toString: function () { return ""; }, removeAllRanges: function () {}, addRange: function () {} }; };
    document.write = document.writeln = function () {
        var html = toArray(arguments).join("");
        // (a script that writes while the page is loading: what it writes goes in the page where the script is, or last)
        var script = global.__cur ? wrap(global.__cur) : null;
        if (script && script.parentNode) { script.insertAdjacentHTML("afterend", html); } else { (this.body || this.documentElement).insertAdjacentHTML("beforeend", html); }
    };
    document.open = document.close = function () {};
    document.createTreeWalker = function () { return { nextNode: function () { return null; } }; };
    document.createNodeIterator = document.createTreeWalker;
    document.addEventListener = addListener;
    document.removeEventListener = removeListener;
    document.dispatchEvent = function (e) { return dispatch(document, e); };
}

// the page: loading, then interactive, then complete
var readyState = "loading";
global.__ready = function () {
    readyState = "interactive";
    dispatch(document, new Event("readystatechange"));
    dispatch(document, new Event("DOMContentLoaded", { bubbles: true }));
    readyState = "complete";
    dispatch(document, new Event("readystatechange"));
    dispatch(global, new Event("load"));
    dispatch(global, new Event("pageshow"));
};

// ---- the window ---------------------------------------------------------------------------------------

var locationObject;
function makeLocation (href) {
    var parts = splitURL(href) || { protocol: "about:", host: "", hostname: "", port: "", pathname: href, search: "", hash: "" };
    var loc = { _p: parts };
    function go (url) {
        var target = resolveURL(url, loc.href);
        var now = splitURL(loc.href), then = splitURL(target);
        if (then && now && then.protocol === now.protocol && then.host === now.host && then.pathname === now.pathname && then.search === now.search && target.indexOf("#") >= 0) {
            var old = loc.href;
            loc._p.hash = then.hash;
            dispatch(global, new Event("hashchange", { bubbles: false }));
        } else {
            D.request("navigate", target, "");
        }
    }
    ["protocol", "host", "hostname", "port", "pathname", "search", "hash"].forEach(function (k) {
        def(loc, k, function () { return loc._p[k]; }, function (v) {
            var copy = {}; for (var x in loc._p) { copy[x] = loc._p[x]; }
            copy[k] = String(v);
            if (k === "hash") { copy.hash = copy.hash && copy.hash.charAt(0) !== "#" ? "#" + copy.hash : copy.hash; }
            go(copy.protocol + "//" + copy.host + copy.pathname + copy.search + copy.hash);
        });
    });
    def(loc, "href", function () { var p = loc._p; return p.protocol + (p.host || p.protocol !== "about:" ? "//" + p.host : "") + p.pathname + p.search + p.hash; }, function (v) { go(String(v)); });
    def(loc, "origin", function () { return loc._p.protocol + "//" + loc._p.host; });
    loc.assign = go;
    loc.replace = go;
    loc.reload = function () { D.request("navigate", loc.href, ""); };
    loc.toString = function () { return loc.href; };
    return loc;
}
var location = null;

function Storage () { hide(this, "_d", {}); }
Storage.prototype.getItem = function (k) { return Object.prototype.hasOwnProperty.call(this._d, k) ? this._d[k] : null; };
Storage.prototype.setItem = function (k, v) { this._d[String(k)] = String(v); };
Storage.prototype.removeItem = function (k) { delete this._d[k]; };
Storage.prototype.clear = function () { this._d = {}; };
Storage.prototype.key = function (i) { return Object.keys(this._d)[i] || null; };
def(Storage.prototype, "length", function () { return Object.keys(this._d).length; });

function timersSetup () {
    var list = [], next = 1;
    function add (fn, ms, args, repeat) {
        if (typeof fn === "string") { var code = fn; fn = new Function(code); }
        ms = Math.max(0, +ms || 0);
        var t = { id: next++, fn: fn, args: args, due: D.now() + ms, every: repeat ? Math.max(ms, 4) : 0 };
        list.push(t);
        return t.id;
    }
    function clear (id) { for (var i = 0; i < list.length; i++) { if (list[i].id === id) { list.splice(i, 1); return; } } }
    global.setTimeout = function (fn, ms) { return add(fn, ms, toArray(arguments).slice(2), false); };
    global.setInterval = function (fn, ms) { return add(fn, ms, toArray(arguments).slice(2), true); };
    global.setImmediate = function (fn) { return add(fn, 0, toArray(arguments).slice(1), false); };
    global.clearTimeout = global.clearInterval = global.clearImmediate = clear;
    global.requestAnimationFrame = function (fn) { return add(function () { fn(D.now()); }, 16, [], false); };
    global.cancelAnimationFrame = clear;
    global.requestIdleCallback = function (fn) { return add(function () { fn({ didTimeout: false, timeRemaining: function () { return 10; } }); }, 1, [], false); };
    global.cancelIdleCallback = clear;
    global.queueMicrotask = function (fn) { later(fn); };
    // the engine calls this: run what is due (each thing once, so a timer that asks for 0 again doesn't take all the time), and say how
    // many milliseconds it is to the next (-1 if there is none)
    global.__tick = function () {
        var now = D.now(), due = list.filter(function (t) { return t.due <= now; });
        due.sort(function (a, b) { return a.due - b.due || a.id - b.id; });
        for (var i = 0; i < due.length && i < 100; i++) {
            var t = due[i];
            if (list.indexOf(t) < 0) { continue; }
            if (t.every) { t.due = Math.max(now, t.due) + t.every; } else { clear(t.id); }
            try { t.fn.apply(global, t.args); } catch (e) { report(e); }
            global.__after();
        }
        if (list.length === 0) { return -1; }
        var soonest = list[0].due;
        for (var j = 1; j < list.length; j++) { if (list[j].due < soonest) { soonest = list[j].due; } }
        return Math.max(0, soonest - D.now());
    };
}

// the headers of an answer, as far as a script can ask
function Headers (type) {
    hide(this, "_t", type);
}
Headers.prototype.get = function (name) { return String(name).toLowerCase() === "content-type" && this._t ? this._t : null; };
Headers.prototype.has = function (name) { return this.get(name) !== null; };
Headers.prototype.forEach = function () {};

function Response (body, init) {
    init = init || {};
    hide(this, "_body", body == null ? "" : String(body));
    this.status = init.status === undefined ? 200 : init.status;
    this.statusText = init.statusText || "";
    this.ok = this.status >= 200 && this.status < 300;
    this.url = init.url || "";
    this.type = "basic"; this.redirected = false; this.bodyUsed = false;
    this.headers = new Headers(init.type);
}
Response.prototype.text = function () { var b = this._body; return Promise.resolve(b); };
Response.prototype.json = function () { var b = this._body; return new Promise(function (ok) { ok(JSON.parse(b)); }); };
Response.prototype.blob = Response.prototype.arrayBuffer = Response.prototype.text;
Response.prototype.clone = function () { return new Response(this._body, this); };
global.Response = Response;
global.Headers = Headers;

// a page asked for by a script: the same fetching as the browser's own (httpget), so only from sites the firewall allows. The
// answer is [number of what went wrong, 0 if nothing, status, body, type, words]
function fetchNow (url, method) {
    if (method && String(method).toUpperCase() !== "GET" && String(method).toUpperCase() !== "HEAD") { return { error: "AerOS can only fetch pages with GET (not " + method + ")" }; }
    var whole = resolveURL(url, location.href);
    if (!/^https?:/.test(whole)) { return { error: "can't fetch " + whole }; }
    var got = D.get(whole);
    if (got[0] !== 0) { return { error: got[4] || "network error", url: whole }; }
    return { status: got[1], body: got[2], type: got[3], text: got[4], url: whole };
}
global.fetch = function (url, init) {
    var r = fetchNow(typeof url === "object" && url ? url.url || String(url) : url, init && init.method);
    if (r.error) { return Promise.reject(new TypeError("Failed to fetch: " + r.error)); }
    return Promise.resolve(new Response(r.body, { status: r.status, statusText: r.text, url: r.url, type: r.type }));
};
global.Request = function (url, init) { this.url = resolveURL(url, location.href); this.method = (init && init.method) || "GET"; };

function XMLHttpRequest () {
    this.readyState = 0; this.status = 0; this.statusText = ""; this.responseText = ""; this.response = ""; this.responseType = "";
    this.responseURL = ""; this.timeout = 0; this.withCredentials = false;
    hide(this, "_method", "GET"); hide(this, "_url", ""); hide(this, "_async", true);
}
mixEvents(XMLHttpRequest.prototype);
XMLHttpRequest.prototype.open = function (method, url, async) { this._method = method; this._url = url; this._async = async !== false; this._change(1); };
XMLHttpRequest.prototype.setRequestHeader = XMLHttpRequest.prototype.overrideMimeType = function () {};
XMLHttpRequest.prototype.abort = function () { this.readyState = 0; };
XMLHttpRequest.prototype.getResponseHeader = function (n) { return String(n).toLowerCase() === "content-type" ? this._type || null : null; };
XMLHttpRequest.prototype.getAllResponseHeaders = function () { return this._type ? "content-type: " + this._type + "\r\n" : ""; };
XMLHttpRequest.prototype._change = function (state) {
    this.readyState = state;
    this.dispatchEvent(new Event("readystatechange"));
};
XMLHttpRequest.prototype._finish = function (name) {
    this.dispatchEvent(new ProgressEvent(name));
    if (name !== "loadend") { this._finish("loadend"); }
};
XMLHttpRequest.prototype.send = function () {
    var self = this;
    var r = fetchNow(this._url, this._method);
    function done () {
        if (r.error) { self.status = 0; self._change(4); self._finish("error"); return; }
        self.status = r.status; self.statusText = r.text; self._type = r.type; self.responseURL = r.url;
        self.responseText = r.body;
        if (self.responseType === "json") { try { self.response = JSON.parse(r.body); } catch (e) { self.response = null; } } else { self.response = r.body; }
        self._change(2); self._change(3); self._change(4);
        self._finish("load");
    }
    if (this._async) { global.setTimeout(done, 0); } else { done(); }
};
XMLHttpRequest.UNSENT = 0; XMLHttpRequest.OPENED = 1; XMLHttpRequest.HEADERS_RECEIVED = 2; XMLHttpRequest.LOADING = 3; XMLHttpRequest.DONE = 4;
global.XMLHttpRequest = XMLHttpRequest;

function FormData (form) {
    hide(this, "_l", []);
    if (form && form.elements) {
        var self = this;
        toArray(form.elements).forEach(function (el) {
            if (!el.name || el.disabled) { return; }
            var type = el.type;
            if ((type === "checkbox" || type === "radio") && !el.checked) { return; }
            if (type === "submit" || type === "button" || type === "image" || type === "reset") { return; }
            self._l.push([el.name, el.value]);
        });
    }
}
FormData.prototype.append = FormData.prototype.set = function (k, v) { this._l.push([String(k), String(v)]); };
FormData.prototype.get = function (k) { for (var i = 0; i < this._l.length; i++) { if (this._l[i][0] === k) { return this._l[i][1]; } } return null; };
FormData.prototype.getAll = function (k) { return this._l.filter(function (p) { return p[0] === k; }).map(function (p) { return p[1]; }); };
FormData.prototype.has = function (k) { return this.get(k) !== null; };
FormData.prototype.entries = function () { return this._l.slice(); };
FormData.prototype.toString = function () { return new URLSearchParams(this._l.reduce(function (o, p) { o[p[0]] = p[1]; return o; }, {})).toString(); };
global.FormData = FormData;

function mixEvents (proto) {
    proto.addEventListener = addListener;
    proto.removeEventListener = removeListener;
    proto.dispatchEvent = function (e) { return dispatch(this, e); };
}

function windowSetup () {
    global.window = global.self = global.top = global.parent = global.globalThis = global;
    global.frames = global;
    global.length = 0;
    global.name = "";
    global.closed = false;
    global.Node = Node; global.Element = Element; global.Text = Text; global.Document = Document; global.DocumentFragment = DocumentFragment;
    global.HTMLElement = global.SVGElement = global.HTMLDocument = Element;
    ["HTMLInputElement", "HTMLButtonElement", "HTMLFormElement", "HTMLAnchorElement", "HTMLImageElement", "HTMLSelectElement",
     "HTMLTextAreaElement", "HTMLDivElement", "HTMLSpanElement", "HTMLBodyElement", "HTMLScriptElement", "HTMLLinkElement",
     "HTMLOptionElement", "HTMLLabelElement", "HTMLTableElement", "HTMLCanvasElement", "HTMLIFrameElement", "HTMLParagraphElement"].forEach(function (n) { global[n] = Element; });
    global.NodeList = global.HTMLCollection = Array;
    global.Comment = Text; global.CharacterData = Text;
    global.EventTarget = Node;
    global.DOMParser = function () { this.parseFromString = function (html) {
        var d = { documentElement: null, body: document.createElement("body"), querySelector: function (s) { return this.body.querySelector(s); }, querySelectorAll: function (s) { return this.body.querySelectorAll(s); } };
        d.body.innerHTML = html;
        return d;
    }; };
    global.XMLSerializer = function () { this.serializeToString = function (n) { return n.outerHTML; }; };
    global.Image = function (w, h) { var i = document.createElement("img"); if (w) { i.width = w; } if (h) { i.height = h; } return i; };
    global.Option = function (text, value, d, selected) { var o = document.createElement("option"); o.textContent = text === undefined ? "" : text; if (value !== undefined) { o.value = value; } if (selected) { o.selected = true; } return o; };
    global.Storage = Storage;
    global.localStorage = new Storage();
    global.sessionStorage = new Storage();
    global.Headers = Headers;
    global.navigator = { userAgent: "Mozilla/5.0 (compatible; AerOS)", appName: "Netscape", appVersion: "5.0", platform: "AerOS", product: "Gecko", vendor: "",
                         language: "en", languages: ["en"], cookieEnabled: false, onLine: true, hardwareConcurrency: 1, maxTouchPoints: 0, doNotTrack: "1",
                         sendBeacon: function () { return false; }, javaEnabled: function () { return false; }, clipboard: { writeText: function () { return Promise.resolve(); }, readText: function () { return Promise.resolve(""); } },
                         serviceWorker: undefined, mediaDevices: undefined, geolocation: undefined, permissions: { query: function () { return Promise.resolve({ state: "denied" }); } } };
    global.screen = { width: 1024, height: 768, availWidth: 1024, availHeight: 768, colorDepth: 24, pixelDepth: 24, orientation: { type: "landscape-primary" } };
    global.devicePixelRatio = 1;
    global.scrollX = global.scrollY = global.pageXOffset = global.pageYOffset = 0;
    global.scrollTo = global.scrollBy = global.scroll = global.focus = global.blur = global.stop = global.print = function () {};
    global.alert = function (m) { D.log("alert", String(m)); };
    global.confirm = function (m) { D.log("alert", "confirm: " + m + " (no)"); return false; };
    global.prompt = function (m) { D.log("alert", "prompt: " + m + " (cancelled)"); return null; };
    global.open = function () { return null; };
    global.close = function () {};
    global.postMessage = function (message) { global.setTimeout(function () { dispatch(global, new MessageEvent("message", { data: message, origin: location.origin })); }, 0); };
    global.getComputedStyle = function (el) {
        var style = new Style(el), tag = D.tag(el.__id);
        var block = " div p h1 h2 h3 h4 h5 h6 ul ol li table tr form section article header footer nav main aside blockquote pre hr dl dt dd body html figure ";
        var shown = style.getPropertyValue("display") || (block.indexOf(" " + tag + " ") >= 0 ? "block" : "inline");
        return { getPropertyValue: function (p) { if (p === "display") { return shown; } var v = style.getPropertyValue(p); return v || (p === "visibility" ? "visible" : ""); },
                 display: shown, visibility: style.getPropertyValue("visibility") || "visible", color: style.getPropertyValue("color"), position: style.getPropertyValue("position") || "static",
                 width: style.getPropertyValue("width"), height: style.getPropertyValue("height"), opacity: style.getPropertyValue("opacity") || "1",
                 fontSize: style.getPropertyValue("font-size") || "16px", overflow: style.getPropertyValue("overflow") || "visible" };
    };
    global.matchMedia = function (q) {
        return { matches: false, media: String(q), onchange: null, addListener: function () {}, removeListener: function () {}, addEventListener: function () {}, removeEventListener: function () {}, dispatchEvent: function () { return false; } };
    };
    global.performance = { now: function () { return D.now(); }, timeOrigin: D.now(), mark: function () {}, measure: function () {}, getEntriesByType: function () { return []; }, getEntriesByName: function () { return []; }, timing: {}, navigation: {} };
    global.history = { length: 1, state: null, scrollRestoration: "auto",
        pushState: function (s, t, url) { this.state = s; if (url) { var u = splitURL(resolveURL(url, location.href)); if (u) { location._p.pathname = u.pathname; location._p.search = u.search; location._p.hash = u.hash; } } },
        replaceState: function (s, t, url) { this.pushState(s, t, url); },
        back: function () { D.request("history", "-1", ""); }, forward: function () { D.request("history", "1", ""); }, go: function (n) { D.request("history", String(n || 0), ""); } };
    global.CSS = { supports: function () { return false; }, escape: function (s) { return String(s).replace(/([^\w-])/g, "\\$1"); } };
    global.customElements = { define: function () {}, get: function () { return undefined; }, whenDefined: function () { return Promise.resolve(); } };
    global.MutationObserver = function () { this.observe = this.disconnect = function () {}; this.takeRecords = function () { return []; }; };
    global.ResizeObserver = function () { this.observe = this.unobserve = this.disconnect = function () {}; };
    // (a page that loads its pictures when they come into view, is told they have: there is no scrolling to wait for)
    global.IntersectionObserver = function (callback) {
        this.observe = function (el) { global.setTimeout(function () { callback([{ isIntersecting: true, intersectionRatio: 1, target: el, time: D.now() }], this); }, 0); };
        this.unobserve = this.disconnect = function () {}; this.takeRecords = function () { return []; };
    };
    global.AbortController = function () { this.signal = { aborted: false, addEventListener: function () {}, removeEventListener: function () {} }; this.abort = function () { this.signal.aborted = true; }; };
    global.Intl = { NumberFormat: function () { this.format = function (n) { return String(n); }; }, DateTimeFormat: function () { this.format = function (d) { return new Date(d || 0).toISOString(); }; this.resolvedOptions = function () { return { timeZone: "UTC", locale: "en" }; }; } };
    global.crypto = { getRandomValues: function (a) { for (var i = 0; i < a.length; i++) { a[i] = Math.floor(Math.random() * 4294967296); } return a; },
                      randomUUID: function () { return "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx".replace(/[xy]/g, function (c) { var r = Math.floor(Math.random() * 16); return (c === "x" ? r : (r & 3) | 8).toString(16); }); } };
    var chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    global.btoa = function (s) {
        s = String(s); var out = "";
        for (var i = 0; i < s.length; i += 3) {
            var a = s.charCodeAt(i), b = s.charCodeAt(i + 1), c = s.charCodeAt(i + 2);
            out += chars.charAt(a >> 2) + chars.charAt(((a & 3) << 4) | (b >> 4 || 0)) + (isNaN(b) ? "=" : chars.charAt(((b & 15) << 2) | (c >> 6 || 0))) + (isNaN(c) ? "=" : chars.charAt(c & 63));
        }
        return out;
    };
    global.atob = function (s) {
        s = String(s).replace(/[^A-Za-z0-9+\/]/g, ""); var out = "";
        for (var i = 0; i < s.length; i += 4) {
            var a = chars.indexOf(s.charAt(i)), b = chars.indexOf(s.charAt(i + 1)), c = chars.indexOf(s.charAt(i + 2)), d = chars.indexOf(s.charAt(i + 3));
            out += String.fromCharCode((a << 2) | (b >> 4));
            if (c >= 0) { out += String.fromCharCode(((b & 15) << 4) | (c >> 2)); }
            if (d >= 0) { out += String.fromCharCode(((c & 3) << 6) | d); }
        }
        return out;
    };
    def(global, "location", function () { return location; }, function (v) { location.href = v; });
    global.event = undefined;
    global.onerror = null;
}

// the engine calls this once, when the page's engine starts
global.__init = function (address, width, height) {
    location = makeLocation(address);
    windowSetup();
    timersSetup();
    setupDocument();
    global.innerWidth = global.outerWidth = width; global.innerHeight = global.outerHeight = height;
};
})(this);
