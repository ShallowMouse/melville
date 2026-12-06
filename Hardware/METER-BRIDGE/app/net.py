"""The meter bridge's network: who it is, what address it has, and changing that (NetworkManager,
as Raspberry Pi OS Bookworm uses: Wi-Fi and a USB Ethernet adapter both)."""
import ipaddress
import json
import subprocess


def _run(*cmd, timeout=15):
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        return r.returncode, r.stdout
    except (OSError, subprocess.TimeoutExpired):
        return -1, ""


def serial():
    """meters- and the last four of its MAC (Wi-Fi's, or else the first that has one)."""
    for dev in ("wlan0", "eth0", "end0", "usb0"):
        try:
            mac = open(f"/sys/class/net/{dev}/address").read().strip()
            if mac and mac != "00:00:00:00:00:00":
                return "meters-" + mac.replace(":", "")[-4:]
        except OSError:
            pass
    import uuid
    return "meters-" + ("%012x" % uuid.getnode())[-4:]


def default_route():
    """(device, gateway) of the default route, or (None, "")."""
    code, out = _run("ip", "-j", "route", "show", "default")
    try:
        routes = json.loads(out) if code == 0 and out.strip() else []
    except ValueError:
        routes = []
    routes.sort(key=lambda r: r.get("metric", 0))
    for r in routes:
        return r.get("dev"), r.get("gateway", "")
    return None, ""


def addresses():
    """[(device, ip, prefix, broadcast)] for every interface that's up, but loopback."""
    code, out = _run("ip", "-j", "-4", "addr", "show", "up")
    out_list = []
    try:
        for i in json.loads(out) if code == 0 else []:
            if i.get("ifname") == "lo":
                continue
            for a in i.get("addr_info", []):
                if a.get("family") == "inet":
                    out_list.append((i["ifname"], a["local"], a["prefixlen"], a.get("broadcast", "")))
    except (ValueError, KeyError):
        pass
    return out_list


def dns():
    try:
        for line in open("/etc/resolv.conf"):
            p = line.split()
            if len(p) >= 2 and p[0] == "nameserver":
                return p[1]
    except OSError:
        pass
    return ""


def now():
    """What it has now: ip, mask, gateway, dns (the default route's interface)."""
    dev, gw = default_route()
    for d, ip, prefix, _ in addresses():
        if dev is None or d == dev:
            mask = str(ipaddress.IPv4Network(f"0.0.0.0/{prefix}").netmask)
            return ip, mask, gw, dns()
    return "", "", gw, dns()


def broadcasts():
    out = []
    for _, ip, prefix, bc in addresses():
        if not bc:
            bc = str(ipaddress.IPv4Network(f"{ip}/{prefix}", strict=False).broadcast_address)
        out.append(bc)
    return out or ["255.255.255.255"]


def _connection():
    """The NetworkManager connection carrying the default route (Wi-Fi or the Ethernet adapter)."""
    dev, _ = default_route()
    code, out = _run("nmcli", "-t", "-f", "NAME,DEVICE", "connection", "show", "--active")
    if code != 0:
        return None
    first = None
    for line in out.splitlines():
        name, _, d = line.rpartition(":")
        name = name.replace("\\:", ":")
        if d == "lo":
            continue
        first = first or name
        if d == dev:
            return name
    return first


def apply(fixed, ip="", mask="", gateway="", dns_server=""):
    """Address by DHCP, or fixed. True if NetworkManager took it."""
    con = _connection()
    if con is None:
        return False
    if fixed:
        prefix = ipaddress.IPv4Network(f"0.0.0.0/{mask}").prefixlen
        args = ["ipv4.method", "manual", "ipv4.addresses", f"{ip}/{prefix}",
                "ipv4.gateway", gateway or "", "ipv4.dns", dns_server or ""]
    else:
        args = ["ipv4.method", "auto", "ipv4.addresses", "", "ipv4.gateway", "", "ipv4.dns", ""]
    code, _ = _run("nmcli", "connection", "modify", con, *args)
    if code != 0:
        return False
    code, _ = _run("nmcli", "connection", "up", con, timeout=40)
    return code == 0


def valid_address(a):
    try:
        ipaddress.IPv4Address(a.strip())
        return True
    except ValueError:
        return False


def valid_mask(m):
    try:
        n = ipaddress.IPv4Network(f"0.0.0.0/{m.strip()}")
        return n.prefixlen > 0
    except ValueError:
        return False
