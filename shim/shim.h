// What the C files share.
#pragma once
#include <stdlib.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_xdg_shell.h>
#include "abi.h"

// Every output shows its own region of the scene, so that a column which has scrolled off one monitor does
// not appear on the next. This is how far apart the regions are.
#define REGION (1 << 24)

// What a scene node belongs to: the data of the nearest parent that has any.
struct owner {
	bool panel; // A struct panel, and otherwise a struct window.
	uint64_t output;
	// Popups are in a layer of their own, so that a neighbouring window does not cover them.
	struct wlr_scene_tree *tree, *popups;
};

// One drawn part of the overview.
struct slot {
	struct wlr_scene_node *node; // NULL while it is not in use.
	uint64_t key; // Hash of everything that its looks depend on.
};

struct output {
	struct wl_list link;
	uint64_t id;
	struct wlr_output *wlr;
	struct wlr_scene_output *scene;
	size_t rank; // Place in the configuration file.
	struct wlr_box box; // In the layout, as last reported.
	bool reported;
	int hidden_frames; // Rendered since the session was locked.
	struct wlr_box area; // What panels leave, relative to the output.
	struct wlr_scene_tree *ui[2]; // Below and above the previews.
	struct slot *slots[2];
	size_t slot_count[2];
	struct wl_listener frame, request_state, destroy;
};

struct window {
	struct owner own; // First, as its address is also that of the window.
	struct wl_list link;
	uint64_t id;
	struct wlr_xdg_toplevel *xdg;
	struct wlr_scene_tree *preview;
	struct wlr_box preview_box; // Empty while there is no preview.
	bool live; // Its preview updates with every frame, others take turns.
	bool dirty; // Something changed since its preview had a turn.
	uint32_t turn; // When that was.
	int32_t w, h, min_w, min_h; // As last reported.
	struct wl_listener commit, map, unmap, destroy, set_parent, set_app_id, request_maximize, request_fullscreen;
};

// What the configuration file says about an output.
struct rule {
	char *name;
	double scale;
};

struct state {
	struct wl_display *display;
	struct wl_event_loop *loop;
	struct wl_event_source *sigint, *sigterm;
	struct wlr_backend *backend;
	struct wlr_session *session; // NULL when nested.
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	// Bottom to top. The panels of the layers top and overlay stay visible in the overview.
	struct wlr_scene_tree *back_layer, *bottom_layer, *window_layer;
	struct wlr_scene_tree *ui_layer[2], *preview_layer; // The previews are between the other two.
	struct wlr_scene_tree *top_layer, *full_layer, *overlay_layer, *popup_layer, *lock_layer;
	struct wlr_scene_rect *bar;
	bool overview, locked;
	// Until the first frame of the overview is complete, its layers are off. Otherwise the scene works out what is
	// visible again after every single change, which takes most of a frame.
	bool filling;
	struct wlr_idle_notifier_v1 *idle;
	struct wlr_security_context_manager_v1 *sandboxes;
	struct wlr_idle_inhibit_manager_v1 *inhibitors;
	struct wl_event_source *inhibitor_gone;
	struct wl_listener new_inhibitor;
	struct wl_event_source *ticker;
	bool ticking;
	double scrolled; // Towards the next step, in the overview.
	struct wlr_output_layout *layout;
	struct wlr_seat *seat;
	struct xkb_context *xkb;
	struct wl_list outputs, windows, panels;
	uint64_t ui_output; // Where a press on our own user interface started.
	bool ui_pressed; // With the mouse.
	bool touched; // The last input came from a touchscreen.
	struct panel *clicked; // A panel that got the keyboard with a click.
	struct wlr_cursor *cursor;
	struct wlr_xcursor_manager *xcursors;
	size_t pointers;
	double drag_x, drag_y; // Layout position of the surface that a button is held on.
	struct wl_listener new_output, new_input, new_toplevel, new_popup, new_surface, new_panel;
	struct wl_listener motion, motion_absolute, button, axis, cursor_frame;
	struct wl_listener set_cursor, set_shape, set_selection, set_primary, grab_end, session_active;
	uint64_t last_id, focused;
	Binding *bindings;
	size_t binding_count;
	struct rule *rules;
	size_t rule_count;
	Event *queue;
	size_t queued, queue_cap;
};

extern struct state s;

// What is at a point of the layout.
struct hit {
	struct output *output;
	struct owner *owner; // NULL for the background and for what we draw ourselves.
	bool ui; // Something that we draw and that takes clicks.
	struct wlr_surface *surface;
	double sx, sy;
};

void push(Event event);
void *must_alloc(size_t size);
void listen_to(struct wl_signal *signal, struct wl_listener *listener, wl_notify_func_t notify);
struct output *find_output(uint64_t id);
struct window *find_window(uint64_t id);
struct output *output_under_cursor(void);
struct hit hit_at(double x, double y);
void set_capabilities(void);
void keyboard_add(struct wlr_keyboard *keyboard);
void spawn(const char *command, int socket, int keep);
// "keep" is a file descriptor that the program gets as well, under the same number, or -1.
struct wl_client *spawn_trusted(const char *command, int keep);
void update_layers(void);
void activity(void);
void pointer_nudge(double dx, double dy);
void add_popup(struct wlr_xdg_popup *xdg, struct wlr_scene_tree *parent);
void refocus(void);

// panels.c
bool panels_open(void);
void panels_arrange(struct output *o);
void panels_close(struct output *o);
struct wlr_surface *panels_focus(void);

// ui.c
void ui_item(const Command *c);
void ui_items(struct output *o, uint32_t below, uint32_t above);
void ui_open(void);
void ui_close(void);

// lock.c
bool lock_open(void);
void lock_close(void);
struct wlr_surface *lock_focus(void);
void lock_rendered(struct output *o);
void lock_confirm(void);
void lock_resize(struct output *o);

// pointer.c
bool pointer_open(void);
void pointer_close(void);
void update_constraint(void);
void pointer_move(struct wlr_input_device *device, uint32_t time, double dx, double dy, double raw_x, double raw_y);
void pointer_move_to(struct wlr_input_device *device, uint32_t time, double x, double y);

// x11.c
void x11_open(void);
void x11_close(void);

// touch.c
void touch_cancel(void);
bool touch_open(void);
void touch_close(void);
bool touch_present(void);
void touch_add(struct wlr_input_device *device);
void touch_map(void);

// typing.c
bool typing_open(void);
void typing_close(void);
void typing_leave_overview(void);

// gamepad.c
bool gamepads_open(struct wl_event_loop *loop);
void gamepads_close(void);
void gamepads_pause(bool pause);
void vl_pad_grab(uint64_t id, bool on);
