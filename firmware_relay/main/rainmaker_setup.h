#pragma once

#include "esp_err.h"

/**
 * Initialize ESP RainMaker node, device, parameters, and start the service.
 * Must be called after wifi_init().
 */
esp_err_t rainmaker_setup(void);

/**
 * Update RainMaker parameters to reflect current scheduler state.
 * Call after schedule changes or relay triggers.
 */
void rainmaker_update_params(void);
