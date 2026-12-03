// Vendor 5.4 retrogame_joypad logger: AXES X, Y, Z, RZ every 100 ms.
// usage: sticklog /dev/input/eventN > /logs/stick.log
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/input/event2";
	int axes[4] = { ABS_X, ABS_Y, ABS_Z, ABS_RZ };
	int fd = open(dev, O_RDONLY);

	if (fd < 0) {
		perror(dev);
		return 1;
	}

	for (;;) {
		int v[4], i;
		struct timespec ts;

		for (i = 0; i < 4; i++) {
			struct input_absinfo ai;

			if (ioctl(fd, EVIOCGABS(axes[i]), &ai) < 0)
				return 1;
			v[i] = ai.value;
		}
		clock_gettime(CLOCK_MONOTONIC, &ts);
		printf("%ld.%03ld %d %d %d %d\n",
		       (long)ts.tv_sec, ts.tv_nsec / 1000000,
		       v[0], v[1], v[2], v[3]);
		fflush(stdout);
		usleep(100000);
	}
}
