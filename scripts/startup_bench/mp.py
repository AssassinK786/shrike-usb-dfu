import os
import serial, sys, time, base64
def open_(port=os.path.expanduser('~/ttyCOM3')):
    s = serial.Serial(port, 115200, timeout=1)
    return s
def raw(s):
    s.write(b'\x03\x03'); time.sleep(0.2); s.reset_input_buffer()
    s.write(b'\x01'); time.sleep(0.2)
    d = s.read_until(b'>')
def run(s, code, timeout=60):
    s.write(code.encode() + b'\x04')
    t = time.time(); buf = b''
    while time.time() - t < timeout:
        buf += s.read(s.in_waiting or 1)
        if buf.count(b'\x04') >= 2 and buf.endswith(b'\x04>'):
            break
    ok = buf[:2] == b'OK'
    parts = buf[2:].split(b'\x04')
    return parts[0].decode(errors='replace'), parts[1].decode(errors='replace') if len(parts) > 1 else ''
def put(s, local, remote):
    data = open(local, 'rb').read()
    out, err = run(s, "f=open(%r,'wb')\nimport binascii\n" % remote)
    for i in range(0, len(data), 1024):
        out, err = run(s, "f.write(binascii.a2b_base64(%r))\n" % base64.b64encode(data[i:i+1024]).decode())
        if err: print('ERR', err); break
    print(run(s, "f.close()\nimport os\nprint(os.stat(%r))" % remote))
if __name__ == '__main__':
    s = open_(); raw(s)
    cmd = sys.argv[1]
    if cmd == 'put': put(s, sys.argv[2], sys.argv[3])
    elif cmd == 'exec':
        code = open(sys.argv[2]).read() if len(sys.argv) > 2 else sys.stdin.read()
        o, e = run(s, code, int(sys.argv[3]) if len(sys.argv) > 3 else 60); print(o); print(e, file=sys.stderr)
