
import struct, sys

def exports(path):
    with open(path, "rb") as f:
        data = f.read()
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    # COFF header at e_lfanew+4 (after "PE\0\0")
    num_sections = struct.unpack_from("<H", data, e_lfanew + 4 + 2)[0]
    size_opt = struct.unpack_from("<H", data, e_lfanew + 4 + 16)[0]
    opt = e_lfanew + 4 + 20
    magic = struct.unpack_from("<H", data, opt)[0]
    # PE32+ => 0x20b
    if magic == 0x20b:
        exp_rva_off = opt + 112  # DataDirectory[0] at 112 for PE32+
    else:
        exp_rva_off = opt + 96
    exp_rva, exp_size = struct.unpack_from("<II", data, exp_rva_off)
    # sections
    sec_off = opt + size_opt
    secs = []
    for i in range(num_sections):
        o = sec_off + i * 40
        va, vs = struct.unpack_from("<II", data, o + 12)
        ra, rs = struct.unpack_from("<II", data, o + 16)
        secs.append((va, vs, ra))
    def rva2off(rva):
        for va, vs, ra in secs:
            if va <= rva < va + vs:
                return ra + (rva - va)
        return None
    if not exp_rva:
        return []
    off = rva2off(exp_rva)
    nfuncs = struct.unpack_from("<I", data, off + 20)[0]
    nnames = struct.unpack_from("<I", data, off + 24)[0]
    addr_funcs = struct.unpack_from("<I", data, off + 28)[0]
    addr_names = struct.unpack_from("<I", data, off + 32)[0]
    def rd_rva(rva):
        o2 = rva2off(rva)
        return struct.unpack_from("<I", data, o2)[0]
    out = []
    for i in range(nnames):
        nrva = rd_rva(addr_names + i * 4)
        noff = rva2off(nrva)
        name = b""
        j = noff
        while data[j] != 0:
            name += bytes([data[j]])
            j += 1
        ord_ = struct.unpack_from("<H", data, addr_funcs + i * 4)[0]
        out.append(name.decode())
    return out

names = exports(sys.argv[1])
print("total:", len(names))
astra = [n for n in names if n.lower().startswith(("astra", "arch"))]
print("astra/arch:", len(astra))
for n in astra[:60]:
    print(" ", n)
print("first 5:", names[:5])
