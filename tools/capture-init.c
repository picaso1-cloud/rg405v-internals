// RG405V vendor-kernel capture init (PID 1).
// Loads the vendor 5.4 modules, mounts the ext4 log partition, dumps pinctrl/gpio,
// runs the vendor-axis logger on retrogame_joypad for 120 s, then powers off.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/reboot.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <linux/input.h>

static int logfd = -1;

static void logmsg(const char *s)
{
	int t;

	if (logfd >= 0) {
		dprintf(logfd, "%s\n", s);
		fsync(logfd);
	}
	t = open("/dev/tty0", O_WRONLY | O_NOCTTY);
	if (t >= 0) {
		dprintf(t, "RG405V: %s\n", s);
		close(t);
	}
}

static int insmod_file(const char *path)
{
	int fd;
	struct stat st;
	void *buf;
	ssize_t n;
	long r;

	fd = open(path, O_RDONLY);
	if (fd < 0)
		return -1;
	if (fstat(fd, &st) < 0 || st.st_size <= 0) {
		close(fd);
		return -1;
	}
	buf = malloc(st.st_size);
	if (!buf) {
		close(fd);
		return -1;
	}
	n = read(fd, buf, st.st_size);
	close(fd);
	if (n != st.st_size) {
		free(buf);
		return -1;
	}
	r = syscall(SYS_init_module, buf, st.st_size, "");
	free(buf);
	return r == 0 ? 0 : -1;
}

static void load_modules(const char *list)
{
	FILE *f = fopen(list, "r");
	char line[256];

	if (!f) {
		logmsg("no modules.load");
		return;
	}
	while (fgets(line, sizeof(line), f)) {
		char p[320];

		line[strcspn(line, "\r\n")] = 0;
		if (!line[0] || line[0] == '#')
			continue;
		snprintf(p, sizeof(p), "/mods/%s", line);
		insmod_file(p);
	}
	fclose(f);
}

static void dump(const char *src, const char *name)
{
	char dst[256], buf[4096];
	int in, out;
	ssize_t n;

	in = open(src, O_RDONLY);
	if (in < 0)
		return;
	snprintf(dst, sizeof(dst), "/logs/%s", name);
	out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (out < 0) {
		close(in);
		return;
	}
	while ((n = read(in, buf, sizeof(buf))) > 0)
		write(out, buf, n);
	close(in);
	close(out);
}

static const char *find_pad(char *out, size_t n)
{
	DIR *d = opendir("/dev/input");
	struct dirent *e;

	if (!d)
		return NULL;
	while ((e = readdir(d))) {
		char path[128], name[256] = {0};
		int fd;

		if (strncmp(e->d_name, "event", 5))
			continue;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		fd = open(path, O_RDONLY | O_NONBLOCK);
		if (fd < 0)
			continue;
		if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) >= 0 &&
		    strstr(name, "retrogame_joypad")) {
			snprintf(out, n, "%s", path);
			close(fd);
			closedir(d);
			return out;
		}
		close(fd);
	}
	closedir(d);
	return NULL;
}

int main(void)
{
	char pad[128];
	const char *ev;
	DIR *pd;
	int m = -1, i;

	mkdir("/proc", 0755);
	mount("proc", "/proc", "proc", 0, NULL);
	mkdir("/sys", 0755);
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	mkdir("/dev", 0755);
	mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
	mkdir("/sys/kernel/debug", 0755);
	mount("debugfs", "/sys/kernel/debug", "debugfs", 0, NULL);

	logmsg("loading vendor modules");
	load_modules("/mods/modules.load");
	insmod_file("/mods/singleadcjoy.ko");

	mkdir("/logs", 0755);
	for (i = 0; i < 100; i++) {
		m = mount("/dev/mmcblk0p3", "/logs", "ext4", 0, NULL);
		if (m == 0)
			break;
		usleep(100000);
	}
	logmsg(m == 0 ? "log partition mounted" : "log partition FAILED");
	logfd = open("/logs/init.log", O_WRONLY | O_CREAT | O_APPEND, 0644);

	dump("/proc/bus/input/devices", "input-devices.txt");
	dump("/sys/kernel/debug/gpio", "gpio.txt");
	pd = opendir("/sys/kernel/debug/pinctrl");
	if (pd) {
		struct dirent *e;

		while ((e = readdir(pd))) {
			char p[300];

			if (e->d_name[0] == '.')
				continue;
			snprintf(p, sizeof(p),
				 "/sys/kernel/debug/pinctrl/%s/pinmux-pins",
				 e->d_name);
			dump(p, "pinmux-pins.txt");
			snprintf(p, sizeof(p),
				 "/sys/kernel/debug/pinctrl/%s/pins",
				 e->d_name);
			dump(p, "pins.txt");
			break;
		}
		closedir(pd);
	}

	ev = find_pad(pad, sizeof(pad));
	logmsg(ev ? ev : "retrogame_joypad NOT FOUND");
	if (ev) {
		int out = open("/logs/stick.log",
			       O_WRONLY | O_CREAT | O_TRUNC, 0644);
		pid_t pid = fork();

		if (pid == 0) {
			if (out >= 0) {
				dup2(out, 1);
				dup2(out, 2);
				close(out);
			}
			execl("/sticklog", "sticklog", ev, (char *)NULL);
			_exit(127);
		}
		if (out >= 0)
			close(out);
		logmsg("capture 120s: MOVE BOTH STICKS NOW");
		sleep(120);
		if (pid > 0) {
			kill(pid, SIGTERM);
			waitpid(pid, NULL, 0);
		}
		logmsg("capture done");
	} else {
		sleep(30);
	}

	sync();
	sync();
	logmsg("poweroff");
	reboot(RB_POWER_OFF);
	return 0;
}
