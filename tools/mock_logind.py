#!/usr/bin/env python3
"""A stand-in for systemd-logind, to test the power menu without ever turning the computer off. Needs python-gobject.

Refuses to run on the system bus of the computer. Usage: tools/mock_logind.py ADDRESS [no-hibernate] [refuse]
"no-hibernate" says that this computer cannot do it, "refuse" turns every request down. Every request is printed, nothing is ever done.
"""
import os
import sys

from gi.repository import Gio, GLib

ADDRESS, FLAGS = sys.argv[1], sys.argv[2:]
if "/run/dbus/system_bus_socket" in ADDRESS or os.path.realpath(ADDRESS.partition("path=")[2]).startswith(("/run/dbus", "/var/run")):
    sys.exit("this is the real system bus")

ASKS = {"CanSuspend": "yes", "CanHibernate": "na" if "no-hibernate" in FLAGS else "yes", "CanReboot": "yes", "CanPowerOff": "challenge"}
DOES = ("Suspend", "Hibernate", "Reboot", "PowerOff")
XML = "<node><interface name='org.freedesktop.login1.Manager'>" + "".join(
    f"<method name='{m}'><arg type='s' direction='out'/></method>" for m in ASKS) + "".join(
    f"<method name='{m}'><arg type='b' direction='in'/></method>" for m in DOES) + "</interface></node>"


def on_call(_bus, _sender, _path, _iface, method, args, call):
    if method in ASKS:
        return call.return_value(GLib.Variant("(s)", (ASKS[method],)))
    print(method, *args.unpack(), flush=True)
    if "refuse" in FLAGS:
        return call.return_dbus_error("org.freedesktop.login1.OperationInProgress", "Something else is in the way")
    call.return_value(None)


BUS = Gio.DBusConnection.new_for_address_sync(
    ADDRESS, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
BUS.register_object("/org/freedesktop/login1", Gio.DBusNodeInfo.new_for_xml(XML).interfaces[0], on_call, None, None)
Gio.bus_own_name_on_connection(BUS, "org.freedesktop.login1", Gio.BusNameOwnerFlags.NONE, lambda *_: print("ready", flush=True), None)
GLib.MainLoop().run()
