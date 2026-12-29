#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# PROVENANCE: trx64-mc core repositories' tools/cor_part.py (MultiCore T53; Alex Damhuis' code in both). Changed here: the part is read from the
# bitstream (pack-large) or the .cor's manifest (check), so every call goes through here, and `part` and `same-app` are new.
"""The SDK's cor_pack.py for a .cor of either FPGA part, the XC7A50T or the XC7A100T (U54).

  cor_part.py part FILE.bit                                  prints xc7a50t or xc7a100t, from the part name in the .bit header
  cor_part.py same-app A.cor B.cor                           A is of the XC7A50T, B of the XC7A100T, and both hold the same app, description and files
  cor_part.py <the SDK's tools/cor_pack.py> pack-large ...   cor_pack.py for the part of its --bit
  cor_part.py <the SDK's tools/cor_pack.py> check FILE.cor   cor_pack.py for the part the manifest names

An SDK whose cor_pack knows both parts (cor_pack.PARTS) gets `--fpga xc7a100t`. An older one compares every bitstream with the constant IDCODE_XC7A50T
and writes "xc7a50t" into the manifest: there the constant is set to the 100T's IDCODE and pack_large's argument fpga to its name, for this process
only. For the 50T nothing is changed."""
import inspect
import os
import re
import sys

IDCODES = {"xc7a50t": 0x0362C093, "xc7a100t": 0x03631093}


def bit_part(path):
    """The .bit header's field b holds the part, e.g. 7a100tfgg484; it lies before the sync word."""
    head = open(path, "rb").read(4096).split(b"\xaa\x99\x55\x66")[0]
    m = re.search(rb"b\x00.(7a(?:50|100)t)[a-z]+[0-9]+[^\x00]*\x00c", head, re.S)
    if not m:
        raise SystemExit("cor_part.py: %s: no XC7A50T or XC7A100T in its header" % path)
    return "xc" + m.group(1).decode()


def cor(path):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import emu_ops
    try:
        man, recs, _ = emu_ops.read_cor(path)
    except emu_ops.Failed as e:
        raise SystemExit("cor_part.py: %s" % e)
    fpga = man.get("fpga")
    if fpga not in IDCODES or int(str(man.get("idcode")), 16) != IDCODES[fpga]:
        raise SystemExit("cor_part.py: %s: fpga %r with IDCODE %r" % (path, fpga, man.get("idcode")))
    return man, recs


def same_app(a, b):
    (ma, ra), (mb, rb) = cor(a), cor(b)
    if (ma["fpga"], mb["fpga"]) != ("xc7a50t", "xc7a100t"):
        raise SystemExit("cor_part.py: %s is of the %s, %s of the %s" % (a, ma["fpga"], b, mb["fpga"]))
    for k in ("id", "name", "version"):
        if ma[k] != mb[k]:
            raise SystemExit("cor_part.py: %s: %r and %r" % (k, ma[k], mb[k]))
    if set(ra) != set(rb):
        raise SystemExit("cor_part.py: records %s and %s" % (sorted(ra), sorted(rb)))
    for t in sorted(set(ra) - {1, 5}):          # 1 the manifest, 5 the bitstream
        if ra[t] != rb[t]:
            raise SystemExit("cor_part.py: record %d differs between %s and %s" % (t, a, b))
    if ra.get(5) == rb.get(5):
        raise SystemExit("cor_part.py: %s and %s hold the same bitstream" % (a, b))
    print("    %s and %s: one app, two bitstreams" % (os.path.basename(a), os.path.basename(b)))


def option(args, name):
    for i, x in enumerate(args):
        if x == name and i + 1 < len(args):
            return args[i + 1]
        if x.startswith(name + "="):
            return x[len(name) + 1:]
    raise SystemExit("cor_part.py: no %s" % name)


def rom_sums_two_files(descrec):
    """SDK 0.10.0's rom_sums_files merges the description files as they are and so refuses ours: menu.toml and desc.toml each name the TOML A
    (`toml_a`), which compile_files takes out of each file before it merges. Here the key goes out the same way."""
    if hasattr(descrec, "rom_sums_files"):
        def rom_sums_files(files):
            docs = [(name, descrec.toml_loads(text)) for name, text in files]
            for _, doc in docs:
                doc.pop("toml_a", None)
            return descrec.rom_sums(descrec.merge_docs(docs))
        descrec.rom_sums_files = rom_sums_files


def main(argv):
    if len(argv) == 2 and argv[0] == "part":
        print(bit_part(argv[1]))
        return 0
    if len(argv) == 3 and argv[0] == "same-app":
        same_app(argv[1], argv[2])
        return 0
    if len(argv) < 3 or argv[1] not in ("pack-large", "check"):
        raise SystemExit(__doc__)
    args = argv[1:]
    fpga = bit_part(option(args, "--bit")) if args[0] == "pack-large" else cor(args[-1])[0]["fpga"]
    sys.path.insert(0, os.path.dirname(os.path.abspath(argv[0])))
    import cor_pack
    rom_sums_two_files(cor_pack.descrec)
    if fpga == "xc7a50t":
        return cor_pack.main(args)
    if hasattr(cor_pack, "PARTS"):
        return cor_pack.main(args + (["--fpga", fpga] if args[0] == "pack-large" else []))
    cor_pack.IDCODE_XC7A50T = IDCODES[fpga]
    pack = cor_pack.pack_large
    sig = inspect.signature(pack)

    def pack_100t(*a, **k):
        b = sig.bind(*a, **k)
        b.arguments["fpga"] = fpga
        return pack(*b.args, **b.kwargs)
    cor_pack.pack_large = pack_100t
    return cor_pack.main(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
