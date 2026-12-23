// The lock screen (ext-session-lock). While locked, only this file's layer of the scene is on, and push() drops
// input. If the locker dies, the session stays locked and we start another one.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/util/log.h>
#include "shim.h"

struct lock_surface {
	struct wl_list link;
	struct wlr_session_lock_surface_v1 *lock;
	struct wlr_scene_tree *tree;
	uint64_t output;
	struct wl_listener map, destroy;
};

static struct {
	char *command;
	struct wl_client *client; // The locker that we started.
	struct wl_listener client_destroy;
	struct wlr_session_lock_v1 *lock; // NULL if there is no locker, even while locked.
	bool confirmed;
	struct wl_list surfaces;
	struct wl_event_source *retry;
	struct wl_listener new_lock, new_surface, unlock, destroy;
} k;

void vl_configure_lock(const char *command) {
	free(k.command);
	if (!(k.command = strdup(command))) abort();
}

static void client_destroy(struct wl_listener *l, void *data) {
	k.client = NULL;
	if (s.locked && !k.lock) wl_event_source_timer_update(k.retry, 1000);
}

static void start_locker(void) {
	if (k.client || !k.command || !*k.command) return;
	if (!(k.client = spawn_trusted(k.command, -1))) return;
	k.client_destroy.notify = client_destroy;
	wl_client_add_destroy_listener(k.client, &k.client_destroy);
}

void vl_lock(void) {
	if (!s.locked) start_locker();
}

static int on_retry(void *data) {
	if (s.locked && !k.lock) {
		wlr_log(WLR_INFO, "The session is locked without a locker, so start one");
		start_locker();
	}
	return 0;
}

// The surface that gets the keyboard: on the monitor with the pointer, or else any.
struct wlr_surface *lock_focus(void) {
	struct output *o = output_under_cursor();
	struct lock_surface *f, *any = NULL;
	wl_list_for_each(f, &k.surfaces, link) {
		if (!f->lock->surface->mapped) continue;
		any = f;
		if (o && f->output == o->id) break;
	}
	return any ? any->lock->surface : NULL;
}

// After an output rendered. The next frame only comes once the previous one is on screen, so two are enough.
void lock_rendered(struct output *o) {
	if (!s.locked) return;
	if (o->hidden_frames < 2 && ++o->hidden_frames < 2) wlr_output_schedule_frame(o->wlr);
	lock_confirm();
}

void lock_confirm(void) {
	if (!k.lock || k.confirmed) return;
	struct output *o;
	wl_list_for_each(o, &s.outputs, link) if (o->hidden_frames < 2) return;
	k.confirmed = true;
	wlr_session_lock_v1_send_locked(k.lock);
	wlr_log(WLR_INFO, "Locked");
}

void lock_resize(struct output *o) {
	struct lock_surface *f;
	wl_list_for_each(f, &k.surfaces, link)
		if (f->output == o->id) wlr_session_lock_surface_v1_configure(f->lock, o->box.width, o->box.height);
}

static void surface_map(struct wl_listener *l, void *data) {
	refocus();
}

static void surface_destroy(struct wl_listener *l, void *data) {
	struct lock_surface *f = wl_container_of(l, f, destroy);
	wl_list_remove(&f->link);
	wl_list_remove(&f->map.link);
	wl_list_remove(&f->destroy.link);
	wlr_scene_node_destroy(&f->tree->node);
	free(f);
	refocus();
}

static void new_surface(struct wl_listener *l, void *data) {
	struct wlr_session_lock_surface_v1 *lock = data;
	struct output *o = lock->output->data;
	if (!o) return;
	struct lock_surface *f = must_alloc(sizeof *f);
	f->lock = lock;
	f->output = o->id;
	if (!(f->tree = wlr_scene_tree_create(s.lock_layer)) ||
			!wlr_scene_subsurface_tree_create(f->tree, lock->surface))
		abort();
	wlr_scene_node_set_position(&f->tree->node, o->scene->x, o->scene->y);
	wl_list_insert(&k.surfaces, &f->link);
	listen_to(&lock->surface->events.map, &f->map, surface_map);
	listen_to(&lock->events.destroy, &f->destroy, surface_destroy);
	wlr_session_lock_surface_v1_configure(lock, o->box.width, o->box.height);
}

static void set_locked(bool locked) {
	struct output *o;
	if (locked) {
		// Whatever is held ends here, or its release would reach the desktop later on.
		push((Event){ .tag = Event_UiCancelled });
		s.ui_pressed = false;
		touch_cancel();
		// A menu or a drag would keep the input to itself.
		wlr_seat_keyboard_end_grab(s.seat);
		wlr_seat_pointer_end_grab(s.seat);
		wlr_seat_touch_end_grab(s.seat);
		wlr_seat_pointer_notify_clear_focus(s.seat);
	}
	s.locked = locked;
	update_layers();
	wl_list_for_each(o, &s.outputs, link) {
		o->hidden_frames = 0;
		wlr_output_schedule_frame(o->wlr);
	}
	refocus();
}

static void lock_unlock(struct wl_listener *l, void *data) {
	set_locked(false);
	wlr_log(WLR_INFO, "Unlocked");
}

static void lock_destroy(struct wl_listener *l, void *data) {
	wl_list_remove(&k.new_surface.link);
	wl_list_remove(&k.unlock.link);
	wl_list_remove(&k.destroy.link);
	k.lock = NULL;
	if (s.locked) wl_event_source_timer_update(k.retry, 1000);
}

static void new_lock(struct wl_listener *l, void *data) {
	struct wlr_session_lock_v1 *lock = data;
	// Any program may lock the session. But once it is locked, taking over means being able to unlock it.
	if (k.lock || (s.locked && wl_resource_get_client(lock->resource) != k.client)) {
		wlr_log(WLR_INFO, "Refused another locker");
		wlr_session_lock_v1_destroy(lock);
		return;
	}
	k.lock = lock;
	k.confirmed = false;
	listen_to(&lock->events.new_surface, &k.new_surface, new_surface);
	listen_to(&lock->events.unlock, &k.unlock, lock_unlock);
	listen_to(&lock->events.destroy, &k.destroy, lock_destroy);
	set_locked(true);
	lock_confirm(); // There may be no outputs to wait for.
}

bool lock_open(void) {
	wl_list_init(&k.surfaces);
	struct wlr_session_lock_manager_v1 *manager = wlr_session_lock_manager_v1_create(s.display);
	if (!manager || !(k.retry = wl_event_loop_add_timer(s.loop, on_retry, NULL))) return false;
	listen_to(&manager->events.new_lock, &k.new_lock, new_lock);
	return true;
}

void lock_close(void) {
	if (k.new_lock.notify) wl_list_remove(&k.new_lock.link);
	if (k.retry) wl_event_source_remove(k.retry);
	free(k.command);
	memset(&k, 0, sizeof k);
}
