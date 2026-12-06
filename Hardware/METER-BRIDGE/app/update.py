"""Updates from MELVILLE: it posts the signed package to http://<bridge>/update with the key the bridge
gave when it was paired (X-Hawthorne-Key, as the HAWTHORNE box takes it). The package is a tar.gz of
this folder, then its RSA signature, then the signature's length (4 bytes) and "MBSG". Only a package
signed with MELVILLE's key is taken; it goes in beside the one running, and the launcher switches to
it - and back again if it won't start."""
import hmac
import io
import json
import os
import shutil
import struct
import subprocess
import tarfile
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.environ.get("METERBRIDGE_ROOT", "/opt/meterbridge")
PUBKEY = os.environ.get("METERBRIDGE_PUBKEY", "/etc/meterbridge/signing_key.pem")
STATE_DIR = os.environ.get("METERBRIDGE_STATE", "/var/lib/meterbridge")
MAX_SIZE = 32 * 1024 * 1024


def split(data):
    """(payload, signature), or raises ValueError."""
    if len(data) < 8 or data[-4:] != b"MBSG":
        raise ValueError("not a meter bridge package")
    n = struct.unpack(">I", data[-8:-4])[0]
    if n < 128 or n > 1024 or n + 8 > len(data):
        raise ValueError("its signature is missing")
    return data[:-(n + 8)], data[-(n + 8):-8]


def verify(payload, signature, pubkey=PUBKEY):
    with tempfile.TemporaryDirectory() as d:
        p, s = os.path.join(d, "p"), os.path.join(d, "s")
        open(p, "wb").write(payload)
        open(s, "wb").write(signature)
        r = subprocess.run(["openssl", "dgst", "-sha256", "-verify", pubkey, "-signature", s, p],
                           capture_output=True, text=True)
        return r.returncode == 0 and "Verified OK" in r.stdout


def version_of(payload):
    with tarfile.open(fileobj=io.BytesIO(payload), mode="r:gz") as t:
        m = t.getmember("meterbridge/VERSION")
        return t.extractfile(m).read().decode().strip()


def install(payload, root=ROOT):
    """Unpacks it beside the running one and points 'current' at it. Returns the version."""
    version = version_of(payload)
    if not version.replace(".", "").replace("-", "").isalnum():
        raise ValueError("odd version")
    releases = os.path.join(root, "releases")
    os.makedirs(releases, exist_ok=True)
    dest = os.path.join(releases, version)
    tmp = dest + ".new"
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    with tarfile.open(fileobj=io.BytesIO(payload), mode="r:gz") as t:
        for m in t.getmembers():
            if not m.name.startswith("meterbridge/") or ".." in m.name or m.issym() or m.islnk():
                raise ValueError("unexpected file in the package: " + m.name)
        t.extractall(tmp, filter="data") if hasattr(tarfile, "data_filter") else t.extractall(tmp)
    shutil.rmtree(dest, ignore_errors=True)
    os.rename(os.path.join(tmp, "meterbridge"), dest)
    shutil.rmtree(tmp, ignore_errors=True)
    current = os.path.join(root, "current")
    previous = os.path.realpath(current) if os.path.exists(current) else ""
    link = current + ".tmp"
    if os.path.lexists(link):
        os.remove(link)
    os.symlink(dest, link)
    os.replace(link, current)
    # the launcher goes back to `previous` if this one won't start (a few tries)
    if previous and previous != dest:
        os.makedirs(STATE_DIR, exist_ok=True)
        json.dump({"previous": previous, "tries": 0}, open(os.path.join(STATE_DIR, "trial.json"), "w"))
    # keep the newest three
    vs = sorted((v for v in os.listdir(releases) if not v.endswith(".new")),
                key=lambda v: os.path.getmtime(os.path.join(releases, v)), reverse=True)
    for v in vs[3:]:
        if os.path.join(releases, v) not in (dest, previous):
            shutil.rmtree(os.path.join(releases, v), ignore_errors=True)
    return version


class Server:
    """POST /update. `key()` gives the key it was paired with; `on_installed(version)` restarts it."""

    def __init__(self, key, on_installed, on_progress=None, port=80):
        owner = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def _answer(self, code, text):
                body = text.encode()
                self.send_response(code)
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do_GET(self):
                self._answer(200, "MELVILLE meter bridge")

            def do_POST(self):
                if self.path.rstrip("/") != "/update":
                    return self._answer(404, "no such thing")
                k = owner.key() or ""
                if not k or not hmac.compare_digest(self.headers.get("X-Hawthorne-Key", ""), k):
                    return self._answer(403, "not paired with this MELVILLE: pair it again")
                n = int(self.headers.get("Content-Length", "0"))
                if n <= 0 or n > MAX_SIZE:
                    return self._answer(400, "that's not an update")
                data = bytearray()
                while len(data) < n:
                    chunk = self.rfile.read(min(65536, n - len(data)))
                    if not chunk:
                        break
                    data += chunk
                    if owner.on_progress:
                        owner.on_progress(len(data) / n)
                if len(data) < n:
                    return self._answer(400, "the update broke off")
                try:
                    payload, sig = split(bytes(data))
                    if not verify(payload, sig):
                        return self._answer(400, "the update isn't signed by MELVILLE: not taken")
                    version = install(payload)
                except (ValueError, OSError, tarfile.TarError, KeyError) as e:
                    return self._answer(400, "couldn't install it: " + str(e))
                self._answer(200, "installed " + version)
                threading.Timer(0.8, lambda: owner.on_installed(version)).start()

        self.key = key
        self.on_installed = on_installed
        self.on_progress = on_progress
        self.port = port
        try:
            self.httpd = ThreadingHTTPServer(("", port), Handler)
        except OSError:
            self.port = 8080           # (not running as root: for trying it out)
            self.httpd = ThreadingHTTPServer(("", self.port), Handler)
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()
