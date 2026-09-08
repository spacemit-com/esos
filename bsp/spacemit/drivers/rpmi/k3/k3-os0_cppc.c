/*
 * Copyright (c) 2022-2026, Spacemit
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rthw.h>
#include <rtthread.h>
#include <dtb_head.h>
#include <librpmi.h>
#include "../spacemit-rpmi.h"
#include "../../cpufreq/k3-cpufreq.h"
#include "clint.h"

/*
 * Static CPPC register data.
 */
static struct rpmi_cppc_regs k3_os0_cppc_regs = {
	.highest_perf		= 2400,
	.nominal_perf		= 2200,
	.lowest_nonlinear_perf	= 614,
	.lowest_perf		= 614,
	.lowest_freq		= 614,
	.nominal_freq		= 2200,
	.reference_perf		= 2200,
};

static rt_int32_t _k3_os0_cppc_init(void *priv)
{
	struct spacemit_rpmi_cppc_config *config = priv;

	config->regs = &k3_os0_cppc_regs;

	return 0;
}

static inline double get_counter_rate(void)
{
	/* TODO: return value is cpu_current_freq(MHz) / 2200 */
	return 1;
}

static const struct k3_os0_cppc_level {
	rt_uint32_t perf;
	rt_uint64_t rate_hz;
} k3_os0_cppc_levels[] = {
	{  614,  614400000ULL },
	{  819,  819200000ULL },
	{ 1000, 1000000000ULL },
	{ 1100, 1100000000ULL },
	{ 1200, 1200000000ULL },
	{ 1300, 1300000000ULL },
	{ 1400, 1400000000ULL },
	{ 1500, 1500000000ULL },
	{ 1600, 1600000000ULL },
	{ 1700, 1700000000ULL },
	{ 1800, 1800000000ULL },
	{ 1850, 1850000000ULL },
	{ 1900, 1900000000ULL },
	{ 2000, 2000000000ULL },
	{ 2100, 2100000000ULL },
	{ 2150, 2150000000ULL },
	{ 2200, 2200000000ULL },
};

/*
 * Convert a Desired Performance value to the nearest supported CPU
 * rate (round up).
 * If perf is greater than 2200, clamps it to 2200.
 * If perf is less than 614, clamps it to 614.
 * Otherwise, round up.
 */
static rt_uint64_t k3_os0_cppc_perf_to_rate(rt_uint64_t perf)
{
	rt_size_t i;

	if (perf > k3_os0_cppc_regs.nominal_perf)
		perf = k3_os0_cppc_regs.nominal_perf;

	for (i = 0; i < sizeof(k3_os0_cppc_levels) / sizeof(k3_os0_cppc_levels[0]); i++) {
		if (perf <= k3_os0_cppc_levels[i].perf)
			return k3_os0_cppc_levels[i].rate_hz;
	}

	return k3_os0_cppc_levels[0].rate_hz;
}

/*
 * Platform CPPC operations.
 */
static enum rpmi_error k3_os0_cppc_get_reg(void *priv, rpmi_uint32_t reg_id,
					   rpmi_uint32_t hart_index,
					   rpmi_uint64_t *val)
{
	struct spacemit_rpmi_cppc_config *config = (struct spacemit_rpmi_cppc_config*)priv;

	if (reg_id == RPMI_CPPC_REFERENCE_PERF_COUNTER) {
		*val = SysTimer_GetLoadValue();
	} else if (reg_id == RPMI_CPPC_DELIVERED_PERF_COUNTER) {
		*val = get_counter_rate() * SysTimer_GetLoadValue();
	} else {
		return RPMI_ERR_NOTSUPP;
	}

	return RPMI_SUCCESS;
}

/*
 * if cur cluster already target freq, just return
 */
static enum rpmi_error k3_os0_cppc_set_reg(void *priv, rpmi_uint32_t reg_id,
					   rpmi_uint32_t hart_index,
					   rpmi_uint64_t val)
{
	struct spacemit_rpmi_cppc_config *config = (struct spacemit_rpmi_cppc_config*)priv;
	struct k3_cpufreq_status status;
	rt_uint64_t rate_hz;
	int ret;

	if (reg_id != RPMI_CPPC_DESIRED_PERF) {
		return RPMI_ERR_NOTSUPP;
	}

	rate_hz = k3_os0_cppc_perf_to_rate(val);

	/* If the cluster already runs at the target rate, just return */
	ret = k3_cpufreq_get_status(K3_CPUFREQ_X100, &status);
	if (!ret && status.core_rate_hz[0] == rate_hz &&
	    status.core_rate_hz[1] == rate_hz)
		return RPMI_SUCCESS;

	ret = k3_cpufreq_set_rate(K3_CPUFREQ_X100, rate_hz);
	if (ret) {
		rt_kprintf("cppc set rate %llu failed: %d\n", rate_hz, ret);
		return RPMI_ERR_HW_FAULT;
	}

	return RPMI_SUCCESS;
}

static enum rpmi_error k3_os0_cppc_update_perf(void *priv,
					       rpmi_uint32_t hart_index,
					       rpmi_uint32_t desired_perf)
{
	return RPMI_ERR_NOTSUPP;
}

static enum rpmi_error k3_os0_cppc_get_current_freq(void *priv,
						    rpmi_uint32_t hart_index,
						    rpmi_uint64_t *current_freq_hz)
{
	return RPMI_ERR_NOTSUPP;
}

static struct rpmi_cppc_platform_ops k3_os0_cppc_pops = {
	.cppc_get_reg = k3_os0_cppc_get_reg,
	.cppc_set_reg = k3_os0_cppc_set_reg,
	.cppc_update_perf = k3_os0_cppc_update_perf,
	.cppc_get_current_freq = k3_os0_cppc_get_current_freq,
};

static struct spacemit_rpmi_cppc_ops k3_os0_cppc_ops = {
	.name = "k3-os0-rpmi-cppc",
	.init = _k3_os0_cppc_init,
	.cppc_ops = &k3_os0_cppc_pops,
};

static rt_int32_t k3_os0_cppc_init(void)
{
	rt_list_init(&k3_os0_cppc_ops.list);

	spacemit_rpmi_cppc_register(&k3_os0_cppc_ops.list);

	return 0;
}
INIT_DEVICE_EXPORT(k3_os0_cppc_init);
