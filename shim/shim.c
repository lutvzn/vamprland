// wlroots side of the compositor. Callbacks only queue events; Blood decides, and answers with commands.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/multi.h>
#include <wlr/backend/session.h>
#include <wlr/backend/wayland.h>
#include <wlr/backend/x11.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/edges.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>
#include "shim.h"

// Every output shows its own region of the scene, so that a column which has scrolled off one monitor does
// not appear on the next. This is how far apart the regions are.
#define REGION (1 << 24)

struct output {
	struct wl_list link;
	uint64_t id;
	struct wlr_output *wlr;
	struct wlr_scene_output *scene;
	size_t rank; // Place in the configuration file.
	struct wlr_box box; // In the layout, as last reported.
	bool reported;
	struct wl_listener frame, request_state, destroy;
};

struct window {
	struct wl_list link;
	uint64_t id, output;
	struct wlr_xdg_toplevel *xdg;
	// Popups are in a layer of their own, so that a neighbouring window does not cover them.
	struct wlr_scene_tree *tree, *popups, *preview;
	struct wlr_box preview_box; // Empty while there is no preview.
	int32_t w, h, min_w, min_h; // As last reported.
	struct wl_listener commit, map, unmap, destroy, set_parent, request_maximize, request_fullscreen;
};

struct popup {
	struct wlr_xdg_popup *xdg;
	struct window *window;
	struct wl_listener commit, reposition, destroy;
};

// Watches a surface for changes that only a preview shows.
struct surface {
	struct wl_listener commit, destroy;
};

struct pointer {
	struct wl_listener destroy;
};

struct keyboard {
	struct wlr_keyboard *wlr;
	bool swallowed[KEY_CNT]; // Pressed as part of a binding, so the client must not see the release.
	struct wl_listener key, modifiers, destroy;
};

// What the configuration file says about an output.
struct rule {
	char *name;
	double scale;
};

static struct {
	struct wl_display *display;
	struct wl_event_loop *loop;
	struct wl_event_source *sigint, *sigterm;
	struct wlr_backend *backend;
	struct wlr_session *session; // NULL when nested.
	struct wlr_renderer *renderer;
	struct wlr_allocator *allocator;
	struct wlr_scene *scene;
	struct wlr_scene_tree *window_layer, *preview_layer, *popup_layer; // Bottom to top.
	struct wlr_scene_rect *bar;
	bool overview;
	struct wlr_output_layout *layout;
	struct wlr_seat *seat;
	struct xkb_context *xkb;
	struct wl_list outputs, windows;
	struct wlr_cursor *cursor;
	struct wlr_xcursor_manager *xcursors;
	size_t pointers;
	double drag_x, drag_y; // Layout position of the surface that a button is held on.
	struct wl_listener new_output, new_input, new_toplevel, new_popup, new_surface;
	struct wl_listener motion, motion_absolute, button, axis, cursor_frame;
	struct wl_listener set_cursor, set_shape, set_selection, set_primary, grab_end, session_active;
	uint64_t last_id, focused;
	Binding *bindings;
	size_t binding_count;
	struct rule *rules;
	size_t rule_count;
	Event *queue;
	size_t queued, queue_cap;
} s;

void push(Event event) {
	if (s.queued == s.queue_cap) {
		size_t cap = s.queue_cap ? s.queue_cap * 2 : 64;
		Event *grown = realloc(s.queue, cap * sizeof *grown);
		if (!grown) abort(); // Dropping an event would leave Blood with a wrong picture.
		s.queue = grown;
		s.queue_cap = cap;
	}
	s.queue[s.queued++] = event;
}

void *must_alloc(size_t size) {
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

// The same number whenever something is plugged into the same connector (FNV-1a).
static uint64_t connector_key(const char *name) {
	uint64_t hash = 0xcbf29ce484222325;
	for (; *name; name++) hash = (hash ^ (unsigned char)*name) * 0x100000001b3;
	return hash;
}

// Puts the outputs side by side: first the configured ones in their order, then others as they came.
static void arrange_outputs(void) {
	int x = 0;
	for (size_t rank = 0; rank <= s.rule_count; rank++) {
		struct output *o;
		wl_list_for_each(o, &s.outputs, link) {
			if (o->rank != rank) continue;
			struct wlr_box box = { .x = x };
			wlr_output_effective_resolution(o->wlr, &box.width, &box.height);
			x += box.width;
			if (o->reported && wlr_box_equal(&box, &o->box)) continue;
			if (!wlr_output_layout_add(s.layout, o->wlr, box.x, 0)) abort();
			push(o->reported ?
				(Event){ .tag = Event_OutputChanged,
					.payload.OutputChanged = { o->id, box.x, box.width, box.height } } :
				(Event){ .tag = Event_OutputAdded, .payload.OutputAdded = {
					o->id, connector_key(o->wlr->name), box.x, box.width, box.height } });
			o->box = box;
			o->reported = true;
		}
	}
}

static void output_request_state(struct wl_listener *l, void *data) {
	struct output *o = wl_container_of(l, o, request_state);
	const struct wlr_output_event_request_state *e = data;
	if (wlr_output_commit_state(o->wlr, e->state)) arrange_outputs();
}

static void output_destroy(struct wl_listener *l, void *data) {
	struct output *o = wl_container_of(l, o, destroy);
	push((Event){ .tag = Event_OutputRemoved, .payload.OutputRemoved = { o->id } });
	wl_list_remove(&o->link);
	wl_list_remove(&o->frame.link);
	wl_list_remove(&o->request_state.link);
	wl_list_remove(&o->destroy.link);
	free(o);
	arrange_outputs();
	// Someone closed the window that we are nested in.
	if (!s.session && wl_list_empty(&s.outputs)) push((Event){ .tag = Event_Quit });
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
	size_t rank = 0;
	while (rank < s.rule_count && strcmp(s.rules[rank].name, wlr->name) != 0) rank++;
	if (rank < s.rule_count) wlr_output_state_set_scale(&state, s.rules[rank].scale);
	bool ok = wlr_output_commit_state(wlr, &state);
	wlr_output_state_finish(&state);
	if (!ok) {
		wlr_log(WLR_ERROR, "Cannot enable output %s", wlr->name);
		return;
	}

	int region = 0;
	struct output *o;
	bool taken;
	do {
		taken = false;
		wl_list_for_each(o, &s.outputs, link) taken |= o->scene->x == region * REGION;
		region += taken;
	} while (taken);
	o = must_alloc(sizeof *o);
	o->id = ++s.last_id;
	o->wlr = wlr;
	o->rank = rank;
	wlr->data = o;
	if (!(o->scene = wlr_scene_output_create(s.scene, wlr))) abort();
	wlr_scene_output_set_position(o->scene, region * REGION, 0);
	wl_list_insert(s.outputs.prev, &o->link);
	listen_to(&wlr->events.frame, &o->frame, output_frame);
	listen_to(&wlr->events.request_state, &o->request_state, output_request_state);
	listen_to(&wlr->events.destroy, &o->destroy, output_destroy);
	wlr_log(WLR_INFO, "Output %s: %dx%d at scale %.2f", wlr->name, wlr->width, wlr->height, wlr->scale);
	arrange_outputs();
}

static void create_output(struct wlr_backend *backend, void *data) {
	if (wlr_backend_is_x11(backend)) wlr_x11_output_create(backend);
	else if (wlr_backend_is_wl(backend)) wlr_wl_output_create(backend);
	else if (wlr_backend_is_headless(backend)) wlr_headless_add_output(backend, 1024, 768);
}

// --- Windows

static uint64_t parent_id(struct window *w) {
	struct window *parent = w->xdg->parent ? w->xdg->parent->base->data : NULL;
	return parent ? parent->id : 0;
}

static void report_size(struct window *w) {
	const struct wlr_box *box = &w->xdg->base->geometry;
	int32_t min_w = w->xdg->current.min_width, min_h = w->xdg->current.min_height;
	if (box->width == w->w && box->height == w->h && min_w == w->min_w && min_h == w->min_h) return;
	w->w = box->width;
	w->h = box->height;
	w->min_w = min_w;
	w->min_h = min_h;
	push((Event){ .tag = Event_WindowSized, .payload.WindowSized = { w->id, w->w, w->h, min_w, min_h } });
}

static void window_commit(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, commit);
	if (w->xdg->base->initial_commit)
		push((Event){ .tag = Event_WindowOpened, .payload.WindowOpened = { w->id, parent_id(w) } });
	if (w->xdg->base->surface->mapped) report_size(w);
}

static void window_map(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, map);
	push((Event){ .tag = Event_WindowMapped, .payload.WindowMapped = { w->id, parent_id(w) } });
	w->w = w->h = 0; // Blood starts from nothing, so report the size even if it is the same as before an unmap.
	report_size(w);
	if (w->xdg->requested.fullscreen)
		push((Event){ .tag = Event_WindowFullscreen, .payload.WindowFullscreen = { w->id, true } });
}

static void window_unmap(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, unmap);
	push((Event){ .tag = Event_WindowUnmapped, .payload.WindowUnmapped = { w->id } });
}

static void window_destroy(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, destroy);
	wlr_scene_node_destroy(&w->popups->node);
	wlr_scene_node_destroy(&w->preview->node);
	wl_list_remove(&w->link);
	wl_list_remove(&w->commit.link);
	wl_list_remove(&w->map.link);
	wl_list_remove(&w->unmap.link);
	wl_list_remove(&w->destroy.link);
	wl_list_remove(&w->set_parent.link);
	wl_list_remove(&w->request_maximize.link);
	wl_list_remove(&w->request_fullscreen.link);
	free(w);
}

static void window_set_parent(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, set_parent);
	if (w->xdg->base->surface->mapped)
		push((Event){ .tag = Event_WindowParent, .payload.WindowParent = { w->id, parent_id(w) } });
}

// xdg-shell wants an answer to these requests even when nothing changes.
static void acknowledge(struct window *w) {
	if (w->xdg->base->initialized) wlr_xdg_surface_schedule_configure(w->xdg->base);
}

static void window_request_maximize(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, request_maximize);
	acknowledge(w);
}

static void window_request_fullscreen(struct wl_listener *l, void *data) {
	struct window *w = wl_container_of(l, w, request_fullscreen);
	// Before the window is mapped, window_map takes care of this.
	if (w->xdg->base->surface->mapped)
		push((Event){ .tag = Event_WindowFullscreen,
			.payload.WindowFullscreen = { w->id, w->xdg->requested.fullscreen } });
	acknowledge(w);
}

static void new_toplevel(struct wl_listener *l, void *data) {
	struct wlr_xdg_toplevel *xdg = data;
	struct wlr_scene_tree *tree = wlr_scene_xdg_surface_create(s.window_layer, xdg->base);
	if (!tree) {
		wl_resource_post_no_memory(xdg->resource);
		return;
	}
	struct window *w = must_alloc(sizeof *w);
	w->id = ++s.last_id;
	w->xdg = xdg;
	w->tree = tree;
	w->popups = wlr_scene_tree_create(s.popup_layer);
	w->preview = wlr_scene_tree_create(s.preview_layer);
	if (!w->popups || !w->preview) abort();
	// How window_at finds its way back.
	xdg->base->data = tree->node.data = w->popups->node.data = w->preview->node.data = w;
	wl_list_insert(&s.windows, &w->link);
	listen_to(&xdg->base->surface->events.commit, &w->commit, window_commit);
	listen_to(&xdg->base->surface->events.map, &w->map, window_map);
	listen_to(&xdg->base->surface->events.unmap, &w->unmap, window_unmap);
	listen_to(&xdg->events.destroy, &w->destroy, window_destroy);
	listen_to(&xdg->events.set_parent, &w->set_parent, window_set_parent);
	listen_to(&xdg->events.request_maximize, &w->request_maximize, window_request_maximize);
	listen_to(&xdg->events.request_fullscreen, &w->request_fullscreen, window_request_fullscreen);
}

// --- Popups

static void popup_unconstrain(struct popup *p) {
	struct wlr_scene_node *node = &p->window->tree->node;
	struct output *o = find_output(p->window->output);
	if (!o) return;
	struct wlr_box box = { o->scene->x - node->x, o->scene->y - node->y, o->box.width, o->box.height };
	wlr_xdg_popup_unconstrain_from_box(p->xdg, &box);
}

static void popup_commit(struct wl_listener *l, void *data) {
	struct popup *p = wl_container_of(l, p, commit);
	if (p->xdg->base->initial_commit) popup_unconstrain(p);
}

static void popup_reposition(struct wl_listener *l, void *data) {
	struct popup *p = wl_container_of(l, p, reposition);
	popup_unconstrain(p);
}

static void popup_destroy(struct wl_listener *l, void *data) {
	struct popup *p = wl_container_of(l, p, destroy);
	wl_list_remove(&p->commit.link);
	wl_list_remove(&p->reposition.link);
	wl_list_remove(&p->destroy.link);
	free(p);
}

static void new_popup(struct wl_listener *l, void *data) {
	struct wlr_xdg_popup *xdg = data;
	struct wlr_xdg_surface *parent = xdg->parent ? wlr_xdg_surface_try_from_wlr_surface(xdg->parent) : NULL;
	if (!parent || !parent->data) return; // Its parent is gone, so it will never show.
	// The data of a toplevel is its window, and that of a popup its scene tree.
	bool nested = parent->role == WLR_XDG_SURFACE_ROLE_POPUP;
	struct wlr_scene_tree *tree = nested ? parent->data : ((struct window *)parent->data)->popups;
	struct wlr_scene_node *node = &tree->node;
	while (!node->data) node = &node->parent->node;
	xdg->base->data = wlr_scene_xdg_surface_create(tree, xdg->base);
	if (!xdg->base->data) {
		wl_resource_post_no_memory(xdg->resource);
		return;
	}
	struct popup *p = must_alloc(sizeof *p);
	p->xdg = xdg;
	p->window = node->data;
	listen_to(&xdg->base->surface->events.commit, &p->commit, popup_commit);
	listen_to(&xdg->events.reposition, &p->reposition, popup_reposition);
	listen_to(&xdg->events.destroy, &p->destroy, popup_destroy);
}

// --- Previews: scaled copies of a window's surfaces that share its buffers, so they stay live.

struct preview_walk {
	struct window *window;
	struct wl_list *next; // The node to reuse, if there is one left.
	double scale;
};

// A copy remembers which commit it shows, to leave a surface that did not change alone.
struct preview_node {
	struct wlr_scene_buffer *buffer;
	struct wlr_surface *surface;
	uint32_t seq;
	struct wl_listener destroy;
};

static void preview_node_destroy(struct wl_listener *l, void *data) {
	struct preview_node *n = wl_container_of(l, n, destroy);
	wl_list_remove(&n->destroy.link);
	free(n);
}

static void preview_surface(struct wlr_surface *surface, int sx, int sy, void *data) {
	struct preview_walk *walk = data;
	struct wlr_scene_tree *tree = walk->window->preview;
	if (!surface->buffer) return;
	struct preview_node *n;
	if (walk->next == &tree->children) {
		n = must_alloc(sizeof *n);
		if (!(n->buffer = wlr_scene_buffer_create(tree, NULL))) abort();
		n->buffer->node.data = n;
		wlr_scene_buffer_set_filter_mode(n->buffer, WLR_SCALE_FILTER_BILINEAR);
		listen_to(&n->buffer->node.events.destroy, &n->destroy, preview_node_destroy);
	} else {
		struct wlr_scene_node *node = wl_container_of(walk->next, node, link);
		n = node->data;
	}
	walk->next = n->buffer->node.link.next;

	// Round both edges, not the size, so that neighbouring surfaces still touch.
	const struct wlr_box *geometry = &walk->window->xdg->base->geometry;
	int x = lround((sx - geometry->x) * walk->scale), y = lround((sy - geometry->y) * walk->scale);
	int right = lround((sx - geometry->x + surface->current.width) * walk->scale);
	int bottom = lround((sy - geometry->y + surface->current.height) * walk->scale);
	wlr_scene_node_set_position(&n->buffer->node, x, y);
	wlr_scene_buffer_set_dest_size(n->buffer, right > x ? right - x : 1, bottom > y ? bottom - y : 1);
	if (n->surface == surface && n->seq == surface->current.seq) return;
	n->surface = surface;
	n->seq = surface->current.seq;
	struct wlr_fbox source;
	wlr_surface_get_buffer_source_box(surface, &source);
	wlr_scene_buffer_set_source_box(n->buffer, &source);
	wlr_scene_buffer_set_transform(n->buffer, surface->current.transform);
	wlr_scene_buffer_set_buffer(n->buffer, &surface->buffer->base);
}

static void update_preview(struct window *w) {
	struct preview_walk walk = { .window = w, .next = w->preview->children.next };
	if (!wlr_box_empty(&w->preview_box) && w->xdg->base->geometry.width > 0) {
		walk.scale = (double)w->preview_box.width / w->xdg->base->geometry.width;
		wlr_xdg_surface_for_each_surface(w->xdg->base, preview_surface, &walk);
	}
	while (walk.next != &w->preview->children) {
		struct wlr_scene_node *node = wl_container_of(walk.next, node, link);
		walk.next = walk.next->next;
		wlr_scene_node_destroy(node);
	}
}

static void send_frame_done(struct wlr_surface *surface, int sx, int sy, void *data) {
	wlr_surface_send_frame_done(surface, data);
}

static void surface_commit(struct wl_listener *l, void *data) {
	// The windows themselves are hidden, so their damage does not lead to a frame.
	struct output *o;
	if (s.overview) wl_list_for_each(o, &s.outputs, link) wlr_output_schedule_frame(o->wlr);
}

static void surface_destroy(struct wl_listener *l, void *data) {
	struct surface *f = wl_container_of(l, f, destroy);
	wl_list_remove(&f->commit.link);
	wl_list_remove(&f->destroy.link);
	free(f);
}

static void new_surface(struct wl_listener *l, void *data) {
	struct wlr_surface *surface = data;
	struct surface *f = must_alloc(sizeof *f);
	listen_to(&surface->events.commit, &f->commit, surface_commit);
	listen_to(&surface->events.destroy, &f->destroy, surface_destroy);
}

// --- Pointer

static struct output *output_under_cursor(void) {
	struct wlr_output *wlr = wlr_output_layout_output_at(s.layout, s.cursor->x, s.cursor->y);
	return wlr ? wlr->data : NULL;
}

static struct window *window_under_cursor(struct wlr_surface **surface, double *sx, double *sy) {
	*surface = NULL;
	struct output *o = output_under_cursor();
	if (!o) return NULL;
	struct wlr_scene_node *node = wlr_scene_node_at(&s.scene->tree.node,
		s.cursor->x - o->box.x + o->scene->x, s.cursor->y - o->box.y + o->scene->y, sx, sy);
	if (!node) return NULL;
	if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_surface *scene_surface =
			wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
		if (scene_surface) *surface = scene_surface->surface;
	}
	// The node itself can carry other data, so start at its parent.
	struct wlr_scene_tree *tree = node->parent;
	while (tree && !tree->node.data) tree = tree->node.parent;
	return tree ? tree->node.data : NULL;
}

// Tells clients where the pointer is, after it or a window moved.
static void point(uint32_t time) {
	struct wlr_seat_pointer_state *state = &s.seat->pointer_state;
	if (state->button_count > 0 && state->focused_surface && !wlr_seat_pointer_has_grab(s.seat)) {
		// While dragging, as in selecting text, the surface keeps the pointer even outside of it.
		wlr_seat_pointer_notify_motion(s.seat, time, s.cursor->x - s.drag_x, s.cursor->y - s.drag_y);
		return;
	}
	struct wlr_surface *surface;
	double sx, sy;
	window_under_cursor(&surface, &sx, &sy);
	if (!surface) {
		wlr_cursor_set_xcursor(s.cursor, s.xcursors, "default");
		wlr_seat_pointer_notify_clear_focus(s.seat);
		return;
	}
	wlr_seat_pointer_notify_enter(s.seat, surface, sx, sy);
	wlr_seat_pointer_notify_motion(s.seat, time, sx, sy);
}

static uint32_t now_msec(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void cursor_motion(struct wl_listener *l, void *data) {
	const struct wlr_pointer_motion_event *e = data;
	wlr_cursor_move(s.cursor, &e->pointer->base, e->delta_x, e->delta_y);
	point(e->time_msec);
}

static void cursor_motion_absolute(struct wl_listener *l, void *data) {
	const struct wlr_pointer_motion_absolute_event *e = data;
	wlr_cursor_warp_absolute(s.cursor, &e->pointer->base, e->x, e->y);
	point(e->time_msec);
}

static void cursor_button(struct wl_listener *l, void *data) {
	const struct wlr_pointer_button_event *e = data;
	if (e->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		struct wlr_surface *surface;
		double sx = 0, sy = 0;
		struct window *w = window_under_cursor(&surface, &sx, &sy);
		struct output *o = output_under_cursor();
		if (w) push((Event){ .tag = Event_WindowClicked, .payload.WindowClicked = { w->id } });
		else if (o) push((Event){ .tag = Event_OutputClicked, .payload.OutputClicked = { o->id } });
		if (s.seat->pointer_state.button_count == 0) {
			s.drag_x = s.cursor->x - sx;
			s.drag_y = s.cursor->y - sy;
		}
	}
	wlr_seat_pointer_notify_button(s.seat, e->time_msec, e->button, e->state);
	if (s.seat->pointer_state.button_count == 0) point(e->time_msec);
}

static void cursor_axis(struct wl_listener *l, void *data) {
	const struct wlr_pointer_axis_event *e = data;
	wlr_seat_pointer_notify_axis(s.seat, e->time_msec, e->orientation, e->delta, e->delta_discrete,
		e->source, e->relative_direction);
}

static void cursor_frame(struct wl_listener *l, void *data) {
	wlr_seat_pointer_notify_frame(s.seat);
}

static void set_cursor(struct wl_listener *l, void *data) {
	const struct wlr_seat_pointer_request_set_cursor_event *e = data;
	if (e->seat_client == s.seat->pointer_state.focused_client)
		wlr_cursor_set_surface(s.cursor, e->surface, e->hotspot_x, e->hotspot_y);
}

static void set_shape(struct wl_listener *l, void *data) {
	const struct wlr_cursor_shape_manager_v1_request_set_shape_event *e = data;
	if (e->seat_client == s.seat->pointer_state.focused_client)
		wlr_cursor_set_xcursor(s.cursor, s.xcursors, wlr_cursor_shape_v1_name(e->shape));
}

static void set_capabilities(void) {
	wlr_seat_set_capabilities(s.seat,
		WL_SEAT_CAPABILITY_KEYBOARD | (s.pointers ? WL_SEAT_CAPABILITY_POINTER : 0));
}

static void pointer_destroy(struct wl_listener *l, void *data) {
	struct pointer *p = wl_container_of(l, p, destroy);
	wl_list_remove(&p->destroy.link);
	free(p);
	s.pointers--;
	set_capabilities();
}

static void new_pointer(struct wlr_input_device *device) {
	struct pointer *p = must_alloc(sizeof *p);
	listen_to(&device->events.destroy, &p->destroy, pointer_destroy);
	wlr_cursor_attach_input_device(s.cursor, device);
	// When nested, every output has a pointer of its own.
	const char *name = wlr_pointer_from_input_device(device)->output_name;
	struct output *o;
	wl_list_for_each(o, &s.outputs, link)
		if (name && strcmp(o->wlr->name, name) == 0) wlr_cursor_map_input_to_output(s.cursor, device, o->wlr);
	s.pointers++;
	set_capabilities();
}

// --- Clipboard

static void set_selection(struct wl_listener *l, void *data) {
	const struct wlr_seat_request_set_selection_event *e = data;
	wlr_seat_set_selection(s.seat, e->source, e->serial);
}

static void set_primary(struct wl_listener *l, void *data) {
	const struct wlr_seat_request_set_primary_selection_event *e = data;
	wlr_seat_set_primary_selection(s.seat, e->source, e->serial);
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

// Ctrl+Alt+F1 and so on, which only mean something outside of a nested window.
static bool switch_vt(struct wlr_keyboard *kb, xkb_keycode_t code) {
	xkb_keysym_t sym = xkb_state_key_get_one_sym(kb->xkb_state, code);
	if (!s.session || sym < XKB_KEY_XF86Switch_VT_1 || sym > XKB_KEY_XF86Switch_VT_12) return false;
	wlr_session_change_vt(s.session, sym - XKB_KEY_XF86Switch_VT_1 + 1);
	return true;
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
		if (tracked && switch_vt(k->wlr, e->keycode + 8)) {
			k->swallowed[e->keycode] = true;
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
	if (device->type == WLR_INPUT_DEVICE_POINTER) new_pointer(device);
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
	set_capabilities();
}

static void enter(struct window *w) {
	struct wlr_keyboard *kb = wlr_seat_get_keyboard(s.seat);
	wlr_seat_keyboard_notify_enter(s.seat, w->xdg->base->surface,
		kb ? kb->keycodes : NULL, kb ? kb->num_keycodes : 0, kb ? &kb->modifiers : NULL);
}

static void focus(uint64_t id) {
	struct window *w = find_window(id);
	if (id && !w) return;
	struct window *old = s.focused != id ? find_window(s.focused) : NULL;
	if (old) {
		// An open menu would hold on to the keyboard.
		struct wlr_xdg_popup *popup, *next;
		wl_list_for_each_safe(popup, next, &old->xdg->base->popups, link) wlr_xdg_popup_destroy(popup);
		wlr_xdg_toplevel_set_activated(old->xdg, false);
	}
	s.focused = id;
	if (!w) {
		wlr_seat_keyboard_notify_clear_focus(s.seat);
		return;
	}
	wlr_xdg_toplevel_set_activated(w->xdg, true);
	enter(w);
}

static void grab_end(struct wl_listener *l, void *data) {
	// The grab ignored any change of focus.
	struct window *w = find_window(s.focused);
	if (w) enter(w);
}

// --- The boundary

static int on_signal(int number, void *data) {
	push((Event){ .tag = Event_Quit });
	return 0;
}

uint32_t vl_keysym(const char *name) {
	return xkb_keysym_from_name(name, XKB_KEYSYM_CASE_INSENSITIVE);
}

void vl_configure_output(const char *name, double scale) {
	s.rules = realloc(s.rules, (s.rule_count + 1) * sizeof *s.rules);
	char *copy = strdup(name);
	if (!s.rules || !copy) abort();
	// Clients hear about the scale in steps of 1/120, so use what they will.
	s.rules[s.rule_count++] = (struct rule){ copy, round(scale * 120) / 120 };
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
	if (!(s.backend = wlr_backend_autocreate(s.loop, &s.session))) return false;
	if (!(s.renderer = wlr_renderer_autocreate(s.backend))) return false;
	if (!wlr_renderer_init_wl_display(s.renderer, s.display)) return false;
	if (!(s.allocator = wlr_allocator_autocreate(s.backend, s.renderer))) return false;

	struct wlr_xdg_shell *shell = wlr_xdg_shell_create(s.display, 6);
	struct wlr_compositor *compositor = wlr_compositor_create(s.display, 6, s.renderer);
	struct wlr_cursor_shape_manager_v1 *shapes = wlr_cursor_shape_manager_v1_create(s.display, 1);
	if (!shell || !compositor || !shapes || !wlr_primary_selection_v1_device_manager_create(s.display) ||
			!wlr_subcompositor_create(s.display) || !wlr_data_device_manager_create(s.display) ||
			!(s.layout = wlr_output_layout_create(s.display)) || !(s.scene = wlr_scene_create()) ||
			!wlr_viewporter_create(s.display) || !wlr_fractional_scale_manager_v1_create(s.display, 1) ||
			!(s.window_layer = wlr_scene_tree_create(&s.scene->tree)) ||
			!(s.preview_layer = wlr_scene_tree_create(&s.scene->tree)) ||
			!(s.bar = wlr_scene_rect_create(&s.scene->tree, 0, 0, (float[]){ 0.8f, 0.1f, 0.2f, 1 })) ||
			!(s.popup_layer = wlr_scene_tree_create(&s.scene->tree)) ||
			!(s.cursor = wlr_cursor_create()) || !(s.xcursors = wlr_xcursor_manager_create(NULL, 24)) ||
			!(s.seat = wlr_seat_create(s.display, "seat0")))
		return false;
	listen_to(&shell->events.new_toplevel, &s.new_toplevel, new_toplevel);
	listen_to(&shell->events.new_popup, &s.new_popup, new_popup);
	listen_to(&compositor->events.new_surface, &s.new_surface, new_surface);
	listen_to(&s.cursor->events.motion, &s.motion, cursor_motion);
	listen_to(&s.cursor->events.motion_absolute, &s.motion_absolute, cursor_motion_absolute);
	listen_to(&s.cursor->events.button, &s.button, cursor_button);
	listen_to(&s.cursor->events.axis, &s.axis, cursor_axis);
	listen_to(&s.cursor->events.frame, &s.cursor_frame, cursor_frame);
	listen_to(&s.seat->events.request_set_cursor, &s.set_cursor, set_cursor);
	listen_to(&shapes->events.request_set_shape, &s.set_shape, set_shape);
	listen_to(&s.seat->events.request_set_selection, &s.set_selection, set_selection);
	listen_to(&s.seat->events.request_set_primary_selection, &s.set_primary, set_primary);
	listen_to(&s.seat->events.keyboard_grab_end, &s.grab_end, grab_end);
	wlr_cursor_attach_output_layout(s.cursor, s.layout);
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
		// A window that chooses its own size is a dialog, and keeps its own borders.
		wlr_xdg_toplevel_set_tiled(w->xdg, c->payload.Configure.w == 0 ? WLR_EDGE_NONE :
			WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
		wlr_xdg_toplevel_set_fullscreen(w->xdg, c->payload.Configure.fullscreen);
		wlr_xdg_toplevel_set_size(w->xdg, c->payload.Configure.w, c->payload.Configure.h);
		return;
	case Command_Place:
		if (!(w = find_window(c->payload.Place.id)) || !(o = find_output(c->payload.Place.output))) return;
		w->output = o->id;
		wlr_scene_node_set_position(&w->tree->node, o->scene->x + c->payload.Place.x, c->payload.Place.y);
		wlr_scene_node_set_position(&w->popups->node, o->scene->x + c->payload.Place.x, c->payload.Place.y);
		return;
	case Command_Raise:
		if ((w = find_window(c->payload.Raise.id))) wlr_scene_node_raise_to_top(&w->tree->node);
		return;
	case Command_Focus:
		focus(c->payload.Focus.id);
		return;
	case Command_Close:
		if ((w = find_window(c->payload.Close.id))) wlr_xdg_toplevel_send_close(w->xdg);
		return;
	case Command_Overview:
		s.overview = c->payload.Overview.on;
		wlr_scene_node_set_enabled(&s.window_layer->node, !s.overview);
		wlr_scene_node_set_enabled(&s.popup_layer->node, !s.overview);
		wlr_scene_node_set_enabled(&s.preview_layer->node, s.overview);
		return;
	case Command_Preview:
		if (!(w = find_window(c->payload.Preview.id))) return;
		w->preview_box = (struct wlr_box){ c->payload.Preview.x, c->payload.Preview.y,
			c->payload.Preview.w, c->payload.Preview.h };
		if ((o = find_output(c->payload.Preview.output))) {
			w->output = o->id;
			wlr_scene_node_set_position(&w->preview->node, o->scene->x + w->preview_box.x, w->preview_box.y);
		}
		update_preview(w);
		return;
	case Command_PadGrab:
		vl_pad_grab(c->payload.PadGrab.id, c->payload.PadGrab.on);
		return;
	case Command_CreateOutput:
		if (!s.session) wlr_multi_for_each_backend(s.backend, create_output, NULL);
		return;
	case Command_Bar:
		if (!(o = find_output(c->payload.Bar.output))) return;
		wlr_scene_node_set_position(&s.bar->node, o->scene->x + c->payload.Bar.x, c->payload.Bar.y);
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
		if (s.overview) wl_list_for_each(w, &s.windows, link)
			if (w->output == o->id && !wlr_box_empty(&w->preview_box))
				wlr_xdg_surface_for_each_surface(w->xdg->base, send_frame_done, &now);
		if (s.pointers) point(now_msec()); // Something may have moved under it.
		return;
	}
}

void vl_submit(const Command *commands, size_t count) {
	for (size_t i = 0; i < count; i++) run_command(&commands[i]);
}

static void session_active(struct wl_listener *l, void *data) {
	gamepads_pause(!s.session->active);
}

bool vl_watch_gamepads(void) {
	if (s.session) listen_to(&s.session->events.active, &s.session_active, session_active);
	return gamepads_open(s.loop);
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
		struct wl_listener *rest[] = { &s.new_popup, &s.new_surface, &s.motion, &s.motion_absolute, &s.button,
			&s.axis, &s.cursor_frame, &s.set_cursor, &s.set_shape, &s.set_selection, &s.set_primary, &s.grab_end,
			&s.session_active };
		for (size_t i = 0; i < sizeof rest / sizeof *rest; i++) stop_listening(rest[i]);
		gamepads_close();
		if (s.xcursors) wlr_xcursor_manager_destroy(s.xcursors);
		if (s.cursor) wlr_cursor_destroy(s.cursor);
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
	for (size_t i = 0; i < s.rule_count; i++) free(s.rules[i].name);
	free(s.rules);
	free(s.queue);
	memset(&s, 0, sizeof s);
}
