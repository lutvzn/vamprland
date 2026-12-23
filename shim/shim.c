// wlroots side of the compositor. Callbacks only queue events; Blood decides, and answers with commands.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>
#include "abi.h"

struct output {
	struct wl_list link;
	uint64_t id;
	struct wlr_output *wlr;
	struct wlr_scene_output *scene;
	struct wl_listener frame, request_state, destroy;
};

struct window {
	struct wl_list link;
	uint64_t id;
	struct wlr_xdg_toplevel *xdg;
	struct wlr_scene_tree *tree;
	struct wl_listener commit, map, unmap, destroy, request_maximize, request_fullscreen;
};

struct keyboard {
	struct wlr_keyboard *wlr;
	bool swallowed[KEY_CNT]; // Pressed as part of a binding, so the client must not see the release.
	struct wl_listener key, modifiers, destroy;
};

static struct {
	struct wl_display *display;
	struct wl_event_loop *loop;
	struct wl_event_source *sigint, *sigterm;
	struct wlr_backend *backend;
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	struct wlr_scene_rect *bar;
	struct wlr_output_layout *layout;
	struct wlr_scene_output_layout *scene_layout;
	struct wlr_seat *seat;
	struct xkb_context *xkb;
	struct wl_list outputs, windows;
	struct wl_listener new_output, new_input, new_toplevel;
	uint64_t last_id, focused;
	Binding *bindings;
	size_t binding_count;
	Event *queue;
	size_t queued, queue_cap;
} s;

static void push(Event event) {
	if (s.queued == s.queue_cap) {
		size_t cap = s.queue_cap ? s.queue_cap * 2 : 64;
		Event *grown = realloc(s.queue, cap * sizeof *grown);
		if (!grown) abort(); // Dropping an event would leave Blood with a wrong picture.
		s.queue = grown;
		s.queue_cap = cap;
	}
	s.queue[s.queued++] = event;
}

static void *must_alloc(size_t size) {
	void *p = calloc(1, size);
	if (!p) abort();
	return p;
}

static void listen_to(struct wl_signal *signal, struct wl_listener *listener, wl_notify_func_t notify) {
	listener->notify = notify;
	wl_signal_add(signal, listener);
}

static struct output *find_output(uint64_t id) {
	struct output *o;
	wl_list_for_each(o, &s.outputs, link) if (o->id == id) return o;
	return NULL;
}

// Only windows that can take a configure: wlroots asserts on any other.
static struct window *find_window(uint64_t id) {
	struct window *w;
	wl_list_for_each(w, &s.windows, link) if (w->id == id && w->xdg->base->initialized) return w;
	return NULL;
}

// --- Outputs

static void output_frame(struct wl_listener *l, void *data) {
	struct output *o = wl_container_of(l, o, frame);
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	push((Event){ .tag = Event_Frame, .payload.Frame = {
		.output = o->id, .time_ns = now.tv_sec * 1000000000ull + now.tv_nsec } });
}

static void output_request_state(struct wl_listener *l, void *data) {
	struct output *o = wl_container_of(l, o, request_state);
	const struct wlr_output_event_request_state *e = data;
	if (!wlr_output_commit_state(o->wlr, e->state)) return;
	int w, h;
	wlr_output_effective_resolution(o->wlr, &w, &h);
	push((Event){ .tag = Event_OutputResized, .payload.OutputResized = { o->id, w, h } });
}

static void output_destroy(struct wl_listener *l, void *data) {
	struct output *o = wl_container_of(l, o, destroy);
	push((Event){ .tag = Event_OutputRemoved, .payload.OutputRemoved = { o->id } });
	wl_list_remove(&o->link);
	wl_list_remove(&o->frame.link);
	wl_list_remove(&o->request_state.link);
	wl_list_remove(&o->destroy.link);
	free(o);
}

static void new_output(struct wl_listener *l, void *data) {
	struct wlr_output *wlr = data;
	if (!wlr_output_init_render(wlr, s.allocator, s.renderer)) {
		wlr_log(WLR_ERROR, "Cannot render to output %s", wlr->name);
		return;
	}
	struct wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_enabled(&state, true);
	struct wlr_output_mode *mode = wlr_output_preferred_mode(wlr);
	if (mode) wlr_output_state_set_mode(&state, mode);
	bool ok = wlr_output_commit_state(wlr, &state);
	wlr_output_state_finish(&state);
	if (!ok) {
		wlr_log(WLR_ERROR, "Cannot enable output %s", wlr->name);
		return;
	}

	struct output *o = must_alloc(sizeof *o);
	o->id = ++s.last_id;
	o->wlr = wlr;
	o->scene = wlr_scene_output_create(s.scene, wlr);
	struct wlr_output_layout_output *lo = wlr_output_layout_add_auto(s.layout, wlr);
	if (!o->scene || !lo) abort();
	wlr_scene_output_layout_add_output(s.scene_layout, lo, o->scene);
	wl_list_insert(&s.outputs, &o->link);
	listen_to(&wlr->events.frame, &o->frame, output_frame);
	listen_to(&wlr->events.request_state, &o->request_state, output_request_state);
	listen_to(&wlr->events.destroy, &o->destroy, output_destroy);
	int w, h;
	wlr_output_effective_resolution(wlr, &w, &h);
	push((Event){ .tag = Event_OutputAdded, .payload.OutputAdded = { o->id, w, h } });
}

// --- Windows

static void window_commit(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, commit);
	if (w->xdg->base->initial_commit)
		push((Event){ .tag = Event_WindowOpened, .payload.WindowOpened = { w->id } });
}

static void window_map(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, map);
	push((Event){ .tag = Event_WindowMapped, .payload.WindowMapped = { w->id } });
}

static void window_unmap(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, unmap);
	push((Event){ .tag = Event_WindowUnmapped, .payload.WindowUnmapped = { w->id } });
}

static void window_destroy(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, destroy);
	wl_list_remove(&w->link);
	wl_list_remove(&w->commit.link);
	wl_list_remove(&w->map.link);
	wl_list_remove(&w->unmap.link);
	wl_list_remove(&w->destroy.link);
	wl_list_remove(&w->request_maximize.link);
	wl_list_remove(&w->request_fullscreen.link);
	free(w);
}

// xdg-shell wants an answer to these requests even when nothing changes.
static void refuse(struct window *w) {
	if (w->xdg->base->initialized) wlr_xdg_surface_schedule_configure(w->xdg->base);
}

static void window_request_maximize(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, request_maximize);
	refuse(w);
}

static void window_request_fullscreen(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, request_fullscreen);
	refuse(w);
}

static void new_toplevel(struct wl_listener *l, void *data) {
	struct wlr_xdg_toplevel *xdg = data;
	struct wlr_scene_tree *tree = wlr_scene_xdg_surface_create(&s.scene->tree, xdg->base);
	if (!tree) {
		wl_resource_post_no_memory(xdg->resource);
		return;
	}
	struct window *w = must_alloc(sizeof *w);
	w->id = ++s.last_id;
	w->xdg = xdg;
	w->tree = tree;
	wl_list_insert(&s.windows, &w->link);
	listen_to(&xdg->base->surface->events.commit, &w->commit, window_commit);
	listen_to(&xdg->base->surface->events.map, &w->map, window_map);
	listen_to(&xdg->base->surface->events.unmap, &w->unmap, window_unmap);
	listen_to(&xdg->events.destroy, &w->destroy, window_destroy);
	listen_to(&xdg->events.request_maximize, &w->request_maximize, window_request_maximize);
	listen_to(&xdg->events.request_fullscreen, &w->request_fullscreen, window_request_fullscreen);
}

// --- Keyboard

// Bindings match here and not in Blood, so ordinary keys reach the client without waiting for a batch.
static const Binding *find_binding(struct wlr_keyboard *kb, xkb_keycode_t code) {
	uint32_t mods = wlr_keyboard_get_modifiers(kb) &
		(WLR_MODIFIER_SHIFT | WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT | WLR_MODIFIER_LOGO);
	const xkb_keysym_t *syms;
	int n = xkb_keymap_key_get_syms_by_level(kb->keymap, code,
		xkb_state_key_get_layout(kb->xkb_state, code), 0, &syms);
	for (int i = 0; i < n; i++)
		for (size_t b = 0; b < s.binding_count; b++)
			if (s.bindings[b].mods == mods && s.bindings[b].keysym == syms[i]) return &s.bindings[b];
	return NULL;
}

static void keyboard_key(struct wl_listener *l, void *data) {
	struct keyboard *k = wl_container_of(l, k, key);
	const struct wlr_keyboard_key_event *e = data;
	bool tracked = e->keycode < KEY_CNT;
	if (e->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		const Binding *b = tracked ? find_binding(k->wlr, e->keycode + 8) : NULL;
		if (b) {
			k->swallowed[e->keycode] = true;
			push((Event){ .tag = Event_Pressed, .payload.Pressed = { b->action } });
			return;
		}
	} else if (tracked && k->swallowed[e->keycode]) {
		k->swallowed[e->keycode] = false;
		return;
	}
	wlr_seat_set_keyboard(s.seat, k->wlr);
	wlr_seat_keyboard_notify_key(s.seat, e->time_msec, e->keycode, e->state);
}

static void keyboard_modifiers(struct wl_listener *l, void *data) {
	struct keyboard *k = wl_container_of(l, k, modifiers);
	wlr_seat_set_keyboard(s.seat, k->wlr);
	wlr_seat_keyboard_notify_modifiers(s.seat, &k->wlr->modifiers);
}

static void keyboard_destroy(struct wl_listener *l, void *data) {
	struct keyboard *k = wl_container_of(l, k, destroy);
	wl_list_remove(&k->key.link);
	wl_list_remove(&k->modifiers.link);
	wl_list_remove(&k->destroy.link);
	free(k);
}

static void new_input(struct wl_listener *l, void *data) {
	struct wlr_input_device *device = data;
	if (device->type != WLR_INPUT_DEVICE_KEYBOARD) return;
	struct wlr_keyboard *wlr = wlr_keyboard_from_input_device(device);
	// Layout comes from the XKB_DEFAULT_* variables.
	struct xkb_keymap *keymap = xkb_keymap_new_from_names(s.xkb, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (!keymap || !wlr_keyboard_set_keymap(wlr, keymap)) {
		wlr_log(WLR_ERROR, "Cannot set a keymap, ignoring keyboard %s", device->name);
		xkb_keymap_unref(keymap);
		return;
	}
	xkb_keymap_unref(keymap);
	wlr_keyboard_set_repeat_info(wlr, 25, 600);
	struct keyboard *k = must_alloc(sizeof *k);
	k->wlr = wlr;
	listen_to(&wlr->events.key, &k->key, keyboard_key);
	listen_to(&wlr->events.modifiers, &k->modifiers, keyboard_modifiers);
	listen_to(&device->events.destroy, &k->destroy, keyboard_destroy);
	wlr_seat_set_keyboard(s.seat, wlr);
	wlr_seat_set_capabilities(s.seat, WL_SEAT_CAPABILITY_KEYBOARD);
}

static void focus(uint64_t id) {
	struct window *w = find_window(id);
	if (id && !w) return;
	struct window *old = s.focused != id ? find_window(s.focused) : NULL;
	if (old) wlr_xdg_toplevel_set_activated(old->xdg, false);
	s.focused = id;
	if (!w) {
		wlr_seat_keyboard_notify_clear_focus(s.seat);
		return;
	}
	wlr_scene_node_raise_to_top(&w->tree->node);
	wlr_scene_node_raise_to_top(&s.bar->node);
	wlr_xdg_toplevel_set_activated(w->xdg, true);
	struct wlr_keyboard *kb = wlr_seat_get_keyboard(s.seat);
	wlr_seat_keyboard_notify_enter(s.seat, w->xdg->base->surface,
		kb ? kb->keycodes : NULL, kb ? kb->num_keycodes : 0, kb ? &kb->modifiers : NULL);
}

// --- The boundary

static int on_signal(int number, void *data) {
	push((Event){ .tag = Event_Quit });
	return 0;
}

bool vl_open(const Binding *bindings, size_t count) {
	wlr_log_init(WLR_INFO, NULL);
	wl_list_init(&s.outputs);
	wl_list_init(&s.windows);
	s.bindings = must_alloc(count * sizeof *bindings + 1);
	memcpy(s.bindings, bindings, count * sizeof *bindings);
	s.binding_count = count;

	if (!(s.xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS))) return false;
	if (!(s.display = wl_display_create())) return false;
	s.loop = wl_display_get_event_loop(s.display);
	s.sigint = wl_event_loop_add_signal(s.loop, SIGINT, on_signal, NULL);
	s.sigterm = wl_event_loop_add_signal(s.loop, SIGTERM, on_signal, NULL);
	if (!(s.backend = wlr_backend_autocreate(s.loop, NULL))) return false;
	if (!(s.renderer = wlr_renderer_autocreate(s.backend))) return false;
	if (!wlr_renderer_init_wl_display(s.renderer, s.display)) return false;
	if (!(s.allocator = wlr_allocator_autocreate(s.backend, s.renderer))) return false;

	struct wlr_xdg_shell *shell = wlr_xdg_shell_create(s.display, 6);
	if (!shell || !wlr_compositor_create(s.display, 6, s.renderer) ||
			!wlr_subcompositor_create(s.display) || !wlr_data_device_manager_create(s.display) ||
			!(s.layout = wlr_output_layout_create(s.display)) || !(s.scene = wlr_scene_create()) ||
			!(s.scene_layout = wlr_scene_attach_output_layout(s.scene, s.layout)) ||
			!(s.bar = wlr_scene_rect_create(&s.scene->tree, 0, 0, (float[]){ 0.8f, 0.1f, 0.2f, 1 })) ||
			!(s.seat = wlr_seat_create(s.display, "seat0")))
		return false;
	listen_to(&shell->events.new_toplevel, &s.new_toplevel, new_toplevel);
	listen_to(&s.backend->events.new_output, &s.new_output, new_output);
	listen_to(&s.backend->events.new_input, &s.new_input, new_input);

	const char *socket = wl_display_add_socket_auto(s.display);
	if (!socket) {
		wlr_log(WLR_ERROR, "Cannot open a Wayland socket in XDG_RUNTIME_DIR");
		return false;
	}
	if (!wlr_backend_start(s.backend)) return false;
	// Only for clients: our own backend has already connected to the outer compositor.
	setenv("WAYLAND_DISPLAY", socket, true);
	wlr_log(WLR_INFO, "Running on %s", socket);
	return true;
}

int64_t vl_dispatch(Event *out, size_t cap) {
	// Idle callbacks can queue events, so they have to run before we decide whether to sleep.
	wl_event_loop_dispatch_idle(s.loop);
	wl_display_flush_clients(s.display);
	if (wl_event_loop_dispatch(s.loop, s.queued ? 0 : -1) < 0) {
		wlr_log_errno(WLR_ERROR, "Event loop failed");
		return -1;
	}
	size_t n = s.queued < cap ? s.queued : cap;
	if (n) memcpy(out, s.queue, n * sizeof *out);
	s.queued -= n;
	if (s.queued) memmove(s.queue, s.queue + n, s.queued * sizeof *out);
	return n;
}

static void run_command(const Command *c) {
	struct window *w;
	struct output *o;
	switch (c->tag) {
	case Command_Configure:
		if (!(w = find_window(c->payload.Configure.id))) return;
		wlr_xdg_toplevel_set_tiled(w->xdg, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
		wlr_xdg_toplevel_set_size(w->xdg, c->payload.Configure.w, c->payload.Configure.h);
		return;
	case Command_Focus:
		focus(c->payload.Focus.id);
		return;
	case Command_Close:
		if ((w = find_window(c->payload.Close.id))) wlr_xdg_toplevel_send_close(w->xdg);
		return;
	case Command_Bar:
		wlr_scene_node_set_position(&s.bar->node, c->payload.Bar.x, c->payload.Bar.y);
		wlr_scene_rect_set_size(s.bar, c->payload.Bar.w, c->payload.Bar.h);
		return;
	case Command_Schedule:
		if ((o = find_output(c->payload.Schedule.output))) wlr_output_schedule_frame(o->wlr);
		return;
	case Command_Render:
		if (!(o = find_output(c->payload.Render.output))) return;
		wlr_scene_output_commit(o->scene, NULL);
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		wlr_scene_output_send_frame_done(o->scene, &now);
		return;
	}
}

void vl_submit(const Command *commands, size_t count) {
	for (size_t i = 0; i < count; i++) run_command(&commands[i]);
}

void vl_spawn(const char *command) {
	pid_t pid = fork();
	if (pid < 0) {
		wlr_log_errno(WLR_ERROR, "Cannot start %s", command);
		return;
	}
	if (pid == 0) {
		// Undo what we inherited from the signal handling above, and fork again so init reaps the client.
		sigset_t none;
		sigemptyset(&none);
		sigprocmask(SIG_SETMASK, &none, NULL);
		signal(SIGPIPE, SIG_DFL);
		setsid();
		if (fork() == 0) {
			execl("/bin/sh", "sh", "-c", command, (char *)NULL);
			_exit(127);
		}
		_exit(0);
	}
	waitpid(pid, NULL, 0);
}

static void stop_listening(struct wl_listener *l) {
	if (l->notify) wl_list_remove(&l->link);
}

void vl_close(void) {
	if (s.display) {
		wl_display_destroy_clients(s.display);
		// wlroots asserts that nobody still listens when these objects go away.
		stop_listening(&s.new_toplevel);
		stop_listening(&s.new_output);
		stop_listening(&s.new_input);
		if (s.scene) wlr_scene_node_destroy(&s.scene->tree.node);
		if (s.allocator) wlr_allocator_destroy(s.allocator);
		if (s.renderer) wlr_renderer_destroy(s.renderer);
		if (s.backend) wlr_backend_destroy(s.backend);
		if (s.sigint) wl_event_source_remove(s.sigint);
		if (s.sigterm) wl_event_source_remove(s.sigterm);
		wl_display_destroy(s.display);
	}
	xkb_context_unref(s.xkb);
	free(s.bindings);
	free(s.queue);
	memset(&s, 0, sizeof s);
}
