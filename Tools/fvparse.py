#!/usr/bin/env python3
"""
taoyao-uefi :: UEFI Firmware Volume / FFS parser (dependency-free).

Supports FFSv1/v2/v3 volumes, FFS file walk, section walk (including nested
FV_IMAGE recursion), EFI_STANDARD_COMPRESSION (LZMA) and GUID-defined LZMA /
LZMAF86 / CRC32. Extracts PE32/TE sections and nested FVs.

Tiano compression is counted and reported as unsupported rather than guessed.
"""
import sys, struct, uuid, os, json, lzma, argparse

FS_GUID_HEX = {
    "78e58c8c3d8a1c4f99358961" "85c32dd3",  # FFSv2 (bytes_le)
    "7ac07354cb3dca4dbd6f1e9689e7349a",     # FFSv3
    "d954937a68044a4481ce0bf617d890df",     # FFSv1
}

FS_GUIDS = {
    "8c8ce578-8a3d-4f1c-9935-896185c32dd3": "FFSv2",
    "5473c07a-3dcb-4dca-bd6f-1e9689e7349a": "FFSv3",
    "7a9354d9-0468-444a-81ce-0bf617d890df": "FFSv1",
}
LZMA_GUID   = uuid.UUID("ee4e5898-3914-4259-9d6e-dc7bd79403cf")
TIANO_GUID  = uuid.UUID("a31280ad-481e-41b6-95e8-127f4c984779")
CRC32_GUID  = uuid.UUID("fc1bcdb0-7d31-49aa-936a-a4600d9dd083")
LZMAF86_GUID = uuid.UUID("d42ae6bd-1352-4bfb-909a-ca72a6eae889")

FFS_TYPES = {
    0x01: "RAW", 0x02: "FREEFORM", 0x03: "SECURITY_CORE", 0x04: "PEI_CORE",
    0x05: "DXE_CORE", 0x06: "PEIM", 0x07: "DRIVER", 0x08: "COMBINED_PEIM_DRIVER",
    0x09: "APPLICATION", 0x0A: "MM", 0x0B: "FIRMWARE_VOLUME_IMAGE",
    0x0C: "COMBINED_MM_DXE", 0x0D: "MM_CORE", 0x0E: "MM_STANDALONE",
    0x0F: "MM_CORE_STANDALONE", 0xF0: "FFS_PAD",
}
SEC_TYPES = {
    0x01: "COMPRESSION", 0x02: "GUID_DEFINED", 0x03: "DISPOSABLE",
    0x10: "PE32", 0x11: "PIC", 0x12: "TE", 0x13: "DXE_DEPEX", 0x14: "VERSION",
    0x15: "USER_INTERFACE", 0x16: "COMPATIBILITY16", 0x17: "FV_IMAGE",
    0x18: "FREEFORM_SUBTYPE_GUID", 0x19: "RAW", 0x1B: "PEI_DEPEX", 0x1C: "MM_DEPEX",
    0x1D: "CRC32", 0x1E: "PAD",
}

def g(b): return uuid.UUID(bytes_le=b)
def u24(b, o): return b[o] | (b[o+1] << 8) | (b[o+2] << 16)

def decomp_lzma(data):
    try:
        return lzma.decompress(data, format=lzma.FORMAT_ALONE), None
    except Exception as e1:
        try:
            filt = [{"id": lzma.FILTER_LZMA1,
                     "dict_size": int.from_bytes(data[1:5], "little"),
                     "lc": data[0] % 9, "lp": (data[0] // 9) % 5, "pb": data[0] // 45}]
            return lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=filt).decompress(data[5:]), None
        except Exception as e2:
            return None, f"{e1} / {e2}"

class Ctx:
    def __init__(self):
        self.fvs = []; self.sections = []; self.unsupported = []
        self.extract_dir = None; self.extracted = 0

    def ext(self, name, data, sub=""):
        if not self.extract_dir: return
        d = os.path.join(self.extract_dir, sub)
        os.makedirs(d, exist_ok=True)
        safe = "".join(c if c.isalnum() or c in "-_. " else "_" for c in name)[:140]
        with open(os.path.join(d, safe), "wb") as f:
            f.write(data)
        self.extracted += 1

CTX = Ctx()

def walk_sections(data, end, path, depth=0):
    off = 0
    ui_name = None
    raws = []
    while off + 4 <= end:
        size = u24(data, off); stype = data[off + 3]
        if size < 4 or off + size > end:
            break
        body = data[off + 4:off + size]
        tname = SEC_TYPES.get(stype, f"0x{stype:02x}")
        node = {"path": path, "type": tname, "size": size, "depth": depth}
        CTX.sections.append(node)
        if stype == 0x19 or stype == 0x02:
            raws.append(body)

        if stype in (0x01, 0x02) and depth < 8:
            inner = None
            if stype == 0x01:
                ctype = body[4]; payload = body[5:]
                if ctype == 0:
                    inner = payload; node["compression"] = "none"
                elif ctype == 1:
                    inner, err = decomp_lzma(payload)
                    node["compression"] = "LZMA" if inner else f"LZMA_FAIL: {err}"
                    if not inner: CTX.unsupported.append((path, "LZMA", err))
                elif ctype == 2:
                    node["compression"] = "Tiano(unsupported)"
                    CTX.unsupported.append((path, "Tiano", "not implemented"))
            else:
                gd = g(body[:16]); doff = struct.unpack_from("<H", body, 16)[0]
                # EFI_GUID_DEFINED_SECTION.DataOffset is relative to the
                # *section header* start (body begins 4 bytes later).
                payload = body[max(doff - 4, 20):]
                if gd == LZMA_GUID:
                    inner, err = decomp_lzma(payload)
                    node["compression"] = "LZMA(guid)" if inner else f"LZMA_FAIL: {err}"
                    if not inner: CTX.unsupported.append((path, "LZMA-guid", err))
                elif gd == CRC32_GUID:
                    inner = payload[4:]; node["compression"] = "CRC32"
                elif gd == LZMAF86_GUID:
                    inner, err = decomp_lzma(payload)
                    node["compression"] = "LZMAF86" if inner else f"LZMAF86_FAIL: {err}"
                elif gd == TIANO_GUID:
                    inner = None
                    node["compression"] = "Tiano(unsupported)"
                    CTX.unsupported.append((path, "Tiano-guid", "not implemented"))
                elif payload[:2] == b"\x1f\x8b":
                    # Qualcomm GUID 1d301fe9-be79-4353-91c2-d23bc959ae0c carries gzip
                    import gzip as _gz
                    try:
                        inner = _gz.decompress(payload)
                        node["compression"] = "gzip(qcom 1d301fe9)"
                    except Exception as e:
                        inner = None
                        node["compression"] = f"gzip_FAIL: {e}"
                        CTX.unsupported.append((path, "gzip", str(e)))
                else:
                    import zlib as _zl
                    if payload[:1] in (b"\x78",) and len(payload) > 2:
                        try:
                            inner = _zl.decompress(payload)
                            node["compression"] = "zlib(sniffed)"
                        except Exception:
                            inner = payload
                            node["compression"] = f"guid {gd} passthrough"
                    else:
                        inner = payload
                        node["compression"] = f"guid {gd} passthrough"
            if inner:
                node["decompressed_size"] = len(inner)
                sub_ui, sub_raws = walk_sections(inner, len(inner), path + "/", depth + 1)
                ui_name = ui_name or sub_ui
                raws.extend(sub_raws)

        elif stype == 0x15:
            try:
                nm = body.decode("utf-16-le").rstrip("\x00")
                if nm and all(32 <= ord(c) < 0x2FFF for c in nm):
                    node["ui"] = nm; ui_name = nm
            except Exception:
                pass
        elif stype == 0x17:
            nested = None
            o = body.find(b"_FVH", 0, 256)
            if o >= 0x28 and body[o - 0x18:o - 0x08].hex() in FS_GUID_HEX:
                nested = body[o - 0x28:]
            if nested:
                node["nested_fv"] = True
                CTX.ext("fv_" + path.replace("/", "_"), nested, "fv")
                parse_fv(0, nested, prefix=path + "/")
            else:
                node["nested_fv"] = "header not found"
        elif stype == 0x10:
            CTX.ext("pe32_" + path.replace("/", "_"), body, "pe32")
        elif stype == 0x12:
            CTX.ext("te_" + path.replace("/", "_"), body, "te")

        off += (size + 3) & ~3
    return ui_name, raws

def parse_fv(off, data, prefix=""):
    if off + 0x38 > len(data) or data[off + 0x28:off + 0x2c] != b"_FVH":
        return None
    fs = str(g(data[off + 0x10:off + 0x20]))
    fvlen = struct.unpack_from("<Q", data, off + 0x20)[0]
    hdrlen = struct.unpack_from("<H", data, off + 0x30)[0]
    fv = {"offset": off, "fs": FS_GUIDS.get(fs, fs), "length": fvlen,
          "header_len": hdrlen, "prefix": prefix, "files": [],
          "attributes": struct.unpack_from("<I", data, off + 0x2c)[0]}
    if fvlen < hdrlen or off + fvlen > len(data):
        fv["error"] = "bad length"; CTX.fvs.append(fv); return fv
    p, end = off + hdrlen, off + fvlen
    while p + 24 <= end:
        name = g(data[p:p + 16]); ftype = data[p + 18]; fsize = u24(data, p + 20)
        if fsize == 0xFFFFFF or fsize < 24 or p + fsize > end:
            break
        ffs = {"name": str(name), "type": FFS_TYPES.get(ftype, f"0x{ftype:02x}"),
               "size": fsize, "offset": p - off, "prefix": prefix, "ui": None}
        fv["files"].append(ffs)
        fpath = f"{prefix}{ffs['type']}_{str(name)[:8]}_{p - off:x}"
        _ui, _raws = walk_sections(data[p + 24:p + fsize], fsize - 24, fpath)
        ffs["ui"] = _ui
        if _ui and _raws and CTX.extract_dir:
            blob = max(_raws, key=len)
            if len(blob) > 8:
                CTX.ext("raw_" + _ui + ".bin", blob, "raw")
        p += (fsize + 7) & ~7
    CTX.fvs.append(fv)
    return fv

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("blob"); ap.add_argument("--json"); ap.add_argument("--extract")
    a = ap.parse_args()
    blob = open(a.blob, "rb").read()
    CTX.extract_dir = a.extract
    i = 0
    while i < len(blob) - 0x38:
        if blob[i + 0x28:i + 0x2c] == b"_FVH" and parse_fv(i, blob):
            i += 0x1000; continue
        i += 0x1000

    print(f"== {os.path.basename(a.blob)}  FV={len(CTX.fvs)}  "
          f"FFS={sum(len(f['files']) for f in CTX.fvs)}  sections={len(CTX.sections)}")
    for fv in CTX.fvs:
        print(f"\nFV @0x{fv['offset']:08x} {fv['fs']} len=0x{fv['length']:x} "
              f"files={len(fv['files'])} prefix={fv['prefix'][:40]}")
        for f in fv["files"]:
            ui = f"  UI={f['ui']}" if f["ui"] else ""
            print(f"  {f['type']:<22} {f['name']}  size=0x{f['size']:<7x}{ui}")
    if CTX.unsupported:
        agg = {}
        for p, k, e in CTX.unsupported: agg[k] = agg.get(k, 0) + 1
        print(f"\nUNSUPPORTED: {agg}")
    print(f"extracted objects: {CTX.extracted}")
    if a.json:
        json.dump({"fvs": CTX.fvs, "sections": CTX.sections}, open(a.json, "w"), indent=1)
        print(f"json -> {a.json}")

if __name__ == "__main__":
    main()
