// The on-screen keyboard, and what lets it or an input method type into apps. Such a program could read and
// inject any text, so only the one that we start ourselves can use these protocols.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_input_method_v2.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_security_context_v1.h>
#include <wlr/types/wlr_text_input_v3.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include "shim.h"

struct field {
	struct wl_list link;
	struct wlr_text_input_v3 *input;
	struct wl_listener enable, commit, disable, destroy;
};

static struct {
	char *command;
	struct wl_client *client; // NULL while there is no on-screen keyboard.
	struct wl_listener client_destroy;
	bool automatic; // It appeared by itself, so it also leaves by itself.
	bool in_overview; // It appeared there, and closes along with it.
	struct wlr_virtual_keyboard_manager_v1 *keyboards;
	struct wlr_input_method_manager_v2 *methods;
	struct wlr_input_method_v2 *method;
	struct wl_list fields;
	struct wl_listener new_keyboard, new_method, new_field, focus_change;
	struct wl_listener method_commit, method_destroy;
} k;

void vl_configure_keyboard(const char *command) {
	free(k.command);
	if (!(k.command = strdup(command))) abort();
}

static void client_destroy(struct wl_listener *l, void *data) {
	k.client = NULL;
}

static void show(bool automatic) {
	if (k.client || !k.command || !*k.command) return;
	if (!(k.client = spawn_trusted(k.command, -1))) return;
	k.client_destroy.notify = client_destroy;
	wl_client_add_destroy_listener(k.client, &k.client_destroy);
	k.automatic = automatic;
	k.in_overview = s.overview;
}

static void hide(void) {
	// It exits when it loses the connection.
	if (k.client) wl_client_destroy(k.client);
}

void typing_leave_overview(void) {
	if (k.in_overview) hide();
}

void vl_toggle_keyboard(void) {
	if (k.client) hide();
	else show(false);
}

static bool allowed(const struct wl_client *client, const struct wl_global *global, void *data) {
	if (!k.keyboards || !k.methods) return true;
	// A sandbox such as Flatpak only gets what an app needs, and not, say, what is on the screen.
	if (s.sandboxes && wlr_security_context_manager_v1_lookup_client(s.sandboxes, client)) {
		static const char *const kept[] = { "zwlr_", "ext_session_lock", "ext_image_", "ext_output_image_",
			"wp_security_context" };
		const char *name = wl_global_get_interface(global)->name;
		for (size_t i = 0; i < sizeof kept / sizeof *kept; i++)
			if (strncmp(name, kept[i], strlen(kept[i])) == 0) return false;
	}
	return (global != k.keyboards->global && global != k.methods->global) || (k.client && client == k.client);
}

static void new_keyboard(struct wl_listener *l, void *data) {
	struct wlr_virtual_keyboard_v1 *virtual = data;
	keyboard_add(&virtual->keyboard);
}

// --- Text fields

static struct field *active_field(void) {
	struct field *f;
	wl_list_for_each(f, &k.fields, link)
		if (f->input->focused_surface && f->input->current_enabled) return f;
	return NULL;
}

static void send_state(struct wlr_text_input_v3 *input) {
	if (!k.method) return;
	const struct wlr_text_input_v3_state *now = &input->current;
	if (input->active_features & WLR_TEXT_INPUT_V3_FEATURE_SURROUNDING_TEXT) {
		wlr_input_method_v2_send_surrounding_text(k.method, now->surrounding.text ? now->surrounding.text : "",
			now->surrounding.cursor, now->surrounding.anchor);
		wlr_input_method_v2_send_text_change_cause(k.method, now->text_change_cause);
	}
	if (input->active_features & WLR_TEXT_INPUT_V3_FEATURE_CONTENT_TYPE)
		wlr_input_method_v2_send_content_type(k.method, now->content_type.hint, now->content_type.purpose);
	wlr_input_method_v2_send_done(k.method);
}

static void field_enable(struct wl_listener *l, void *data) {
	struct field *f = wl_container_of(l, f, enable);
	if (s.touched) show(true);
	if (k.method) wlr_input_method_v2_send_activate(k.method);
	send_state(f->input);
}

static void field_commit(struct wl_listener *l, void *data) {
	struct field *f = wl_container_of(l, f, commit);
	if (f->input->current_enabled) send_state(f->input);
}

static void field_off(void) {
	if (k.method && k.method->active) {
		wlr_input_method_v2_send_deactivate(k.method);
		wlr_input_method_v2_send_done(k.method);
	}
	if (k.automatic) hide();
}

static void field_disable(struct wl_listener *l, void *data) {
	field_off();
}

static void field_destroy(struct wl_listener *l, void *data) {
	struct field *f = wl_container_of(l, f, destroy);
	bool active = f->input->current_enabled;
	wl_list_remove(&f->link);
	wl_list_remove(&f->enable.link);
	wl_list_remove(&f->commit.link);
	wl_list_remove(&f->disable.link);
	wl_list_remove(&f->destroy.link);
	free(f);
	if (active) field_off();
}

static void enter_field(struct field *f, struct wlr_surface *surface) {
	struct wlr_text_input_v3 *input = f->input;
	if (input->focused_surface == surface) return;
	if (input->focused_surface) {
		bool active = input->current_enabled;
		wlr_text_input_v3_send_leave(input);
		if (active) field_off();
	}
	if (surface && wl_resource_get_client(input->resource) == wl_resource_get_client(surface->resource))
		wlr_text_input_v3_send_enter(input, surface);
}

static void focus_change(struct wl_listener *l, void *data) {
	const struct wlr_seat_keyboard_focus_change_event *e = data;
	struct field *f;
	wl_list_for_each(f, &k.fields, link) enter_field(f, e->new_surface);
}

static void new_field(struct wl_listener *l, void *data) {
	struct wlr_text_input_v3 *input = data;
	struct field *f = must_alloc(sizeof *f);
	f->input = input;
	wl_list_insert(&k.fields, &f->link);
	listen_to(&input->events.enable, &f->enable, field_enable);
	listen_to(&input->events.commit, &f->commit, field_commit);
	listen_to(&input->events.disable, &f->disable, field_disable);
	listen_to(&input->events.destroy, &f->destroy, field_destroy);
	enter_field(f, s.seat->keyboard_state.focused_surface);
}

// --- Input methods. shortcut: without their popups and keyboard grab, add those for typing Chinese and so on.

static void method_commit(struct wl_listener *l, void *data) {
	const struct wlr_input_method_v2_state *now = &k.method->current;
	struct field *f = active_field();
	if (!f) return;
	if (now->preedit.text)
		wlr_text_input_v3_send_preedit_string(f->input, now->preedit.text, now->preedit.cursor_begin,
			now->preedit.cursor_end);
	if (now->commit_text) wlr_text_input_v3_send_commit_string(f->input, now->commit_text);
	if (now->delete.before_length || now->delete.after_length)
		wlr_text_input_v3_send_delete_surrounding_text(f->input, now->delete.before_length, now->delete.after_length);
	wlr_text_input_v3_send_done(f->input);
}

static void method_destroy(struct wl_listener *l, void *data) {
	wl_list_remove(&k.method_commit.link);
	wl_list_remove(&k.method_destroy.link);
	k.method = NULL;
}

static void new_method(struct wl_listener *l, void *data) {
	struct wlr_input_method_v2 *method = data;
	if (k.method) {
		wlr_input_method_v2_send_unavailable(method);
		return;
	}
	k.method = method;
	listen_to(&method->events.commit, &k.method_commit, method_commit);
	listen_to(&method->events.destroy, &k.method_destroy, method_destroy);
	struct field *f = active_field();
	if (!f) return;
	wlr_input_method_v2_send_activate(method);
	send_state(f->input);
}

bool typing_open(void) {
	wl_list_init(&k.fields);
	struct wlr_text_input_manager_v3 *fields = wlr_text_input_manager_v3_create(s.display);
	k.keyboards = wlr_virtual_keyboard_manager_v1_create(s.display);
	k.methods = wlr_input_method_manager_v2_create(s.display);
	if (!fields || !k.keyboards || !k.methods) return false;
	wl_display_set_global_filter(s.display, allowed, NULL);
	listen_to(&fields->events.new_text_input, &k.new_field, new_field);
	listen_to(&k.keyboards->events.new_virtual_keyboard, &k.new_keyboard, new_keyboard);
	listen_to(&k.methods->events.new_input_method, &k.new_method, new_method);
	listen_to(&s.seat->keyboard_state.events.focus_change, &k.focus_change, focus_change);
	return true;
}

void typing_close(void) {
	struct wl_listener *all[] = { &k.new_field, &k.new_keyboard, &k.new_method, &k.focus_change };
	for (size_t i = 0; i < 4; i++) if (all[i]->notify) wl_list_remove(&all[i]->link);
	free(k.command);
	memset(&k, 0, sizeof k);
}
