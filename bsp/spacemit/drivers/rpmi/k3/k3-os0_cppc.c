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

static enum rpmi_error k3_os0_cppc_set_reg(void *priv, rpmi_uint32_t reg_id,
					   rpmi_uint32_t hart_index,
					   rpmi_uint64_t val)
{
	struct spacemit_rpmi_cppc_config *config = (struct spacemit_rpmi_cppc_config*)priv;

	if (reg_id != RPMI_CPPC_DESIRED_PERF) {
		return RPMI_ERR_NOTSUPP;
	}

	/* TODO: set cpu freq according to `val` */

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
