#!/usr/bin/env python3
"""A stand-in for NetworkManager, to test Wi-Fi without touching the real one. Needs python-gobject.

Refuses to run on the system bus of the computer. Usage: tools/mock_network_manager.py ADDRESS
Networks: Home (saved with an outdated password, the right one is "homehome"), Cafe (open, wants a sign-in), CUNY_WIFI and eduroam (login
"me@login.cuny.edu" / "secret"; the certificate of eduroam cannot be checked), Neighbours (WPA).
Every profile it is asked to add or delete is printed, with the secrets blanked.
"""
import sys

from gi.repository import Gio, GLib

NM = "org.freedesktop.NetworkManager"
ROOT = "/org/freedesktop/NetworkManager"
DEVICE = f"{ROOT}/Devices/3"
PROPS = "org.freedesktop.DBus.Properties"
TREE = "org.freedesktop.DBus.ObjectManager"
SECRETS = {"psk", "password"}
PSK, EAP = 0x100, 0x200
NETWORKS = {1: ("Home", 80, PSK), 2: ("Cafe", 72, 0), 3: ("CUNY_WIFI", 64, EAP), 4: ("eduroam", 55, EAP), 5: ("Neighbours", 30, PSK)}

XML = f"""<node>
<interface name="{TREE}"><method name="GetManagedObjects"><arg type="a{{oa{{sa{{sv}}}}}}" direction="out"/></method></interface>
<interface name="{NM}">
 <method name="AddAndActivateConnection"><arg type="a{{sa{{sv}}}}" direction="in"/><arg type="o" direction="in"/><arg type="o" direction="in"/><arg type="o" direction="out"/><arg type="o" direction="out"/></method>
 <method name="ActivateConnection"><arg type="o" direction="in"/><arg type="o" direction="in"/><arg type="o" direction="in"/><arg type="o" direction="out"/></method>
 <property name="Connectivity" type="u" access="read"/>
</interface>
<interface name="{NM}.Device"><method name="Disconnect"/></interface>
<interface name="{NM}.Device.Wireless"><method name="RequestScan"><arg type="a{{sv}}" direction="in"/></method></interface>
<interface name="{NM}.Settings.Connection"><method name="Delete"/><method name="GetSettings"><arg type="a{{sa{{sv}}}}" direction="out"/></method></interface>
</node>"""
V = GLib.Variant
IFACES = {i.name: i for i in Gio.DBusNodeInfo.new_for_xml(XML).interfaces}


def ssid(settings):
    return bytes(settings["802-11-wireless"]["ssid"].unpack()).decode()


def ap_path(i):
    return f"{ROOT}/AccessPoint/{i}" if i else "/"


class Mock:
    def __init__(self, bus):
        self.bus, self.state, self.active, self.connectivity = bus, 100, 1, 4
        self.profiles, self.ids, self.next = {}, {}, 1
        self.export("/org/freedesktop", TREE)
        self.export(ROOT, NM)
        self.export(DEVICE, f"{NM}.Device")
        self.export(DEVICE, f"{NM}.Device.Wireless")
        self.add({"connection": {}, "802-11-wireless": {"ssid": V("ay", b"Home")}, "802-11-wireless-security": {"psk": V("s", "outdated")}})

    def export(self, path, iface):
        return self.bus.register_object(path, IFACES[iface], self.on_call, lambda *_: V("u", self.connectivity), None)

    def emit(self, path, iface, member, types, values):
        self.bus.emit_signal(None, path, iface, member, V(types, values))

    def objects(self):
        out = {
            ROOT: {NM: {"WirelessEnabled": V("b", True), "WirelessHardwareEnabled": V("b", True), "Connectivity": V("u", self.connectivity)}},
            DEVICE: {f"{NM}.Device": {"State": V("u", self.state)}, f"{NM}.Device.Wireless": {"ActiveAccessPoint": V("o", ap_path(self.active))}},
        }
        for i, (name, strength, key) in NETWORKS.items():
            out[ap_path(i)] = {f"{NM}.AccessPoint": {"Ssid": V("ay", name.encode()), "Strength": V("y", strength), "Flags": V("u", 1 if key else 0), "WpaFlags": V("u", 0), "RsnFlags": V("u", key)}}
        for i in self.profiles:
            out[f"{ROOT}/Settings/{i}"] = {f"{NM}.Settings.Connection": {"Unsaved": V("b", False)}}
        return out

    def add(self, settings):
        settings["connection"] = {"type": V("s", "802-11-wireless")}
        i, self.next = self.next, self.next + 1
        self.profiles[i] = settings
        self.ids[i] = self.export(f"{ROOT}/Settings/{i}", f"{NM}.Settings.Connection")
        self.emit("/org/freedesktop", TREE, "InterfacesAdded", "(oa{sa{sv}})", (f"{ROOT}/Settings/{i}", {f"{NM}.Settings.Connection": {"Unsaved": V("b", False)}}))
        return i

    def delete(self, i):
        print("deleted", i, ssid(self.profiles.pop(i)), flush=True)
        self.bus.unregister_object(self.ids.pop(i))
        self.emit("/org/freedesktop", TREE, "InterfacesRemoved", "(oas)", (f"{ROOT}/Settings/{i}", [f"{NM}.Settings.Connection"]))

    def changed(self, path, iface, props):
        self.emit(path, PROPS, "PropertiesChanged", "(sa{sv}as)", (iface, props, []))

    def set_state(self, state, reason=0):
        old, self.state = self.state, state
        self.changed(DEVICE, f"{NM}.Device", {"State": V("u", state)})
        self.emit(DEVICE, f"{NM}.Device", "StateChanged", "(uuu)", (state, old, reason))

    def set_active(self, ap):
        self.active = ap
        self.changed(DEVICE, f"{NM}.Device.Wireless", {"ActiveAccessPoint": V("o", ap_path(ap))})

    def set_connectivity(self, value):
        self.connectivity = value
        self.changed(ROOT, NM, {"Connectivity": V("u", value)})
        return False

    def why_not(self, settings):
        """The reason NetworkManager would give for a failure, or 0."""
        def get(section, key):
            value = settings.get(section, {}).get(key)
            return value and value.unpack()
        name = ssid(settings)
        if name in ("CUNY_WIFI", "eduroam"):
            if name == "eduroam" and get("802-1x", "system-ca-certs"):
                return 10
            return 0 if (get("802-1x", "identity"), get("802-1x", "password")) == ("me@login.cuny.edu", "secret") else 7
        if name == "Home":
            return 0 if get("802-11-wireless-security", "psk") == "homehome" else 7
        return 0

    def join(self, i, ap):
        settings = self.profiles[i]
        # The order of the real one: the old connection ends before the new access point is named.
        self.set_state(110)
        self.set_active(0)
        self.set_state(30)
        self.set_connectivity(1)
        self.set_state(40)
        self.set_active(ap)

        def end():
            reason = self.why_not(settings)
            print(f"failed {reason}" if reason else "joined", i, ssid(settings), flush=True)
            if reason:
                self.set_state(120, reason)
                self.set_active(0)
                self.set_state(30)
            else:
                self.set_state(100)
                GLib.timeout_add(400, self.set_connectivity, 2 if ssid(settings) == "Cafe" else 4)
            return False

        GLib.timeout_add(900, end)
        return False

    def on_call(self, bus, sender, path, iface, method, args, reply):
        number = int(path.rsplit("/", 1)[1]) if path[-1].isdigit() else 0
        if method == "GetManagedObjects":
            return reply.return_value(V("(a{oa{sa{sv}}})", (self.objects(),)))
        if method == "GetSettings":
            shown = {k: {a: b for a, b in v.items() if a not in SECRETS} for k, v in self.profiles[number].items()}
            return reply.return_value(V("(a{sa{sv}})", (shown,)))
        if method == "ActivateConnection":
            i = int(args.unpack()[0].rsplit("/", 1)[1])
            print("activated", i, ssid(self.profiles[i]), flush=True)
            reply.return_value(V("(o)", (f"{ROOT}/ActiveConnection/{i}",)))
            GLib.idle_add(self.join, i, next(n for n, net in NETWORKS.items() if net[0] == ssid(self.profiles[i])))
            return None
        if method == "AddAndActivateConnection":
            raw = args.get_child_value(0)
            settings = {}
            for n in range(raw.n_children()):
                section = raw.get_child_value(n)
                values = section.get_child_value(1)
                pairs = [values.get_child_value(k) for k in range(values.n_children())]
                settings[section.get_child_value(0).get_string()] = {p.get_child_value(0).get_string(): p.get_child_value(1).get_variant() for p in pairs}
            i = self.add(settings)
            print("added", i, ssid(settings), {k: {a: "***" if a in SECRETS else b.unpack() for a, b in v.items()} for k, v in settings.items() if k not in ("connection", "802-11-wireless")}, flush=True)
            reply.return_value(V("(oo)", (f"{ROOT}/Settings/{i}", f"{ROOT}/ActiveConnection/{i}")))
            GLib.idle_add(self.join, i, int(args.unpack()[2].rsplit("/", 1)[1]))
            return None
        reply.return_value(None)
        if method == "Delete":
            self.delete(number)
        elif method == "Disconnect":
            self.set_active(0)
            self.set_state(30)
        return None


if len(sys.argv) != 2 or "system_bus_socket" in sys.argv[1]:
    sys.exit(__doc__)
connection = Gio.DBusConnection.new_for_address_sync(sys.argv[1], Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
mock = Mock(connection)
Gio.bus_own_name_on_connection(connection, NM, Gio.BusNameOwnerFlags.NONE, lambda *_: print("ready", flush=True), None)
GLib.MainLoop().run()
