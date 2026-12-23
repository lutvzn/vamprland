// Panels, wallpapers and launchers that use wlr-layer-shell.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xdg_shell.h>
#include "shim.h"

struct panel {
	struct owner own; // First, as its address is also that of the panel.
	struct wl_list link;
	struct wlr_layer_surface_v1 *layer;
	struct wlr_scene_layer_surface_v1 *scene;
	struct wl_listener commit, map, unmap, destroy, new_popup;
};

static struct wlr_scene_tree *layer_tree(enum zwlr_layer_shell_v1_layer layer) {
	switch (layer) {
	case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND: return s.back_layer;
	case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM: return s.bottom_layer;
	case ZWLR_LAYER_SHELL_V1_LAYER_TOP: return s.top_layer;
	default: return s.overlay_layer;
	}
}

// Places the panels of an output, and tells Blood what space is left.
void panels_arrange(struct output *o) {
	struct wlr_box full = { o->scene->x, o->scene->y, o->box.width, o->box.height }, left = full;
	// Those that reserve space come first, so that the others stay clear of them.
	for (int reserve = 1; reserve >= 0; reserve--) {
		for (int layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY; layer >= 0; layer--) {
			struct panel *p;
			wl_list_for_each(p, &s.panels, link) {
				if (p->own.output != o->id || !p->layer->initialized) continue;
				if ((int)p->layer->current.layer != layer) continue;
				if ((p->layer->current.exclusive_zone > 0) != reserve) continue;
				wlr_scene_layer_surface_v1_configure(p->scene, &full, &left);
				wlr_scene_node_set_position(&p->own.popups->node, p->own.tree->node.x, p->own.tree->node.y);
			}
		}
	}
	struct wlr_box area = { left.x - full.x, left.y - full.y, left.width, left.height };
	// Panels that want nearly everything do not get it.
	if (area.width < 64 || area.height < 64) area = (struct wlr_box){ 0, 0, full.width, full.height };
	if (wlr_box_equal(&area, &o->area)) return;
	o->area = area;
	push((Event){ .tag = Event_OutputArea,
		.payload.OutputArea = { o->id, area.x, area.y, area.width, area.height } });
}

// The surface of a panel that should have the keyboard.
struct wlr_surface *panels_focus(void) {
	for (int layer = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY; layer >= ZWLR_LAYER_SHELL_V1_LAYER_TOP; layer--) {
		struct panel *p;
		wl_list_for_each(p, &s.panels, link)
			if (p->layer->surface->mapped && (int)p->layer->current.layer == layer &&
					p->layer->current.keyboard_interactive ==
						ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE)
				return p->layer->surface;
	}
	if (s.clicked && s.clicked->layer->surface->mapped && s.clicked->layer->current.keyboard_interactive)
		return s.clicked->layer->surface;
	return NULL;
}

static void rearrange(struct panel *p) {
	struct output *o = find_output(p->own.output);
	if (o) panels_arrange(o);
}

static void panel_commit(struct wl_listener *l, void *data) {
	struct panel *p = wl_container_of(l, p, commit);
	if (!p->layer->initial_commit && !p->layer->current.committed) return;
	wlr_scene_node_reparent(&p->own.tree->node, layer_tree(p->layer->current.layer));
	rearrange(p);
	if (p->layer->surface->mapped) refocus();
}

// Only a mapped panel reserves space.
static void panel_map(struct wl_listener *l, void *data) {
	struct panel *p = wl_container_of(l, p, map);
	rearrange(p);
	refocus();
}

static void panel_unmap(struct wl_listener *l, void *data) {
	struct panel *p = wl_container_of(l, p, unmap);
	rearrange(p);
	if (s.clicked == p) s.clicked = NULL;
	refocus();
}

static void panel_new_popup(struct wl_listener *l, void *data) {
	struct panel *p = wl_container_of(l, p, new_popup);
	add_popup(data, p->own.popups);
}

static void panel_destroy(struct wl_listener *l, void *data) {
	struct panel *p = wl_container_of(l, p, destroy);
	if (s.clicked == p) s.clicked = NULL;
	wl_list_remove(&p->link);
	wl_list_remove(&p->commit.link);
	wl_list_remove(&p->map.link);
	wl_list_remove(&p->unmap.link);
	wl_list_remove(&p->destroy.link);
	wl_list_remove(&p->new_popup.link);
	wlr_scene_node_destroy(&p->own.popups->node);
	rearrange(p);
	free(p);
}

static void new_panel(struct wl_listener *l, void *data) {
	struct wlr_layer_surface_v1 *layer = data;
	struct window *w = find_window(s.focused);
	struct output *o = layer->output ? layer->output->data : NULL;
	if (!layer->output) {
		if (w) o = find_output(w->own.output);
		if (!o) o = output_under_cursor();
		if (!o && !wl_list_empty(&s.outputs)) o = wl_container_of(s.outputs.next, o, link);
	}
	struct wlr_scene_layer_surface_v1 *scene =
		o ? wlr_scene_layer_surface_v1_create(layer_tree(layer->pending.layer), layer) : NULL;
	if (!scene) {
		wlr_layer_surface_v1_destroy(layer);
		return;
	}
	layer->output = o->wlr;
	struct panel *p = must_alloc(sizeof *p);
	p->layer = layer;
	p->scene = scene;
	p->own = (struct owner){ .panel = true, .output = o->id, .tree = scene->tree,
		.popups = wlr_scene_tree_create(s.popup_layer) };
	if (!p->own.popups) abort();
	p->own.tree->node.data = p->own.popups->node.data = &p->own;
	wl_list_insert(s.panels.prev, &p->link);
	listen_to(&layer->surface->events.commit, &p->commit, panel_commit);
	listen_to(&layer->surface->events.map, &p->map, panel_map);
	listen_to(&layer->surface->events.unmap, &p->unmap, panel_unmap);
	listen_to(&layer->events.destroy, &p->destroy, panel_destroy);
	listen_to(&layer->events.new_popup, &p->new_popup, panel_new_popup);
}

// The output goes away, and is no longer in the list.
void panels_close(struct output *o) {
	struct panel *p, *next;
	wl_list_for_each_safe(p, next, &s.panels, link)
		if (p->own.output == o->id) wlr_layer_surface_v1_destroy(p->layer);
}

bool panels_open(void) {
	struct wlr_layer_shell_v1 *shell = wlr_layer_shell_v1_create(s.display, 4);
	if (!shell) return false;
	listen_to(&shell->events.new_surface, &s.new_panel, new_panel);
	return true;
}
