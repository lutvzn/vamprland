// What the C files share.
#pragma once
#include <wayland-server-core.h>
#include "abi.h"

void push(Event event);
void *must_alloc(size_t size);

bool gamepads_open(struct wl_event_loop *loop);
void gamepads_close(void);
void gamepads_pause(bool pause);
void vl_pad_grab(uint64_t id, bool on);
