/*
 * Copyright (c) 2022-2026, Spacemit
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rthw.h>
#include <rtthread.h>
#include <rtdevice.h>
#include <dtb_head.h>
#include <drivers/clk-provider.h>
#include <drivers/dtb_node.h>
#include <drivers/regulator.h>
#include "../clk/ccu_mix.h"
#include "../clk/ccu_plla.h"
#include "k3-cpufreq.h"

#define K3_PLL_LOCK_DELAY_US	5
#define K3_PLL_LOCK_STARTUP_US	50
#define K3_PLL_LOCK_TIMEOUT_US	3000

/**
 * enum k3_cpufreq_clock_index - clock roles supplied for each DVFS domain
 * @K3_CPUFREQ_CLK_CORE0: first core clock in the domain
 * @K3_CPUFREQ_CLK_CORE1: second core clock in the domain
 * @K3_CPUFREQ_CLK_PLL0: primary programmable PLL
 * @K3_CPUFREQ_CLK_PLL1: secondary programmable PLL
 * @K3_CPUFREQ_CLK_PLL_SOURCE: PLL source mux for the second core
 * @K3_CPUFREQ_CLK_PLL_PARENT: primary PLL D1 output selected after relock
 * @K3_CPUFREQ_CLK_COUNT: number of clock roles in each domain
 *
 * Keep this order aligned with clock-names in the spacemit,k3-cpufreq node.
 */
enum k3_cpufreq_clock_index {
	K3_CPUFREQ_CLK_CORE0,
	K3_CPUFREQ_CLK_CORE1,
	K3_CPUFREQ_CLK_PLL0,
	K3_CPUFREQ_CLK_PLL1,
	K3_CPUFREQ_CLK_PLL_SOURCE,
	K3_CPUFREQ_CLK_PLL_PARENT,
	K3_CPUFREQ_CLK_COUNT,
};

/* Define a voltage-managed OPP with a 4 mV acceptable upper margin. */
#define K3_CPUFREQ_OPP(_rate_hz, _target_uv)			\
	{							\
		.rate_hz = (_rate_hz),				\
		.min_uv = (_target_uv),				\
		.target_uv = (_target_uv),			\
		.max_uv = (_target_uv) + 4000,			\
	}

/* Define an OPP for a domain whose voltage rail is managed elsewhere. */
#define K3_CPUFREQ_FIXED_OPP(_rate_hz)				\
	{							\
		.rate_hz = (_rate_hz),				\
	}

/* X100 OPPs include the voltage range used to program its regulator. */
static const struct k3_cpufreq_opp k3_x100_opps[] = {
	K3_CPUFREQ_OPP(2400000000ULL, 1000000),
	K3_CPUFREQ_OPP(2300000000ULL, 1000000),
	K3_CPUFREQ_OPP(2200000000ULL, 950000),
	K3_CPUFREQ_OPP(2150000000ULL, 880000),
	K3_CPUFREQ_OPP(2100000000ULL, 880000),
	K3_CPUFREQ_OPP(2000000000ULL, 880000),
	K3_CPUFREQ_OPP(1900000000ULL, 880000),
	K3_CPUFREQ_OPP(1850000000ULL, 880000),
	K3_CPUFREQ_OPP(1800000000ULL, 880000),
	K3_CPUFREQ_OPP(1700000000ULL, 880000),
	K3_CPUFREQ_OPP(1600000000ULL, 880000),
	K3_CPUFREQ_OPP(1500000000ULL, 850000),
	K3_CPUFREQ_OPP(1400000000ULL, 850000),
	K3_CPUFREQ_OPP(1300000000ULL, 850000),
	K3_CPUFREQ_OPP(1200000000ULL, 850000),
	K3_CPUFREQ_OPP(1100000000ULL, 850000),
	K3_CPUFREQ_OPP(K3_CPUFREQ_TURBO0_HZ, 800000),
	K3_CPUFREQ_OPP(K3_CPUFREQ_STABLE_HZ, 800000),
	K3_CPUFREQ_OPP(K3_CPUFREQ_LOW_HZ, 800000),
};

/* The current A100 implementation uses a fixed voltage rail. */
static const struct k3_cpufreq_opp k3_a100_opps[] = {
	K3_CPUFREQ_FIXED_OPP(2000000000ULL),
	K3_CPUFREQ_FIXED_OPP(1900000000ULL),
	K3_CPUFREQ_FIXED_OPP(1850000000ULL),
	K3_CPUFREQ_FIXED_OPP(1800000000ULL),
	K3_CPUFREQ_FIXED_OPP(1700000000ULL),
	K3_CPUFREQ_FIXED_OPP(1600000000ULL),
	K3_CPUFREQ_FIXED_OPP(1500000000ULL),
	K3_CPUFREQ_FIXED_OPP(1400000000ULL),
	K3_CPUFREQ_FIXED_OPP(1300000000ULL),
	K3_CPUFREQ_FIXED_OPP(1200000000ULL),
	K3_CPUFREQ_FIXED_OPP(1100000000ULL),
	K3_CPUFREQ_FIXED_OPP(K3_CPUFREQ_TURBO0_HZ),
	K3_CPUFREQ_FIXED_OPP(K3_CPUFREQ_STABLE_HZ),
	K3_CPUFREQ_FIXED_OPP(K3_CPUFREQ_LOW_HZ),
};

/* DTS clock-names indexed by DVFS domain and enum k3_cpufreq_clock_index. */
static const char *const
k3_cpufreq_clock_names[K3_CPUFREQ_CLUSTER_COUNT][K3_CPUFREQ_CLK_COUNT] = {
	[K3_CPUFREQ_X100] = {
		"x100-core0", "x100-core1", "x100-pll0", "x100-pll1",
		"x100-pll-source", "x100-pll-parent",
	},
	[K3_CPUFREQ_A100] = {
		"a100-core0", "a100-core1", "a100-pll0", "a100-pll1",
		"a100-pll-source", "a100-pll-parent",
	},
};

/**
 * struct k3_cpufreq_domain - resources and policy for one CPU DVFS domain
 * @opps: supported frequency and voltage operating points
 * @opp_count: number of entries in @opps
 * @voltage_required: whether this driver must sequence the supply voltage
 * @core: domain-local core clocks; C0/C1 for X100, C2/C3 for A100
 * @pll: primary and secondary programmable PLLs
 * @pll_source: mux selecting the PLL input of the second core
 * @relock_parent: primary PLL D1 output selected after PLL reprogramming
 * @regulator: cached regulator handle for a voltage-managed domain
 *
 * X100 uses PLL3/PLL4 and A100 uses PLL5/PLL8. Both cores are programmed
 * together and ultimately use the primary PLL after a high-rate transition.
 */
struct k3_cpufreq_domain {
	const struct k3_cpufreq_opp *opps;
	rt_size_t opp_count;
	rt_bool_t voltage_required;
	struct clk *core[2];
	struct clk *pll[2];
	struct clk *pll_source;
	struct clk *relock_parent;
	struct rt_regulator *regulator;
};

/* Static domain policy; hardware handles are populated during lazy init. */
static struct k3_cpufreq_domain k3_cpufreq_domains[] = {
	[K3_CPUFREQ_X100] = {
		.opps = k3_x100_opps,
		.opp_count = sizeof(k3_x100_opps) /
			     sizeof(k3_x100_opps[0]),
		.voltage_required = RT_TRUE,
	},
	[K3_CPUFREQ_A100] = {
		.opps = k3_a100_opps,
		.opp_count = sizeof(k3_a100_opps) /
			     sizeof(k3_a100_opps[0]),
	},
};

/*
 * Serialize status reads and complete ESOS DVFS transitions. Cross-OS
 * ownership is enforced by enabling the DT node only for the owning OS.
 */
static struct rt_mutex k3_cpufreq_lock;

/* Set after all clocks and the mutex have been initialized successfully. */
static rt_bool_t k3_cpufreq_ready;

static int k3_cpufreq_get_named_clock(struct dtb_node *node, const char *name,
				      struct clk **clock)
{
	struct clk *value;

	if (*clock)
		return RT_EOK;

	value = of_clk_get_by_name(node, name);
	if (IS_ERR(value))
		return (int)PTR_ERR(value);
	if (!value)
		return -RT_ENOSYS;

	*clock = value;
	return RT_EOK;
}

static int k3_cpufreq_init_domain_clocks(struct dtb_node *node, int cluster)
{
	struct k3_cpufreq_domain *domain = &k3_cpufreq_domains[cluster];
	struct clk **clocks[K3_CPUFREQ_CLK_COUNT] = {
		&domain->core[0],
		&domain->core[1],
		&domain->pll[0],
		&domain->pll[1],
		&domain->pll_source,
		&domain->relock_parent,
	};
	int i;
	int ret;

	for (i = 0; i < K3_CPUFREQ_CLK_COUNT; i++) {
		ret = k3_cpufreq_get_named_clock(node,
						 k3_cpufreq_clock_names[cluster][i],
						 clocks[i]);
		if (ret)
			return ret;
	}

	return RT_EOK;
}

static int k3_cpufreq_init(void)
{
	struct dtb_node *node;
	int cluster;
	int ret;

	if (k3_cpufreq_ready)
		return RT_EOK;

	/*
	 * The common DTSI defines this node as disabled. A board DTS enables it
	 * only when that OS instance owns CPU DVFS.
	 */
	node = dtb_node_find_compatible_node(get_dtb_node_head(),
					     "spacemit,k3-cpufreq");
	if (!node)
		return -RT_ENOSYS;
	if (!dtb_node_device_is_available(node)) {
		dtb_node_put(node);
		return -RT_ENOSYS;
	}

	for (cluster = 0; cluster < K3_CPUFREQ_CLUSTER_COUNT; cluster++) {
		ret = k3_cpufreq_init_domain_clocks(node, cluster);
		if (ret)
			goto out_put_node;
	}

#if defined(RT_USING_REGULATOR)
	if (!k3_cpufreq_domains[K3_CPUFREQ_X100].regulator) {
		struct rt_regulator *regulator;

		regulator = rt_regulator_get(node, "vdd");
		if (IS_ERR(regulator)) {
			ret = (int)PTR_ERR(regulator);
			goto out_put_node;
		}
		if (!regulator) {
			ret = -RT_ENOSYS;
			goto out_put_node;
		}

		k3_cpufreq_domains[K3_CPUFREQ_X100].regulator = regulator;
	}
#endif

	ret = rt_mutex_init(&k3_cpufreq_lock, "k3cpufrq", RT_IPC_FLAG_PRIO);
	if (ret)
		goto out_put_node;

	k3_cpufreq_ready = RT_TRUE;

out_put_node:
	dtb_node_put(node);
	return ret;
}

const struct k3_cpufreq_opp *
k3_cpufreq_get_opps(int cluster, rt_size_t *count)
{
	if (count)
		*count = 0;

	if (cluster < 0 || cluster >= K3_CPUFREQ_CLUSTER_COUNT)
		return RT_NULL;

	if (count)
		*count = k3_cpufreq_domains[cluster].opp_count;

	return k3_cpufreq_domains[cluster].opps;
}

static const struct k3_cpufreq_opp *
k3_cpufreq_find_opp(int cluster, rt_uint64_t rate_hz)
{
	const struct k3_cpufreq_domain *domain;
	rt_size_t i;

	if (cluster < 0 || cluster >= K3_CPUFREQ_CLUSTER_COUNT)
		return RT_NULL;

	domain = &k3_cpufreq_domains[cluster];
	for (i = 0; i < domain->opp_count; i++) {
		if (domain->opps[i].rate_hz == rate_hz)
			return &domain->opps[i];
	}

	return RT_NULL;
}

rt_bool_t k3_cpufreq_rate_supported(int cluster, rt_uint64_t rate_hz)
{
	return k3_cpufreq_find_opp(cluster, rate_hz) != RT_NULL;
}

static int
k3_cpufreq_set_voltage(struct rt_regulator *regulator,
		       const struct k3_cpufreq_opp *opp)
{
#if defined(RT_USING_REGULATOR)
	int actual_uv;
	int ret;

	if (!rt_regulator_is_supported_voltage(regulator, opp->min_uv,
					       opp->max_uv))
		return -RT_EINVAL;

	ret = rt_regulator_set_voltage_triplet(regulator, opp->min_uv,
					       opp->target_uv,
					       opp->max_uv);
	if (ret)
		return ret;

	actual_uv = rt_regulator_get_voltage(regulator);
	if (actual_uv < (int)opp->min_uv || actual_uv > (int)opp->max_uv)
		return actual_uv < 0 ? actual_uv : -RT_EIO;

	return RT_EOK;
#else
	return -RT_ENOSYS;
#endif
}

static rt_uint64_t
k3_cpufreq_get_core_parent_rate(struct k3_cpufreq_domain *domain,
				int core_index, rt_uint32_t parent,
				rt_uint32_t reg)
{
	/*
	 * Rates for CPU mux sources 0 through 6. Source 4 is reserved, while
	 * source 7 is the programmable PLL path handled below.
	 */
	static const rt_uint64_t fixed_parent_rate[] = {
		819200000ULL,
		491520000ULL,
		614400000ULL,
		1000000000ULL,
		0,
		1228800000ULL,
		1500000000ULL,
	};
	struct clk_hw *pll_hw;
	int pll_index;

	if (parent < ARRAY_SIZE(fixed_parent_rate))
		return fixed_parent_rate[parent];
	if (parent != 7)
		return 0;

	/*
	 * Source 7 is the programmable PLL path. Core0 always uses the primary
	 * PLL; for core1, bit 13 selects primary PLL0 or secondary PLL1.
	 */
	pll_index = (core_index == 0 || (reg & BIT(13))) ? 0 : 1;
	pll_hw = __clk_get_hw(domain->pll[pll_index]);
	if (!pll_hw)
		return 0;

	return ccu_plla_ops.recalc_rate(pll_hw, 0);
}

static int
k3_cpufreq_read_core_state(struct k3_cpufreq_domain *domain, int index,
			   rt_uint64_t *rate_hz, rt_uint32_t *reg)
{
	struct clk_hw *hw;
	struct ccu_mix *core;
	rt_uint64_t parent_rate;
	rt_uint32_t value;
	rt_uint32_t parent;
	rt_uint32_t div;

	if (index < 0 || index >= 2 || !rate_hz || !reg)
		return -RT_EINVAL;

	hw = __clk_get_hw(domain->core[index]);
	if (!hw)
		return -RT_ERROR;

	core = hw_to_ccu_mix(hw);
	if (!core->common.base)
		return -RT_ERROR;

	/*
	 * Read the shared hardware register directly. Linux may have changed
	 * the mux/divider without updating the ESOS clock framework cache.
	 */
	value = readl(core->common.base + core->common.reg_ctrl);
	parent = value & 0x7;
	div = (value >> 3) & 0x7;
	parent_rate = k3_cpufreq_get_core_parent_rate(domain, index, parent,
						      value);

	*reg = value;
	if (!parent_rate) {
		*rate_hz = 0;
		return RT_EOK;
	}

	if (parent < CCU_DIV_VALID_SRC_MAX)
		*rate_hz = DIV_ROUND_UP_ULL(parent_rate, div + 1);
	else
		*rate_hz = parent_rate;

	return RT_EOK;
}

static int
k3_cpufreq_read_pll_state(struct k3_cpufreq_domain *domain, int index,
			  rt_uint64_t *rate_hz, rt_uint32_t regs[3],
			  rt_bool_t *locked)
{
	struct clk_hw *hw;
	struct ccu_plla *pll;

	if (index < 0 || index >= 2)
		return -RT_EINVAL;

	hw = __clk_get_hw(domain->pll[index]);
	if (!hw)
		return -RT_ERROR;

	pll = hw_to_ccu_plla(hw);
	if (!pll->common.base || !pll->pll.lock_base)
		return -RT_ERROR;

	/* Decode the live SWCR values rather than relying on the cached rate. */
	if (rate_hz)
		*rate_hz = ccu_plla_ops.recalc_rate(hw, 0);

	if (regs) {
		regs[0] = readl(pll->common.base + pll->common.reg_ctrl);
		regs[1] = readl(pll->common.base + pll->common.reg_sel);
		regs[2] = readl(pll->common.base + pll->common.reg_xtc);
	}

	if (locked)
		*locked = !!(readl((void *)pll->pll.lock_base +
				   pll->pll.reg_lock) &
			     pll->pll.lock_enable_bit);

	return RT_EOK;
}

static int k3_cpufreq_read_domain_status(struct k3_cpufreq_domain *domain,
					 struct k3_cpufreq_status *status)
{
#if defined(RT_USING_REGULATOR)
	int voltage_uv;
#endif
	int i;
	int ret;

	rt_memset(status, 0, sizeof(*status));

	for (i = 0; i < 2; i++) {
		ret = k3_cpufreq_read_core_state(domain, i,
						 &status->core_rate_hz[i],
						 &status->core_reg[i]);
		if (ret)
			return ret;

		ret = k3_cpufreq_read_pll_state(domain, i,
						&status->pll_rate_hz[i],
						status->pll_reg[i],
						&status->pll_locked[i]);
		if (ret)
			return ret;
	}

#if defined(RT_USING_REGULATOR)
	if (domain->voltage_required && domain->regulator) {
		voltage_uv = rt_regulator_get_voltage(domain->regulator);
		if (voltage_uv > 0 &&
		    voltage_uv != RT_REGULATOR_UVOLT_INVALID) {
			status->voltage_uv = voltage_uv;
			status->voltage_valid = RT_TRUE;
		}
	}
#endif

	return RT_EOK;
}

int k3_cpufreq_get_status(int cluster, struct k3_cpufreq_status *status)
{
	int ret;

	if (cluster < 0 || cluster >= K3_CPUFREQ_CLUSTER_COUNT || !status)
		return -RT_EINVAL;

	ret = k3_cpufreq_init();
	if (ret)
		return ret;

	ret = rt_mutex_take(&k3_cpufreq_lock, RT_WAITING_FOREVER);
	if (ret)
		return ret;

	ret = k3_cpufreq_read_domain_status(&k3_cpufreq_domains[cluster],
					    status);
	rt_mutex_release(&k3_cpufreq_lock);

	return ret;
}

static int
k3_cpufreq_wait_pll_lock(struct k3_cpufreq_domain *domain, int index)
{
	rt_bool_t locked;
	int elapsed;
	int ret;

	/* The PLL needs an initial stabilization delay before lock polling. */
	rt_hw_us_delay(K3_PLL_LOCK_STARTUP_US);

	for (elapsed = 0; elapsed <= K3_PLL_LOCK_TIMEOUT_US;
	     elapsed += K3_PLL_LOCK_DELAY_US) {
		ret = k3_cpufreq_read_pll_state(domain, index, RT_NULL,
						RT_NULL, &locked);
		if (ret)
			return ret;
		if (locked)
			return RT_EOK;
		if (elapsed < K3_PLL_LOCK_TIMEOUT_US)
			rt_hw_us_delay(K3_PLL_LOCK_DELAY_US);
	}

	return -RT_ETIMEOUT;
}

/*
 * Preselect PLL0 behind core[1]'s source-7 input. The core clock remains on
 * its current outer-mux source until its rate is changed separately.
 */
static int
k3_cpufreq_select_primary_pll_for_second_core(
	struct k3_cpufreq_domain *domain)
{
	struct clk_hw *parent_hw;
	struct clk_hw *hw;
	int ret;

	hw = __clk_get_hw(domain->pll_source);
	parent_hw = __clk_get_hw(domain->relock_parent);
	if (!hw || !parent_hw)
		return -RT_EINVAL;
	if (clk_hw_get_parent_by_index(hw, 1) != parent_hw)
		return -RT_EINVAL;

	/* Parent index 1 is PLL3_D1 for X100 and PLL5_D1 for A100. */
	ret = clk_hw_set_parent(hw, parent_hw);
	if (ret)
		return ret;

	/*
	 * Linux can change this shared mux behind the ESOS clock cache.
	 * Force the hardware write even if the cached parent already matches.
	 */
	ret = ccu_mix_ops.set_parent(hw, 1);
	if (ret)
		return ret;

	return ccu_mix_ops.get_parent(hw) == 1 ? RT_EOK : -RT_EIO;
}

static int
k3_cpufreq_set_and_verify_pll_rate(struct k3_cpufreq_domain *domain,
				   int index, rt_uint64_t rate_hz)
{
	rt_uint64_t actual_rate_hz;
	rt_uint64_t alternate_rate_hz;
	int ret;

	ret = clk_set_rate(domain->pll[index], rate_hz);
	if (ret)
		return ret;

	ret = k3_cpufreq_read_pll_state(domain, index, &actual_rate_hz,
					RT_NULL, RT_NULL);
	if (ret)
		return ret;

	if (actual_rate_hz != rate_hz) {
		/*
		 * Linux may have changed the PLL behind the ESOS clock cache.
		 * Moving through another valid table entry guarantees that the
		 * final clk_set_rate() cannot be skipped as a cached no-op.
		 */
		alternate_rate_hz = rate_hz == K3_CPUFREQ_PLL_MIN_HZ ?
			K3_CPUFREQ_PLL_MIN_HZ + K3_CPUFREQ_PLL_STEP_HZ :
			K3_CPUFREQ_PLL_MIN_HZ;

		ret = clk_set_rate(domain->pll[index], alternate_rate_hz);
		if (ret)
			return ret;

		ret = clk_set_rate(domain->pll[index], rate_hz);
		if (ret)
			return ret;
	}

	ret = k3_cpufreq_read_pll_state(domain, index, &actual_rate_hz,
					RT_NULL, RT_NULL);
	if (ret)
		return ret;

	return actual_rate_hz == rate_hz ? RT_EOK : -RT_EIO;
}

static int
k3_cpufreq_set_and_verify_core_rate(struct k3_cpufreq_domain *domain,
				    int index, rt_uint64_t rate_hz)
{
	rt_uint64_t actual_rate_hz;
	rt_uint64_t alternate_rate_hz;
	rt_uint32_t reg;
	int ret;

	ret = clk_set_rate(domain->core[index], rate_hz);
	if (ret)
		return ret;

	ret = k3_cpufreq_read_core_state(domain, index, &actual_rate_hz, &reg);
	if (ret)
		return ret;
	if (actual_rate_hz == rate_hz)
		return RT_EOK;

	/*
	 * If the framework cache hid the first request, move through another
	 * valid rate so the final transition must reach the hardware.
	 */
	alternate_rate_hz = rate_hz == K3_CPUFREQ_STABLE_HZ ?
		K3_CPUFREQ_LOW_HZ : K3_CPUFREQ_STABLE_HZ;

	ret = clk_set_rate(domain->core[index], alternate_rate_hz);
	if (ret)
		return ret;
	ret = clk_set_rate(domain->core[index], rate_hz);
	if (ret)
		return ret;

	ret = k3_cpufreq_read_core_state(domain, index, &actual_rate_hz, &reg);
	if (ret)
		return ret;

	return actual_rate_hz == rate_hz ? RT_EOK : -RT_EIO;
}

int k3_cpufreq_set_rate(int cluster, rt_uint64_t rate_hz)
{
	const struct k3_cpufreq_opp *opp;
	struct k3_cpufreq_domain *domain;
	struct k3_cpufreq_status status;
	struct rt_regulator *regulator = RT_NULL;
	rt_bool_t relock_pll_held = RT_FALSE;
	int current_uv = 0;
	int ret;
	int i;

	opp = k3_cpufreq_find_opp(cluster, rate_hz);
	if (!opp)
		return -RT_EINVAL;

	ret = k3_cpufreq_init();
	if (ret)
		return ret;

	domain = &k3_cpufreq_domains[cluster];
	ret = rt_mutex_take(&k3_cpufreq_lock, RT_WAITING_FOREVER);
	if (ret)
		return ret;

	ret = k3_cpufreq_read_domain_status(domain, &status);
	if (ret)
		goto out;
	if (!status.core_rate_hz[0] || !status.core_rate_hz[1]) {
		ret = -RT_EIO;
		goto out;
	}

	if (domain->voltage_required) {
#if defined(RT_USING_REGULATOR)
		regulator = domain->regulator;
		if (!regulator) {
			ret = -RT_ENOSYS;
			goto out;
		}

		current_uv = rt_regulator_get_voltage(regulator);
		if (current_uv <= 0 ||
		    current_uv == RT_REGULATOR_UVOLT_INVALID) {
			ret = current_uv < 0 ? current_uv : -RT_EIO;
			goto out;
		}

		if ((rt_uint32_t)current_uv < opp->min_uv) {
			ret = k3_cpufreq_set_voltage(regulator, opp);
			if (ret)
				goto out;
		}
#else
		ret = -RT_ENOSYS;
		goto out;
#endif
	}

	if (status.core_rate_hz[0] == rate_hz &&
	    status.core_rate_hz[1] == rate_hz) {
		ret = RT_EOK;
		goto lower_voltage;
	}

	if (rate_hz > K3_CPUFREQ_TURBO0_HZ) {
		/* Never reprogram a PLL while either core is still using it. */
		if (status.core_rate_hz[0] > K3_CPUFREQ_TURBO0_HZ ||
		    status.core_rate_hz[1] > K3_CPUFREQ_TURBO0_HZ) {
			for (i = 0; i < 2; i++) {
				ret = k3_cpufreq_set_and_verify_core_rate(
					domain, i, K3_CPUFREQ_STABLE_HZ);
				if (ret)
					goto out;
			}
		}

		for (i = 0; i < 2; i++) {
			ret = k3_cpufreq_set_and_verify_pll_rate(domain, i,
								 rate_hz);
			if (ret)
				goto out;
		}

		/*
		 * Keep the primary PLL enabled while switching the domain back
		 * from the stable clock to the newly programmed PLL path.
		 */
		ret = clk_prepare_enable(domain->pll[0]);
		if (ret)
			goto out;
		relock_pll_held = RT_TRUE;

		ret = k3_cpufreq_wait_pll_lock(domain, 0);
		if (ret)
			goto out;
	}

	ret = k3_cpufreq_select_primary_pll_for_second_core(domain);
	if (ret)
		goto out;

	for (i = 0; i < 2; i++) {
		ret = k3_cpufreq_set_and_verify_core_rate(domain, i, rate_hz);
		if (ret)
			goto out;
	}

	ret = k3_cpufreq_read_domain_status(domain, &status);
	if (ret)
		goto out;
	if (status.core_rate_hz[0] != rate_hz ||
	    status.core_rate_hz[1] != rate_hz) {
		ret = -RT_EIO;
		goto out;
	}

lower_voltage:
	/* Frequency is already stable here, so it is safe to reduce voltage. */
	if (domain->voltage_required &&
	    (rt_uint32_t)current_uv > opp->max_uv)
		ret = k3_cpufreq_set_voltage(regulator, opp);

out:
	if (relock_pll_held)
		clk_disable_unprepare(domain->pll[0]);
	rt_mutex_release(&k3_cpufreq_lock);
	return ret;
}
