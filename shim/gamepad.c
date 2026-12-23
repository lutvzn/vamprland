// Reads game controllers through evdev and reports everything on them as buttons.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <errno.h>
#include <math.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <libudev.h>
#include <linux/input.h>
#include <wlr/util/log.h>
#include "shim.h"

// An axis counts as pressed past ON, and as released again under OFF, in hundredths of its range.
enum { ON = 60, OFF = 40 };

struct axis {
	uint16_t code;
	bool centered; // A stick or D-pad, and not a trigger.
	uint16_t low, high; // The buttons it stands for.
};

static const struct axis axes[] = {
	{ ABS_HAT0X, true, BTN_DPAD_LEFT, BTN_DPAD_RIGHT },
	{ ABS_HAT0Y, true, BTN_DPAD_UP, BTN_DPAD_DOWN },
	{ ABS_X, true, BTN_DPAD_LEFT, BTN_DPAD_RIGHT },
	{ ABS_Y, true, BTN_DPAD_UP, BTN_DPAD_DOWN },
	{ ABS_Z, false, 0, BTN_TL2 },
	{ ABS_RZ, false, 0, BTN_TR2 },
};
// A button that is not on any controller: BTN_EAST was held for a while.
enum { HELD_EAST = 0x300, HOLD_MS = 600 };

enum { AXES = sizeof axes / sizeof *axes };

struct pad {
	struct wl_list link;
	uint64_t id;
	int fd;
	char *path;
	struct wl_event_source *source;
	struct input_absinfo range[AXES];
	bool low[AXES], high[AXES];
	bool keys[KEY_CNT];
	bool want_grab, grabbed;
	struct input_absinfo stick_range[2];
	double stick[2]; // The right one, from -1 to 1.
	struct wl_event_source *hold;
	bool lost; // Events were dropped, so ignore the rest of the batch.
};

static struct {
	struct wl_event_loop *loop;
	struct udev *udev;
	struct udev_monitor *monitor;
	struct wl_event_source *source;
	struct wl_list pads;
	uint64_t last_id;
	bool paused;
	struct wl_event_source *mover;
	bool moving;
} g;

static void report(struct pad *p, uint16_t code, bool down) {
	push((Event){ .tag = Event_PadButton, .payload.PadButton = { p->id, code, down } });
}

static bool neutral(const struct pad *p) {
	for (size_t i = 0; i < AXES; i++) if (p->low[i] || p->high[i]) return false;
	return memchr(p->keys, true, sizeof p->keys) == NULL;
}

// A grab hides everything after it from other readers, including releases. So change it only while nothing
// is held: a game never gets a button that seems stuck, nor the end of a press that was not meant for it.
static void settle_grab(struct pad *p) {
	if (g.paused || p->want_grab == p->grabbed || !neutral(p)) return;
	if (ioctl(p->fd, EVIOCGRAB, p->want_grab ? 1 : 0) < 0) {
		wlr_log_errno(WLR_ERROR, "Cannot %s controller %s", p->want_grab ? "take over" : "release", p->path);
		p->want_grab = p->grabbed;
		return;
	}
	p->grabbed = p->want_grab;
}

static void set_key(struct pad *p, uint16_t code, bool down) {
	if (code >= KEY_CNT || p->keys[code] == down) return;
	p->keys[code] = down;
	report(p, code, down);
	if (code == BTN_EAST) wl_event_source_timer_update(p->hold, down ? HOLD_MS : 0);
}

static int on_hold(void *data) {
	report(data, HELD_EAST, true);
	report(data, HELD_EAST, false);
	return 0;
}

// The right stick is a pointer in the overview, mostly for the on-screen keyboard.
static int on_move(void *data) {
	g.moving = false;
	struct pad *p;
	wl_list_for_each(p, &g.pads, link) {
		double x = p->stick[0], y = p->stick[1], far = fmin(hypot(x, y), 1);
		if (!p->want_grab || !p->grabbed || far < 0.2) continue;
		// Slow near the middle, to hit small keys.
		double speed = 18 * far * far;
		pointer_nudge(x / far * speed, y / far * speed);
		push((Event){ .tag = Event_PadPointed, .payload.PadPointed = { p->id } });
		g.moving = true;
	}
	if (g.moving) wl_event_source_timer_update(g.mover, 16);
	return 0;
}

static void set_axis(struct pad *p, uint16_t code, int32_t value) {
	if (code == ABS_RX || code == ABS_RY) {
		const struct input_absinfo *r = &p->stick_range[code == ABS_RY];
		if (r->maximum <= r->minimum) return;
		p->stick[code == ABS_RY] = ((double)value - r->minimum) / ((double)r->maximum - r->minimum) * 2 - 1;
		if (!g.moving && p->want_grab) {
			g.moving = true;
			wl_event_source_timer_update(g.mover, 1);
		}
		return;
	}
	for (size_t i = 0; i < AXES; i++) {
		const struct axis *a = &axes[i];
		const struct input_absinfo *r = &p->range[i];
		if (a->code != code || r->maximum <= r->minimum) continue;
		double part = ((double)value - r->minimum) / ((double)r->maximum - r->minimum) * 100;
		if (a->centered) part = part * 2 - 100;
		bool high = part > (p->high[i] ? OFF : ON), low = a->centered && -part > (p->low[i] ? OFF : ON);
		if (high != p->high[i]) report(p, a->high, p->high[i] = high);
		if (low != p->low[i]) report(p, a->low, p->low[i] = low);
	}
}

static void remove_pad(struct pad *p) {
	wlr_log(WLR_INFO, "Controller gone: %s", p->path);
	push((Event){ .tag = Event_PadRemoved, .payload.PadRemoved = { p->id } });
	wl_event_source_remove(p->source);
	wl_event_source_remove(p->hold);
	close(p->fd);
	wl_list_remove(&p->link);
	free(p->path);
	free(p);
}

// Asks the kernel what is held, after it dropped events.
static void resync(struct pad *p) {
	uint8_t held[KEY_CNT / 8 + 1] = { 0 };
	if (ioctl(p->fd, EVIOCGKEY(sizeof held), held) >= 0)
		for (int code = BTN_MISC; code < KEY_CNT; code++) set_key(p, code, held[code / 8] >> (code % 8) & 1);
	for (size_t i = 0; i < AXES; i++) {
		struct input_absinfo now;
		if (ioctl(p->fd, EVIOCGABS(axes[i].code), &now) >= 0) set_axis(p, axes[i].code, now.value);
	}
}

// Another session on the seat gets the controllers while ours is in the background.
void gamepads_pause(bool pause) {
	if (!g.udev || g.paused == pause) return;
	g.paused = pause;
	struct pad *p;
	wl_list_for_each(p, &g.pads, link) {
		wl_event_source_fd_update(p->source, pause ? 0 : WL_EVENT_READABLE);
		if (pause) {
			if (p->grabbed) ioctl(p->fd, EVIOCGRAB, 0);
			p->grabbed = false;
			for (int code = 0; code < KEY_CNT; code++) set_key(p, code, false);
			for (size_t i = 0; i < AXES; i++) {
				if (p->high[i]) report(p, axes[i].high, p->high[i] = false);
				if (p->low[i]) report(p, axes[i].low, p->low[i] = false);
			}
		} else {
			struct input_event old[64];
			while (read(p->fd, old, sizeof old) > 0) {} // Meant for the other session.
			resync(p);
			settle_grab(p);
		}
	}
}

static int on_input(int fd, uint32_t mask, void *data) {
	struct pad *p = data;
	struct input_event events[64];
	ssize_t n;
	while ((n = read(fd, events, sizeof events)) > 0) {
		for (size_t i = 0; i < n / sizeof *events; i++) {
			const struct input_event *e = &events[i];
			if (e->type == EV_SYN && e->code == SYN_DROPPED) {
				p->lost = true;
			} else if (e->type == EV_SYN && e->code == SYN_REPORT && p->lost) {
				p->lost = false;
				resync(p);
			} else if (p->lost) {
				continue;
			} else if (e->type == EV_KEY && e->value != 2) {
				set_key(p, e->code, e->value);
			} else if (e->type == EV_ABS) {
				set_axis(p, e->code, e->value);
			}
		}
	}
	if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
		remove_pad(p);
		return 0;
	}
	settle_grab(p);
	return 0;
}

static void add_pad(struct udev_device *device) {
	const char *path = udev_device_get_devnode(device);
	const char *joystick = udev_device_get_property_value(device, "ID_INPUT_JOYSTICK");
	if (!path || strncmp(path, "/dev/input/event", 16) != 0 || !joystick || strcmp(joystick, "1") != 0) return;
	struct pad *p;
	wl_list_for_each(p, &g.pads, link) if (strcmp(p->path, path) == 0) return;

	int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		wlr_log_errno(WLR_ERROR, "Cannot open controller %s", path);
		return;
	}
	uint8_t keys[KEY_CNT / 8 + 1] = { 0 };
	struct input_id id = { 0 };
	ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
	ioctl(fd, EVIOCGID, &id);
	// Steam Input adds a virtual copy of each controller. Reading both would double every press.
	bool steam_copy = id.vendor == 0x28de && id.product == 0x11ff;
	if (!(keys[BTN_SOUTH / 8] >> (BTN_SOUTH % 8) & 1) || steam_copy) {
		close(fd);
		return;
	}
	p = must_alloc(sizeof *p);
	p->id = ++g.last_id;
	p->fd = fd;
	if (!(p->path = strdup(path))) abort();
	for (size_t i = 0; i < AXES; i++) ioctl(fd, EVIOCGABS(axes[i].code), &p->range[i]);
	ioctl(fd, EVIOCGABS(ABS_RX), &p->stick_range[0]);
	ioctl(fd, EVIOCGABS(ABS_RY), &p->stick_range[1]);
	if (!(p->hold = wl_event_loop_add_timer(g.loop, on_hold, p))) abort();
	p->source = wl_event_loop_add_fd(g.loop, fd, WL_EVENT_READABLE, on_input, p);
	if (!p->source) abort();
	if (g.paused) wl_event_source_fd_update(p->source, 0);
	wl_list_insert(&g.pads, &p->link);
	wlr_log(WLR_INFO, "Controller %s (%04x:%04x)", path, id.vendor, id.product);
	push((Event){ .tag = Event_PadAdded, .payload.PadAdded = { p->id } });
	if (!g.paused) resync(p);
}

static int on_udev(int fd, uint32_t mask, void *data) {
	struct udev_device *device = udev_monitor_receive_device(g.monitor);
	if (!device) return 0;
	const char *action = udev_device_get_action(device);
	// Removal shows up as a read error on the controller itself.
	if (action && strcmp(action, "add") == 0) add_pad(device);
	udev_device_unref(device);
	return 0;
}

bool gamepads_open(struct wl_event_loop *loop) {
	g.loop = loop;
	wl_list_init(&g.pads);
	if (!(g.udev = udev_new()) || !(g.mover = wl_event_loop_add_timer(loop, on_move, NULL))) return false;
	// Listen first, so that a controller plugged in meanwhile is not missed.
	if (!(g.monitor = udev_monitor_new_from_netlink(g.udev, "udev")) ||
			udev_monitor_filter_add_match_subsystem_devtype(g.monitor, "input", NULL) < 0 ||
			udev_monitor_enable_receiving(g.monitor) < 0 ||
			!(g.source = wl_event_loop_add_fd(loop, udev_monitor_get_fd(g.monitor), WL_EVENT_READABLE, on_udev, NULL)))
		return false;
	struct udev_enumerate *list = udev_enumerate_new(g.udev);
	if (!list) return false;
	udev_enumerate_add_match_subsystem(list, "input");
	udev_enumerate_scan_devices(list);
	struct udev_list_entry *entry;
	udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(list)) {
		struct udev_device *device = udev_device_new_from_syspath(g.udev, udev_list_entry_get_name(entry));
		if (!device) continue;
		add_pad(device);
		udev_device_unref(device);
	}
	udev_enumerate_unref(list);
	return true;
}

void gamepads_close(void) {
	if (!g.udev) return;
	struct pad *p, *next;
	wl_list_for_each_safe(p, next, &g.pads, link) remove_pad(p);
	if (g.source) wl_event_source_remove(g.source);
	if (g.mover) wl_event_source_remove(g.mover);
	udev_monitor_unref(g.monitor);
	udev_unref(g.udev);
	memset(&g, 0, sizeof g);
}

void vl_pad_grab(uint64_t id, bool on) {
	struct pad *p;
	if (!g.udev) return;
	wl_list_for_each(p, &g.pads, link) {
		if (p->id != id) continue;
		p->want_grab = on;
		settle_grab(p);
		return;
	}
}
