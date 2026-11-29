"""JavaScript: the engine (mujs, lib/mujs, with sys/js.c around it) through AerLang's jsrun(), at the prompt:
what it does, the maths and the clock it needs from AerOS, and the limits that hold a script in."""

from aeros import GUEST_PROMPT


def js(aeros, source, timeout=90):
    """Run JavaScript with jsrun and leave its answer on a clean screen."""
    # (inside an AerLang string, a backslash and a quote each need a backslash in front)
    quoted = source.replace('\\', '\\\\').replace('"', '\\"')
    aeros.cls()
    aeros.run(f'print(jsrun("{quoted}"))', timeout=timeout)


def check(aeros, source, answer):
    """The answer to this JavaScript is this text (on a line of its own)."""
    js(aeros, source)
    aeros.expect_line(answer)


def test_javascript(t):
    aeros = t.boot()
    aeros.wait_for(GUEST_PROMPT, 60)

    # the language: expressions, functions and closures, arrays, objects, JSON, strings, regular expressions
    check(aeros, '1 + 2', '3')
    check(aeros, '[1, 2, 3].map(function (n) { return n * 2 }).join("-")', '2-4-6')
    check(aeros, '(function () { var count = 0; function next() { return ++count } next(); next(); return next() })()', '3')
    check(aeros, 'JSON.stringify({a: [1, 2, {b: 3}], c: "x"})', '{"a":[1,2,{"b":3}],"c":"x"}')
    check(aeros, 'JSON.parse("[1, 2, {\\"k\\": 5}]")[2].k', '5')
    check(aeros, '"hello world".replace(/o/g, "0").toUpperCase()', 'HELL0 W0RLD')
    check(aeros, '/(\\d+)-(\\d+)/.exec("tel 555-1234")[2]', '1234')
    check(aeros, 'typeof undefined + " " + typeof null + " " + typeof function () {}', 'undefined object function')
    check(aeros, '(function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2) })(18)', '2584')

    # errors say what they are (and do not stop the next script)
    check(aeros, 'nothere + 1', "ReferenceError: 'nothere' is not defined")
    check(aeros, '(function () { throw new Error("my own") })()', 'Error: my own')

    # the maths: AerOS's own (the FPU's instructions), to the last digit
    check(aeros, 'Math.pow(2, 10) + " " + Math.pow(-8, 3) + " " + Math.pow(10, -2)', '1024 -512 0.01')
    check(aeros, 'Math.exp(1) + " " + Math.exp(0)', '2.718281828459045 1')
    check(aeros, 'Math.log(10) + " " + Math.log(1) + " " + Math.log(0)', '2.302585092994046 0 -Infinity')
    # (the same number as a person writes it; mujs prints this one's last digit as 2, where other engines print 1)
    check(aeros, 'Math.sqrt(2) === 1.4142135623730951 && Math.sqrt(16) === 4 && Math.atan2(1, 1) === Math.PI / 4', 'true')
    check(aeros, 'Math.atan(1) + " " + Math.asin(1)', '0.7853981633974483 1.5707963267948966')
    check(aeros, 'Math.acos(0) + " " + Math.tan(0)', '1.5707963267948966 0')
    check(aeros, 'Math.ceil(2.1) + " " + Math.floor(-2.1) + " " + Math.round(2.5)', '3 -3 3')
    check(aeros, 'Math.abs(-3) + " " + Math.max(1, 9, 4) + " " + Math.min(2, 1)', '3 9 1')
    # (arithmetic is the usual IEEE doubles: only how a number is written can differ from other engines, in the last
    # of its 17 digits, as mujs prints with the Grisu2 method, which isn't always the shortest or the closest)
    check(aeros, '0.1 + 0.2 === 0.30000000000000004 && 0.1 + 0.7 === 0.7999999999999999', 'true')
    check(aeros, '(255).toString(16) + " " + (1 / 3) + " " + 1e21', 'ff 0.3333333333333333 1e+21')
    check(aeros, '(123.456).toFixed(1) + " " + parseFloat("2.5e3x")', '123.5 2500')
    # (numbers as text with a number of digits, which AerOS's printing can't do: sys/js.c does it)
    check(aeros, '(1234.5678).toFixed(2) + " " + (-1.5).toFixed(3) + " " + (7).toFixed(0)', '1234.57 -1.500 7')
    check(aeros, '(0.000123).toExponential(2) + " " + (123456).toPrecision(3)', '1.23e-4 1.23e+5')
    check(aeros, '(3.14159).toPrecision(3) + " " + (1e20).toFixed(2) + " " + (0).toFixed(2)', '3.14 100000000000000000000.00 0.00')

    # the clock: Date works from AerOS's (UTC), leap days and the days before 1970 included
    check(aeros, 'new Date(Date.UTC(2024, 1, 29)).toISOString()', '2024-02-29T00:00:00.000Z')
    check(aeros, 'new Date(-86400000).toISOString() + " " + new Date(0).getUTCDay()', '1969-12-31T00:00:00.000Z 4')
    check(aeros, 'Date.UTC(2026, 10, 29, 12, 30)', '1795955400000')
    check(aeros, 'Date.now() > 1700000000000 && Date.now() < 4000000000000', 'true')

    # console.log prints, and the answer follows
    aeros.cls()
    aeros.run('print(jsrun("console.log(\\"seen\\", 1 + 1); 5"))')
    aeros.expect_line('seen 2')

    # what holds a script in: an end to a loop that has none, to recursion, and to memory, and the engine is
    # fine afterwards (each script is a new engine)
    check(aeros, '(function () { while (true) {} })()', 'script ran too long')
    check(aeros, '(function f() { return f() })()', 'Error: call stack overflow')
    check(aeros, '(function () { var s = "x"; for (;;) { s += s } })()', 'out of memory')
    check(aeros, '(function () { var a = []; for (;;) { a.push({x: 1}) } })()', 'out of memory')
    check(aeros, 'JSON.parse(Array(5000).join("["))', 'stack overflow')
    check(aeros, 'eval(Array(300).join("(") + "1" + Array(300).join(")"))', 'SyntaxError: (eval):1: too much recursion')
    check(aeros, '6 * 7', '42')
