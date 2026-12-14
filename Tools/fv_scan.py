#!/usr/bin/env python3
"""taoyao-uefi :: scan a blob for UEFI firmware-volume headers (FFSv2) and FFS files."""
import sys, struct, uuid, os

FFS2 = uuid.UUID("8c8ce578-8a3d-4f1c-9935-896185c32dd3")   # EFI_FIRMWARE_FILE_SYSTEM2_GUID
FFS3 = uuid.UUID("5473c07a-3dcb-4dca-bd6f-1e9689e7349a")
FFS1 = uuid.UUID("7a9354d9-0468-444a-81ce-0bf617d890df")

def guid_le(b):
    return uuid.UUID(bytes_le=b)

def find_fvs(data):
    out = []
    for i in range(0, len(data) - 0x38, 8):
        if data[i:i+4] == b"\x00\x00\x00\x00" or True:
            g = data[i+0x10:i+0x20]
            if len(g) == 16 and guid_le(g) in (FFS2, FFS3, FFS1):
                if data[i+0x28:i+0x2c] == b"_FVH":
                    fvlen = struct.unpack_from("<Q", data, i+0x20)[0]
                    attrs = struct.unpack_from("<I", data, i+0x2c)[0]
                    hdr = struct.unpack_from("<H", data, i+0x30)[0]
                    rev = data[i+0x37]
                    out.append(dict(off=i, fs=str(guid_le(g)), fvlen=fvlen, attrs=attrs,
                                    hdrlen=hdr, revision=rev))
    return out

def main():
    p = sys.argv[1]
    d = open(p, "rb").read()
    fvs = find_fvs(d)
    print(f"== {os.path.basename(p)}  size={len(d)}  FV count={len(fvs)}")
    for fv in fvs:
        print(f"  FV @0x{fv['off']:08x} rev={fv['revision']} len=0x{fv['fvlen']:x} "
              f"hdr=0x{fv['hdrlen']:x} attrs=0x{fv['attrs']:x} fs={fv['fs'][:8]}")

if __name__ == "__main__":
    main()
