/*
 * Copyright (c) 2022-2026, Spacemit
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _K3_CPUFREQ_H_
#define _K3_CPUFREQ_H_

#include <rtthread.h>

/* Fixed-clock operating points and the safe PLL reprogramming rate. */
#define K3_CPUFREQ_LOW_HZ		614400000ULL
#define K3_CPUFREQ_STABLE_HZ		819200000ULL
#define K3_CPUFREQ_TURBO0_HZ		1000000000ULL

/* Programmable CPU PLL range and rate granularity. */
#define K3_CPUFREQ_PLL_MIN_HZ		1050000000ULL
#define K3_CPUFREQ_PLL_STEP_HZ		50000000ULL
#define K3_CPUFREQ_X100_MAX_HZ		2400000000ULL
#define K3_CPUFREQ_A100_MAX_HZ		2000000000ULL

/*
 * enum k3_cpufreq_cluster - CPU DVFS domain selector
 * @K3_CPUFREQ_X100: C0/C1 domain using PLL3 and PLL4
 * @K3_CPUFREQ_A100: C2/C3 domain using PLL5 and PLL8
 * @K3_CPUFREQ_CLUSTER_COUNT: number of supported CPU DVFS domains
 */
enum k3_cpufreq_cluster {
	K3_CPUFREQ_X100,
	K3_CPUFREQ_A100,
	K3_CPUFREQ_CLUSTER_COUNT,
};

/*
 * struct k3_cpufreq_opp - supported operating point
 * @rate_hz: target core clock rate in Hz
 * @min_uv: minimum acceptable supply voltage in microvolts
 * @target_uv: preferred supply voltage in microvolts
 * @max_uv: maximum acceptable supply voltage in microvolts
 *
 * Voltage fields are zero for a domain whose voltage is not managed here.
 */
struct k3_cpufreq_opp {
	rt_uint64_t rate_hz;
	rt_uint32_t min_uv;
	rt_uint32_t target_uv;
	rt_uint32_t max_uv;
};

/*
 * struct k3_cpufreq_status - live hardware state of one CPU DVFS domain
 * @core_rate_hz: core clock output rates in Hz
 * @pll_rate_hz: rates decoded from the two programmable PLLs in Hz
 * @core_reg: raw mux/divider control register for each core clock
 * @pll_reg: raw control, select, and XTC registers for each PLL
 * @pll_locked: live lock state of each PLL
 * @voltage_uv: current domain supply voltage in microvolts
 * @voltage_valid: whether @voltage_uv contains a valid regulator reading
 *
 * Array index 0/1 maps to C0/C1 for X100 and C2/C3 for A100. These values
 * are read from live hardware rather than the ESOS clock framework cache.
 */
struct k3_cpufreq_status {
	rt_uint64_t core_rate_hz[2];
	rt_uint64_t pll_rate_hz[2];
	rt_uint32_t core_reg[2];
	rt_uint32_t pll_reg[2][3];
	rt_bool_t pll_locked[2];
	rt_uint32_t voltage_uv;
	rt_bool_t voltage_valid;
};

const struct k3_cpufreq_opp *
k3_cpufreq_get_opps(int cluster, rt_size_t *count);
rt_bool_t k3_cpufreq_rate_supported(int cluster, rt_uint64_t rate_hz);
int k3_cpufreq_get_status(int cluster, struct k3_cpufreq_status *status);
int k3_cpufreq_set_rate(int cluster, rt_uint64_t rate_hz);

#endif /* _K3_CPUFREQ_H_ */
