import struct

held = struct.unpack("<I", open("cycle.txt","rb").read(4))[0]
f = open("wave_0037.ppm","rb")
f.readline(); f.readline(); f.readline()
raw = f.read()
f.close()
h = 0
for i in range(0, len(raw), 3072):
    h = (h + raw[i]) & 0xFFFFFFFF
h = ((h >> 13) ^ (h << 5)) & 0xFFFFFFFF
new = held ^ h
open("cycle.txt","wb").write(struct.pack("<I", new))
print(f"   shift: 0x{held:08x} ^ 0x{h:08x} = 0x{new:08x}")
