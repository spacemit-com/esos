/*
 * Copyright (c) 2022-2025, Spacemit
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rthw.h>
#include <rtthread.h>
#include <dtb_head.h>
#include <dtb_node.h>
#include <libfdt.h>
#include <rtdevice.h>
#include <spacemit_sdk_soc.h>
#include <register_defination.h>
#ifdef BSP_USING_RPMSG_SERIAL
#include "drivers/uart/rpmsg_serial.h"
#endif
#ifdef RT_USING_ARMSCP_MODULE
#include <fwk_arch.h>
#endif

extern unsigned char __bss_end__[];

#if defined(RT_USING_CLK) && defined(RT_USING_MUTEX)
struct rt_mutex clk_prepare_mutex;
struct rt_mutex of_clk_mutex;
struct rt_mutex clocks_mutex;

struct rt_spinlock enable_lock;

extern int of_fixed_clk_setup(void);
extern int spacemit_ccu_init(void);
#endif

#ifdef RT_USING_RADIX_TREE
extern void radix_tree_init_maxindex(void);
#endif

#if defined(RT_USING_PIN) && defined(RT_USING_MUTEX)
struct rt_mutex pinctrldev_list_mutex;
struct rt_mutex pinctrl_list_mutex;
struct rt_mutex pinctrl_maps_mutex;
extern int spacemit_pcs_init(void);
#endif

#if defined(RT_USING_GPIO)
struct rt_spinlock gpio_lock;
extern int spacemit_gpio_init(void);
#endif

#if defined(RT_USING_LIBRPMI)
struct rt_mutex rpmi_hsm_mtx;
struct rt_mutex rpmi_clk_mtx;
struct rt_mutex rpmi_voltage_mtx;
struct rt_mutex rpmi_device_power_mtx;
struct rt_mutex rpmi_rtc_mtx;
struct rt_mutex rpmi_pwrkey_mtx;
struct rt_mutex rpmi_sysreset_mtx;
struct rt_mutex rpmi_msi_mtx;
struct rt_mutex rpmi_cppc_mtx;
#endif

extern unsigned long __irf_start[];

void rt_hw_us_delay(rt_uint32_t us)
{
	rt_uint64_t _start;
	rt_uint64_t _delte;

	_start = SysTimer_GetLoadValue();

	_delte = (rt_uint64_t)us * (SOC_TIMER_FREQ) / 1000000;

	while ((SysTimer_GetLoadValue() - _start) < _delte)
		asm volatile ("nop");
}

static void rt_hw_core_frequency_set(void)
{
	struct clk *cpu_clk, *apb_clk, *axi_clk, *rcpu_clk;
	unsigned int cpu_frequency;
	unsigned int apb_frequency;
	unsigned int axi_frequency;
	unsigned int rcpu_frequency;
	struct dtb_node *dtb_head_node = get_dtb_node_head();
	struct dtb_node *cpus = dtb_node_get_dtb_node_by_path(dtb_head_node, "/cpus/cpu@0");

	dtb_node_read_u32(cpus, "cpu_frequency", &cpu_frequency);

	cpu_clk = of_clk_get(cpus, 0);
	if (IS_ERR(cpu_clk))
		return;

	/* set the cpu clk */
	clk_prepare_enable(cpu_clk);
	clk_set_rate(cpu_clk, cpu_frequency);

	/* set the bus & axi clk */
	apb_clk = of_clk_get(cpus, 1);
	if (IS_ERR(apb_clk))
		return;

	axi_clk = of_clk_get(cpus, 2);
	if (IS_ERR(axi_clk))
		return;

	rcpu_clk = of_clk_get(cpus, 3);
	if (IS_ERR(rcpu_clk))
		return;

	/* get the cpu_frequency */
	dtb_node_read_u32(cpus, "apb_frequency", &apb_frequency);
	dtb_node_read_u32(cpus, "axi_frequency", &axi_frequency);
	dtb_node_read_u32(cpus, "rcpu_frequency", &rcpu_frequency);

	clk_prepare_enable(cpu_clk);
	clk_prepare_enable(apb_clk);
	clk_prepare_enable(axi_clk);
	clk_prepare_enable(rcpu_clk);


	clk_set_rate(rcpu_clk, rcpu_frequency);
	clk_set_rate(axi_clk, axi_frequency);
	clk_set_rate(apb_clk, apb_frequency);
}

/**
 * This function will initial smart-evb board.
 */
/*
 * Multi power-scheme support: SPL detects the pmic type from the TLV (EEPROM)
 * and writes it into /chosen/spacemit,pmic-type of this DTB. Before the DTB is
 * parsed, rewrite the x100/a100 regulator nodes' compatible + slave_addr so the
 * regulator driver binds the matching scheme, without a per-scheme board rev.
 */
struct pmic_scheme_map {
	const char *pmic_type;
	const char *x100_compatible;
	const char *a100_compatible;
	rt_uint32_t x100_addr;
	rt_uint32_t a100_addr;
};

static const struct pmic_scheme_map pmic_scheme_maps[] = {
	{ "au4562",       "regulator-au4562-1",       "regulator-au4562-2",       0x75, 0x75 },
	{ "au4562_2p0",   "regulator-au4562-2p0-1",   "regulator-au4562-2p0-2",   0x75, 0x75 },
	{ "spm-p3",       "regulator-p3-1",           "regulator-p3-2",           0x61, 0x61 },
};

static void fixup_pmic_scheme(void *fdt)
{
	const char *type;
	const struct pmic_scheme_map *map = RT_NULL;
	int chosen, aliases, i;

	chosen = fdt_path_offset(fdt, "/chosen");
	if (chosen < 0)
		return;

	type = fdt_getprop(fdt, chosen, "spacemit,pmic-type", RT_NULL);
	if (!type)
		return;

	for (i = 0; i < sizeof(pmic_scheme_maps) / sizeof(pmic_scheme_maps[0]); ++i) {
		if (!rt_strcmp(type, pmic_scheme_maps[i].pmic_type)) {
			map = &pmic_scheme_maps[i];
			break;
		}
	}
	if (!map) {
		rt_kprintf("pmic: unknown type %s, keep default\n", type);
		return;
	}

	/*
	 * Resolve the x100/a100 voltage-rail nodes from /aliases rather than
	 * hardcoding node names: au4562 uses adcdc1/adcdc2 while other schemes
	 * use edcdc1/edcdc2. dynamic0 = x100, dynamic17 = a100 (a100 may be
	 * absent on some boards).
	 */
	{
		static const struct {
			const char *alias;
			int is_x100;
		} rails[2] = {
			{ "regulator-dynamic0",  1 }, /* x100 */
			{ "regulator-dynamic17", 0 }, /* a100 */
		};

		aliases = fdt_path_offset(fdt, "/aliases");
		if (aliases < 0) {
			rt_kprintf("pmic: no /aliases, skip scheme fixup\n");
			return;
		}

		for (i = 0; i < 2; ++i) {
			const rt_uint32_t *ph;
			int len = 0, node;
			const char *compat;
			rt_uint32_t addr;

			ph = fdt_getprop(fdt, aliases, rails[i].alias, &len);
			if (!ph || len != sizeof(*ph))
				continue;	/* rail not present on this board */

			node = fdt_node_offset_by_phandle(fdt, fdt32_to_cpu(*ph));
			if (node < 0) {
				rt_kprintf("pmic: %s phandle unresolved\n", rails[i].alias);
				continue;
			}

			compat = rails[i].is_x100 ? map->x100_compatible : map->a100_compatible;
			addr   = rails[i].is_x100 ? map->x100_addr       : map->a100_addr;

			fdt_setprop_string(fdt, node, "compatible", compat);
			fdt_setprop_inplace_u32(fdt, node, "slave_addr", addr);
			rt_kprintf("pmic: %s -> %s @0x%x\n", rails[i].alias, compat, addr);
		}
	}
}

void rt_hw_board_init(void)
{
#ifdef RT_USING_HEAP
    rt_system_heap_init((void *)RT_HEAP_START, (void *)RT_HEAP_END);
#endif

#ifdef SOC_SPACEMIT_K1_X
    device_tree_setup((void *)__irf_start);
#else
    void *dtb_base = RT_NULL;
    int offset = 0;
    const void *board_property = RT_NULL;
    const void *cpu_property = RT_NULL;

    for (dtb_base = (void *)DTB_TABLE_BASE_ADDR;;dtb_base += (unsigned long)DTB_TABLE_STEP) {
	  if (fdt_check_header(dtb_base))
		  continue;
	  offset = fdt_path_offset(dtb_base, "/");
	  board_property = fdt_getprop_namelen(dtb_base, offset, "model", rt_strlen("model"), RT_NULL);
	  if (board_property) {
                offset = fdt_path_offset(dtb_base, "/cpus/cpu@0");
		cpu_property = fdt_getprop_namelen(dtb_base, offset, "reg", rt_strlen("reg"), RT_NULL);
		if (rt_strcmp(board_property, (char *)AR_DATA_INTERACTION_BASE) == 0) {
			if (read_csr(mhartid) == fdt32_to_cpu(*(unsigned int *)cpu_property)) {
                                fixup_pmic_scheme((void *)dtb_base);
                                device_tree_setup((void *)dtb_base);
				break;
			}
		}
	  }
    }
#endif

#ifdef RT_USING_RADIX_TREE
    radix_tree_init_maxindex();
#endif

#if defined(RT_USING_CLK) && defined(RT_USING_MUTEX)
    rt_mutex_init(&clk_prepare_mutex, "clk_prepare_mutex", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&of_clk_mutex, "of_clk_mutex", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&clocks_mutex, "clk_mutex", RT_IPC_FLAG_PRIO);

    rt_spin_lock_init(&enable_lock);

    of_fixed_clk_setup();
    spacemit_ccu_init();

    rt_hw_core_frequency_set();
#endif


#if defined(RT_USING_PIN) && defined(RT_USING_MUTEX)
    rt_mutex_init(&pinctrldev_list_mutex, "gpindev_mut", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&pinctrl_list_mutex, "gpin_mut", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&pinctrl_maps_mutex, "gpin_maps", RT_IPC_FLAG_PRIO);
    spacemit_pcs_init();
#endif

#if defined(RT_USING_GPIO)
    rt_spin_lock_init(&gpio_lock);
    spacemit_gpio_init();
#endif

#if defined(RT_USING_LIBRPMI)
    rt_mutex_init(&rpmi_hsm_mtx, "rpmi_hsm_mtx", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&rpmi_clk_mtx, "rpmi_clk_mtx", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&rpmi_voltage_mtx, "rpmi_vol_mtx", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&rpmi_device_power_mtx, "rpmi_pm_mtx", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&rpmi_rtc_mtx, "rpmi_rtc_mtx", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&rpmi_pwrkey_mtx, "rpmi_pwrkey_mtx", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&rpmi_sysreset_mtx, "rpmi_sysreset_mtx", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&rpmi_msi_mtx, "rpmi_msi_mtx", RT_IPC_FLAG_PRIO);
    rt_mutex_init(&rpmi_cppc_mtx, "rpmi_cppc_mtx", RT_IPC_FLAG_PRIO);
#endif
    /* uart must be initialize here */
#ifdef RT_USING_COMPONENTS_INIT
    rt_components_board_init();
#endif

#if defined(RT_USING_CONSOLE) && defined(RT_USING_DEVICE)
#ifdef BSP_USING_RPMSG_SERIAL
    /* console/msh run over the rpmsg virtual serial instead of the UART */
    rt_console_set_device(RT_RPMSG_SERIAL_NAME);
#else
    rt_console_set_device(RT_CONSOLE_DEVICE_NAME);
#endif
#endif

#ifdef RT_USING_ARMSCP_MODULE
    /* this framework will enable the tick timer */
    fwk_arch_init();
#endif
}

/*@}*/
