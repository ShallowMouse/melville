#!/usr/bin/env python3
"""Builds the meter bridge's release files (MELVILLE's build runs it):
   <out>/METER BRIDGE-<version>.bin   the package, signed: what MELVILLE carries and puts on a bridge
   <out>/meterbridge.bin              the same, under a fixed name (the installer downloads it)
   <out>/meterbridge-install.sh       the one-line installer, with the public key, launcher and service in it
Usage: make_release.py <private key.pem> <out folder>"""
import base64
import io
import os
import struct
import subprocess
import sys
import tarfile
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def package():
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz") as t:
        for f in sorted(os.listdir(os.path.join(HERE, "app"))):
            if f.endswith((".py", ".png", ".ttf", ".txt")) or f == "VERSION":
                info = t.gettarinfo(os.path.join(HERE, "app", f), arcname="meterbridge/" + f)
                info.uid = info.gid = 0
                info.uname = info.gname = "root"
                info.mtime = 0
                t.addfile(info, open(os.path.join(HERE, "app", f), "rb"))
    return buf.getvalue()


def sign(payload, key):
    with tempfile.TemporaryDirectory() as d:
        p, s = os.path.join(d, "p"), os.path.join(d, "s")
        open(p, "wb").write(payload)
        subprocess.run(["openssl", "dgst", "-sha256", "-sign", key, "-out", s, p], check=True)
        sig = open(s, "rb").read()
        # and check it against the public key the bridges carry
        r = subprocess.run(["openssl", "dgst", "-sha256", "-verify", os.path.join(HERE, "signing_key.pem"), "-signature", s, p],
                           capture_output=True, text=True)
        if "Verified OK" not in r.stdout:
            sys.exit("The signature doesn't match signing_key.pem")
    return payload + sig + struct.pack(">I", len(sig)) + b"MBSG"


def main():
    key, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    version = open(os.path.join(HERE, "app", "VERSION")).read().strip()
    signed = sign(package(), key)
    open(os.path.join(out, f"METER BRIDGE-{version}.bin"), "wb").write(signed)
    open(os.path.join(out, "meterbridge.bin"), "wb").write(signed)
    b64 = lambda f: base64.encodebytes(open(os.path.join(HERE, f), "rb").read()).decode().strip()
    s = open(os.path.join(HERE, "install.sh.in")).read()
    s = s.replace("@PUBKEY@", b64("signing_key.pem")).replace("@LAUNCH@", b64("launch.py")).replace("@SERVICE@", b64("meterbridge.service"))
    open(os.path.join(out, "meterbridge-install.sh"), "w").write(s)
    print(f"meter bridge {version}, signed")


if __name__ == "__main__":
    main()
