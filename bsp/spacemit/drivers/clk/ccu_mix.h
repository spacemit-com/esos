/*
 * Copyright (c) 2022-2025, Spacemit
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef _CCU_MIX_H_
#define _CCU_MIX_H_

#include <rtthread.h>
#include <rtdevice.h>
#include <riscv-ops.h>
#include "ccu-common.h"

#define SPACEMIT_CLK_GATE_NEED_DELAY BIT(0)

/*
 * ccu-private divider flags, carried in the same _flags word as the standard
 * CLK_* framework flags (bit ranges do not overlap: CLK_* use low bits,
 * CLK_DIVIDER_* use bits 0..7, these use the top bits). Ported from linux
 * drivers/clk/spacemit/ccu_common.h.
 */
/* The maximum divisor (0xF) is invalid to the 4-bit divider in PMUAP base */
#define CCU_DIV_4BIT_NO_0F_FLAG		BIT(30)
/* Some dividers in PMUAP are only valid for the first four clock sources */
#define CCU_DIV_VALID_FIRST4_SRC_FLAG	BIT(29)
#define CCU_DIV_VALID_SRC_MAX		4

struct ccu_gate_config {
	rt_uint32_t		gate_mask;
	rt_uint32_t		val_enable;
	rt_uint32_t		val_disable;
	rt_uint32_t		flags;
};

struct ccu_factor_config {
	rt_uint32_t		div;
	rt_uint32_t		mul;
};

struct ccu_mux_config {
	rt_uint8_t		shift;
	rt_uint8_t		width;
	const rt_uint8_t	*table;
	rt_uint32_t		flags;
};

struct ccu_div_config {
	rt_uint8_t		shift;
	rt_uint8_t		width;
	rt_uint32_t		max;
	rt_uint32_t		offset;
	rt_uint32_t		flags;
	struct clk_div_table	*table;
};

struct ccu_mix {
	struct ccu_gate_config		*gate;
	struct ccu_factor_config	*factor;
	struct ccu_div_config		*div;
	struct ccu_mux_config		*mux;
	struct ccu_common		common;
};

#define CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, _flags)	\
	(&(struct ccu_gate_config) {				\
		.gate_mask   = _gate_mask,			\
		.val_enable  = _val_enable,			\
		.val_disable = _val_disable,			\
		.flags	= _flags,				\
	})

#define CCU_FACTOR_INIT(_div, _mul)		\
	(&(struct ccu_factor_config) {		\
		.div = _div,			\
		.mul = _mul,			\
	})


#define CCU_MUX_INIT(_shift, _width, _table, _flags)	\
	(&(struct ccu_mux_config) {			\
		.shift	= _shift,			\
		.width	= _width,			\
		.table	= _table,			\
		.flags	= _flags,			\
	})

#define CCU_DIV_INIT(_shift, _width, _table, _flags)	\
	(&(struct ccu_div_config) {			\
		.shift	= _shift,			\
		.width	= _width,			\
		.flags	= _flags,			\
		.table	= _table,			\
	})

#define SPACEMIT_CCU_GATE(_struct, _name, _parent, _base_type, _reg,	\
			_gate_mask, _val_enable, _val_disable, _flags)	\
	struct ccu_mix _struct = {				\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	\
		.common = {					\
			.reg_ctrl = _reg,			\
			.base_type = _base_type,		\
			.name = _name,				\
			.num_parents = 1,			\
			.hw.init = CLK_HW_INIT(_name,		\
					       _parent,		\
					       &ccu_mix_ops,	\
					       _flags),		\
		}						\
	}
#define SPACEMIT_CCU_GATE_NO_PARENT(_struct, _name, _parent, _base_type, _reg,	\
				_gate_mask, _val_enable, _val_disable, _flags)	\
	struct ccu_mix _struct = {				\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	 \
		.common = { 					\
			.reg_ctrl = _reg, 			\
			.base_type = _base_type,		\
			.name = _name,				\
			.num_parents = 0,			\
			.hw.init = CLK_HW_INIT_NO_PARENT(_name,	\
							 &ccu_mix_ops,	\
							 _flags),	\
		}						\
	}

#define SPACEMIT_CCU_FACTOR(_struct, _name, _parent, _div, _mul)	\
	struct ccu_mix _struct = {				\
		.factor = CCU_FACTOR_INIT(_div, _mul),	 	\
		.common = { 					\
			.name = _name,				\
			.num_parents = 1,			\
			.hw.init = CLK_HW_INIT(_name,		\
					       _parent,		\
					       &ccu_mix_ops,	\
					       0),		\
		}						\
	}

#define SPACEMIT_CCU_MUX(_struct, _name, _parents, _base_type, _reg,	\
			 _shift, _width, _flags)		\
	struct ccu_mix _struct = {				\
		.mux = CCU_MUX_INIT(_shift, _width, NULL, 0),	 \
		.common = { 					\
			.reg_ctrl = _reg, 			\
			.base_type = _base_type,		\
			.name = _name,				\
			.parent_names = _parents,		\
			.num_parents = ARRAY_SIZE(_parents),	\
			.hw.init = CLK_HW_INIT_PARENTS(_name,	\
						       _parents,	\
						       &ccu_mix_ops,	\
						       _flags|CLK_GET_RATE_NOCACHE),	\
		}						\
	}

#define SPACEMIT_CCU_DIV(_struct, _name, _parent, _base_type, _reg,	\
			 _shift, _width, _flags)		\
	struct ccu_mix _struct = {				\
		.div = CCU_DIV_INIT(_shift, _width, NULL, _flags),	 \
		.common = { 					\
			.reg_ctrl = _reg, 			\
			.base_type = _base_type,		\
			.name = _name,				\
			.num_parents = 1,			\
			.hw.init = CLK_HW_INIT(_name,		\
					       _parent,		\
					       &ccu_mix_ops,	\
					       _flags|CLK_GET_RATE_NOCACHE),	\
		}						\
	}

#define SPACEMIT_CCU_GATE_FACTOR(_struct, _name, _parent, _base_type, _reg,	\
				 _gate_mask, _val_enable, _val_disable,	\
				 _div, _mul, _flags)		\
	struct ccu_mix _struct = {				\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	 \
		.factor = CCU_FACTOR_INIT(_div, _mul),	 	\
		.common = { 					\
			.reg_ctrl = _reg, 			\
			.base_type = _base_type,		\
			.name = _name,				\
			.num_parents = 1,			\
			.hw.init = CLK_HW_INIT(_name,		\
					       _parent,		\
					       &ccu_mix_ops,	\
					       _flags),		\
		}						\
	}


#define SPACEMIT_CCU_MUX_GATE(_struct, _name, _parents, _base_type, _reg,	\
			      _shift, _width, _gate_mask, _val_enable, _val_disable, _flags)	\
	struct ccu_mix _struct = {				\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	\
		.mux = CCU_MUX_INIT(_shift, _width, NULL, 0),	\
		.common = { 					\
			.reg_ctrl = _reg, 			\
			.base_type = _base_type,		\
			.name = _name,				\
			.parent_names = _parents,		\
			.num_parents = ARRAY_SIZE(_parents),	\
			.hw.init = CLK_HW_INIT_PARENTS(_name,	\
						       _parents,\
						       &ccu_mix_ops,	\
						       _flags|CLK_GET_RATE_NOCACHE),	\
		}						\
	}

#define SPACEMIT_CCU_DIV_GATE(_struct, _name, _parent, _base_type, _reg,	\
			      _shift, _width, _gate_mask, _val_enable, _val_disable, _flags)	\
	struct ccu_mix _struct = {				\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	\
		.div = CCU_DIV_INIT(_shift, _width, NULL, _flags),	\
		.common = { 					\
			.reg_ctrl = _reg, 			\
			.base_type = _base_type,		\
			.name = _name,				\
			.num_parents = 1,			\
			.hw.init = CLK_HW_INIT(_name,		\
					       _parent,		\
					       &ccu_mix_ops,	\
					      _flags|CLK_GET_RATE_NOCACHE),	\
		}						\
	}


#define SPACEMIT_CCU_DIV_MUX_GATE(_struct, _name, _parents, _base_type,		\
				  _reg_ctrl, _mshift, _mwidth, _muxshift,	\
				  _muxwidth, _gate_mask, _val_enable,		\
				  _val_disable, _flags)			\
	struct ccu_mix _struct = {					\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	\
		.div = CCU_DIV_INIT(_mshift, _mwidth, NULL, _flags),		\
		.mux = CCU_MUX_INIT(_muxshift, _muxwidth, NULL, 0),	\
		.common = {						\
			.reg_ctrl = _reg_ctrl,				\
			.base_type = _base_type,			\
			.name = _name,					\
			.parent_names = _parents,			\
			.num_parents = ARRAY_SIZE(_parents),		\
			.hw.init = CLK_HW_INIT_PARENTS(_name,		\
						       _parents,	\
						       &ccu_mix_ops,	\
						       _flags|CLK_GET_RATE_NOCACHE),	\
		},							\
	}

#define SPACEMIT_CCU_DIV2_FC_MUX_GATE(_struct, _name, _parents, _base_type,	\
				      _reg_ctrl, _reg_sel, _mshift, _mwidth,	\
				      _fc, _muxshift, _muxwidth, _gate_mask,	\
				      _val_enable, _val_disable, _flags)	\
	struct ccu_mix _struct = {					\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	\
		.div = CCU_DIV_INIT(_mshift, _mwidth, NULL, _flags),		\
		.mux = CCU_MUX_INIT(_muxshift, _muxwidth, NULL, 0),	\
		.common = { 					\
		    .reg_type = CLK_DIV_TYPE_2REG_FC_V4,	\
			.reg_ctrl = _reg_ctrl,			\
			.reg_sel = _reg_sel, 			\
			.fc = _fc,				\
			.base_type = _base_type,		\
			.name = _name,				\
			.parent_names = _parents,		\
			.num_parents = ARRAY_SIZE(_parents),	\
			.hw.init = CLK_HW_INIT_PARENTS(_name,	\
						       _parents,	\
						       &ccu_mix_ops,	\
						       _flags|CLK_GET_RATE_NOCACHE),	\
		},						\
	}


#define SPACEMIT_CCU_DIV_FC_MUX_GATE(_struct, _name, _parents, _base_type, _reg_ctrl,	\
				     _mshift, _mwidth, _fc, _muxshift, _muxwidth,	\
				     _gate_mask, _val_enable, _val_disable, _flags)	\
	struct ccu_mix _struct = {				\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	\
		.div = CCU_DIV_INIT(_mshift, _mwidth, NULL, _flags),	\
		.mux = CCU_MUX_INIT(_muxshift, _muxwidth, NULL, 0), \
		.common = { 					\
		    .reg_type = CLK_DIV_TYPE_1REG_FC_V2,	\
			.reg_ctrl = _reg_ctrl,			\
			.fc = _fc,				\
			.base_type = _base_type,		\
			.name = _name,				\
			.parent_names = _parents,		\
			.num_parents = ARRAY_SIZE(_parents),	\
			.hw.init = CLK_HW_INIT_PARENTS(_name,	\
						       _parents,	\
						       &ccu_mix_ops,	\
						       _flags|CLK_GET_RATE_NOCACHE),	\
		},						\
	}

#define SPACEMIT_CCU_DIV_MFC_MUX_GATE(_struct, _name, _parents, _base_type,	\
				      _reg_ctrl, _mshift, _mwidth, _fc,		\
				      _muxshift, _muxwidth, _gate_mask,		\
				      _val_enable, _val_disable, _flags)	\
		struct ccu_mix _struct = {					\
			.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	\
			.div = CCU_DIV_INIT(_mshift, _mwidth, NULL, _flags),		\
			.mux = CCU_MUX_INIT(_muxshift, _muxwidth, NULL, 0),	\
			.common = { 				\
				.reg_type = CLK_DIV_TYPE_1REG_FC_MUX_V6,	\
				.reg_ctrl = _reg_ctrl,		\
				.fc = _fc,			\
				.base_type = _base_type,	\
				.name = _name,			\
				.parent_names = _parents, 	\
				.num_parents = ARRAY_SIZE(_parents), 		\
				.hw.init = CLK_HW_INIT_PARENTS(_name,		\
							       _parents, 	\
							       &ccu_mix_ops,	\
							       _flags|CLK_GET_RATE_NOCACHE), 	\
			},					\
		}

#define SPACEMIT_CCU_DIV_FC(_struct, _name, _parent, _base_type,	\
				      _reg_ctrl, _mshift, _mwidth, _fc,		\
				      _flags)			\
	struct ccu_mix _struct = {				\
		.div = CCU_DIV_INIT(_mshift, _mwidth, NULL, _flags),	\
		.common = { 					\
			.reg_type = CLK_DIV_TYPE_1REG_FC_V2,	\
			.reg_ctrl = _reg_ctrl, 			\
			.fc = _fc,				\
			.base_type = _base_type,		\
			.name = _name,				\
			.num_parents = 1,			\
			.hw.init = CLK_HW_INIT(_name,		\
					       _parent,		\
					       &ccu_mix_ops,	\
					       _flags|CLK_GET_RATE_NOCACHE),		\
		},						\
	}

#define SPACEMIT_CCU_DIV_FC_WITH_GATE(_struct, _name, _parent, _base_type,	\
				      _reg_ctrl, _mshift, _mwidth, _fc,		\
				      _gate_mask, _val_enable, _val_disable,	\
				      _flags)			\
	struct ccu_mix _struct = {				\
		.gate = CCU_GATE_INIT(_gate_mask, _val_enable, _val_disable, 0),	\
		.div = CCU_DIV_INIT(_mshift, _mwidth, NULL, _flags),	\
		.common = { 					\
			.reg_type = CLK_DIV_TYPE_1REG_FC_V2,	\
			.reg_ctrl = _reg_ctrl, 			\
			.fc = _fc,				\
			.base_type = _base_type,		\
			.name = _name,				\
			.num_parents = 1,			\
			.hw.init = CLK_HW_INIT(_name,		\
					       _parent,		\
					       &ccu_mix_ops,	\
					       _flags|CLK_GET_RATE_NOCACHE),		\
		},						\
	}

#define SPACEMIT_CCU_DIV_MUX(_struct, _name, _parents, _base_type,	\
			     _reg_ctrl, _mshift, _mwidth, _muxshift,	\
			     _muxwidth, _flags)			\
	struct ccu_mix _struct = {				\
		.div = CCU_DIV_INIT(_mshift, _mwidth, NULL, _flags),	\
		.mux = CCU_MUX_INIT(_muxshift, _muxwidth, NULL, 0),	\
		.common = { 					\
			.reg_ctrl = _reg_ctrl,			\
			.base_type = _base_type,		\
			.name = _name,				\
			.parent_names = _parents,		\
			.num_parents = ARRAY_SIZE(_parents),	\
			.hw.init = CLK_HW_INIT_PARENTS(_name,	\
						       _parents,	\
						       &ccu_mix_ops,	\
						       _flags|CLK_GET_RATE_NOCACHE),	\
		},						\
	}

#define SPACEMIT_CCU_DIV_FC_MUX(_struct, _name, _parents, _base_type,	\
			        _reg_ctrl, _mshift, _mwidth, _fc,	\
                                _muxshift, _muxwidth, _flags)		\
	struct ccu_mix _struct = {					\
		.div = CCU_DIV_INIT(_mshift, _mwidth, NULL, _flags),		\
		.mux = CCU_MUX_INIT(_muxshift, _muxwidth, NULL, 0),	\
		.common = { 					\
			.reg_type = CLK_DIV_TYPE_1REG_FC_V2,	\
			.reg_ctrl = _reg_ctrl, 			\
			.fc = _fc,				\
			.base_type = _base_type,		\
			.name = _name,				\
			.parent_names = _parents,		\
			.num_parents = ARRAY_SIZE(_parents),	\
			.hw.init = CLK_HW_INIT_PARENTS(_name,	\
						       _parents,	\
						       &ccu_mix_ops,	\
						       _flags|CLK_GET_RATE_NOCACHE),	\
		},						\
	}

#define SPACEMIT_CCU_MUX_FC(_struct, _name, _parents, _base_type,	\
			    _reg_ctrl, _fc, _muxshift, _muxwidth,	\
			    _flags)				\
	struct ccu_mix _struct = {				\
		.mux = CCU_MUX_INIT(_muxshift, _muxwidth, NULL, 0),	\
		.common = { 					\
			.reg_type = CLK_DIV_TYPE_1REG_FC_V2,	\
			.reg_ctrl = _reg_ctrl,			\
			.fc = _fc,				\
			.base_type = _base_type,		\
			.name = _name,				\
			.parent_names = _parents, 		\
			.num_parents = ARRAY_SIZE(_parents), 	\
			.hw.init = CLK_HW_INIT_PARENTS(_name,		\
						       _parents, 	\
						       &ccu_mix_ops,	\
						       _flags|CLK_GET_RATE_NOCACHE), 	\
		},						\
	}

static inline struct ccu_mix *hw_to_ccu_mix(struct clk_hw *hw)
{
	struct ccu_common *common = hw_to_ccu_common(hw);

	return rt_container_of(common, struct ccu_mix, common);
}

extern const struct clk_ops ccu_mix_ops;

#endif /* _CCU_DIV_H_ */
