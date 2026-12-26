#!/usr/bin/env python3
"""A stand-in for BlueZ, to test Bluetooth without touching the real one. Needs python-gobject.

Refuses to run on the system bus of the computer. Usage: tools/mock_bluez.py ADDRESS
Paired: Headphones (connected, 82 %), Game Controller, Old Speaker (out of range). In range: Phone (asks whether both show 123456... the same
number), Keyboard (wants a code typed on it), Car Kit (wants the PIN 1234), Label Printer (shows 042042, to be typed here), Mouse (asks
nothing), Beacon (only asks whether to pair at all), Broken Lamp (refuses).
Lines on its standard input change the world: "power 0", "block 1" (a switch turned it off), "adapter 0", "slow 400" (milliseconds before each
answer), "crowd 30" (more devices), "away Phone", "hang 1" (it answers no more), "nophone 1" (the one asked cancels), "type 3" (digits typed on
the keyboard so far), "battery 40". Every call is printed, and what came of each pairing, but never a code that was typed.
"""
import sys

from gi.repository import Gio, GLib

TREE = "org.freedesktop.DBus.ObjectManager"
PROPS = "org.freedesktop.DBus.Properties"
BLUEZ = "org.bluez"
ADAPTER, DEVICE, BATTERY, AGENT = f"{BLUEZ}.Adapter1", f"{BLUEZ}.Device1", f"{BLUEZ}.Battery1", f"{BLUEZ}.Agent1"
ROOT = "/org/bluez/hci0"
V = GLib.Variant
XML = f"""<node>
<interface name="{TREE}"><method name="GetManagedObjects"><arg type="a{{oa{{sa{{sv}}}}}}" direction="out"/></method></interface>
<interface name="{ADAPTER}"><method name="StartDiscovery"/><method name="StopDiscovery"/><method name="RemoveDevice"><arg type="o" direction="in"/></method>
<property name="Powered" type="b" access="readwrite"/></interface>
<interface name="{DEVICE}"><method name="Connect"/><method name="Disconnect"/><method name="Pair"/><method name="CancelPairing"/><property name="Trusted" type="b" access="readwrite"/></interface>
<interface name="{BLUEZ}.AgentManager1"><method name="RegisterAgent"><arg type="o" direction="in"/><arg type="s" direction="in"/></method>
<method name="UnregisterAgent"><arg type="o" direction="in"/></method></interface></node>"""
IFACES = {i.name: i for i in Gio.DBusNodeInfo.new_for_xml(XML).interfaces}


class Device:
    def __init__(self, n, name, icon, paired=False, connected=False, battery=None, asks=None, reachable=True):
        self.address = f"AA:00:00:00:{n // 256:02X}:{n % 256:02X}"
        self.path = f"{ROOT}/dev_{self.address.replace(':', '_')}"
        self.name, self.icon, self.paired, self.connected, self.battery, self.asks, self.reachable = name, icon, paired, connected, battery, asks, reachable
        self.job = None

    def props(self):
        return {"Address": V("s", self.address), "Alias": V("s", self.name), "Icon": V("s", self.icon), "Paired": V("b", self.paired),
                "Connected": V("b", self.connected), "Trusted": V("b", self.paired), "Adapter": V("o", ROOT), "UUIDs": V("as", [])}

    def tree(self):
        tree = {DEVICE: self.props()}
        if self.connected and self.battery is not None:
            tree[BATTERY] = {"Percentage": V("y", self.battery)}
        return tree


class Mock:
    def __init__(self, bus):
        self.bus, self.powered, self.blocked, self.adapter, self.slow, self.hang, self.withdraws = bus, True, False, True, 0, False, False
        self.agent = None
        self.ids = {}
        paired = [Device(1, "Headphones", "audio-headphones", True, True, 82), Device(2, "Game Controller", "input-gaming", True, battery=60),
                  Device(3, "Old Speaker", "audio-card", True, reachable=False)]
        near = [Device(16, "Phone", "phone", asks="confirm"), Device(17, "Keyboard", "input-keyboard", battery=71, asks="display"),
                Device(18, "Car Kit", "audio-card", asks="pin"), Device(19, "Label Printer", "printer", asks="passkey"),
                Device(20, "Mouse", "input-mouse", battery=90), Device(21, "Beacon", "", asks="allow"), Device(22, "Broken Lamp", "", asks="refuse")]
        self.devices = {d.path: d for d in paired}
        self.near = near
        self.export("/", TREE)
        self.export("/org/bluez", f"{BLUEZ}.AgentManager1")
        self.export(ROOT, ADAPTER)
        for d in paired:
            self.export(d.path, DEVICE)

    def export(self, path, iface):
        self.ids.setdefault(path, []).append(self.bus.register_object(path, IFACES[iface], self.on_call, lambda *_: V("b", True), None))

    def emit(self, path, iface, name, types, args):
        self.bus.emit_signal(None, path, iface, name, V(types, args))

    def changed(self, path, iface, values):
        self.emit(path, PROPS, "PropertiesChanged", "(sa{sv}as)", (iface, values, []))

    def adapter_props(self):
        return {"Address": V("s", "AA:00:00:00:00:00"), "Alias": V("s", "desk"), "Powered": V("b", self.powered),
                "PowerState": V("s", "off-blocked" if self.blocked else "on" if self.powered else "off"), "Discovering": V("b", False)}

    def objects(self):
        objects = {"/org/bluez": {f"{BLUEZ}.AgentManager1": {}}}
        if self.adapter:
            objects[ROOT] = {ADAPTER: self.adapter_props()}
            objects |= {d.path: d.tree() for d in self.devices.values()}
        return objects

    def come(self, d):
        if d.path not in self.devices:
            self.devices[d.path] = d
            self.export(d.path, DEVICE)
            self.emit("/", TREE, "InterfacesAdded", "(oa{sa{sv}})", (d.path, d.tree()))

    def go(self, d):
        if self.devices.pop(d.path, None):
            for i in self.ids.pop(d.path, []):
                self.bus.unregister_object(i)
            self.emit("/", TREE, "InterfacesRemoved", "(oas)", (d.path, [DEVICE, BATTERY]))

    def set_connected(self, d, connected):
        d.connected = connected
        self.changed(d.path, DEVICE, {"Connected": V("b", connected)})
        if d.battery is not None and connected:
            self.emit("/", TREE, "InterfacesAdded", "(oa{sa{sv}})", (d.path, {BATTERY: {"Percentage": V("y", d.battery)}}))
        elif d.battery is not None:
            self.emit("/", TREE, "InterfacesRemoved", "(oas)", (d.path, [BATTERY]))

    def on_call(self, conn, sender, path, iface, method, args, inv):
        if method != "GetManagedObjects":
            print(path.rsplit("/", 1)[-1], method, args if method in ("RegisterAgent", "RemoveDevice") else "", flush=True)
        if self.hang:
            return
        if self.slow and method != "GetManagedObjects":
            GLib.timeout_add(self.slow, lambda: self.act(sender, path, iface, method, args, inv) and False)
        else:
            self.act(sender, path, iface, method, args, inv)

    def fail(self, inv, name, text=""):
        inv.return_dbus_error(f"{BLUEZ}.Error.{name}", text or name)

    def act(self, sender, path, iface, method, args, inv):
        d = self.devices.get(path)
        if method == "GetManagedObjects":
            inv.return_value(V("(a{oa{sa{sv}}})", (self.objects(),)))
        elif method == "Set":
            _, name, value = args.unpack()
            print("  set", name, value, flush=True)
            if name == "Powered" and value and self.blocked:
                return self.fail(inv, "Blocked")
            if name == "Powered":
                self.powered = value
                self.changed(ROOT, ADAPTER, self.adapter_props())
            inv.return_value(None)
        elif method == "RegisterAgent":
            self.agent = (sender, args.unpack()[0])
            inv.return_value(None)
        elif method == "UnregisterAgent":
            self.agent = None
            inv.return_value(None)
        elif method == "StartDiscovery":
            inv.return_value(None)
            for k, near in enumerate(self.near):
                GLib.timeout_add(150 + 60 * k, lambda near=near: self.come(near))
        elif method == "RemoveDevice":
            self.go(self.devices[args.unpack()[0]])
            inv.return_value(None)
        elif method == "Pair":
            d.job = inv
            self.pair(d)
        elif method == "CancelPairing":
            inv.return_value(None)
            self.end(d, "AuthenticationCanceled")
        elif method == "Connect":
            d.job = inv
            GLib.timeout_add(900, self.connected, d)
        elif method == "Disconnect":
            inv.return_value(None)
            if d.job:
                self.end(d, "Failed", "br-connection-canceled")
            GLib.timeout_add(300, lambda: self.set_connected(d, False))
        else:
            inv.return_value(None)

    def connected(self, d):
        if not d.job:
            return
        job, d.job = d.job, None
        if not d.reachable:
            return self.fail(job, "Failed", "br-connection-page-timeout")
        self.set_connected(d, True)
        job.return_value(None)

    def end(self, d, error=None, text=""):
        if not d.job:
            return
        job, d.job = d.job, None
        print("  pairing of", d.name, error or "worked", flush=True)
        if error:
            return self.fail(job, error, text)
        d.paired = True
        self.changed(d.path, DEVICE, {"Paired": V("b", True)})
        job.return_value(None)

    def ask(self, d, method, types, args, check=None):
        sender, path = self.agent

        def on_answer(bus, result):
            try:
                answer = bus.call_finish(result).unpack()
            except GLib.Error as e:
                print("  answer: refused" if "Rejected" in e.message else f"  answer: {e.message}", flush=True)
                return self.end(d, "AuthenticationRejected")
            print("  answer: yes", flush=True)
            if check and answer[0] != check:
                return self.end(d, "AuthenticationFailed")
            if method != "DisplayPasskey":
                self.end(d)

        self.bus.call(sender, path, AGENT, method, V(types, args), None, Gio.DBusCallFlags.NONE, 60000, None, on_answer)
        if self.withdraws:
            GLib.timeout_add(1500, lambda: self.bus.call(sender, path, AGENT, "Cancel", None, None, 0, -1, None, None) and False)
            GLib.timeout_add(1550, lambda: self.end(d, "AuthenticationTimeout"))

    def pair(self, d):
        if d.asks == "confirm":
            self.ask(d, "RequestConfirmation", "(ou)", (d.path, 482913))
        elif d.asks == "allow":
            self.ask(d, "RequestAuthorization", "(o)", (d.path,))
        elif d.asks == "pin":
            self.ask(d, "RequestPinCode", "(o)", (d.path,), "1234")
        elif d.asks == "passkey":
            self.ask(d, "RequestPasskey", "(o)", (d.path,), 42042)
        elif d.asks == "display":
            self.ask(d, "DisplayPasskey", "(ouq)", (d.path, 7315, 0))
        else:
            GLib.timeout_add(700, self.end, d, "AuthenticationFailed" if d.asks == "refuse" else None)

    def on_line(self, stream, _):
        word, *rest = stream.readline().split(maxsplit=1) or ["end"]
        rest = rest[0].strip() if rest else ""
        by_name = {d.name: d for d in [*self.devices.values(), *self.near]}
        if word == "end":
            return False
        if word == "power":
            self.powered = rest == "1"
            self.changed(ROOT, ADAPTER, self.adapter_props())
        elif word == "block":
            self.blocked, self.powered = rest == "1", rest != "1"
            self.changed(ROOT, ADAPTER, self.adapter_props())
        elif word == "adapter":
            self.adapter = rest == "1"
            if self.adapter:
                self.emit("/", TREE, "InterfacesAdded", "(oa{sa{sv}})", (ROOT, {ADAPTER: self.adapter_props()}))
            else:
                self.emit("/", TREE, "InterfacesRemoved", "(oas)", (ROOT, [ADAPTER]))
        elif word == "crowd":
            for k in range(int(rest)):
                self.come(Device(300 + k, f"Gadget {k + 1:02}", "computer"))
        elif word == "away":
            self.go(by_name[rest])
        elif word == "type":
            d = by_name["Keyboard"]
            self.ask(d, "DisplayPasskey", "(ouq)", (d.path, 7315, int(rest)))
            if rest == "6":
                GLib.timeout_add(300, self.end, d)
        elif word == "battery":
            self.changed(by_name["Headphones"].path, BATTERY, {"Percentage": V("y", int(rest))})
        elif word in ("slow", "hang", "nophone"):
            setattr(self, {"slow": "slow", "hang": "hang", "nophone": "withdraws"}[word], int(rest))
        return True


if "system_bus_socket" in sys.argv[1]:
    sys.exit("not on the real system bus")
connection = Gio.DBusConnection.new_for_address_sync(
    sys.argv[1], Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
mock = Mock(connection)
Gio.bus_own_name_on_connection(connection, BLUEZ, Gio.BusNameOwnerFlags.NONE, lambda *_: print("ready", flush=True), None)
if not sys.stdin.closed:
    GLib.io_add_watch(sys.stdin, GLib.IO_IN, mock.on_line)
GLib.MainLoop().run()
