#ifndef IO_DEADMAN_H
#define IO_DEADMAN_H

#include <stdint.h>
#include <stdbool.h>
// Returns true when the deadman switch input is LOW.

#ifdef __cplusplus
extern "C" {
#endif

bool deadman_read(void);
/**
 * @brief Initialize the deadman component
 * @return true on success, false on failure
 */
bool io_deadman_init(void);

/**
 * @brief Deinitialize the deadman component
 * @return true on success, false on failure
 */
bool io_deadman_deinit(void);

/**
 * @brief Feed the deadman watchdog to prevent timeout
 * @return true on success, false on failure
 */
bool io_deadman_feed(void);

/**
 * @brief Set the deadman timeout interval in milliseconds
 * @param timeout_ms Timeout value in milliseconds
 * @return true on success, false on failure
 */
bool io_deadman_set_timeout(uint32_t timeout_ms);

/**
 * @brief Get the current deadman timeout value in milliseconds
 * @return Timeout value in milliseconds
 */
uint32_t io_deadman_get_timeout(void);

/**
 * @brief Check if deadman has timed out
 * @return true if timed out, false otherwise
 */
bool io_deadman_is_timed_out(void);

/**
 * @brief Reset the deadman timeout counter
 * @return true on success, false on failure
 */
bool io_deadman_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* IO_DEADMAN_H */
