"""Memory protection with paging (src/sys/paging.c): page 0, the kernel's code and every stack's
guard page fault, and the error screen says why in plain words. The faults are caused on purpose
by the hidden FAULTTEST command, which only exists when the kernel's command line has the word
"faulttest"."""

import time

from aeros import GUEST_PROMPT


def crash(t, what):
    """Boot with FAULTTEST, run `faulttest what`, and wait for the error screen. Gives the machine
    and what the serial port said about the exception."""
    aeros = t.boot(words='fast faulttest')
    aeros.wait_for(GUEST_PROMPT, 60)
    aeros.ask('faulttest ' + what)
    start = time.time()
    while '*** CPU EXCEPTION' not in aeros.serial():
        if time.time() - start > 30:
            aeros.fail(f'faulttest {what} did not stop AerOS with the exception screen')
        time.sleep(0.1)
    time.sleep(0.5)   # the rest of the lines
    return aeros, aeros.serial().split('*** CPU EXCEPTION', 1)[1]


def expect_report(aeros, report, *texts):
    """Every text must be both in the serial report and on the (text mode) screen."""
    for text in texts:
        if text not in report:
            aeros.fail(f'the serial report has no {text!r}:\n{report}')
    aeros.expect(*(text.split(': ', 1)[1] for text in texts if text.startswith('reason: ')))


def test_paging_is_on(t):
    aeros = t.boot()
    aeros.wait_for(GUEST_PROMPT, 60)
    if '[ OK ] Memory protection: paging on' not in aeros.serial():
        aeros.fail('the boot log does not say paging is on')
    # without "faulttest" on the command line there is no such command
    aeros.run('faulttest null')
    if '*** CPU EXCEPTION' in aeros.serial():
        aeros.fail('FAULTTEST worked without "faulttest" on the command line')


def test_null_pointer(t):
    aeros, report = crash(t, 'null')
    expect_report(aeros, report, 'PAGE FAULT', 'reason: NULL pointer', 'address: 00000000 (read, page not mapped)',
                  'thread: main')
    aeros.expect('CPU EXCEPTION 14 >> PAGE FAULT', 'REASON: NULL pointer', 'THREAD: main')


def test_write_to_kernel_code(t):
    aeros, report = crash(t, 'code')
    expect_report(aeros, report, 'PAGE FAULT', 'reason: write to read-only kernel code',
                  '(write, page is read-only)')
    aeros.expect('REASON: write to read-only kernel code')


def test_stack_overflow_in_a_thread(t):
    aeros, report = crash(t, 'stack')
    expect_report(aeros, report, 'DOUBLE FAULT', 'reason: stack overflow in thread "overflow"',
                  'the stack ran into its guard page', 'thread: overflow')
    aeros.expect('REASON: stack overflow in thread "overflow"')


def test_stack_overflow_in_main(t):
    aeros, report = crash(t, 'mainstack')
    expect_report(aeros, report, 'DOUBLE FAULT', 'reason: stack overflow in thread "main"')


def test_address_not_mapped(t):
    aeros, report = crash(t, 'wild')
    expect_report(aeros, report, 'PAGE FAULT', 'reason: address not mapped', 'address: c0000000 (read, page not mapped)')
