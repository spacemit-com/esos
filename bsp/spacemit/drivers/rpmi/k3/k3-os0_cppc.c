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
static struct rpmi_cppc_regs k3_os0_cppc_x100_regs = {
	.highest_perf		= 2400,
	.nominal_perf		= 2200,
	.lowest_nonlinear_perf	= 614,
	.lowest_perf		= 614,
	.lowest_freq		= 614,
	.nominal_freq		= 2200,
	.reference_perf		= 2200,
};

static const struct rpmi_cppc_regs k3_os0_cppc_a100_regs = {
	.highest_perf		= 2000,
	.nominal_perf		= 1800,
	.lowest_nonlinear_perf	= 614,
	.lowest_perf		= 614,
	.lowest_freq		= 614,
	.nominal_freq		= 1800,
	.reference_perf		= 1800,
};

static int k3_os0_cppc_domain(void *priv, rpmi_uint32_t hart_index)
{
	struct spacemit_rpmi_cppc_config *config = priv;
	struct rpmi_hsm *hsm = config->priv;
	rpmi_uint32_t hart_id;

	if (!hsm)
		return -RT_EINVAL;

	hart_id = rpmi_hsm_hart_index2id(hsm, hart_index);
	if (hart_id < 8)
		return K3_CPUFREQ_X100;
	if (hart_id < 16)
		return K3_CPUFREQ_A100;

	return -RT_EINVAL;
}

static const struct rpmi_cppc_regs *
k3_os0_cppc_get_regs_per_hart(void *priv, rpmi_uint32_t hart_index)
{
	int domain = k3_os0_cppc_domain(priv, hart_index);

	if (domain == K3_CPUFREQ_X100)
		return &k3_os0_cppc_x100_regs;
	if (domain == K3_CPUFREQ_A100)
		return &k3_os0_cppc_a100_regs;

	return RT_NULL;
}

static rt_int32_t _k3_os0_cppc_init(void *priv)
{
	struct spacemit_rpmi_cppc_config *config = priv;

	config->regs = &k3_os0_cppc_x100_regs;

	return 0;
}

static inline double get_counter_rate(void)
{
	/* TODO: return value is cpu_current_freq(MHz) / 2200 */
	return 1;
}

static rt_uint64_t k3_os0_cppc_perf_to_rate(int domain, rt_uint64_t perf)
{
	const struct k3_cpufreq_opp *opps;
	rt_uint64_t max_perf, requested_hz, rate_hz = 0;
	rt_size_t count, i;

	/* Preserve the existing X100 cap; A100's fixed rail supports boost OPPs. */
	max_perf = domain == K3_CPUFREQ_X100 ?
		k3_os0_cppc_x100_regs.nominal_perf :
		k3_os0_cppc_a100_regs.highest_perf;
	if (perf > max_perf)
		perf = max_perf;
	requested_hz = perf * 1000000ULL;

	opps = k3_cpufreq_get_opps(domain, &count);
	if (!opps)
		return 0;

	for (i = 0; i < count; i++) {
		if (opps[i].rate_hz >= requested_hz &&
		    opps[i].rate_hz <= max_perf * 1000000ULL &&
		    (!rate_hz || opps[i].rate_hz < rate_hz))
			rate_hz = opps[i].rate_hz;
	}

	return rate_hz;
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
	struct k3_cpufreq_status status;
	rt_uint64_t rate_hz;
	int domain, ret;

	if (reg_id != RPMI_CPPC_DESIRED_PERF) {
		return RPMI_ERR_NOTSUPP;
	}

	domain = k3_os0_cppc_domain(priv, hart_index);
	if (domain < 0)
		return RPMI_ERR_INVALID_PARAM;

	rate_hz = k3_os0_cppc_perf_to_rate(domain, val);
	if (!rate_hz) {
		rt_kprintf("cppc: no OPP for domain %d performance %llu\n",
			   domain, val);
		return RPMI_ERR_HW_FAULT;
	}

	/* If the cluster already runs at the target rate, just return */
	ret = k3_cpufreq_get_status(domain, &status);
	if (!ret && status.core_rate_hz[0] == rate_hz &&
	    status.core_rate_hz[1] == rate_hz)
		return RPMI_SUCCESS;

	ret = k3_cpufreq_set_rate(domain, rate_hz);
	if (ret) {
		rt_kprintf("cppc domain %d set rate %llu failed: %d\n",
			   domain, rate_hz, ret);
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
	.cppc_get_regs_per_hart = k3_os0_cppc_get_regs_per_hart,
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
