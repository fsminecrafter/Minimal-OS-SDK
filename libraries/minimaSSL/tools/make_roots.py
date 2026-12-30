#!/usr/bin/env python3
"""Turn a PEM bundle of root certificates into a C table for mssl_x509_verify().

  python3 tools/make_roots.py ca-certificates.crt --source "..." -o src/roots_data.c

Only the subject name and the public key of each root are kept. Skipped, with
a line on stderr: keys MinimaSSL cannot or will not use (RSA below 2048 bits,
curves other than P-256 and P-384), roots that have expired, and doubles.
Whatever is in the input becomes trusted by every Minimal-OS machine, so use
the files of the Mozilla list itself, e.g. Debian's
/usr/share/ca-certificates/mozilla/*.crt. Do NOT use /etc/ssl/certs: that also
holds roots added on this one computer, such as a company or sandbox proxy that
reads HTTPS traffic. Such paths are refused.
"""
import argparse, base64, datetime, os, re, sys

RSA = bytes.fromhex("2a864886f70d010101")
EC = bytes.fromhex("2a8648ce3d0201")
CURVES = {bytes.fromhex("2a8648ce3d030107"): ("BR_EC_secp256r1", 65),
          bytes.fromhex("2b81040022"): ("BR_EC_secp384r1", 97)}


def tlv(b, i):
    """The element at b[i]: (tag, content start, end)."""
    tag, n = b[i], b[i + 1]
    i += 2
    if n & 0x80:
        k = n & 0x7F
        if not 1 <= k <= 4:
            raise ValueError("bad DER length")
        n = int.from_bytes(b[i:i + k], "big")
        i += k
    if i + n > len(b):
        raise ValueError("DER element too long")
    return tag, i, i + n


def children(b, start, end):
    out = []
    while start < end:
        tag, s, e = tlv(b, start)
        out.append((tag, start, s, e))      # tag, element start, content, end
        start = e
    return out


def when(b, item):
    s = b[item[2]:item[3]].decode("ascii")
    if item[0] == 0x17:
        s = ("20" if int(s[:2]) < 50 else "19") + s
    return datetime.datetime.strptime(s, "%Y%m%d%H%M%SZ")


def parse(der):
    _, s, e = tlv(der, 0)
    _, s, e = tlv(der, s)
    f = children(der, s, e)
    if f[0][0] == 0xA0:
        f = f[1:]
    # serial, sigalg, issuer, validity, subject, spki
    dates = children(der, f[3][2], f[3][3])
    subject = der[f[4][1]:f[4][3]]
    alg, bits = children(der, f[5][2], f[5][3])[:2]
    oids = children(der, alg[2], alg[3])
    key = der[bits[2] + 1:bits[3]]
    return subject, when(der, dates[1]), der[oids[0][2]:oids[0][3]], \
        der[oids[1][2]:oids[1][3]] if len(oids) > 1 else b"", key


def common_name(subject):
    i = subject.rfind(b"\x55\x04\x03")
    if i < 0:
        i = subject.rfind(b"\x55\x04\x0b")
    if i < 0:
        return "?"
    _, s, e = tlv(subject, i + 3)
    return re.sub(r"[^A-Za-z0-9 .()-]", "?", subject[s:e].decode("latin-1"))


def c_bytes(name, b):
    rows = [", ".join("0x%02x" % x for x in b[i:i + 16]) for i in range(0, len(b), 16)]
    return "static const unsigned char %s[] = {\n    %s\n};\n" % (name, ",\n    ".join(rows))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pem", nargs="+")
    ap.add_argument("-o", "--output", required=True)
    ap.add_argument("--name", default="mssl_mozilla_roots")
    ap.add_argument("--source", required=True)
    a = ap.parse_args()
    for path in a.pem:
        if os.path.realpath(path).startswith(("/etc/", "/usr/local/")):
            sys.exit("%s holds this computer's own roots, not only Mozilla's" % path)
    now = datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None)
    data, table, seen = [], [], set()
    for path in a.pem:
        text = open(path, encoding="latin-1").read()
        for m in re.finditer(r"-----BEGIN CERTIFICATE-----(.+?)-----END CERTIFICATE-----",
                             text, re.S):
            dn, end, alg, param, key = parse(base64.b64decode(m.group(1)))
            cn, i, why = common_name(dn), len(table), None
            if end < now:
                why = "expired"
            elif (dn, key) in seen:
                why = "double"
            elif alg == RSA:
                _, s, e = tlv(key, 0)
                n, x = (key[k[2]:k[3]].lstrip(b"\0") for k in children(key, s, e))
                if len(n) < 256 or len(n) > 512:
                    why = "RSA key of %d bits" % (len(n) * 8)
                else:
                    data += [c_bytes("n%d" % i, n), c_bytes("e%d" % i, x)]
                    pk = "{ BR_KEYTYPE_RSA, { .rsa = { U(n%d), sizeof n%d, U(e%d), sizeof e%d } } }" % (i, i, i, i)
            elif alg == EC and param in CURVES and len(key) == CURVES[param][1]:
                data.append(c_bytes("n%d" % i, key))
                pk = "{ BR_KEYTYPE_EC, { .ec = { %s, U(n%d), sizeof n%d } } }" % (CURVES[param][0], i, i)
            else:
                why = "unsupported key"
            if why:
                print("skipped %s: %s" % (cn, why), file=sys.stderr)
                continue
            seen.add((dn, key))
            data.append("/* %s */\n" % cn + c_bytes("d%d" % i, dn))
            table.append("    { { U(d%d), sizeof d%d }, BR_X509_TA_CA, %s }," % (i, i, pk))
    if not table:
        sys.exit("no usable certificates")
    source = re.sub(r"[^A-Za-z0-9 .,:()/+~-]", "?", a.source)
    with open(a.output, "w") as f:
        f.write("/* Made by tools/make_roots.py. Do not edit.\n * Source: %s\n * %d roots. */\n"
                % (source, len(table)))
        f.write('#include "bearssl/bearssl.h"\n#include "minimaSSL/x509.h"\n\n'
                "/* BearSSL's struct has no const, but it never writes here. */\n"
                "#define U(x) ((unsigned char*)(x))\n\n")
        f.write("\n".join(data))
        f.write("\nstatic const br_x509_trust_anchor anchors[] = {\n%s\n};\n\n" % "\n".join(table))
        f.write('const mssl_root_list %s = {\n    anchors, sizeof anchors / sizeof anchors[0], "%s"\n};\n'
                % (a.name, source))
    print("%d roots" % len(table), file=sys.stderr)


main()
