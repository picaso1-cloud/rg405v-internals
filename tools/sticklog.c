// sticklog — sample the RG405V joypad axes every 100 ms, timestamped.
// usage: sticklog [/dev/input/eventN] > /tmp/stick.log
// Static aarch64 build:
//   aarch64-linux-gnu-gcc -static -O2 -o sticklog sticklog.c
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/input/event4";
	int axes[4] = { ABS_X, ABS_Y, ABS_RX, ABS_RY };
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

			if (ioctl(fd, EVIOCGABS(axes[i]), &ai) < 0) {
				perror("EVIOCGABS");
				return 1;
			}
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
