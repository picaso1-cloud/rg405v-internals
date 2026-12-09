/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ROCKNIX singleadc joypad driver
 *
 * Copyright (C) 2024 ROCKNIX (https://github.com/ROCKNIX)
 */

/*----------------------------------------------------------------------------*/
#include <linux/module.h>
#include <linux/input.h>
#include <linux/platform_device.h>
#include <linux/iio/consumer.h>
#include <linux/version.h>
#include <linux/gpio/consumer.h>
#include <linux/delay.h>
#include <linux/of.h>
#include <linux/pwm.h>
#include "rocknix-joypad.h"

#include <linux/kthread.h>
#include <linux/tty.h>
#include <linux/tty_driver.h>
#include <linux/tty_flip.h>
#include <linux/fs.h>
#include <linux/termios.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>

/*----------------------------------------------------------------------------*/
#define DRV_NAME "rocknix-singleadc-joypad"
/*----------------------------------------------------------------------------*/
#define	ADC_MAX_VOLTAGE		1800
#define	ADC_DATA_TUNING(x, p)	((x * p) / 100)
#define	ADC_TUNING_DEFAULT	180
#define	CLAMP(x, low, high)  (((x) > (high)) ? (high) : (((x) < (low)) ? (low) : (x)))

/* We add a 5s inactivity timeout for re-opening ttyS1 */
#define MIYOO_SERIAL_INACTIVITY_TIMEOUT (5 * HZ)

struct bt_adc {
	/* report value (mV) */
	int value;
	/* report type */
	int report_type;
	/* input device init value (mV) */
	int max, min;
	/* calibrated adc value */
	int cal;
	/*  adc scale value */
	int scale;
	/* invert report */
	bool invert;
	/* amux channel */
	int amux_ch;
	/* adc data tuning value([percent), p = positive, n = negative */
	int tuning_p, tuning_n;
};

struct analog_mux {
	struct gpio_desc *ctl[4];
	int ctl_count;
	/* IIO ADC Channel : amux connect channel */
	struct iio_channel *iio_ch;
	/* analog mux select(a,b) gpio */
	struct gpio_desc *sel_a_gpio, *sel_b_gpio;
	/* analog mux enable gpio */
	struct gpio_desc *en_gpio;
};

struct bt_gpio {
	/* GPIO Request label */
	const char *label;
	/* GPIO descriptor */
	struct gpio_desc *desc;
	/* report type */
	int report_type;
	/* report linux code */
	int linux_code;
	/* prev button value */
	bool old_value;
};

/* Replicate the calibration and constants from the userland code. */
#define MIYOO_FRAME_SIZE        6
#define MIYOO_MAGIC_START       0xFF
#define MIYOO_MAGIC_END         0xFE

/* For calibrating final ranges to [-32760..32760] */
#define MIYOO_AXIS_MIN          (-32760)
#define MIYOO_AXIS_MAX          ( 32760)

/* We'll gather 50 frames for auto-cal */
#define MIYOO_CALIBRATION_FRAMES    50

/* We'll use a default 10% radial deadzone ratio for example */
static float miyoo_deadzone_ratio = 0.10f;

struct miyoo_cal {
	int x_min;
	int x_max;
	int x_zero;
	int y_min;
	int y_max;
	int y_zero;
};

/*
 * We'll store the "left stick" and "right stick" calibrations
 * plus live data for the Miyoo serial approach
 */
struct miyoo_serial_stick {
	struct miyoo_cal left_cal;
	struct miyoo_cal right_cal;

	/* We keep the last parsed values for x,y each stick */
	int left_x;
	int left_y;
	int right_x;
	int right_y;
};

/* A forward-declare for our kernel thread function */
static int miyoo_serial_threadfn(void *data);

/*
 * We'll define a helper that directly manipulates the tty struct
 * instead of doing an ioctl() with a kernel pointer.
 */
static void set_tty_9600_8N1(struct file *filp)
{
	struct tty_file_private *file_priv;
	struct tty_struct *tty;
	struct ktermios newt;

	if (!filp || !filp->private_data)
		return;

	/* filp->private_data is typically a struct tty_file_private if this is a TTY */
	file_priv = filp->private_data;
	if (!file_priv || !file_priv->tty)
		return;

	tty = file_priv->tty;

	/* Copy existing termios and modify it in-kernel. */
	newt = tty->termios;
	newt.c_iflag = 0;
	newt.c_oflag = 0;
	newt.c_cflag = B9600 | CS8 | CREAD | CLOCAL;
	newt.c_lflag = 0;
	memset(newt.c_cc, 0, NCCS);
	newt.c_cc[VMIN]  = 1;
	newt.c_cc[VTIME] = 0;

	/*
	 * This bypasses the userland copy checks, because we are
	 * operating in kernel space.
	 */
	tty_set_termios(tty, &newt);
}

struct joypad {
	struct device *dev;
	int poll_interval;

	/* report enable/disable */
	bool enable;

	/* analog mux & joystick control */
	struct analog_mux *amux;
	/* analog mux max count */
	int amux_count;
	/* analog button */
	struct bt_adc *adcs;

	/* report reference point */
	bool invert_absx;
	bool invert_absy;
	bool invert_absrx;
	bool invert_absry;

	/* report interval (ms) */
	int bt_gpio_count;
	struct bt_gpio *gpios;

	/* button auto repeat */
	int auto_repeat;

	/* report threshold (mV) */
	int bt_adc_fuzz, bt_adc_flat;
	/* adc read value scale */
	int bt_adc_scale;
	/* joystick deadzone control */
	int bt_adc_deadzone;
	int stable_count;
	int prevval[4];

	struct mutex lock;

	/* pwm device for rumble*/
	struct input_dev *input;
	struct pwm_device *pwm;
	struct work_struct play_work;
	u16 level;
	u16 boost_weak;
	u16 boost_strong;
	bool has_rumble;
	bool rumble_enabled; /* to turn rumble on/off if a device has it */


	/* New property to override logic with Miyoo serial approach */
	bool use_miyoo_serial;
	/*
	 * We store everything for the Miyoo logic:
	 *   - calibration data
	 *   - kernel thread
	 *   - file pointer, etc.
	 */
	struct miyoo_serial_stick miyoo;
	struct task_struct *miyoo_thread;
	struct file *miyoo_filp;

	/*
	 * We'll do a delayed work item to do the TTY initialization
	 * after the driver has finished loading. This ensures we
	 * don't block the kernel boot.
	 */
	struct delayed_work miyoo_init_work;

	/* For detecting inactivity on the Miyoo TTY */
	unsigned long last_data_jiffies;

};

static struct input_dev *joypad_input_g;

static int pwm_vibrator_start(struct joypad *joypad, u16 level)
{
	struct pwm_state state;
	int err;

	pwm_get_state(joypad->pwm, &state);
	pwm_set_relative_duty_cycle(&state, level, 0xffff);
	state.enabled = true;

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 11, 0))
	err = pwm_apply_state(joypad->pwm, &state);
#else
	err = pwm_apply_might_sleep(joypad->pwm, &state);
#endif
	if (err) {
		 dev_err(joypad->dev, "failed to apply pwm state: %d", err);
		 return err;
	}

	return 0;
}

static void pwm_vibrator_stop(struct joypad *joypad)
{
	pwm_disable(joypad->pwm);
}

static void pwm_vibrator_play_work(struct work_struct *work)
{
	struct joypad *joypad = container_of(work,
					    struct joypad, play_work);
	u16 level;

	mutex_lock(&joypad->lock);
	if (!READ_ONCE(joypad->rumble_enabled)) {
		pwm_vibrator_stop(joypad);
		mutex_unlock(&joypad->lock);
		return;
	}

	/* Read level once, so the check and the duty cycle use the same value. */
	level = READ_ONCE(joypad->level);
	if (level)
		 pwm_vibrator_start(joypad, level);
	else
		 pwm_vibrator_stop(joypad);

	mutex_unlock(&joypad->lock);
}

/*----------------------------------------------------------------------------*/
static int force_ch = -1;
static int deadzone_override = -1;
module_param(deadzone_override, int, 0644);
MODULE_PARM_DESC(deadzone_override, "override button-adc-deadzone (-1 = use DT)");
static bool recal_disable;
module_param(recal_disable, bool, 0644);
MODULE_PARM_DESC(recal_disable, "disable periodic re-centering (input capture/debug)");
static int ctl_map = -1;
module_param(ctl_map, int, 0644);
MODULE_PARM_DESC(ctl_map, "per-axis ctl line map (4 nibbles, axis0 in bits 0-3); -1 = identity");

/* Optional fixed per-axis calibration, in report order X, Y, RX, RY.
 * The vendor singleadcjoy adc_cal values are small trims; the equivalent
 * mainline cal (subtracted from raw*scale) is adc->max - vendor_cal.
 * Default -1 = auto-calibrate at open. */
static int cal_x = -1;
static int cal_y = -1;
static int cal_rx = -1;
static int cal_ry = -1;
module_param(cal_x, int, 0644);
module_param(cal_y, int, 0644);
module_param(cal_rx, int, 0644);
module_param(cal_ry, int, 0644);
MODULE_PARM_DESC(cal_x, "fixed X cal (-1 = auto at open)");
MODULE_PARM_DESC(cal_y, "fixed Y cal (-1 = auto at open)");
MODULE_PARM_DESC(cal_rx, "fixed RX cal (-1 = auto at open)");
MODULE_PARM_DESC(cal_ry, "fixed RY cal (-1 = auto at open)");

/* 4x4 cross-talk correction for the RG405V analog mux.  Measured on this
 * unit: each wiper's movement also lifts/sinks the other three mux channels.
 * The matrix is the inverse response, scaled x1000, applied to the four
 * (raw*scale - cal) values in report order X, Y, RX, RY before the deadzone.
 * Enable with xtalk=1. */
static bool xtalk;
module_param(xtalk, bool, 0644);
MODULE_PARM_DESC(xtalk, "apply the RG405V cross-talk correction matrix");
static const int xtalk_c[4][4] = {
	{  576,   347,   43, -631 },
	{  240,  1422,  102,-1446 },
	{   45,   141,  534, -483 },
	{ -202, -1001, -110, 1559 },
};
static int addr_map = -1;
static unsigned int settle_us = 1000;
module_param(settle_us, uint, 0644);
MODULE_PARM_DESC(settle_us, "settle delay in us after switching ctl/mux before the ADC read");
module_param(addr_map, int, 0644);
MODULE_PARM_DESC(addr_map, "per-axis mux address map (4 nibbles); -1 = identity");
module_param(force_ch, int, 0644);
MODULE_PARM_DESC(force_ch, "diagnostic: pin the amux to one channel (0-3), -1 = normal");

static int joypad_amux_select(struct analog_mux *amux, int channel)
{
	if (force_ch >= 0 && force_ch < 4)
		channel = force_ch;

	/* The ctl lines are static enables (held asserted at probe), not
	 * per-read selects - cycling them per read killed the signal.
	 * The address map stays tunable for experiments. */
	if (addr_map >= 0)
		channel = (addr_map >> (channel * 4)) & 0xf;

	/* Optional per-channel divider power: ctl_map >= 0 enables it.
	 * Nibble N is the ctl line for mux channel N.  With -1 every ctl is
	 * left high (stock behaviour).  Powering only the selected divider
	 * stops the other wipers from pulling the shared ADC node when one
	 * stick is pushed high (the "both pointers go top-left" coupling). */
	if (ctl_map >= 0 && channel >= 0 && channel < 4) {
		int idx = (ctl_map >> (channel * 4)) & 0xf;
		int i;

		for (i = 0; i < amux->ctl_count; i++)
			gpiod_set_value_cansleep(amux->ctl[i],
						 i == idx ? 1 : 0);
	}

	/* select mux channel */
	if (amux->en_gpio != NULL)
		gpiod_set_value_cansleep(amux->en_gpio, 1);

	/* Channel order from the vendor singleadcjoy driver's raw tables:
	 * sel_a = [0,1,0,1], sel_b = [0,0,1,1] (raw GPIO levels). Our GPIOs use
	 * ACTIVE_HIGH flags so the logical value equals the raw level. */
	switch(channel) {
		case 0:	/* EVENT (ABS_RY) */
			gpiod_set_value_cansleep(amux->sel_a_gpio, 0);
			gpiod_set_value_cansleep(amux->sel_b_gpio, 0);
			break;
		case 1:	/* EVENT (ABS_RX) */
			gpiod_set_value_cansleep(amux->sel_a_gpio, 1);
			gpiod_set_value_cansleep(amux->sel_b_gpio, 0);
			break;
		case 2:	/* EVENT (ABS_Y) */
			gpiod_set_value_cansleep(amux->sel_a_gpio, 0);
			gpiod_set_value_cansleep(amux->sel_b_gpio, 1);
			break;
		case 3:	/* EVENT (ABS_X) */
			gpiod_set_value_cansleep(amux->sel_a_gpio, 1);
			gpiod_set_value_cansleep(amux->sel_b_gpio, 1);
			break;
		default:
			/* amux disable */
			if (amux->en_gpio != NULL)
				gpiod_set_value_cansleep(amux->en_gpio, 0);
			return -1;
	}
	/* Mux/ctl switching speed: 35ns(on) / 9ns(off) on the chip, but the
	 * ADC needs to see a settled analog node - without a settle delay every
	 * axis reports the PREVIOUS axis sample (all axes move in lockstep). */
	if (settle_us)
		usleep_range(settle_us, settle_us + 50);
	return 0;
}

/*----------------------------------------------------------------------------*/
static int joypad_adc_read(struct analog_mux *amux, struct bt_adc *adc)
{
	int value;


	if (joypad_amux_select(amux, adc->amux_ch))
		return 0;

	if (iio_read_channel_processed(amux->iio_ch, &value) < 0)
		return 0;

	value *= adc->scale;

	return value;
}

/*----------------------------------------------------------------------------*/
/*
 * ATTRIBUTES:
 *
 * /sys/devices/platform/rocknix-singleadc-joypad/rumble_enable [rw]
 */
/*----------------------------------------------------------------------------*/
static ssize_t joypad_store_rumble_enable(struct device *dev,
					  struct device_attribute *attr,
					  const char *buf,
					  size_t count)
{
	struct platform_device *pdev  = to_platform_device(dev);
	struct joypad *joypad = platform_get_drvdata(pdev);
	bool enable = simple_strtoul(buf, NULL, 10);

	bool stop = false;

	/*
	 * cancel_work_sync() must run outside the lock: play_work takes it too, so waiting for
	 * the work while holding it could never finish.
	 */
	mutex_lock(&joypad->lock);
	if (enable && !joypad->rumble_enabled) {
		WRITE_ONCE(joypad->rumble_enabled, true);
	} else if (!enable && joypad->rumble_enabled) {
		WRITE_ONCE(joypad->rumble_enabled, false);
		WRITE_ONCE(joypad->level, 0);
		stop = true;
	}
	mutex_unlock(&joypad->lock);
	if (stop) {
		cancel_work_sync(&joypad->play_work);
		mutex_lock(&joypad->lock);
		pwm_vibrator_stop(joypad);
		mutex_unlock(&joypad->lock);
	}
	return count;
}

/*----------------------------------------------------------------------------*/
static ssize_t joypad_show_rumble_enable(struct device *dev,
					 struct device_attribute *attr,
					 char *buf)
{
	struct platform_device *pdev  = to_platform_device(dev);
	struct joypad *joypad = platform_get_drvdata(pdev);
	return sprintf(buf, "%d\n", joypad->rumble_enabled ? 1 : 0);
}

/*----------------------------------------------------------------------------*/
static DEVICE_ATTR(rumble_enable, S_IWUSR | S_IRUGO,
		   joypad_show_rumble_enable,
		   joypad_store_rumble_enable);

/*----------------------------------------------------------------------------*/
static struct attribute *joypad_rumble_attrs[] = {
	&dev_attr_rumble_enable.attr,
	NULL,
};

static struct attribute_group joypad_rumble_attr_group = {
	.attrs = joypad_rumble_attrs,
};

/*----------------------------------------------------------------------------*/
static void joypad_gpio_check(struct input_dev *input)
{
	struct joypad *joypad = input_get_drvdata(input);
	int nbtn, value;

	for (nbtn = 0; nbtn < joypad->bt_gpio_count; nbtn++) {
		struct bt_gpio *gpio = &joypad->gpios[nbtn];

		value = gpiod_get_value_cansleep(gpio->desc);
		if (value != gpio->old_value) {
			input_event(input,
				gpio->report_type,
				gpio->linux_code,
				value == 1);
			gpio->old_value = value;
		}
	}
	input_sync(input);
}

/*----------------------------------------------------------------------------*/

/*----------------------------------------------------------------------------*/
/* If every axis pegs at the same time the ADC/mux state moved under us and the
 * center calibration went stale (observed as a stuck full deflection); instead
 * of reporting a permanently deflected stick, re-center. */
static void joypad_recal(struct joypad *joypad)
{
	int nbtn;

	for (nbtn = 0; nbtn < joypad->amux_count; nbtn++) {
		struct bt_adc *adc = &joypad->adcs[nbtn];
		int value = joypad_adc_read(joypad->amux, adc);

		if (value)
			adc->cal = value;
	}
}

static void joypad_adc_check(struct input_dev *input)
{
	struct joypad *joypad = input_get_drvdata(input);
	int nbtn;

	/* Vendor singleadcjoy math: per-axis deadzone, not a radial one.
	 * On this board the mux has measurable cross-talk; the radial
	 * variant sees the sum and lets the ghost through, while the
	 * vendor subtract-or-zero lets each axis ignore it. */
	{
		int prefilled = 0;

		if (xtalk && joypad->amux_count == 4) {
			int v[4];
			int i, j;

			for (i = 0; i < 4; i++) {
				v[i] = joypad_adc_read(joypad->amux,
						       &joypad->adcs[i]);
				if (!v[i])
					break;
				v[i] -= joypad->adcs[i].cal;
			}
			if (i == 4) {
				for (i = 0; i < 4; i++) {
					long c = 0;

					for (j = 0; j < 4; j++)
						c += (long)xtalk_c[i][j] * v[j];
					joypad->adcs[i].value = (int)(c / 1000);
				}
				prefilled = 1;
			}
		}

		if (prefilled)
			goto scaled;

		for (nbtn = 0; nbtn < joypad->amux_count; nbtn++) {
			struct bt_adc *adc = &joypad->adcs[nbtn];

			adc->value = joypad_adc_read(joypad->amux, adc);
			if (!adc->value) {
				dev_err_ratelimited(joypad->dev,
						    "read failed axis %d\n", nbtn);
				continue;
			}
			adc->value -= adc->cal;
		}
	}

scaled:
	for (nbtn = 0; nbtn < joypad->amux_count; nbtn++) {
		struct bt_adc *adc = &joypad->adcs[nbtn];

		{
			int dz = deadzone_override >= 0 ?
				 deadzone_override : joypad->bt_adc_deadzone;

			if (dz) {
				if (adc->value > dz)
					adc->value -= dz;
				else if (adc->value < -dz)
					adc->value += dz;
				else
					adc->value = 0;
			}
		}

		/* Vendor noise floor. */
		if (adc->value > -16 && adc->value < 16)
			adc->value = 0;

		/* stability: unchanged since last poll */
		if (adc->value != joypad->prevval[nbtn])
			joypad->stable_count = -1;
		joypad->prevval[nbtn] = adc->value;

		/* adc data tuning */
		if (adc->tuning_n && adc->value < 0)
			adc->value = ADC_DATA_TUNING(adc->value, adc->tuning_n);
		if (adc->tuning_p && adc->value > 0)
			adc->value = ADC_DATA_TUNING(adc->value, adc->tuning_p);

		/* Clamp to [min, max] */
		adc->value = adc->value > adc->max ? adc->max : adc->value;
		adc->value = adc->value < adc->min ? adc->min : adc->value;

		input_report_abs(input, adc->report_type,
			adc->invert ? adc->value * (-1) : adc->value);
	}

	/* Values stable (hands off, or holding perfectly still) for ~1.2s:
	 * re-center the calibration. This heals the analog baseline drift
	 * (rest voltage rises after activity) which otherwise leaves the
	 * sticks permanently offset and half-dead. */
	if (!recal_disable && joypad->amux_count) {
		if (joypad->stable_count >= 0)
			joypad->stable_count++;
		if (joypad->stable_count > 300) {
			dev_info(joypad->dev, "recal: stable input, re-centering\n");
			joypad_recal(joypad);
			joypad->stable_count = 0;
		}
	}

	input_sync(input);
}

/*----------------------------------------------------------------------------*/
static void joypad_poll(struct input_dev *input)
{
	struct joypad *joypad = input_get_drvdata(input);

	if (joypad->enable) {
		if (joypad->use_miyoo_serial) {
			/*
			 * Instead of ADC, we rely on the data read in
			 * our miyoo_serial_threadfn(). We'll just do
			 * input_report_abs here from the stored values.
			 */
			input_report_abs(input, ABS_X,  joypad->miyoo.left_x);
			input_report_abs(input, ABS_Y,  joypad->miyoo.left_y);
			input_report_abs(input, ABS_RX, joypad->miyoo.right_x);
			input_report_abs(input, ABS_RY, joypad->miyoo.right_y);
			input_sync(input);

			joypad_gpio_check(input);
		} else {
			joypad_adc_check(input);
			joypad_gpio_check(input);
		}
	}
}

/*----------------------------------------------------------------------------*/
static int joypad_open(struct input_dev *input)
{
	struct joypad *joypad = input_get_drvdata(input);
	int nbtn;

	for (nbtn = 0; nbtn < joypad->bt_gpio_count; nbtn++) {
		struct bt_gpio *gpio = &joypad->gpios[nbtn];
		int val = gpiod_get_value_cansleep(gpio->desc);
		if (val < 0)
			val = 0;
		gpio->old_value = val;

		// Immediately report the current state
		input_event(input, gpio->report_type,
					gpio->linux_code,
					val == 1);
	}
	input_sync(input);

	for (nbtn = 0; nbtn < joypad->amux_count; nbtn++) {
		struct bt_adc *adc = &joypad->adcs[nbtn];

		adc->value = joypad_adc_read(joypad->amux, adc);
		if (!adc->value) {
			dev_err(joypad->dev, "saradc channels[%d]!\n", nbtn);
			continue;
		}
		adc->cal = adc->value;
		switch (nbtn) {
		case 0: if (cal_x >= 0) adc->cal = cal_x; break;
		case 1: if (cal_y >= 0) adc->cal = cal_y; break;
		case 2: if (cal_rx >= 0) adc->cal = cal_rx; break;
		case 3: if (cal_ry >= 0) adc->cal = cal_ry; break;
		}
	}
	/* buttons status sync */
	joypad_adc_check(input);
	joypad_gpio_check(input);

	/* button report enable */
	mutex_lock(&joypad->lock);
	joypad->enable = true;
	mutex_unlock(&joypad->lock);
	return 0;
}

/*----------------------------------------------------------------------------*/
static void joypad_close(struct input_dev *input)
{
	struct joypad *joypad = input_get_drvdata(input);

	if (joypad->has_rumble) {
		cancel_work_sync(&joypad->play_work);
		pwm_vibrator_stop(joypad);
	}

	/* button report disable */
	mutex_lock(&joypad->lock);
	joypad->enable = false;
	mutex_unlock(&joypad->lock);
}

/*----------------------------------------------------------------------------*/
static int joypad_amux_setup(struct device *dev, struct joypad *joypad)
{
	struct analog_mux *amux;
	enum iio_chan_type type;
	int error;

	/* analog mux control struct init */
	joypad->amux = devm_kzalloc(dev, sizeof(struct analog_mux),
					GFP_KERNEL);
	if (!joypad->amux) {
		dev_err(dev, "amux devm_kzmalloc error!");
		return -ENOMEM;
	}
	amux = joypad->amux;
	amux->iio_ch = devm_iio_channel_get(dev, "amux_adc");
	if (PTR_ERR(amux->iio_ch) == -EPROBE_DEFER)
		return -EPROBE_DEFER;
	if (IS_ERR(amux->iio_ch)) {
		dev_err(dev, "iio channel get error\n");
		return -EINVAL;
	}
	if (!amux->iio_ch->indio_dev)
		return -ENXIO;

	if (iio_get_channel_type(amux->iio_ch, &type))
		return -EINVAL;

	if (type != IIO_VOLTAGE) {
		dev_err(dev, "Incompatible channel type %d\n", type);
		return -EINVAL;
	}

	/* The stock singleadcjoy driver sets the PMIC ADC channel scale to 1.
	 * That is what keeps the stick wipers inside the ADC's input range:
	 * at the default scale 0 the channel saturates around 1.2 V, and a
	 * stick pushed past that couples into the other mux channels (the
	 * "both sticks move when one goes up" symptom).  The sc27xx
	 * write_raw returns IIO_VAL_INT (1) even on success, so only a
	 * negative value is an error. */
	if (iio_write_channel_attribute(amux->iio_ch, 1, 0,
					IIO_CHAN_INFO_SCALE) < 0)
		dev_warn(dev, "failed to set amux ADC scale 1\n");
	else
		dev_info(dev, "amux ADC scale set to 1\n");

	amux->sel_a_gpio = devm_gpiod_get(dev, "amux-a", GPIOD_OUT_LOW);
	if (IS_ERR(amux->sel_a_gpio)) {
		error = PTR_ERR(amux->sel_a_gpio);
		dev_err(dev, "failed to request amux-a, error: %d\n", error);
		return error;
	}

	amux->sel_b_gpio = devm_gpiod_get(dev, "amux-b", GPIOD_OUT_LOW);
	if (IS_ERR(amux->sel_b_gpio)) {
		error = PTR_ERR(amux->sel_b_gpio);
		dev_err(dev, "failed to request amux-b, error: %d\n", error);
		return error;
	}

	amux->en_gpio = devm_gpiod_get_optional(dev, "amux-en", GPIOD_OUT_LOW);
	if (IS_ERR(amux->en_gpio)) {
		error = PTR_ERR(amux->en_gpio);
		dev_err(dev, "failed to request amux-en, error: %d\n", error);
		return error;
	}

	/* Optional stick-power lines (RG405V stock: adc-power-en on ap_gpio 16
	 * plus ctl1..ctl4 on 19/21/22/24). Hold every one asserted, otherwise
	 * the stick divider is unpowered and all axes read a constant value. */
	{
		static const char * const power_ids[] = {
			"adc-power-en", "adc-power-ctl1", "adc-power-ctl2",
			"adc-power-ctl3", "adc-power-ctl4",
		};
		struct gpio_desc *pg;
		int i;

		for (i = 0; i < ARRAY_SIZE(power_ids); i++) {
			pg = devm_gpiod_get_optional(dev, power_ids[i],
						     GPIOD_OUT_HIGH);
			if (IS_ERR(pg))
				return PTR_ERR(pg);
			if (!pg)
				continue;	/* property absent: do not deref */
			/* ctl1..ctl4 are the per-divider power lines; keep them
			 * for the ctl_map experiment (all high by default). */
			if (i > 0 && amux->ctl_count < 4)
				amux->ctl[amux->ctl_count++] = pg;
			gpiod_set_value_cansleep(pg, 1);
		}
	}

	return	0;
}

/*----------------------------------------------------------------------------*/
static int joypad_adc_setup(struct device *dev, struct joypad *joypad)
{
	int nbtn;
	u32 channel_mapping[] = {0, 1, 2, 3};

	if (device_property_present(dev, "amux-channel-mapping")) {
		int ret;
		ret = of_property_read_u32_array(dev->of_node,
				"amux-channel-mapping", channel_mapping, 4);
		if (ret < 0) {
			dev_err(dev, "invalid channel mapping\n");
			return -EINVAL;
		}
	}

	/* adc button struct init */
	joypad->adcs = devm_kzalloc(dev, joypad->amux_count *
				sizeof(struct bt_adc), GFP_KERNEL);
	if (!joypad->adcs) {
		dev_err(dev, "devm_kzmalloc error!");
		return -ENOMEM;
	}

	for (nbtn = 0; nbtn < joypad->amux_count; nbtn++) {
		struct bt_adc *adc = &joypad->adcs[nbtn];

		adc->scale = joypad->bt_adc_scale;

		adc->max = (ADC_MAX_VOLTAGE / 2);
		adc->min = (ADC_MAX_VOLTAGE / 2) * (-1);
		if (adc->scale) {
			adc->max *= adc->scale;
			adc->min *= adc->scale;
		}
		adc->invert = false;

		switch (nbtn) {
			case 0:	/* left X */
				if (joypad->invert_absx)
					adc->invert = true;
				adc->report_type = ABS_X;
				if (device_property_read_u32(dev,
					"abs_x-p-tuning",
					&adc->tuning_p))
					adc->tuning_p = ADC_TUNING_DEFAULT;
				if (device_property_read_u32(dev,
					"abs_x-n-tuning",
					&adc->tuning_n))
					adc->tuning_n = ADC_TUNING_DEFAULT;
				break;
			case 1:	/* left Y */
				if (joypad->invert_absy)
					adc->invert = true;
				adc->report_type = ABS_Y;
				if (device_property_read_u32(dev,
					"abs_y-p-tuning",
					&adc->tuning_p))
					adc->tuning_p = ADC_TUNING_DEFAULT;
				if (device_property_read_u32(dev,
					"abs_y-n-tuning",
					&adc->tuning_n))
					adc->tuning_n = ADC_TUNING_DEFAULT;
				break;
			case 2:	/* right X */
				if (joypad->invert_absrx)
					adc->invert = true;
				/* stock/GarlicOS exposes the right stick as Z/RZ */
				adc->report_type = ABS_Z;
				if (device_property_read_u32(dev,
					"abs_rx-p-tuning",
					&adc->tuning_p))
					adc->tuning_p = ADC_TUNING_DEFAULT;
				if (device_property_read_u32(dev,
					"abs_rx-n-tuning",
					&adc->tuning_n))
					adc->tuning_n = ADC_TUNING_DEFAULT;
				break;
			case 3:	/* right Y */
				if (joypad->invert_absry)
					adc->invert = true;
				adc->report_type = ABS_RZ;
				if (device_property_read_u32(dev,
					"abs_ry-p-tuning",
					&adc->tuning_p))
					adc->tuning_p = ADC_TUNING_DEFAULT;
				if (device_property_read_u32(dev,
					"abs_ry-n-tuning",
					&adc->tuning_n))
					adc->tuning_n = ADC_TUNING_DEFAULT;
				break;
			default :
				dev_err(dev, "amux count(%d) error!", nbtn);
				return -EINVAL;
		}
		adc->amux_ch = channel_mapping[nbtn];
	}
	return	0;
}

/*----------------------------------------------------------------------------*/
static int joypad_gpio_setup(struct device *dev, struct joypad *joypad)
{
	struct device_node *node, *pp;
	int nbtn;

	node = dev->of_node;
	if (!node)
		return -ENODEV;

	joypad->gpios = devm_kzalloc(dev, joypad->bt_gpio_count *
				sizeof(struct bt_gpio), GFP_KERNEL);

	if (!joypad->gpios) {
		dev_err(dev, "devm_kzmalloc error!");
		return -ENOMEM;
	}

	nbtn = 0;
	// TODO: once we no longer support versions < 6.11,
	// use for_each_child_of_node_scoped.
	for_each_child_of_node(node, pp) {
		struct bt_gpio *gpio = &joypad->gpios[nbtn++];

		gpio->label = of_get_property(pp, "label", NULL);
		gpio->desc = devm_fwnode_gpiod_get(dev, of_fwnode_handle(pp),
			NULL, GPIOD_IN, gpio->label);
		if (IS_ERR(gpio->desc)) {
			int error = PTR_ERR(gpio->desc);
			dev_err(dev,
				"new Failed to request GPIO %s, error %d\n",
				gpio->label, error);
			of_node_put(pp);
			return error;
		}
		if (of_property_read_u32(pp, "linux,code", &gpio->linux_code)) {
			dev_err(dev, "Button without keycode: %s\n",
				gpio->label);
			of_node_put(pp);
			return -EINVAL;
		}
		if (of_property_read_u32(pp, "linux,input-type",
				&gpio->report_type))
			gpio->report_type = EV_KEY;
	}
	/* Buttons may live in a separate gpio-keys node (as on the RG405V),
	 * so zero GPIO children is only an error when there is no amux either. */
	if (nbtn == 0 && joypad->amux_count == 0)
		return -EINVAL;

	return	0;
}

/*----------------------------------------------------------------------------*/
static int rumble_play_effect(struct input_dev *dev, void *data, struct ff_effect *effect)
{
	struct joypad *joypad = data;
	u32 boosted_level;
	if (effect->type != FF_RUMBLE)
		 return 0;

	/*
	 * ff-memless calls this in atomic context (dev->event_lock held with interrupts off, also
	 * from its effect timer), so it must not sleep: no joypad->lock here. play_work holds that
	 * mutex while it applies the PWM state (pwm_apply_might_sleep), and meeting it here (a
	 * "stop" and a "start" back to back, i.e. every change of strength) hard-locked the device
	 * with the motor on. Only store the level; play_work applies it under the lock.
	 */
	if (!READ_ONCE(joypad->rumble_enabled))
		return 0; // Ignore rumble effects if disabled

	if (effect->u.rumble.strong_magnitude)
		boosted_level = effect->u.rumble.strong_magnitude + joypad->boost_strong;
	else
		boosted_level = effect->u.rumble.weak_magnitude + joypad->boost_weak;

	WRITE_ONCE(joypad->level, (u16)CLAMP(boosted_level, 0, 0xffff));

	schedule_work(&joypad->play_work);
	return 0;
}

/*----------------------------------------------------------------------------*/
static int joypad_rumble_setup(struct device *dev, struct joypad *joypad)
{
	int error;
	struct pwm_state state;

	joypad->pwm = devm_pwm_get(dev, "enable");
	if (IS_ERR(joypad->pwm)) {
		dev_err(dev, "rumble get error\n");
		return -EINVAL;
	}

	INIT_WORK(&joypad->play_work, pwm_vibrator_play_work);

	/* Sync up PWM state and ensure it is off. */
	pwm_init_state(joypad->pwm, &state);
	state.enabled = false;

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 11, 0))
	error = pwm_apply_state(joypad->pwm, &state);
#else
	error = pwm_apply_might_sleep(joypad->pwm, &state);
#endif
	if (error) {
		 dev_err(dev, "failed to apply initial PWM state: %d",
			 error);
		 return error;
	}

	dev_info(dev, "rumble setup success!\n");
	return 0;
}

/*----------------------------------------------------------------------------*/
static int joypad_input_setup(struct device *dev, struct joypad *joypad)
{
	struct input_dev *input;
	int nbtn, error;
	u32 joypad_bustype = BUS_HOST;
	u32 joypad_vendor = 0;
	u32 joypad_revision = 0;
	u32 joypad_product = 0;

	input = devm_input_allocate_device(dev);
	if (!input) {
		dev_err(dev, "no memory for input device\n");
		return -ENOMEM;
	}

	input_set_drvdata(input, joypad);
	joypad->input = input;

	input->name = DRV_NAME;

	joypad_input_g = input;

	device_property_read_string(dev, "joypad-name", &input->name);
	input->phys = DRV_NAME"/input0";

	device_property_read_u32(dev, "joypad-bustype", &joypad_bustype);
	device_property_read_u32(dev, "joypad-vendor", &joypad_vendor);
	device_property_read_u32(dev, "joypad-revision", &joypad_revision);
	device_property_read_u32(dev, "joypad-product", &joypad_product);
	input->id.bustype = (u16)joypad_bustype;
	input->id.vendor  = (u16)joypad_vendor;
	input->id.product = (u16)joypad_product;
	input->id.version = (u16)joypad_revision;

	/* IIO ADC key setup (0 mv ~ 1800 mv) * adc->scale */
	/*
	 * We always want 4 axes available if using Miyoo
	 * or if we have actual amux_count > 0
	 */
	if (joypad->amux_count > 0 || joypad->use_miyoo_serial) {
		__set_bit(EV_ABS, input->evbit);
	}

	// Set mapped ones on dt
	for(nbtn = 0; nbtn < joypad->amux_count; nbtn++) {
		struct bt_adc *adc = &joypad->adcs[nbtn];
		input_set_abs_params(input, adc->report_type,
				adc->min, adc->max,
				joypad->bt_adc_fuzz,
				joypad->bt_adc_flat);
		dev_info(dev,
			"SCALE = %d, ABS min = %d, max = %d,"
			" fuzz = %d, flat = %d, deadzone = %d\n",
			adc->scale, adc->min, adc->max,
			joypad->bt_adc_fuzz, joypad->bt_adc_flat,
			joypad->bt_adc_deadzone);
		dev_info(dev,
			"adc tuning_p = %d, adc_tuning_n = %d\n\n",
			adc->tuning_p, adc->tuning_n);
	}

	/*
	 * For the Miyoo serial approach, we'll also ensure that
	 * ABS_X, ABS_Y, ABS_RX, ABS_RY are defined ([-32760..32760]) if used:
	 */
	if (joypad->use_miyoo_serial) {
		input_set_abs_params(input, ABS_X,
				     MIYOO_AXIS_MIN, MIYOO_AXIS_MAX, 16, 16);
		input_set_abs_params(input, ABS_Y,
				     MIYOO_AXIS_MIN, MIYOO_AXIS_MAX, 16, 16);
		input_set_abs_params(input, ABS_RX,
				     MIYOO_AXIS_MIN, MIYOO_AXIS_MAX, 16, 16);
		input_set_abs_params(input, ABS_RY,
				     MIYOO_AXIS_MIN, MIYOO_AXIS_MAX, 16, 16);
	}

	/* Rumble setup */
	if (joypad->has_rumble) {
		u32 boost_weak = 0;
		u32 boost_strong = 0;
		device_property_read_u32(dev, "rumble-boost-weak", &boost_weak);
		device_property_read_u32(dev, "rumble-boost-strong", &boost_strong);
		joypad->boost_weak = boost_weak;
		joypad->boost_strong = boost_strong;
		dev_info(dev, "Boost = %d, %d", boost_weak, boost_strong);
		input_set_capability(input, EV_FF, FF_RUMBLE);
		error = input_ff_create_memless(input, joypad, rumble_play_effect);
		if (error) {
			dev_err(dev, "unable to register rumble, err=%d\n",
				error);
			return error;
		}
	}

	/* GPIO key setup */
	__set_bit(EV_KEY, input->evbit);
	for(nbtn = 0; nbtn < joypad->bt_gpio_count; nbtn++) {
		struct bt_gpio *gpio = &joypad->gpios[nbtn];
		input_set_capability(input, gpio->report_type,
				gpio->linux_code);
	}

	if (joypad->auto_repeat)
		__set_bit(EV_REP, input->evbit);

	joypad->dev = dev;

	input->open  = joypad_open;
	input->close = joypad_close;

	error = input_setup_polling(input, joypad_poll);
	if (error) {
		dev_err(dev, "unable to set up polling, err=%d\n", error);
		return error;
	}
	input_set_poll_interval(input, joypad->poll_interval);

	error = input_register_device(input);
	if (error) {
		dev_err(dev, "unable to register input device, err=%d\n",
			error);
		return error;
	}

	return 0;
}

/*
 * Utility for calibration & applying radial deadzone 
 * (mirroring the userland logic from miyoostick).
 */
static int miyoo_calibrate_axis_x(const struct miyoo_cal *cal, int raw)
{
    int rangePos, rangeNeg, result;

    if (!cal)
        return 0;

    rangePos = cal->x_max - cal->x_zero;
    rangeNeg = cal->x_zero - cal->x_min;
    result = 0;

	if (raw > cal->x_zero) {
		int diff = raw - cal->x_zero;
		if (rangePos != 0) {
			result = (diff * MIYOO_AXIS_MAX) / rangePos;
			if (result > MIYOO_AXIS_MAX) result = MIYOO_AXIS_MAX;
		}
	} else if (raw < cal->x_zero) {
		int diff = cal->x_zero - raw;
		if (rangeNeg != 0) {
			result = -(diff * (-MIYOO_AXIS_MIN)) / rangeNeg;
			if (result < MIYOO_AXIS_MIN) result = MIYOO_AXIS_MIN;
		}
	}
	return result;
}

static int miyoo_calibrate_axis_y(const struct miyoo_cal *cal, int raw)
{
    int rangePos, rangeNeg, result;

    if (!cal)
        return 0;

    rangePos = cal->y_max - cal->y_zero;
    rangeNeg = cal->y_zero - cal->y_min;
    result = 0;

	if (raw > cal->y_zero) {
		int diff = raw - cal->y_zero;
		if (rangePos != 0) {
			result = (diff * MIYOO_AXIS_MAX) / rangePos;
			if (result > MIYOO_AXIS_MAX) result = MIYOO_AXIS_MAX;
		}
	} else if (raw < cal->y_zero) {
		int diff = cal->y_zero - raw;
		if (rangeNeg != 0) {
			result = -(diff * (-MIYOO_AXIS_MIN)) / rangeNeg;
			if (result < MIYOO_AXIS_MIN) result = MIYOO_AXIS_MIN;
		}
	}
	return result;
}

static void miyoo_apply_deadzone(int *px, int *py)
{
	int x = *px;
	int y = *py;
	long long magSq = (long long)x * x + (long long)y * y;
	long long dead = (long long)(miyoo_deadzone_ratio * MIYOO_AXIS_MAX);
	long long deadSq = dead * dead;

	if (magSq <= deadSq) {
		*px = 0;
		*py = 0;
	}
}
/*----------------------------------------------------------------------------*/
static int miyoo_autocal(struct joypad *joypad)
{
	long sumYL = 0, sumXL = 0, sumYR = 0, sumXR = 0;
	int framesRead = 0;
	unsigned char buf[MIYOO_FRAME_SIZE];

	dev_info(joypad->dev, "Auto-calibration: reading %d frames...", MIYOO_CALIBRATION_FRAMES);

	while (framesRead < MIYOO_CALIBRATION_FRAMES) {
		ssize_t n = kernel_read(joypad->miyoo_filp, buf, MIYOO_FRAME_SIZE, &joypad->miyoo_filp->f_pos);
		if (n < 0) {
			dev_err(joypad->dev, "Auto-cal read error: %zd\n", n);
			msleep(10);
			continue;
		}
		if (n < MIYOO_FRAME_SIZE) {
			msleep(10);
			continue;
		}
		if (buf[0] == MIYOO_MAGIC_START && buf[5] == MIYOO_MAGIC_END) {
			sumYL += buf[1];
			sumXL += buf[2];
			sumYR += buf[3];
			sumXR += buf[4];
			framesRead++;
		}
	}

	if (framesRead == 0) {
		dev_err(joypad->dev, "No calibration frames read!\n");
		return -EIO;
	}
	{
		int avgYL = sumYL / framesRead;
		int avgXL = sumXL / framesRead;
		int avgYR = sumYR / framesRead;
		int avgXR = sumXR / framesRead;
		dev_info(joypad->dev, "  Average YL=%d, XL=%d, YR=%d, XR=%d\n",
			 avgYL, avgXL, avgYR, avgXR);

		joypad->miyoo.left_cal.x_zero  = avgXL;
		joypad->miyoo.left_cal.y_zero  = avgYL;
		joypad->miyoo.right_cal.x_zero = avgXR;
		joypad->miyoo.right_cal.y_zero = avgYR;
	}
	dev_info(joypad->dev, "Auto-calibration complete.\n");
	return 0;
}

static void miyoo_parse_frame(struct joypad *joypad, unsigned char *frame)
{
	if (frame[0] != MIYOO_MAGIC_START || frame[5] != MIYOO_MAGIC_END) {
		return;
	}

	/* We got a valid frame, so reset our inactivity timer */
	joypad->last_data_jiffies = jiffies;

	{
		int rawYL = frame[1];
		int rawXL = frame[2];
		int rawYR = frame[3];
		int rawXR = frame[4];

		int lx = miyoo_calibrate_axis_x(&joypad->miyoo.left_cal, rawXL);
		int ly = miyoo_calibrate_axis_y(&joypad->miyoo.left_cal, rawYL);
		int rx = miyoo_calibrate_axis_x(&joypad->miyoo.right_cal, rawXR);
		int ry = miyoo_calibrate_axis_y(&joypad->miyoo.right_cal, rawYR);

		miyoo_apply_deadzone(&lx, &ly);
		miyoo_apply_deadzone(&rx, &ry);

		joypad->miyoo.left_x  = lx;
		joypad->miyoo.left_y  = ly;
		joypad->miyoo.right_x = rx;
		joypad->miyoo.right_y = ry;
	}
}

/* 
 * We'll factor out open/close so we can easily reopen after inactivity.
 */
static int miyoo_serial_open(struct joypad *joypad)
{
	struct file *filp;

	filp = filp_open("/dev/ttyS1", O_RDWR | O_NOCTTY, 0);
	if (IS_ERR(filp)) {
		dev_err(joypad->dev, "ERROR: open /dev/ttyS1 failed: %ld\n", PTR_ERR(filp));
		return PTR_ERR(filp);
	}
	joypad->miyoo_filp = filp;

	/* 
	 * Instead of doing an ioctl() with a kernel pointer, 
	 * we set 9600 8N1 by manipulating the underlying tty->termios directly.
	 */
	set_tty_9600_8N1(filp);

	dev_info(joypad->dev, "Opened serial port /dev/ttyS1 and set 9600 8N1 (in-kernel).\n");
	return 0;
}

static void miyoo_serial_close(struct joypad *joypad)
{
	if (joypad->miyoo_filp) {
		dev_info(joypad->dev, "Closing /dev/ttyS1.\n");
		filp_close(joypad->miyoo_filp, NULL);
		joypad->miyoo_filp = NULL;
	}
}

static int miyoo_serial_threadfn(void *data)
{
	struct joypad *joypad = data;
	unsigned char frame[MIYOO_FRAME_SIZE];

	dev_info(joypad->dev, "Starting Miyoo serial read loop.\n");

	while (!kthread_should_stop()) {
		ssize_t n = kernel_read(joypad->miyoo_filp, frame, MIYOO_FRAME_SIZE, &joypad->miyoo_filp->f_pos);
		if (n < 0) {
			dev_err(joypad->dev, "Serial read error: %zd\n", n);
			msleep(10);
			continue;
		}
		if (n < MIYOO_FRAME_SIZE) {
			msleep(10);
			continue;
		}
		miyoo_parse_frame(joypad, frame);

		/*
		 * Check for inactivity. If we haven't received a valid frame for
		 * MIYOO_SERIAL_INACTIVITY_TIMEOUT jiffies, re-init the port.
		 */
		if (time_after(jiffies, joypad->last_data_jiffies + MIYOO_SERIAL_INACTIVITY_TIMEOUT)) {
			dev_warn(joypad->dev, "No data from /dev/ttyS1 for 5s; re-opening TTY.\n");

			/* Step 1: close the old filp */
			miyoo_serial_close(joypad);

			/* Step 2: attempt to reopen the TTY */
			if (miyoo_serial_open(joypad) == 0) {
				/*
				 * We do NOT re-auto-cal on reconnection, per request.
				 * Just reset the timer so we won't keep re-opening.
				 */
				joypad->last_data_jiffies = jiffies;
				dev_info(joypad->dev, "TTY re-init success!\n");
			} else {
				dev_err(joypad->dev,
					"Failed to re-open /dev/ttyS1; will retry in loop.\n");
				/*
				 * If the open fails, the next iteration of the loop 
				 * will keep failing reads until a successful open.
				 */
			}
		}
	}

	dev_info(joypad->dev, "Miyoo serial thread exiting.\n");
	return 0;
}

static int miyoo_start_serial(struct joypad *joypad)
{
	int ret;
	
	dev_info(joypad->dev, "Starting /dev/ttyS1 init after driver load.\n");

	ret = miyoo_serial_open(joypad);
	if (ret < 0)
		return ret;

	/*
	 * We do an initial auto-cal here if desired. 
	 * This is the only time we'll calibrate, not on reconnection.
	 */
	ret = miyoo_autocal(joypad);
	if (ret < 0) {
		dev_err(joypad->dev, "Auto-calibration failed: %d\n", ret);
		/* We can continue, but the user won't have a correct zero. */
	}

	joypad->miyoo_thread = kthread_run(miyoo_serial_threadfn, joypad, "miyoo-serial-thread");
	if (IS_ERR(joypad->miyoo_thread)) {
		dev_err(joypad->dev, "Failed to create Miyoo serial thread.\n");
		miyoo_serial_close(joypad);
		return PTR_ERR(joypad->miyoo_thread);
	}

	joypad->last_data_jiffies = jiffies;

	dev_info(joypad->dev, "Miyoo serial logic started successfully!\n");
	return 0;
}

/*
 * We'll define a delayed work function that calls miyoo_start_serial()
 * after 10 seconds. This ensures the driver loads fully first.
 */
static void miyoo_delayed_init_workfn(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct joypad *joypad = container_of(dwork, struct joypad, miyoo_init_work);

	miyoo_start_serial(joypad);
}

/*----------------------------------------------------------------------------*/
static int joypad_dt_parse(struct device *dev, struct joypad *joypad)
{
	int error = 0;

	/* initialize values from device-tree */
	device_property_read_u32(dev, "button-adc-fuzz",
				&joypad->bt_adc_fuzz);
	device_property_read_u32(dev, "button-adc-flat",
				&joypad->bt_adc_flat);
	device_property_read_u32(dev, "button-adc-scale",
				&joypad->bt_adc_scale);
	device_property_read_u32(dev, "button-adc-deadzone",
				&joypad->bt_adc_deadzone);

	device_property_read_u32(dev, "amux-count",
				&joypad->amux_count);

	device_property_read_u32(dev, "poll-interval",
				&joypad->poll_interval);

	joypad->auto_repeat = device_property_present(dev, "autorepeat");

	/* change the report reference point? (ADC MAX - read value) */
	joypad->invert_absx = device_property_present(dev, "invert-absx");
	joypad->invert_absy = device_property_present(dev, "invert-absy");
	joypad->invert_absrx = device_property_present(dev, "invert-absrx");
	joypad->invert_absry = device_property_present(dev, "invert-absry");
	dev_info(dev, "invert-absx = %d, inveret-absy = %d, invert-absrx = %d, invert-absry = %d\n",
		joypad->invert_absx, joypad->invert_absy, joypad->invert_absrx, joypad->invert_absry);

	joypad->bt_gpio_count = device_get_child_node_count(dev);

	if ((joypad->amux_count == 0) && (joypad->bt_gpio_count == 0)) {
		dev_err(dev, "adc key = %d, gpio key = %d error!",
			joypad->amux_count, joypad->bt_gpio_count);
		/* not a fatal error if we are using Miyoo,
		   but let's keep it for safety (later we'll override). */
	}

	error = 0;
	if (joypad->amux_count > 0) {
		error = joypad_adc_setup(dev, joypad);
		if (error)
			return error;

		error = joypad_amux_setup(dev, joypad);
		if (error)
			return error;
	}

	error = joypad_gpio_setup(dev, joypad);
	if (error)
		return error;

	dev_info(dev, "adc key cnt = %d, gpio key cnt = %d\n",
			joypad->amux_count, joypad->bt_gpio_count);

	joypad->has_rumble =
		device_property_present(dev, "pwm-names");
	if (joypad->has_rumble)
		dev_info(dev, "has rumble\n");

	joypad->use_miyoo_serial =
		device_property_present(dev, "rocknix,use-miyoo-serial-joypad");
	if (joypad->use_miyoo_serial) {
		dev_info(dev, "using Miyoo Serial Joypad logic\n");
		/*
		 * We'll define some default calibrations for raw [85..200]
		 * from your original userland code, so that x_zero=130, etc.
		 */
		joypad->miyoo.left_cal.x_min = 85;
		joypad->miyoo.left_cal.x_max = 200;
		joypad->miyoo.left_cal.x_zero= 130;
		joypad->miyoo.left_cal.y_min = 85;
		joypad->miyoo.left_cal.y_max = 200;
		joypad->miyoo.left_cal.y_zero= 130;

		joypad->miyoo.right_cal.x_min = 85;
		joypad->miyoo.right_cal.x_max = 200;
		joypad->miyoo.right_cal.x_zero= 130;
		joypad->miyoo.right_cal.y_min = 85;
		joypad->miyoo.right_cal.y_max = 200;
		joypad->miyoo.right_cal.y_zero= 130;

		joypad->miyoo.left_x  = 0;
		joypad->miyoo.left_y  = 0;
		joypad->miyoo.right_x = 0;
		joypad->miyoo.right_y = 0;
	}

	return error;
}

static int __maybe_unused joypad_suspend(struct device *dev)
{
	struct platform_device *pdev  = to_platform_device(dev);
	struct joypad *joypad = platform_get_drvdata(pdev);
	if (joypad->has_rumble) {
		cancel_work_sync(&joypad->play_work);
		if (joypad->level)
			 pwm_vibrator_stop(joypad);
	}
	return 0;
}

static int __maybe_unused joypad_resume(struct device *dev)
{
	struct platform_device *pdev  = to_platform_device(dev);
	struct joypad *joypad = platform_get_drvdata(pdev);
	u16 level;

	if (joypad->has_rumble) {
		/*
		 * level can be left non-zero after rumble was disabled (a play
		 * callback racing the rumble_enable store), so check both.
		 */
		level = READ_ONCE(joypad->level);
		if (READ_ONCE(joypad->rumble_enabled) && level)
			 pwm_vibrator_start(joypad, level);
	}
	return 0;
}

static SIMPLE_DEV_PM_OPS(joypad_pm_ops, joypad_suspend, joypad_resume);

/*----------------------------------------------------------------------------*/
static int joypad_probe(struct platform_device *pdev)
{
	struct joypad *joypad;
	struct device *dev = &pdev->dev;
	int error;

	joypad = devm_kzalloc(dev, sizeof(struct joypad), GFP_KERNEL);
	if (!joypad) {
		dev_err(dev, "joypad devm_kzmalloc error!");
		return -ENOMEM;
	}

	/* device tree data parse */
	error = joypad_dt_parse(dev, joypad);
	if (error) {
		dev_err(dev, "dt parse error!(err = %d)\n", error);
		return error;
	}

	mutex_init(&joypad->lock);
	platform_set_drvdata(pdev, joypad);

	/* poll input device setup */
	error = joypad_input_setup(dev, joypad);
	if (error) {
		dev_err(dev, "input setup failed!(err = %d)\n", error);
		return error;
	}

        if (joypad->has_rumble) {
		/* rumble setup */
		error = sysfs_create_group(&pdev->dev.kobj, &joypad_rumble_attr_group);
		if (error) {
			dev_err(dev, "create sysfs group fail, error: %d\n",
				error);
			return error;
		}

		error = joypad_rumble_setup(dev, joypad);
		if (error) {
			 dev_err(dev, "rumble setup failed!(err = %d)\n", error);
			 return error;
		}

		joypad->rumble_enabled = true;
	}

	if (joypad->use_miyoo_serial) {
		/*
		 * Instead of blocking in probe or using a separate boot
		 * thread, we schedule a delayed work for 10 seconds.
		 */
		INIT_DELAYED_WORK(&joypad->miyoo_init_work, miyoo_delayed_init_workfn);
		schedule_delayed_work(&joypad->miyoo_init_work, 10 * HZ);
	}

	dev_info(dev, "probe success\n");
	return 0;
}

/*----------------------------------------------------------------------------*/
static const struct of_device_id joypad_of_match[] = {
	{ .compatible = "rocknix-singleadc-joypad", },
	{},
};

MODULE_DEVICE_TABLE(of, joypad_of_match);

/*----------------------------------------------------------------------------*/
static struct platform_driver joypad_driver = {
	.probe = joypad_probe,
	.driver = {
		.name = DRV_NAME,
		.pm = &joypad_pm_ops,
		.of_match_table = of_match_ptr(joypad_of_match),
	},
};

/*----------------------------------------------------------------------------*/
static int __init joypad_init(void)
{
	return platform_driver_register(&joypad_driver);
}

/*----------------------------------------------------------------------------*/
static void __exit joypad_exit(void)
{
	platform_driver_unregister(&joypad_driver);
}

/*----------------------------------------------------------------------------*/
late_initcall(joypad_init);
module_exit(joypad_exit);

/*----------------------------------------------------------------------------*/
MODULE_AUTHOR("ROCKNIX");
MODULE_DESCRIPTION("ROCKNIX singleadc joypad driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:" DRV_NAME);
MODULE_INFO(intree, "Y");
MODULE_IMPORT_NS("IIO_CONSUMER");
MODULE_IMPORT_NS("PWM");

/*----------------------------------------------------------------------------*/
