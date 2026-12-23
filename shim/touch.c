// Touchscreens and touchpad swipes. Three or more fingers belong to us, fewer to whatever is under them.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <math.h>
#include <string.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_touch.h>
#include "shim.h"

enum { HOLD_MS = 450, SLIP = 12 };

struct contact {
	bool down;
	int32_t id;
	enum { APP, UI, SWIPE } use;
	double x, y; // In the layout.
	double from_x, from_y;
	double off_x, off_y; // Layout position of the surface that it went down on.
};

struct screen {
	struct wl_list link;
	struct wlr_touch *touch;
	struct wl_listener destroy;
};

static struct {
	struct contact contacts[16];
	size_t swiping; // Fingers of a swipe that are still down.
	uint32_t fingers; // The most that it had.
	double dx, dy;
	struct wl_event_source *hold;
	struct wl_list screens;
	struct wl_listener down, up, motion, cancel, frame, swipe_begin, swipe_update, swipe_end;
	double pad_dx, pad_dy;
	uint32_t pad_fingers;
} t;

static struct contact *find_contact(int32_t id) {
	for (size_t i = 0; i < 16; i++) if (t.contacts[i].down && t.contacts[i].id == id) return &t.contacts[i];
	return NULL;
}

static size_t count(int use) {
	size_t n = 0;
	for (size_t i = 0; i < 16; i++) n += t.contacts[i].down && (int)t.contacts[i].use == use;
	return n;
}

static void report_swipe(uint32_t fingers, double dx, double dy, bool done) {
	push((Event){ .tag = Event_Swiped, .payload.Swiped = { fingers, lround(dx), lround(dy), done } });
}

static void lift(struct contact *c, uint32_t time, bool cancelled);

// All contacts become one swipe, and whoever had them hears that they never were.
static void begin_swipe(uint32_t time) {
	for (size_t i = 0; i < 16; i++) {
		struct contact *c = &t.contacts[i];
		if (!c->down || c->use == SWIPE) continue;
		if (c->use == APP) {
			struct wlr_touch_point *point = wlr_seat_touch_get_point(s.seat, c->id);
			if (point) wlr_seat_touch_notify_cancel(s.seat, point->client);
		} else {
			push((Event){ .tag = Event_UiCancelled });
		}
		c->use = SWIPE;
		c->from_x = c->x;
		c->from_y = c->y;
	}
	t.swiping = count(SWIPE);
	if (t.swiping > t.fingers) t.fingers = t.swiping;
}

void touch_cancel(void) {
	for (size_t i = 0; i < 16; i++) if (t.contacts[i].down) lift(&t.contacts[i], 0, true);
}

static void on_down(struct wl_listener *l, void *data) {
	const struct wlr_touch_down_event *e = data;
	struct contact *c = NULL;
	for (size_t i = 0; i < 16 && !c; i++) if (!t.contacts[i].down) c = &t.contacts[i];
	if (!c || find_contact(e->touch_id)) return;
	double x, y;
	wlr_cursor_absolute_to_layout_coords(s.cursor, &e->touch->base, e->x, e->y, &x, &y);
	*c = (struct contact){ .down = true, .id = e->touch_id, .x = x, .y = y, .from_x = x, .from_y = y };
	s.touched = true;
	activity();
	// Fingers that join while others already swipe count as well.
	if (t.swiping || count(APP) + count(UI) >= 3) {
		c->use = SWIPE;
		begin_swipe(e->time_msec);
		return;
	}
	struct hit hit = hit_at(x, y);
	if (!hit.output) {
		c->down = false;
		return;
	}
	bool panel = hit.owner && hit.owner->panel;
	s.clicked = panel ? (struct panel *)hit.owner : NULL;
	refocus();
	if (hit.ui || (s.overview && !panel)) {
		c->use = UI;
		if (count(UI) > 1) return; // Only the first finger does something.
		push((Event){ .tag = Event_UiDown, .payload.UiDown = { hit.output->id,
			floor(x - hit.output->box.x), floor(y - hit.output->box.y), true } });
		s.ui_output = hit.output->id;
		wl_event_source_timer_update(t.hold, HOLD_MS);
		return;
	}
	c->use = APP;
	c->off_x = x - hit.sx;
	c->off_y = y - hit.sy;
	if (hit.owner && !panel) push((Event){ .tag = Event_WindowClicked,
		.payload.WindowClicked = { ((struct window *)hit.owner)->id } });
	else if (!panel) push((Event){ .tag = Event_OutputClicked, .payload.OutputClicked = { hit.output->id } });
	if (hit.surface) wlr_seat_touch_notify_down(s.seat, hit.surface, e->time_msec, c->id, hit.sx, hit.sy);
}

static bool first_ui(struct contact *c) {
	for (size_t i = 0; i < 16; i++)
		if (t.contacts[i].down && t.contacts[i].use == UI) return &t.contacts[i] == c;
	return false;
}

static void on_motion(struct wl_listener *l, void *data) {
	const struct wlr_touch_motion_event *e = data;
	struct contact *c = find_contact(e->touch_id);
	if (!c) return;
	wlr_cursor_absolute_to_layout_coords(s.cursor, &e->touch->base, e->x, e->y, &c->x, &c->y);
	if (c->use == APP) {
		if (wlr_seat_touch_get_point(s.seat, c->id))
			wlr_seat_touch_notify_motion(s.seat, e->time_msec, c->id, c->x - c->off_x, c->y - c->off_y);
	} else if (c->use == UI) {
		struct output *o = find_output(s.ui_output);
		if (!o || !first_ui(c)) return;
		if (hypot(c->x - c->from_x, c->y - c->from_y) > SLIP) wl_event_source_timer_update(t.hold, 0);
		push((Event){ .tag = Event_UiMoved,
			.payload.UiMoved = { floor(c->x - o->box.x), floor(c->y - o->box.y) } });
	} else {
		double dx = 0, dy = 0;
		for (size_t i = 0; i < 16; i++) {
			if (!t.contacts[i].down) continue;
			dx += t.contacts[i].x - t.contacts[i].from_x;
			dy += t.contacts[i].y - t.contacts[i].from_y;
		}
		t.dx = dx / t.swiping;
		t.dy = dy / t.swiping;
		// Fingers do not land or lift together, so only count while all of them are down.
		if (t.swiping == t.fingers) report_swipe(t.fingers, t.dx, t.dy, false);
	}
}

static void lift(struct contact *c, uint32_t time, bool cancelled) {
	if (c->use == APP) {
		struct wlr_touch_point *point = wlr_seat_touch_get_point(s.seat, c->id);
		if (point && cancelled) wlr_seat_touch_notify_cancel(s.seat, point->client);
		else if (point) wlr_seat_touch_notify_up(s.seat, time, c->id);
	} else if (c->use == UI) {
		if (first_ui(c)) {
			wl_event_source_timer_update(t.hold, 0);
			push((Event){ .tag = cancelled ? Event_UiCancelled : Event_UiUp });
			// Those that are left never went anywhere.
			for (size_t i = 0; i < 16; i++) if (t.contacts[i].use == UI) t.contacts[i].down = false;
		}
	} else if (--t.swiping == 0) {
		report_swipe(0, 0, 0, true);
		t.fingers = 0;
	}
	c->down = false;
}

static void on_up(struct wl_listener *l, void *data) {
	const struct wlr_touch_up_event *e = data;
	struct contact *c = find_contact(e->touch_id);
	if (c) lift(c, e->time_msec, false);
}

static void on_cancel(struct wl_listener *l, void *data) {
	const struct wlr_touch_cancel_event *e = data;
	struct contact *c = find_contact(e->touch_id);
	if (c) lift(c, e->time_msec, true);
}

static void on_frame(struct wl_listener *l, void *data) {
	wlr_seat_touch_notify_frame(s.seat);
}

static int on_hold(void *data) {
	push((Event){ .tag = Event_UiHeld });
	return 0;
}

// --- Touchpads

static void on_swipe_begin(struct wl_listener *l, void *data) {
	const struct wlr_pointer_swipe_begin_event *e = data;
	t.pad_dx = t.pad_dy = 0;
	t.pad_fingers = e->fingers;
}

static void on_swipe_update(struct wl_listener *l, void *data) {
	const struct wlr_pointer_swipe_update_event *e = data;
	t.pad_dx += e->dx;
	t.pad_dy += e->dy;
	report_swipe(t.pad_fingers, t.pad_dx, t.pad_dy, false);
}

static void on_swipe_end(struct wl_listener *l, void *data) {
	report_swipe(0, 0, 0, true);
}

// --- Devices

static void screen_destroy(struct wl_listener *l, void *data) {
	struct screen *screen = wl_container_of(l, screen, destroy);
	wl_list_remove(&screen->link);
	wl_list_remove(&screen->destroy.link);
	free(screen);
	touch_cancel(); // Its fingers will never lift.
	set_capabilities();
	if (wl_list_empty(&t.screens)) push((Event){ .tag = Event_Touchscreen, .payload.Touchscreen = { false } });
}

bool touch_present(void) { return !wl_list_empty(&t.screens); }

// The screen that a touchscreen is on: the one that it names, or else the built-in one.
void touch_map(void) {
	struct screen *screen;
	wl_list_for_each(screen, &t.screens, link) {
		struct wlr_output *to = NULL;
		struct output *o;
		wl_list_for_each(o, &s.outputs, link) {
			const char *name = o->wlr->name;
			bool built_in = strncmp(name, "eDP", 3) == 0 || strncmp(name, "LVDS", 4) == 0 || strncmp(name, "DSI", 3) == 0;
			if (screen->touch->output_name ? strcmp(name, screen->touch->output_name) == 0 : built_in) to = o->wlr;
		}
		wlr_cursor_map_input_to_output(s.cursor, &screen->touch->base, to);
	}
}

void touch_add(struct wlr_input_device *device) {
	struct screen *screen = must_alloc(sizeof *screen);
	screen->touch = wlr_touch_from_input_device(device);
	wl_list_insert(&t.screens, &screen->link);
	listen_to(&device->events.destroy, &screen->destroy, screen_destroy);
	wlr_cursor_attach_input_device(s.cursor, device);
	touch_map();
	set_capabilities();
	push((Event){ .tag = Event_Touchscreen, .payload.Touchscreen = { true } });
}

bool touch_open(void) {
	wl_list_init(&t.screens);
	if (!(t.hold = wl_event_loop_add_timer(s.loop, on_hold, NULL))) return false;
	listen_to(&s.cursor->events.touch_down, &t.down, on_down);
	listen_to(&s.cursor->events.touch_up, &t.up, on_up);
	listen_to(&s.cursor->events.touch_motion, &t.motion, on_motion);
	listen_to(&s.cursor->events.touch_cancel, &t.cancel, on_cancel);
	listen_to(&s.cursor->events.touch_frame, &t.frame, on_frame);
	listen_to(&s.cursor->events.swipe_begin, &t.swipe_begin, on_swipe_begin);
	listen_to(&s.cursor->events.swipe_update, &t.swipe_update, on_swipe_update);
	listen_to(&s.cursor->events.swipe_end, &t.swipe_end, on_swipe_end);
	return true;
}

void touch_close(void) {
	if (!t.hold) return;
	touch_cancel();
	struct wl_listener *all[] = { &t.down, &t.up, &t.motion, &t.cancel, &t.frame, &t.swipe_begin,
		&t.swipe_update, &t.swipe_end };
	for (size_t i = 0; i < sizeof all / sizeof *all; i++) wl_list_remove(&all[i]->link);
	wl_event_source_remove(t.hold);
	t.hold = NULL;
}
