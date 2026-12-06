"""OSC, just what the meter bridge needs: messages with ints, floats, strings and blobs."""
import struct


def _pad(b):
    return b + b"\0" * (4 - len(b) % 4)


def _string(s):
    return _pad(s.encode("utf-8"))


def encode(address, *args):
    tags = ","
    data = b""
    for a in args:
        if isinstance(a, bool):
            tags += "T" if a else "F"
        elif isinstance(a, int):
            tags += "i"
            data += struct.pack(">i", a)
        elif isinstance(a, float):
            tags += "f"
            data += struct.pack(">f", a)
        elif isinstance(a, (bytes, bytearray)):
            tags += "b"
            data += struct.pack(">i", len(a)) + bytes(a) + b"\0" * ((4 - len(a) % 4) % 4)
        else:
            tags += "s"
            data += _string(str(a))
    return _string(address) + _string(tags) + data


def _read_string(p, at):
    end = p.index(b"\0", at)
    s = p[at:end].decode("utf-8", "replace")
    return s, at + ((end - at) // 4 + 1) * 4


def decode(packet):
    """[(address, [args])] - a bundle gives every message in it."""
    out = []
    if packet.startswith(b"#bundle"):
        at = 16
        while at + 4 <= len(packet):
            n = struct.unpack(">i", packet[at:at + 4])[0]
            out += decode(packet[at + 4:at + 4 + n])
            at += 4 + n
        return out
    try:
        address, at = _read_string(packet, 0)
        if at >= len(packet):
            return [(address, [])]
        tags, at = _read_string(packet, at)
        args = []
        for t in tags[1:]:
            if t == "i":
                args.append(struct.unpack(">i", packet[at:at + 4])[0]); at += 4
            elif t == "f":
                args.append(struct.unpack(">f", packet[at:at + 4])[0]); at += 4
            elif t == "s":
                s, at = _read_string(packet, at); args.append(s)
            elif t == "b":
                n = struct.unpack(">i", packet[at:at + 4])[0]
                args.append(packet[at + 4:at + 4 + n]); at += 4 + n + ((4 - n % 4) % 4)
            elif t == "T":
                args.append(True)
            elif t == "F":
                args.append(False)
            elif t == "h":
                args.append(struct.unpack(">q", packet[at:at + 8])[0]); at += 8
            elif t == "d":
                args.append(struct.unpack(">d", packet[at:at + 8])[0]); at += 8
        out.append((address, args))
    except (ValueError, struct.error):
        pass
    return out
