// Draws the overview: plain rectangles through the scene, everything else with cairo into buffers that are
// kept until their looks change.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <math.h>
#include <string.h>
#include <time.h>
#include <drm_fourcc.h>
#include <librsvg/rsvg.h>
#include <pango/pangocairo.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/types/wlr_xdg_shell.h>
#include "shim.h"

struct text {
	uint64_t id;
	char *string;
	// When it is the path of an image. `failed` says not to try again.
	cairo_surface_t *image;
	int size;
	bool failed;
};

static struct {
	struct text *texts;
	size_t count;
	uint64_t deadline; // For decoding images within one frame.
	bool postponed;
} u;

static uint64_t now_ns(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000000ull + now.tv_nsec;
}

static struct text *find_text(uint64_t id) {
	for (size_t i = 0; i < u.count; i++) if (u.texts[i].id == id) return &u.texts[i];
	return NULL;
}

void vl_text(uint64_t id, const char *string) {
	struct text *t = find_text(id);
	if (t && strcmp(t->string, string) == 0) return;
	if (!t) {
		if (!(u.texts = realloc(u.texts, (u.count + 1) * sizeof *u.texts))) abort();
		t = &u.texts[u.count++];
		*t = (struct text){ .id = id };
	}
	free(t->string);
	if (!(t->string = g_utf8_make_valid(string, -1))) abort();
}

// --- Buffers

struct picture {
	struct wlr_buffer base;
	cairo_surface_t *surface;
};

static void picture_destroy(struct wlr_buffer *base) {
	struct picture *p = wl_container_of(base, p, base);
	wlr_buffer_finish(base);
	cairo_surface_destroy(p->surface);
	free(p);
}

static bool picture_begin(struct wlr_buffer *base, uint32_t flags, void **data, uint32_t *format, size_t *stride) {
	struct picture *p = wl_container_of(base, p, base);
	if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE) return false;
	*data = cairo_image_surface_get_data(p->surface);
	*format = DRM_FORMAT_ARGB8888;
	*stride = cairo_image_surface_get_stride(p->surface);
	return true;
}

static void picture_end(struct wlr_buffer *base) {}

static const struct wlr_buffer_impl picture_impl = {
	.destroy = picture_destroy,
	.begin_data_ptr_access = picture_begin,
	.end_data_ptr_access = picture_end,
};

// --- Drawing

static const float FLOOR[] = { 0.07f, 0.04f, 0.06f, 1 }, SPACE[] = { 0.13f, 0.07f, 0.10f, 1 },
	ACCENT[] = { 0.8f, 0.1f, 0.2f, 1 }, DIM[] = { 0.4f, 0.15f, 0.2f, 1 };

static void box(cairo_t *c, double x, double y, double w, double h, double r) {
	cairo_new_sub_path(c);
	cairo_arc(c, x + w - r, y + r, r, -G_PI_2, 0);
	cairo_arc(c, x + w - r, y + h - r, r, 0, G_PI_2);
	cairo_arc(c, x + r, y + h - r, r, G_PI_2, G_PI);
	cairo_arc(c, x + r, y + r, r, G_PI, 3 * G_PI_2);
	cairo_close_path(c);
}

static void write_text(cairo_t *c, const char *string, double x, double y, double w, double h, int points, bool centered) {
	PangoLayout *layout = pango_cairo_create_layout(c);
	PangoFontDescription *font = pango_font_description_from_string("Sans");
	pango_font_description_set_absolute_size(font, points * PANGO_SCALE);
	pango_layout_set_font_description(layout, font);
	pango_layout_set_single_paragraph_mode(layout, true);
	pango_layout_set_width(layout, fmax(w, 1) * PANGO_SCALE);
	pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
	pango_layout_set_alignment(layout, centered ? PANGO_ALIGN_CENTER : PANGO_ALIGN_LEFT);
	// A title can be as long as a client likes.
	char *valid = g_utf8_make_valid(string, strnlen(string, 300));
	pango_layout_set_text(layout, valid, -1);
	int height;
	pango_layout_get_pixel_size(layout, NULL, &height);
	cairo_move_to(c, x, y + (h - height) / 2);
	pango_cairo_show_layout(c, layout);
	g_free(valid);
	pango_font_description_free(font);
	g_object_unref(layout);
}

static cairo_surface_t *load(const char *path, int size) {
	cairo_surface_t *out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
	cairo_t *c = cairo_create(out);
	bool ok = false;
	if (g_str_has_suffix(path, ".png")) {
		cairo_surface_t *png = cairo_image_surface_create_from_png(path);
		double w = cairo_image_surface_get_width(png), h = cairo_image_surface_get_height(png);
		if ((ok = cairo_surface_status(png) == CAIRO_STATUS_SUCCESS && w > 0 && h > 0)) {
			double scale = size / fmax(w, h);
			cairo_translate(c, (size - w * scale) / 2, (size - h * scale) / 2);
			cairo_scale(c, scale, scale);
			cairo_set_source_surface(c, png, 0, 0);
			cairo_pattern_set_filter(cairo_get_source(c), CAIRO_FILTER_GOOD);
			cairo_paint(c);
		}
		cairo_surface_destroy(png);
	} else {
		RsvgHandle *svg = rsvg_handle_new_from_file(path, NULL);
		if (svg) {
			ok = rsvg_handle_render_document(svg, c, &(RsvgRectangle){ 0, 0, size, size }, NULL);
			g_object_unref(svg);
		}
	}
	cairo_destroy(c);
	if (ok) return out;
	cairo_surface_destroy(out);
	return NULL;
}

// The image, or NULL if there is none or it has to wait for the next frame.
static cairo_surface_t *image(struct text *t, int size) {
	if (!t || !*t->string || t->failed) return NULL;
	if (t->image && t->size == size) return t->image;
	if (now_ns() > u.deadline) {
		u.postponed = true;
		return NULL;
	}
	if (t->image) cairo_surface_destroy(t->image);
	t->image = load(t->string, size);
	t->size = size;
	t->failed = !t->image;
	return t->image;
}

static void draw_icon(cairo_t *c, cairo_surface_t *icon, const char *name, double x, double y, double size, double scale) {
	if (icon) {
		cairo_save(c);
		cairo_translate(c, x, y);
		cairo_scale(c, 1 / scale, 1 / scale);
		cairo_set_source_surface(c, icon, 0, 0);
		cairo_paint(c);
		cairo_restore(c);
		return;
	}
	box(c, x, y, size, size, size / 5);
	cairo_set_source_rgb(c, DIM[0], DIM[1], DIM[2]);
	cairo_fill(c);
	char *valid = g_utf8_make_valid(name, strnlen(name, 300));
	char *first = g_utf8_substring(valid, 0, g_utf8_strlen(valid, -1) > 0);
	char *letter = g_utf8_strup(first, -1);
	cairo_set_source_rgb(c, 1, 1, 1);
	write_text(c, letter, x, y, size, size, size / 2, true);
	g_free(letter);
	g_free(first);
	g_free(valid);
}

static void draw(cairo_t *c, Style style, bool selected, double w, double h, const char *text,
		cairo_surface_t *icon, double icon_size, double scale) {
	if (selected && style != Style_Search && style != Style_Button) {
		box(c, 1, 1, w - 2, h - 2, 12);
		cairo_set_source_rgba(c, ACCENT[0], ACCENT[1], ACCENT[2], 0.35);
		cairo_fill_preserve(c);
		cairo_set_source_rgb(c, ACCENT[0], ACCENT[1], ACCENT[2]);
		cairo_set_line_width(c, 2);
		cairo_stroke(c);
	}
	switch (style) {
	case Style_Title:
		cairo_set_source_rgb(c, 0.9, 0.85, 0.87);
		write_text(c, text, 0, 0, w, h, 14, true);
		return;
	case Style_Close:
		cairo_arc(c, w / 2, h / 2, 14, 0, 2 * G_PI);
		cairo_set_source_rgb(c, ACCENT[0], ACCENT[1], ACCENT[2]);
		cairo_fill(c);
		cairo_set_source_rgb(c, 1, 1, 1);
		cairo_set_line_width(c, 2);
		cairo_move_to(c, w / 2 - 5, h / 2 - 5);
		cairo_line_to(c, w / 2 + 5, h / 2 + 5);
		cairo_move_to(c, w / 2 + 5, h / 2 - 5);
		cairo_line_to(c, w / 2 - 5, h / 2 + 5);
		cairo_stroke(c);
		return;
	case Style_Search:
		box(c, 1, 1, w - 2, h - 2, h / 2 - 1);
		cairo_set_source_rgb(c, SPACE[0], SPACE[1], SPACE[2]);
		cairo_fill_preserve(c);
		const float *edge = selected ? ACCENT : DIM;
		cairo_set_source_rgb(c, edge[0], edge[1], edge[2]);
		cairo_set_line_width(c, 2);
		cairo_stroke(c);
		cairo_set_source_rgba(c, 1, 1, 1, selected ? 1 : 0.6);
		write_text(c, text, 24, 0, w - 48, h, 17, false);
		return;
	case Style_Grip:
		box(c, w / 2 - 3, h / 4, 6, h / 2, 3);
		cairo_set_source_rgb(c, 0.9, 0.85, 0.87);
		cairo_fill_preserve(c);
		cairo_set_source_rgb(c, FLOOR[0], FLOOR[1], FLOOR[2]);
		cairo_set_line_width(c, 1);
		cairo_stroke(c);
		return;
	case Style_Button:
		cairo_arc(c, w / 2, h / 2, w / 2 - 1, 0, 2 * G_PI);
		cairo_set_source_rgba(c, SPACE[0], SPACE[1], SPACE[2], 0.8);
		cairo_fill_preserve(c);
		cairo_set_source_rgba(c, ACCENT[0], ACCENT[1], ACCENT[2], 0.8);
		cairo_set_line_width(c, 2);
		cairo_stroke(c);
		for (int i = 0; i < 2; i++) box(c, w * (0.27 + 0.25 * i), h * 0.34, w * 0.21, h * 0.32, 3);
		cairo_set_source_rgba(c, 0.9, 0.85, 0.87, 0.9);
		cairo_fill(c);
		return;
	case Style_Panel:
		box(c, 0, 0, w, h, 20);
		cairo_set_source_rgb(c, SPACE[0], SPACE[1], SPACE[2]);
		cairo_fill(c);
		return;
	case Style_Icon:
		draw_icon(c, icon, text, (w - icon_size) / 2, (h - icon_size) / 2, icon_size, scale);
		return;
	case Style_Grid:
		cairo_set_source_rgb(c, 0.9, 0.85, 0.87);
		for (int i = 0; i < 9; i++) {
			cairo_new_sub_path(c);
			cairo_arc(c, w / 2 + (i % 3 - 1) * w / 5, h / 2 + (i / 3 - 1) * w / 5, w / 16, 0, 2 * G_PI);
		}
		cairo_fill(c);
		return;
	case Style_App:
		draw_icon(c, icon, text, (w - icon_size) / 2, 16, icon_size, scale);
		cairo_set_source_rgb(c, 0.95, 0.9, 0.92);
		write_text(c, text, 6, 24 + icon_size, w - 12, h - icon_size - 32, 14, true);
		return;
	default:
		return;
	}
}

// --- Slots

static const float *plain(Style style, bool selected) {
	switch (style) {
	case Style_Floor: case Style_Band: return FLOOR;
	case Style_Space: return SPACE;
	case Style_Frame: return selected ? ACCENT : DIM;
	case Style_Dot: return ACCENT;
	default: return NULL;
	}
}

static uint64_t mix(uint64_t hash, const void *data, size_t size) {
	for (const unsigned char *p = data; size--; p++) hash = (hash ^ *p) * 0x100000001b3;
	return hash;
}

void ui_item(const Command *c) {
	const __typeof__(c->payload.Item) *item = &c->payload.Item;
	struct output *o = find_output(item->output);
	if (!o || item->w <= 0 || item->h <= 0) return;
	bool above = item->style >= Style_Band;
	if (item->slot == 0 && !above) {
		u.deadline = now_ns() + 3000000;
		u.postponed = false;
	}
	size_t *count = &o->slot_count[above];
	if (item->slot >= *count) {
		size_t grown = item->slot + 16;
		if (!(o->slots[above] = realloc(o->slots[above], grown * sizeof(struct slot)))) abort();
		memset(o->slots[above] + *count, 0, (grown - *count) * sizeof(struct slot));
		*count = grown;
	}
	struct slot *slot = &o->slots[above][item->slot];

	const float *color = plain(item->style, item->selected);
	double scale = o->wlr->scale;
	const char *string = "";
	cairo_surface_t *icon = NULL;
	double icon_size = 0;
	if (!color) {
		struct text *t = find_text(item->text);
		if (t) string = t->string;
		struct window *w = item->window ? find_window(item->window) : NULL;
		if (w) string = (item->style == Style_Icon && w->xdg->app_id ? w->xdg->app_id : w->xdg->title) ?: "";
		if (item->style == Style_Icon || item->style == Style_App) {
			icon_size = item->style == Style_App ? 64 : fmin(48, item->w);
			icon = image(find_text(item->icon), ceil(icon_size * scale));
		}
	}
	uint64_t key = 0xcbf29ce484222325;
	key = mix(key, (int32_t[]){ item->style, item->selected, item->w, item->h }, 4 * sizeof(int32_t));
	key = mix(key, &scale, sizeof scale);
	key = mix(key, &icon, sizeof icon);
	key = mix(key, string, strlen(string));

	if (!slot->node || slot->key != key) {
		if (slot->node) wlr_scene_node_destroy(slot->node);
		if (color) {
			struct wlr_scene_rect *rect = wlr_scene_rect_create(o->ui[above], item->w, item->h, color);
			if (!rect) abort();
			slot->node = &rect->node;
		} else {
			struct picture *p = must_alloc(sizeof *p);
			int w = ceil(item->w * scale), h = ceil(item->h * scale);
			p->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
			cairo_t *cairo = cairo_create(p->surface);
			cairo_scale(cairo, scale, scale);
			draw(cairo, item->style, item->selected, item->w, item->h, string, icon, icon_size, scale);
			cairo_destroy(cairo);
			cairo_surface_flush(p->surface);
			wlr_buffer_init(&p->base, &picture_impl, w, h);
			struct wlr_scene_buffer *buffer = wlr_scene_buffer_create(o->ui[above], &p->base);
			if (!buffer) abort();
			wlr_buffer_drop(&p->base); // The scene has it now.
			wlr_scene_buffer_set_dest_size(buffer, item->w, item->h);
			slot->node = &buffer->node;
		}
		slot->key = key;
		// The tree is in the order of the slots.
		if (item->slot == 0) wlr_scene_node_lower_to_bottom(slot->node);
		else if (slot[-1].node) wlr_scene_node_place_above(slot->node, slot[-1].node);
	}
	wlr_scene_node_set_position(slot->node, item->x, item->y);
}

// Removes the slots that are no longer in use.
void ui_items(struct output *o, uint32_t below, uint32_t above) {
	for (int i = 0; i < 2; i++) {
		for (size_t n = i ? above : below; n < o->slot_count[i]; n++) {
			if (o->slots[i][n].node) wlr_scene_node_destroy(o->slots[i][n].node);
			o->slots[i][n].node = NULL;
		}
	}
	if (below && u.postponed) wlr_output_schedule_frame(o->wlr);
}

// Loads the font, which takes longer than a frame.
void ui_open(void) {
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 100, 30);
	cairo_t *c = cairo_create(surface);
	write_text(c, "Type to search", 0, 0, 100, 30, 14, false);
	cairo_destroy(c);
	cairo_surface_destroy(surface);
}

void ui_close(void) {
	for (size_t i = 0; i < u.count; i++) {
		free(u.texts[i].string);
		if (u.texts[i].image) cairo_surface_destroy(u.texts[i].image);
	}
	free(u.texts);
	memset(&u, 0, sizeof u);
}
