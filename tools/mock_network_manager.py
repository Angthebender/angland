#!/usr/bin/env python3
"""A stand-in for NetworkManager, to test Wi-Fi without touching the real one. Needs python-gobject.

Refuses to run on the system bus of the computer. Usage: tools/mock_network_manager.py ADDRESS
Networks: Home (saved with an outdated password, the right one is "homehome"), Cafe (open, wants a sign-in), Campus and eduroam (login
"me@login.college.edu" / "secret"; the certificate of eduroam cannot be checked), Neighbours (WPA).
Every profile it is asked to add or delete is printed, with the secrets blanked.
Lines on its standard input change the world: "radio 0", "switch 0" (the one of the computer), "adapter 0", "crowd 30" (more networks),
"away Cafe", "strength Cafe 90", "clear" (none in range), "hang 1" (it answers no more), and the same with 1 to put it back.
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
NETWORKS = {1: ("Home", 80, PSK), 2: ("Cafe", 72, 0), 3: ("Campus", 64, EAP), 4: ("eduroam", 55, EAP), 5: ("Neighbours", 30, PSK), 6: ("Old Router", 25, 1)}

XML = f"""<node>
<interface name="{TREE}"><method name="GetManagedObjects"><arg type="a{{oa{{sa{{sv}}}}}}" direction="out"/></method></interface>
<interface name="{NM}">
 <method name="AddAndActivateConnection"><arg type="a{{sa{{sv}}}}" direction="in"/><arg type="o" direction="in"/><arg type="o" direction="in"/><arg type="o" direction="out"/><arg type="o" direction="out"/></method>
 <method name="ActivateConnection"><arg type="o" direction="in"/><arg type="o" direction="in"/><arg type="o" direction="in"/><arg type="o" direction="out"/></method>
 <property name="Connectivity" type="u" access="read"/>
 <property name="WirelessEnabled" type="b" access="readwrite"/>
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
        self.radio = self.switch = self.adapter = True
        self.hang = False
        self.waiting = 0
        self.current = 1
        self.profiles, self.ids, self.next = {}, {}, 1
        self.export("/org/freedesktop", TREE)
        self.export(ROOT, NM)
        self.export(DEVICE, f"{NM}.Device")
        self.export(DEVICE, f"{NM}.Device.Wireless")
        self.add({"connection": {}, "802-11-wireless": {"ssid": V("ay", b"Home")}, "802-11-wireless-security": {"psk": V("s", "outdated")}})

    def export(self, path, iface):
        return self.bus.register_object(path, IFACES[iface], self.on_call, lambda *_: V("u", self.connectivity), self.on_set)

    def on_set(self, bus, sender, path, iface, name, value):
        self.set_radio(value.unpack())
        return True

    def emit(self, path, iface, member, types, values):
        self.bus.emit_signal(None, path, iface, member, V(types, values))

    def objects(self):
        out = {
            ROOT: {NM: {"WirelessEnabled": V("b", self.radio), "WirelessHardwareEnabled": V("b", self.switch), "Connectivity": V("u", self.connectivity)}},
            DEVICE: {f"{NM}.Device": {"State": V("u", self.state)}, f"{NM}.Device.Wireless": {"ActiveAccessPoint": V("o", ap_path(self.active))}},
        }
        if not self.adapter:
            del out[DEVICE]
        for i in NETWORKS if self.adapter and self.radio and self.switch else ():
            out[ap_path(i)] = self.access_point(i)
        for i in self.profiles:
            out[f"{ROOT}/Settings/{i}"] = {f"{NM}.Settings.Connection": {"Unsaved": V("b", False)}}
        return out

    def access_point(self, i):
        name, strength, key = NETWORKS[i]
        return {f"{NM}.AccessPoint": {"Ssid": V("ay", name.encode()), "Strength": V("y", strength), "Flags": V("u", 1 if key else 0), "WpaFlags": V("u", 0), "RsnFlags": V("u", key if key > 1 else 0)}}

    def come(self, i):
        self.emit("/org/freedesktop", TREE, "InterfacesAdded", "(oa{sa{sv}})", (ap_path(i), self.access_point(i)))

    def go(self, i):
        self.emit("/org/freedesktop", TREE, "InterfacesRemoved", "(oas)", (ap_path(i), [f"{NM}.AccessPoint"]))

    def set_radio(self, is_on):
        self.radio = is_on
        self.changed(ROOT, NM, {"WirelessEnabled": V("b", is_on)})
        self.leave()

    def leave(self):
        """What the device does when a switch was moved."""
        is_on = self.radio and self.switch
        if self.waiting:
            GLib.source_remove(self.waiting)
            self.waiting = 0
        self.set_active(0)
        self.set_state(30 if is_on else 20)
        for i in NETWORKS:
            (self.come if is_on else self.go)(i)

    def on_line(self, stream, _):
        word, *rest = stream.readline().split(maxsplit=1) or ["end"]
        rest = rest[0].strip() if rest else ""
        by_name = {net[0]: i for i, net in NETWORKS.items()}
        if word == "end":
            return False
        if word == "radio":
            self.set_radio(rest == "1")
        elif word == "switch":
            self.switch = rest == "1"
            self.changed(ROOT, NM, {"WirelessHardwareEnabled": V("b", self.switch)})
            self.leave()
        elif word == "adapter":
            self.adapter = rest == "1"
            if self.adapter:
                self.emit("/org/freedesktop", TREE, "InterfacesAdded", "(oa{sa{sv}})", (DEVICE, self.objects()[DEVICE]))
                for i in NETWORKS:
                    self.come(i)
            else:
                self.emit("/org/freedesktop", TREE, "InterfacesRemoved", "(oas)", (DEVICE, [f"{NM}.Device", f"{NM}.Device.Wireless"]))
        elif word == "crowd":
            for k in range(int(rest)):
                NETWORKS[100 + k] = (f"Flat {k + 1}", 60 - k, PSK)
                self.come(100 + k)
        elif word == "away":
            self.go(by_name[rest])
            del NETWORKS[by_name[rest]]
        elif word == "strength":
            name, value = rest.rsplit(" ", 1)
            i = by_name[name]
            NETWORKS[i] = (name, int(value), NETWORKS[i][2])
            self.changed(ap_path(i), f"{NM}.AccessPoint", {"Strength": V("y", int(value))})
        elif word == "clear":
            for i in list(NETWORKS):
                self.go(i)
                del NETWORKS[i]
        elif word == "hang":
            self.hang = rest == "1"
        return True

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
        if name in ("Campus", "eduroam"):
            if name == "eduroam" and get("802-1x", "system-ca-certs"):
                return 10
            return 0 if (get("802-1x", "identity"), get("802-1x", "password")) == ("me@login.college.edu", "secret") else 7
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
        self.current = i

        def end():
            self.waiting = 0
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

        self.waiting = GLib.timeout_add(900, end)
        return False

    def on_call(self, bus, sender, path, iface, method, args, reply):
        if self.hang:
            print("ignored", method, flush=True)
            return None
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
            if self.active and self.current == number and self.state == 100:
                self.set_state(110, 38)
                self.set_active(0)
                self.set_state(30, 38)
        elif method == "Disconnect":
            if self.waiting:
                GLib.source_remove(self.waiting)
                self.waiting = 0
            self.set_state(110, 39)
            self.set_active(0)
            self.set_state(30, 39)
        return None


if len(sys.argv) != 2 or "system_bus_socket" in sys.argv[1]:
    sys.exit(__doc__)
connection = Gio.DBusConnection.new_for_address_sync(sys.argv[1], Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
mock = Mock(connection)
Gio.bus_own_name_on_connection(connection, NM, Gio.BusNameOwnerFlags.NONE, lambda *_: print("ready", flush=True), None)
if not sys.stdin.closed:
    GLib.io_add_watch(sys.stdin, GLib.IO_IN, mock.on_line)
GLib.MainLoop().run()
