import shrike, utime
from machine import Pin
def probe(ms=4000):
    nr = Pin(14, Pin.OUT); ud = Pin(15, Pin.OUT)
    nr.value(0); utime.sleep_ms(200); nr.value(1); ud.value(1)
    cp = [Pin(p, Pin.IN) for p in (2, 1, 3, 0)]
    ch = 0; prev = -1; seen = 0
    t = utime.ticks_ms()
    while utime.ticks_diff(utime.ticks_ms(), t) < ms:
        v = 0
        for i in range(4):
            v |= cp[i].value() << i
        if v != prev:
            ch += 1; prev = v; seen |= 1 << v
    return ch, bin(seen).count('1')
def trial(fn, n):
    for k in range(n):
        shrike.flash(fn)
        print('R', fn, k, probe())
