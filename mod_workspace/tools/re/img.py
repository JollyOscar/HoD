import re, struct, sys
import os
# Guest memory dump produced by running the exe with HRMOD_DUMP_IMAGE=<dir> (see mod_extras.cpp)
IMG = os.environ.get("HOD_GUEST_IMAGE", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "re_dump", "guest_image.bin"))
BASE = 0x82000000
data = open(IMG, "rb").read()

def u32(a):
    o = a - BASE
    return struct.unpack(">I", data[o:o+4])[0]

def cstr(a, n=64):
    o = a - BASE
    e = data.find(b"\0", o, o + n)
    return data[o:e if e >= 0 else o + n]

def find_str(pat):
    out = []
    for m in re.finditer(pat, data):
        out.append((BASE + m.start(), m.group(0)))
    return out

if __name__ == "__main__":
    cmd = sys.argv[1]
    if cmd == "bounds":
        print([u32(0x821D4878 + 4 * i) for i in range(17)])
    elif cmd == "str":
        for a, s in find_str(sys.argv[2].encode())[:int(sys.argv[3]) if len(sys.argv) > 3 else 50]:
            # print the whole surrounding C string
            o = a - BASE
            st = o
            while st > 0 and data[st - 1] != 0 and o - st < 80:
                st -= 1
            print(hex(BASE + st), cstr(BASE + st, 120))
    elif cmd == "u32":
        a = int(sys.argv[2], 16)
        n = int(sys.argv[3]) if len(sys.argv) > 3 else 16
        for i in range(n):
            print(hex(a + 4 * i), hex(u32(a + 4 * i)))
    elif cmd == "xref":
        # find 32-bit big-endian occurrences of a value in the image
        v = struct.pack(">I", int(sys.argv[2], 16))
        for m in re.finditer(re.escape(v), data):
            print(hex(BASE + m.start()))
