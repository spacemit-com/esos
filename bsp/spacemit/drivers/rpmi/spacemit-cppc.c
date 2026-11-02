/*
 * Copyright (c) 2022-2026, Spacemit
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rthw.h>
#include <rtthread.h>
#include <rtservice.h>
#include <dtb_node.h>
#include "spacemit-rpmi.h"

static rt_list_t rpmi_cppc_list = RT_LIST_OBJECT_INIT(rpmi_cppc_list);
extern struct rt_mutex rpmi_cppc_mtx;

static rt_int32_t spacemit_rpmi_get_cppc_config(struct dtb_node *node,
						void *con, char *match)
{
	rt_int32_t ret = 0;
	struct spacemit_rpmi_config *c = (struct spacemit_rpmi_config *)con;
	struct spacemit_rpmi_cppc_config *config = &c->cppc_config;
	struct spacemit_rpmi_cppc_ops *pos = RT_NULL;

	config->node = node;

	rt_mutex_take(&rpmi_cppc_mtx, RT_WAITING_FOREVER);
	rt_list_for_each_entry(pos, &rpmi_cppc_list, list) {
		if (!rt_strcmp(pos->name, match))
			break;
	}
	rt_mutex_release(&rpmi_cppc_mtx);

	if (pos) {
		config->ops = pos->cppc_ops;
		ret = pos->init((void *)config);
	}

	return ret;
}

static enum rpmi_error spacemit_cppc_get_reg(void *priv, rpmi_uint32_t reg_id,
					     rpmi_uint32_t hart_index,
					     rpmi_uint64_t *val)
{
	struct spacemit_rpmi_cppc_config *config = priv;

	return config->ops->cppc_get_reg(priv, reg_id, hart_index, val);
}

static enum rpmi_error spacemit_cppc_set_reg(void *priv, rpmi_uint32_t reg_id,
					     rpmi_uint32_t hart_index,
					     rpmi_uint64_t val)
{
	struct spacemit_rpmi_cppc_config *config = priv;

	return config->ops->cppc_set_reg(priv, reg_id, hart_index, val);
}

static enum rpmi_error spacemit_cppc_update_perf(void *priv,
		rpmi_uint32_t hart_index, rpmi_uint32_t desired_perf)
{
	struct spacemit_rpmi_cppc_config *config = priv;

	return config->ops->cppc_update_perf(priv, hart_index, desired_perf);
}

static enum rpmi_error spacemit_cppc_get_current_freq(void *priv,
						      rpmi_uint32_t hart_index,
						      rpmi_uint64_t *current_freq_hz)
{
	struct spacemit_rpmi_cppc_config *config = priv;

	return config->ops->cppc_get_current_freq(priv, hart_index, current_freq_hz);
}

static const struct rpmi_cppc_regs *
spacemit_cppc_get_regs_per_hart(void *priv, rpmi_uint32_t hart_index)
{
	struct spacemit_rpmi_cppc_config *config = priv;

	if (config->ops->cppc_get_regs_per_hart)
		return config->ops->cppc_get_regs_per_hart(priv, hart_index);

	return config->regs;
}

static struct rpmi_cppc_platform_ops spacemit_cppc_ops = {
	.cppc_get_reg = spacemit_cppc_get_reg,
	.cppc_set_reg = spacemit_cppc_set_reg,
	.cppc_update_perf = spacemit_cppc_update_perf,
	.cppc_get_current_freq = spacemit_cppc_get_current_freq,
	.cppc_get_regs_per_hart = spacemit_cppc_get_regs_per_hart,
};

static rt_int32_t spacemit_rpmi_register_cppc_service(void *con,
						      struct rpmi_context *cntx)
{
	rt_int32_t ret;
	struct rpmi_service_group *group = NULL;
	struct spacemit_rpmi_config *c = (struct spacemit_rpmi_config *)con;
	struct spacemit_rpmi_cppc_config *config = &c->cppc_config;
	struct rpmi_hsm *hsm = c->hsm_config.hsm;

	if (!hsm) {
		rt_kprintf("cppc: hsm instance not available, hsm group must be enabled\n");
		return -RT_EINVAL;
	}

	if (!config->regs) {
		rt_kprintf("cppc: platform cppc register data missing\n");
		return -RT_EINVAL;
	}

	config->priv = hsm;
	group = rpmi_service_group_cppc_create(hsm, config->regs,
					       RPMI_CPPC_PASSIVE_MODE, NULL, 0, 0,
					       &spacemit_cppc_ops, config);
	if (!group) {
		rt_kprintf("Failed to create cppc service group\n");
		return -RT_EINVAL;
	}

	ret = rpmi_context_add_group(cntx, group);
	if (ret != RPMI_SUCCESS) {
		rt_kprintf("Failed to add cppc service group (ret=%d)\n", ret);
		return -RT_EINVAL;
	}

	return 0;
}

struct spacemit_rpmi_func rpmi_cppc_func = {
	.rmpi_get_configuration = spacemit_rpmi_get_cppc_config,
	.rpmi_register_service = spacemit_rpmi_register_cppc_service,
};

rt_int32_t spacemit_rpmi_cppc_register(rt_list_t *node)
{
	rt_mutex_take(&rpmi_cppc_mtx, RT_WAITING_FOREVER);
	rt_list_insert_after(&rpmi_cppc_list, node);
	rt_mutex_release(&rpmi_cppc_mtx);

	return 0;
}
