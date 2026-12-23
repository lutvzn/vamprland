"""A green panel at the top that reserves 40 pixels; with an argument, a launcher that wants the keyboard."""
import sys
import gi
gi.require_version("Gtk", "3.0")
gi.require_version("GtkLayerShell", "0.1")
from gi.repository import Gtk, GtkLayerShell as Shell

window = Gtk.Window()
Shell.init_for_window(window)
style = Gtk.CssProvider()
window.get_style_context().add_provider(style, Gtk.STYLE_PROVIDER_PRIORITY_USER)
if len(sys.argv) > 1:
    style.load_from_data(b"window { background: #ff0000; }")
    Shell.set_layer(window, Shell.Layer.OVERLAY)
    Shell.set_keyboard_mode(window, Shell.KeyboardMode.EXCLUSIVE)
    window.set_size_request(200, 100)
    typed = []
    def key(_, event):
        typed.append(event.string)
        with open(sys.argv[1], "w") as f:
            f.write("".join(typed))
        if event.string == ".":
            Gtk.main_quit()
    window.connect("key-press-event", key)
else:
    style.load_from_data(b"window { background: #00ff00; }")
    for edge in (Shell.Edge.TOP, Shell.Edge.LEFT, Shell.Edge.RIGHT):
        Shell.set_anchor(window, edge, True)
    window.set_size_request(-1, 40)
    Shell.auto_exclusive_zone_enable(window)
window.show_all()
Gtk.main()
