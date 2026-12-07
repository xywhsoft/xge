#ifndef XUI_NUMERIC_INPUT_INTERNAL_H
#define XUI_NUMERIC_INPUT_INTERNAL_H

#include "xui.h"
#include <limits.h>

/* Public NumericInput setters and callbacks retain their float ABI. */
int xuiInternalNumericInputSetRange(xui_widget widget, double minimum, double maximum);
int xuiInternalNumericInputSetValue(xui_widget widget, double value);

static inline void xuiInternalGridNumericRange(const xui_table_grid_editor_config_t* config,
	int type, double* minimum, double* maximum)
{
	const bool integer = type == XUI_TABLE_CELL_TYPE_INT;
	const double lower = integer ? INT_MIN : -1000000000.0;
	const double upper = integer ? INT_MAX : 1000000000.0;
	if ( config == NULL || config->fMin == config->fMax ) {
		*minimum = lower;
		*maximum = upper;
	} else {
		*minimum = integer && config->fMin < lower ? lower : config->fMin;
		*maximum = integer && config->fMax > upper ? upper : config->fMax;
	}
}

#endif
