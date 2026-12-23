// X11 apps, through xwayland-satellite. We own the socket of the X11 display and start the program when the first
// app connects, and again after it ended.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <wlr/util/log.h>
#include "shim.h"

static struct {
	char *command;
	int display, socket;
	char lock[32], path[32];
	struct wl_event_source *waiting, *again;
	struct wl_client *client;
	struct wl_listener client_destroy;
} x = { .socket = -1 };

void vl_configure_x11(const char *command) {
	free(x.command);
	if (!(x.command = strdup(command))) abort();
}

// Whether the first word of the command is a program.
static bool installed(void) {
	size_t length = strcspn(x.command, " ");
	if (length == 0) return false;
	if (memchr(x.command, '/', length)) return true;
	const char *dir = getenv("PATH");
	while (dir && *dir) {
		size_t n = strcspn(dir, ":");
		char file[4096];
		if (snprintf(file, sizeof file, "%.*s/%.*s", (int)n, dir, (int)length, x.command) < (int)sizeof file &&
				access(file, X_OK) == 0)
			return true;
		dir += n + (dir[n] == ':');
	}
	return false;
}

// The lock file that X servers agree on: the process id, in 10 characters.
static bool claim(void) {
	for (int attempt = 0; attempt < 2; attempt++) {
		int fd = open(x.lock, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0444);
		if (fd >= 0) {
			char id[12];
			snprintf(id, sizeof id, "%10d\n", (int)getpid());
			bool written = write(fd, id, 11) == 11;
			close(fd);
			if (!written) unlink(x.lock);
			return written;
		}
		if (errno != EEXIST || (fd = open(x.lock, O_RDONLY | O_CLOEXEC | O_NOFOLLOW)) < 0) return false;
		char id[12] = { 0 };
		ssize_t n = read(fd, id, 11);
		close(fd);
		int pid = n == 11 ? atoi(id) : 0;
		if (pid <= 0 || kill(pid, 0) == 0 || errno != ESRCH || unlink(x.lock) != 0) return false;
	}
	return false;
}

// Not every X server takes the lock, and apps first try the abstract socket, whose name starts with a zero.
static bool answers(bool abstract) {
	struct sockaddr_un address = { .sun_family = AF_UNIX };
	strcpy(address.sun_path + abstract, x.path);
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
	socklen_t size = offsetof(struct sockaddr_un, sun_path) + abstract + strlen(x.path);
	bool yes = fd < 0 || connect(fd, (struct sockaddr *)&address, size) == 0 ||
		(errno != ECONNREFUSED && errno != ENOENT);
	if (fd >= 0) close(fd);
	return yes;
}

static bool open_display(void) {
	mkdir("/tmp/.X11-unix", 01777);
	for (x.display = 0; x.display < 100; x.display++) {
		snprintf(x.lock, sizeof x.lock, "/tmp/.X%d-lock", x.display);
		snprintf(x.path, sizeof x.path, "/tmp/.X11-unix/X%d", x.display);
		if (!claim()) continue;
		if (answers(false) || answers(true)) {
			unlink(x.lock);
			continue;
		}
		struct sockaddr_un address = { .sun_family = AF_UNIX };
		strcpy(address.sun_path, x.path);
		x.socket = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
		unlink(x.path); // Left behind, as nobody answers.
		if (x.socket >= 0 && bind(x.socket, (struct sockaddr *)&address, sizeof address) == 0 &&
				listen(x.socket, 16) == 0)
			return true;
		if (x.socket >= 0) close(x.socket);
		x.socket = -1;
		unlink(x.lock);
	}
	return false;
}

static int on_again(void *data);

static void client_destroy(struct wl_listener *l, void *data) {
	x.client = NULL;
	if (x.again) wl_event_source_timer_update(x.again, 1000); // Not at once, in case it cannot start.
}

static int on_connection(int fd, uint32_t mask, void *data) {
	wl_event_source_remove(x.waiting);
	x.waiting = NULL;
	char command[4200];
	// Xwayland would inherit the variable and use our connection. It only stays open to show when they end.
	snprintf(command, sizeof command, "unset WAYLAND_SOCKET; exec %s :%d -listenfd %d", x.command, x.display, x.socket);
	wlr_log(WLR_INFO, "Starting %s for X11 apps", x.command);
	if ((x.client = spawn_trusted(command, x.socket))) {
		x.client_destroy.notify = client_destroy;
		wl_client_add_destroy_listener(x.client, &x.client_destroy);
	} else {
		wl_event_source_timer_update(x.again, 1000);
	}
	return 0;
}

static int on_again(void *data) {
	if (!x.waiting) x.waiting = wl_event_loop_add_fd(s.loop, x.socket, WL_EVENT_READABLE, on_connection, NULL);
	return 0;
}

// Without it, apps work as before, so this only reports problems.
void x11_open(void) {
	if (!x.command || !*x.command) return;
	if (!installed()) {
		wlr_log(WLR_INFO, "There is no %s, so X11 apps will not work", x.command);
		return;
	}
	if (!open_display()) {
		wlr_log(WLR_ERROR, "Cannot open an X11 display");
		return;
	}
	if (!(x.again = wl_event_loop_add_timer(s.loop, on_again, NULL))) abort();
	on_again(NULL);
	char name[16];
	snprintf(name, sizeof name, ":%d", x.display);
	setenv("DISPLAY", name, true);
	wlr_log(WLR_INFO, "X11 apps can use %s", name);
}

void x11_close(void) {
	if (x.waiting) wl_event_source_remove(x.waiting);
	if (x.again) wl_event_source_remove(x.again);
	if (x.socket >= 0) {
		close(x.socket);
		unlink(x.path);
		unlink(x.lock);
	}
	free(x.command);
	memset(&x, 0, sizeof x);
	x.socket = -1;
}
