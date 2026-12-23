"""A blue window with a green dialog, for test/nested.sh."""
import gi

gi.require_version("Gdk", "3.0")
gi.require_version("Gtk", "3.0")
from gi.repository import Gdk, GLib, Gtk

css = Gtk.CssProvider()
css.load_from_data(b"#parent { background: #0000ff } #dialog { background: #00ff00 }")
Gtk.StyleContext.add_provider_for_screen(Gdk.Screen.get_default(), css, 800)

parent = Gtk.Window(name="parent")
parent.connect("destroy", Gtk.main_quit)
parent.show_all()
dialog = Gtk.Window(name="dialog", transient_for=parent, default_width=200, default_height=150)
# Like a real dialog, it opens when the parent is on screen: xdg-shell ignores a parent that is not.
GLib.timeout_add(500, dialog.show_all)
Gtk.main()
