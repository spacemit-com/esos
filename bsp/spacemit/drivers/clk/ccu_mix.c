/*
 * Copyright (c) 2022-2025, Spacemit
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rthw.h>
#include "ccu_mix.h"

#define TIMEOUT_LIMIT (20000) /* max timeout 10000us */
static int twsi8_reg_val = 0x04;
const char * tswi8_clk_name = "twsi8_clk";

static void ccu_mix_disable(struct clk_hw *hw)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	struct ccu_gate_config *gate = mix->gate;
	rt_uint64_t rate;
	rt_uint32_t tmp;
	rt_uint64_t flags;

	if (!gate)
		return;

	if (!rt_strcmp(common->name, tswi8_clk_name)){
		twsi8_reg_val &= ~gate->gate_mask;;
		twsi8_reg_val |= gate->val_disable;
		tmp = twsi8_reg_val;
		if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
			|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
			writel(tmp, common->base + common->reg_sel);
		else
			writel(tmp, common->base + common->reg_ctrl);
		return;
	}

	flags = rt_spin_lock_irqsave(&common->lock);

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		tmp = readl(common->base + common->reg_sel);
	else
		tmp = readl(common->base + common->reg_ctrl);

	tmp &= ~gate->gate_mask;
	tmp |= gate->val_disable;

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		writel(tmp, common->base + common->reg_sel);
	else
		writel(tmp, common->base + common->reg_ctrl);

	rt_spin_unlock_irqrestore(&common->lock, flags);

	if (gate->flags & SPACEMIT_CLK_GATE_NEED_DELAY) {
		rate = clk_hw_get_rate(&common->hw);

		if (rate == 0)
			rt_kprintf("clock rate of %s is 0.\n", clk_hw_get_name(&common->hw));
		else {
			/* Need delay 2M cycles, translate to ms */
			rt_hw_us_delay(DIV_ROUND_UP(2000000, rate));
		}
	}

	return;
}

static int ccu_mix_enable(struct clk_hw *hw)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	struct ccu_gate_config *gate = mix->gate;
	rt_uint64_t rate;
	rt_uint32_t tmp;
	rt_uint32_t val = 0;
	int timeout_power = 1;
	rt_uint64_t flags;

	if (!gate)
		return 0;

	if (!rt_strcmp(common->name, tswi8_clk_name)){
		twsi8_reg_val &= ~gate->gate_mask;;
		twsi8_reg_val |= gate->val_enable;
		tmp = twsi8_reg_val;
		if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
			|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
			writel(tmp, common->base + common->reg_sel);
		else
			writel(tmp, common->base + common->reg_ctrl);
		return 0;
	}

	flags = rt_spin_lock_irqsave(&common->lock);

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		tmp = readl(common->base + common->reg_sel);
	else
		tmp = readl(common->base + common->reg_ctrl);

	tmp &= ~gate->gate_mask;
	tmp |= gate->val_enable;

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		writel(tmp, common->base + common->reg_sel);
	else
		writel(tmp, common->base + common->reg_ctrl);

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		val = readl(common->base + common->reg_sel);
	else
		val = readl(common->base + common->reg_ctrl);

	rt_spin_unlock_irqrestore(&common->lock, flags);

	while ((val & gate->gate_mask) != gate->val_enable && (timeout_power < TIMEOUT_LIMIT)) {

		rt_hw_us_delay(timeout_power);

		if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
			val = readl(common->base + common->reg_sel);
		else
			val = readl(common->base + common->reg_ctrl);
		timeout_power *= 10;
	}

	if (timeout_power > 1) {
		if (val == tmp)
			rt_kprintf("write clk_gate %s timeout occur, read pass after %d us delay\n",
			clk_hw_get_name(&common->hw), timeout_power);
		else
			rt_kprintf("write clk_gate  %s timeout after %d us!\n", clk_hw_get_name(&common->hw), timeout_power);
	}

	if (gate->flags & SPACEMIT_CLK_GATE_NEED_DELAY) {
		rate = clk_hw_get_rate(&common->hw);

		if (rate == 0)
			rt_kprintf("clock rate of %s is 0.\n", clk_hw_get_name(&common->hw));
		else {
			rt_hw_us_delay(DIV_ROUND_UP(2000000, rate));
		}
	}

	return 0;
}

static int ccu_mix_is_enabled(struct clk_hw *hw)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	struct ccu_gate_config *gate = mix->gate;
	rt_uint32_t tmp;
	rt_uint64_t flags;

	if (!gate)
		return 1;

	if (!rt_strcmp(common->name, tswi8_clk_name)){
		return (twsi8_reg_val & gate->gate_mask) == gate->val_enable;
	}

	flags = rt_spin_lock_irqsave(&common->lock);

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		tmp = readl(common->base + common->reg_sel);
	else
		tmp = readl(common->base + common->reg_ctrl);

	rt_spin_unlock_irqrestore(&common->lock, flags);

	return (tmp & gate->gate_mask) == gate->val_enable;
}

static rt_uint64_t ccu_mix_recalc_rate(struct clk_hw *hw,
					rt_uint64_t parent_rate)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	struct ccu_div_config *div = mix->div;
	rt_uint64_t val;
	rt_uint32_t reg;

	if (!div){
		if (mix->factor)
			return parent_rate * mix->factor->mul / mix->factor->div;
		else
		    return parent_rate;
	}

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		reg = readl(common->base + common->reg_sel);
	else
		reg = readl(common->base + common->reg_ctrl);

	/*
	 * For dividers valid only on the first four sources, a selected source
	 * index >= CCU_DIV_VALID_SRC_MAX runs undivided: report the parent rate.
	 */
	if ((div->flags & CCU_DIV_VALID_FIRST4_SRC_FLAG) && mix->mux) {
		rt_uint32_t parent_id = (reg >> mix->mux->shift) &
					((1 << mix->mux->width) - 1);

		if (parent_id >= CCU_DIV_VALID_SRC_MAX)
			return parent_rate;
	}

	val = reg >> div->shift;
	val &= (1 << div->width) - 1;

	val = divider_recalc_rate(hw, parent_rate, val, div->table,
				  div->flags, div->width);

	return val;
}


static int ccu_mix_trigger_fc(struct clk_hw *hw)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	rt_uint64_t val = 0;

	int ret = 0, timeout = 50;

	if (common->reg_type == CLK_DIV_TYPE_1REG_FC_V2
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4
		|| common->reg_type == CLK_DIV_TYPE_1REG_FC_DIV_V5
		|| common->reg_type == CLK_DIV_TYPE_1REG_FC_MUX_V6) {

		timeout = 50;
		val = readl(common->base + common->reg_ctrl);
		val |= common->fc;
		writel(val, common->base + common->reg_ctrl);

		do {
			val = readl(common->base + common->reg_ctrl);
			timeout--;
			if (!(val & (common->fc)))
				break;
		} while (timeout);

		if (timeout == 0) {
			timeout = 5000;
			do {
				val = readl(common->base + common->reg_ctrl);
				timeout--;
				if (!(val & (common->fc)))
					break;
			} while (timeout);
			if (timeout != 0) {
				ret = 0;

			} else {
				ret = -1;
			}
		}
	}

	return ret;

}

static long ccu_mix_round_rate(struct clk_hw *hw, rt_uint64_t rate,
				rt_uint64_t *prate)
{
	return rate;
}

rt_uint64_t ccu_mix_calc_best_rate(struct clk_hw *hw, rt_uint64_t rate, rt_uint32_t *mux_val, rt_uint32_t *div_val)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	struct ccu_div_config *div = mix->div? mix->div: NULL;
	struct clk_hw *parent;
	rt_uint64_t parent_rate = 0, best_rate = 0;
	rt_uint32_t i, j, div_max;

	for (i = 0; i < common->num_parents; i++) {

		parent = clk_hw_get_parent_by_index(hw, i);
		if (!parent)
			continue;
		parent_rate = clk_get_rate(clk_hw_get_clk(parent, common->name));

		if (div) {
			div_max = 1 << div->width;
			/*
			 * 4-bit dividers in the PMUAP base reject divisor 0xF,
			 * so the largest usable divisor is (2^width - 1).
			 */
			if (div->flags & CCU_DIV_4BIT_NO_0F_FLAG)
				div_max -= 1;
			/*
			 * Some PMUAP dividers are only valid for the first four
			 * clock sources; later sources must run undivided.
			 */
			if ((div->flags & CCU_DIV_VALID_FIRST4_SRC_FLAG)
			    && i >= CCU_DIV_VALID_SRC_MAX)
				div_max = 1;
		}
		else
			div_max = 1;

		for(j = 1; j <= div_max; j++){
			if(abs(parent_rate/j - rate) < abs(best_rate - rate)){
				best_rate = DIV_ROUND_UP_ULL(parent_rate, j);
				*mux_val = i;
				*div_val = j - 1;
			}
		}
	}

	return best_rate;
}

static int ccu_mix_determine_rate(struct clk_hw *hw, struct clk_rate_request *req)
{
	return 0;
}

static int ccu_mix_set_rate(struct clk_hw *hw, rt_uint64_t rate,
			   rt_uint64_t parent_rate)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	struct ccu_div_config *div = mix->div? mix->div: NULL;
	struct ccu_mux_config *mux = mix->mux? mix->mux: NULL;
	rt_uint64_t flags;
	rt_uint32_t cur_mux, cur_div, mux_val = 0, div_val = 0;
	rt_uint32_t reg = 0;
	int ret = 0;

	if(!div && !mux){
		return 0;
	}

	ccu_mix_calc_best_rate(hw, rate, &mux_val, &div_val);
	if (!rt_strcmp(common->name, tswi8_clk_name)){
		if(mux){
		cur_mux = twsi8_reg_val >> mux->shift;
		cur_mux &= (1 << mux->width) - 1;
		if(cur_mux != mux_val)
			clk_hw_set_parent(hw, clk_hw_get_parent_by_index(hw, mux_val));
		}
		return 0;
	}
	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		reg = readl(common->base + common->reg_sel);
	else
		reg = readl(common->base + common->reg_ctrl);

	if(mux){
		cur_mux = reg >> mux->shift;
		cur_mux &= (1 << mux->width) - 1;
		if(cur_mux != mux_val)
			clk_hw_set_parent(hw, clk_hw_get_parent_by_index(hw, mux_val));
	}
	if(div){
		cur_div = reg >> div->shift;
		cur_div &= (1 << div->width) - 1;
		if(cur_div == div_val)
			return 0;
	}else{
		return 0;
	}

	flags = rt_spin_lock_irqsave(&common->lock);
	
	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		reg = readl(common->base + common->reg_sel);
	else
		reg = readl(common->base + common->reg_ctrl);

	reg &= ~RT_GENMASK(div->width + div->shift - 1, div->shift);


	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		writel(reg | (div_val << div->shift),
	       common->base + common->reg_sel);
	else
		writel(reg | (div_val << div->shift),
	       common->base + common->reg_ctrl);

	if (common->reg_type == CLK_DIV_TYPE_1REG_FC_V2
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4
		|| common->reg_type == CLK_DIV_TYPE_1REG_FC_DIV_V5) {

		ret = ccu_mix_trigger_fc(hw);
	}

	rt_spin_unlock_irqrestore(&common->lock, flags);

	if(ret)
		rt_kprintf("%s of %s timeout\n", __func__, clk_hw_get_name(&common->hw));

	return 0;
}

static unsigned char ccu_mix_get_parent(struct clk_hw *hw)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	struct ccu_mux_config *mux = mix->mux;
	rt_uint32_t reg;
	unsigned char parent;

	if(!mux)
		return 0;

	if (!rt_strcmp(common->name, tswi8_clk_name)){
		parent = twsi8_reg_val >> mux->shift;
		parent &= (1 << mux->width) - 1;
		return parent;
	}

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		reg = readl(common->base + common->reg_sel);
	else
		reg = readl(common->base + common->reg_ctrl);

	parent = reg >> mux->shift;
	parent &= (1 << mux->width) - 1;

	if (mux->table) {
		int num_parents = clk_hw_get_num_parents(&common->hw);
		int i;

		for (i = 0; i < num_parents; i++)
			if (mux->table[i] == parent)
				return i;
	}
	return parent;
}

static int ccu_mix_set_parent(struct clk_hw *hw, unsigned char index)
{
	struct ccu_mix *mix = hw_to_ccu_mix(hw);
	struct ccu_common * common = &mix->common;
	struct ccu_mux_config *mux = mix->mux;
	rt_uint32_t reg = 0;
	rt_uint64_t flags;
	int ret = 0;

	if(!mux)
		return 0;

	if (mux->table)
		index = mux->table[index];

	if (!rt_strcmp(common->name, tswi8_clk_name)){
		twsi8_reg_val &= ~RT_GENMASK(mux->width + mux->shift - 1, mux->shift);
		twsi8_reg_val |= (index << mux->shift);
		reg = twsi8_reg_val;
		if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
			|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
			writel(reg, common->base + common->reg_sel);
		else
			writel(reg, common->base + common->reg_ctrl);
		return 0;
	}

	flags = rt_spin_lock_irqsave(&common->lock);

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		reg = readl(common->base + common->reg_sel);
	else
		reg = readl(common->base + common->reg_ctrl);

	reg &= ~RT_GENMASK(mux->width + mux->shift - 1, mux->shift);

	if (common->reg_type == CLK_DIV_TYPE_2REG_NOFC_V3
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4)
		writel(reg | (index << mux->shift), common->base + common->reg_sel);
	else
		writel(reg | (index << mux->shift), common->base + common->reg_ctrl);

	if (common->reg_type == CLK_DIV_TYPE_1REG_FC_V2
		|| common->reg_type == CLK_DIV_TYPE_2REG_FC_V4
		|| common->reg_type == CLK_DIV_TYPE_1REG_FC_MUX_V6) {

		ret = ccu_mix_trigger_fc(hw);
	}

	rt_spin_unlock_irqrestore(&common->lock, flags);

	if(ret)
		rt_kprintf("%s of %s timeout\n", __func__, clk_hw_get_name(&common->hw));

	return 0;
}

const struct clk_ops ccu_mix_ops = {
	.disable	 = ccu_mix_disable,
	.enable		 = ccu_mix_enable,
	.is_enabled	 = ccu_mix_is_enabled,
	.get_parent	 = ccu_mix_get_parent,
	.set_parent	 = ccu_mix_set_parent,
	.determine_rate = ccu_mix_determine_rate,
	.round_rate  = ccu_mix_round_rate,
	.recalc_rate = ccu_mix_recalc_rate,
	.set_rate	 = ccu_mix_set_rate,
};
