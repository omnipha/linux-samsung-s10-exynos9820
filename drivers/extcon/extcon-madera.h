/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * extcon-madera.h - Internal definitions for Cirrus Logic Madera extcon
 *
 * Copyright 2015-2017 Cirrus Logic
 */

#ifndef __EXTCON_MADERA_H
#define __EXTCON_MADERA_H

#include <linux/completion.h>
#include <linux/device.h>
#include <linux/extcon.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/limits.h>
#include <linux/mutex.h>
#include <linux/regulator/consumer.h>
#include <linux/workqueue.h>

#define MADERA_MAX_ACCESSORY		1
#define MADERA_MAX_MICD_RANGE		8

/* Treat INT_MAX impedance as open circuit */
#define MADERA_HP_Z_OPEN		INT_MAX

/* output clamp pin for cirrus,hpd-pins */
#define MADERA_HPD_OUT_OUT1L		0
#define MADERA_HPD_OUT_OUT1R		1
#define MADERA_HPD_OUT_OUT2L		2
#define MADERA_HPD_OUT_OUT2R		3

/* Sense pin selection for cirrus,hpd-pins */
#define MADERA_HPD_SENSE_MICDET1	0
#define MADERA_HPD_SENSE_MICDET2	1
#define MADERA_HPD_SENSE_MICDET3	2
#define MADERA_HPD_SENSE_MICDET4	3
#define MADERA_HPD_SENSE_HPDET1		4
#define MADERA_HPD_SENSE_HPDET2		5
#define MADERA_HPD_SENSE_JD1		6
#define MADERA_HPD_SENSE_JD2		7

/* source setting for cirrus,micd-configs (cs47l35, cs47l85) */
#define MADERA_ACCD_SENSE_MICDET1	0
#define MADERA_ACCD_SENSE_MICDET2	1

/* bias setting for cirrus,micd-configs (cs47l35, cs47l85) */
#define MADERA_ACCD_BIAS_SRC_MICBIAS1	1
#define MADERA_ACCD_BIAS_SRC_MICBIAS2	2

/* source setting for cirrus,micd-configs */
#define MADERA_MICD1_SENSE_MICDET1	0
#define MADERA_MICD1_SENSE_MICDET2	1
#define MADERA_MICD1_SENSE_MICDET3	2
#define MADERA_MICD1_SENSE_MICDET4	3

/* ground setting for cirrus,micd-configs */
#define MADERA_MICD1_GND_MICDET1	0
#define MADERA_MICD1_GND_MICDET2	1
#define MADERA_MICD1_GND_MICDET3	2
#define MADERA_MICD1_GND_MICDET4	3

/* bias setting for cirrus,micd-configs */
#define MADERA_MICD_BIAS_SRC_MICBIAS1A	0x0
#define MADERA_MICD_BIAS_SRC_MICBIAS1B	0x1
#define MADERA_MICD_BIAS_SRC_MICBIAS1C	0x2
#define MADERA_MICD_BIAS_SRC_MICBIAS1D	0x3
#define MADERA_MICD_BIAS_SRC_MICBIAS2A	0x4
#define MADERA_MICD_BIAS_SRC_MICBIAS2B	0x5
#define MADERA_MICD_BIAS_SRC_MICBIAS2C	0x6
#define MADERA_MICD_BIAS_SRC_MICBIAS2D	0x7
#define MADERA_MICD_BIAS_SRC_MICVDD	0xF

/* HP gnd setting for cirrus,micd-configs */
#define MADERA_HPD_GND_HPOUTFB1		0
#define MADERA_HPD_GND_HPOUTFB2		1
#define MADERA_HPD_GND_HPOUTFB3		2
#define MADERA_HPD_GND_HPOUTFB4		3

/* Conversion between ohms and hundredths of an ohm. */
static inline unsigned int madera_hohm_to_ohm(unsigned int hohms)
{
	if (hohms == INT_MAX)
		return hohms;
	else
		return (hohms + 50) / 100;
}

static inline unsigned int madera_ohm_to_hohm(unsigned int ohms)
{
	if (ohms >= (INT_MAX / 100))
		return INT_MAX;
	else
		return ohms * 100;
}

#define MADERA_MICD_LVL_1_TO_7 \
		(MADERA_MICD_LVL_1 | MADERA_MICD_LVL_2 | \
		 MADERA_MICD_LVL_3 | MADERA_MICD_LVL_4 | \
		 MADERA_MICD_LVL_5 | MADERA_MICD_LVL_6 | \
		 MADERA_MICD_LVL_7)

#define MADERA_MICD_LVL_0_TO_7 (MADERA_MICD_LVL_0 | MADERA_MICD_LVL_1_TO_7)

#define MADERA_MICD_LVL_0_TO_8 (MADERA_MICD_LVL_0_TO_7 | MADERA_MICD_LVL_8)

struct madera_hpdet_notify_data {
	unsigned int impedance_x100;
};

struct madera_micdet_notify_data {
	unsigned int impedance_x100;
	bool present;
	int out_num;
};

struct madera_micd_config {
	u32 src;
	u32 gnd;
	u32 bias;
	bool gpio;
	u32 hp_gnd;
};

struct madera_micd_range {
	int max;
	int key;
};

struct madera_accdet_pdata {
	bool enabled;
	u32 output;
	bool jd_use_jd2;
	bool jd_invert;
	u32 fixed_hpdet_imp_x100;
	u32 hpdet_ext_res_x100;
	u32 hpdet_short_circuit_imp;
	u32 hpdet_channel;
	u32 micd_detect_debounce_ms;
	u32 micd_manual_debounce;
	u32 micd_bias_start_time;
	u32 micd_rate;
	u32 micd_dbtime;
	u32 micd_timeout_ms;
	u32 micd_clamp_mode;
	bool micd_force_micbias;
	bool micd_open_circuit_declare;
	bool micd_software_compare;
	const struct madera_micd_range *micd_ranges;
	int num_micd_ranges;
	const struct madera_micd_config *micd_configs;
	int num_micd_configs;
	u32 hpd_pins[4];
};

struct madera_micd_bias {
	unsigned int bias;
	bool enabled;
};

struct madera_hpdet_trims {
	int off_x4;
	int grad_x4;
};

enum madera_accdet_mode {
	MADERA_ACCDET_MODE_MIC,
	MADERA_ACCDET_MODE_HPL,
	MADERA_ACCDET_MODE_HPR,
	MADERA_ACCDET_MODE_HPM,
	MADERA_ACCDET_MODE_ADC,
	MADERA_ACCDET_MODE_INVALID,
};

struct madera_extcon;

struct madera_jd_state {
	enum madera_accdet_mode mode;

	int (*start)(struct madera_extcon *info);
	void (*restart)(struct madera_extcon *info);
	int (*reading)(struct madera_extcon *info, int val);
	void (*stop)(struct madera_extcon *info);

	int (*timeout_ms)(struct madera_extcon *info);
	void (*timeout)(struct madera_extcon *info);
};

struct madera_extcon {
	struct device *dev;
	struct madera *madera;
	struct madera_accdet_pdata accdet;
	const struct madera_accdet_pdata *pdata;
	struct mutex lock;
	struct regulator *micvdd;
	struct input_dev *input;
	struct extcon_dev *edev;
	struct gpio_desc *micd_pol_gpio;

	u16 last_jackdet;
	int hp_tuning_level;
	unsigned int hp_impedance_x100;
	unsigned int ep_sel;

	const struct madera_hpdet_calibration_data *hpdet_ranges;
	int num_hpdet_ranges;
	unsigned int hpdet_init_range;
	const struct madera_hpdet_trims *hpdet_trims;

	unsigned int hpdet_short_x100;

	int micd_mode;
	const struct madera_micd_config *micd_modes;
	int num_micd_modes;

	const struct madera_micd_range *micd_ranges;
	int num_micd_ranges;

	int micd_res_old;
	int micd_debounce;
	int micd_count;

	struct completion manual_mic_completion;

	struct delayed_work micd_detect_work;
	int hpdet_irq;

	bool have_mic;
	bool detecting;
	int jack_flips;

	const struct madera_jd_state *state;
	struct delayed_work state_timeout_work;

	struct madera_micd_bias micd_bias;
};

#endif /* __EXTCON_MADERA_H */
