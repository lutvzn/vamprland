"""A window that says who it is with its colour. C copies its name, V writes what was copied to the file."""
import os
import sys
import gi
gi.require_version("Gdk", "3.0")
gi.require_version("Gtk", "3.0")
from gi.repository import Gdk, Gtk

name, colour, out = sys.argv[1:]
window = Gtk.Window(title=name)
window.set_decorated(False)
style = Gtk.CssProvider()
style.load_from_data(b"window { background: #%s; }" % colour.encode())
window.get_style_context().add_provider(style, Gtk.STYLE_PROVIDER_PRIORITY_USER)
clipboard = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)


def key(_, event):
    if event.string == "c":
        clipboard.set_text(f"from {name} on {type(window.get_display()).__name__}", -1)
    elif event.string == "v":
        text = clipboard.wait_for_text() or ""
        with open(out + ".part", "w") as f:
            f.write(text)
        os.rename(out + ".part", out)


window.connect("key-press-event", key)
window.connect("destroy", Gtk.main_quit)
window.show_all()
Gtk.main()
