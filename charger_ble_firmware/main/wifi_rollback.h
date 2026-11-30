#pragma once
#include <stdbool.h>
#include "esp_err.h"

/* Call only after Wi-Fi initialization, serialized by a single task.
 * Begin must succeed before handing credentials to the provisioner.
 * Restore must run with the station stopped or disconnected. The backup
 * survives resets until commit or a successful restoration. */
esp_err_t wifi_rollback_begin(void);
esp_err_t wifi_rollback_restore(bool *had_backup);
esp_err_t wifi_rollback_commit(void);
