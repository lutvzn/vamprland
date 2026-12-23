// Moves the pointer, with what games ask for: raw movement (relative-pointer), and a pointer that stays in place
// or within an area (pointer-constraints). Only the window that has the keyboard can hold the pointer, so that
// every shortcut that takes the focus away also frees it.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/region.h>
#include "shim.h"

struct constraint {
	struct wl_listener set_region, destroy;
};

static struct {
	struct wlr_pointer_constraints_v1 *all;
	struct wlr_relative_pointer_manager_v1 *relative;
	struct wlr_pointer_constraint_v1 *active;
	struct wl_listener new_constraint;
	double last_x, last_y; // Of a device that only knows positions.
} p;

static struct wlr_pointer_constraint_v1 *wanted(void) {
	struct wlr_seat_pointer_state *at = &s.seat->pointer_state;
	if (!at->focused_surface ||
			wlr_surface_get_root_surface(at->focused_surface) != s.seat->keyboard_state.focused_surface)
		return NULL;
	struct wlr_pointer_constraint_v1 *c =
		wlr_pointer_constraints_v1_constraint_for_surface(p.all, at->focused_surface, s.seat);
	if (!c || c == p.active) return c;
	return pixman_region32_contains_point(&c->region, floor(at->sx), floor(at->sy), NULL) ? c : NULL;
}

// Where the game drew its own pointer, if it told us.
static void apply_hint(struct wlr_pointer_constraint_v1 *c) {
	struct wlr_seat_pointer_state *at = &s.seat->pointer_state;
	if (c->type != WLR_POINTER_CONSTRAINT_V1_LOCKED || !c->current.cursor_hint.enabled ||
			at->focused_surface != c->surface)
		return;
	double x = c->current.cursor_hint.x, y = c->current.cursor_hint.y;
	if (x < 0 || y < 0 || x >= c->surface->current.width || y >= c->surface->current.height) return;
	wlr_cursor_warp_closest(s.cursor, NULL, s.cursor->x - at->sx + x, s.cursor->y - at->sy + y);
	wlr_seat_pointer_warp(s.seat, x, y);
}

void update_constraint(void) {
	struct wlr_pointer_constraint_v1 *next = wanted(), *old = p.active;
	if (next == old) return;
	p.active = NULL; // Deactivating can destroy it.
	if (old) {
		apply_hint(old);
		wlr_pointer_constraint_v1_send_deactivated(old);
	}
	if (!next) return;
	p.active = next;
	wlr_pointer_constraint_v1_send_activated(next);
}

static void constraint_set_region(struct wl_listener *l, void *data) {
	update_constraint();
}

static void constraint_destroy(struct wl_listener *l, void *data) {
	struct constraint *c = wl_container_of(l, c, destroy);
	if (p.active == data) {
		p.active = NULL;
		apply_hint(data);
	}
	wl_list_remove(&c->set_region.link);
	wl_list_remove(&c->destroy.link);
	free(c);
}

static void new_constraint(struct wl_listener *l, void *data) {
	struct wlr_pointer_constraint_v1 *constraint = data;
	struct constraint *c = must_alloc(sizeof *c);
	listen_to(&constraint->events.set_region, &c->set_region, constraint_set_region);
	listen_to(&constraint->events.destroy, &c->destroy, constraint_destroy);
	update_constraint();
}

// Moves to x, y in the layout, as far as allowed.
static void move_to(struct wlr_input_device *device, double x, double y) {
	struct wlr_seat_pointer_state *at = &s.seat->pointer_state;
	if (p.active && p.active->type == WLR_POINTER_CONSTRAINT_V1_LOCKED) return;
	if (p.active) {
		double in_x, in_y;
		if (!wlr_region_confine(&p.active->region, at->sx, at->sy, at->sx + x - s.cursor->x,
				at->sy + y - s.cursor->y, &in_x, &in_y))
			return;
		x = s.cursor->x + in_x - at->sx;
		y = s.cursor->y + in_y - at->sy;
	}
	wlr_cursor_warp_closest(s.cursor, device, x, y);
}

void pointer_move(struct wlr_input_device *device, uint32_t time, double dx, double dy, double raw_x, double raw_y) {
	wlr_relative_pointer_manager_v1_send_relative_motion(p.relative, s.seat, time * 1000ull, dx, dy, raw_x, raw_y);
	move_to(device, s.cursor->x + dx, s.cursor->y + dy);
}

void pointer_move_to(struct wlr_input_device *device, uint32_t time, double x, double y) {
	wlr_cursor_absolute_to_layout_coords(s.cursor, device, x, y, &x, &y);
	double dx = x - p.last_x, dy = y - p.last_y;
	p.last_x = x;
	p.last_y = y;
	wlr_relative_pointer_manager_v1_send_relative_motion(p.relative, s.seat, time * 1000ull, dx, dy, dx, dy);
	move_to(device, x, y);
}

bool pointer_open(void) {
	p.all = wlr_pointer_constraints_v1_create(s.display);
	p.relative = wlr_relative_pointer_manager_v1_create(s.display);
	if (!p.all || !p.relative) return false;
	listen_to(&p.all->events.new_constraint, &p.new_constraint, new_constraint);
	return true;
}

void pointer_close(void) {
	if (p.new_constraint.notify) wl_list_remove(&p.new_constraint.link);
	memset(&p, 0, sizeof p);
}
