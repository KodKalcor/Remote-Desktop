#ifndef RD_SERVICE_H
#define RD_SERVICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Service installation */
int rd_service_install(const char *service_name, const char *display_name, 
                       const char *description, const char *exe_path, 
                       const char *args);

/* Service uninstallation */
int rd_service_uninstall(const char *service_name);

/* Check if service is installed */
int rd_service_is_installed(const char *service_name);

/* Start/stop service */
int rd_service_start(const char *service_name);
int rd_service_stop(const char *service_name);

/* Get service status */
typedef enum rd_service_status {
    RD_SERVICE_STOPPED = 0,
    RD_SERVICE_START_PENDING,
    RD_SERVICE_STOP_PENDING,
    RD_SERVICE_RUNNING,
    RD_SERVICE_CONTINUE_PENDING,
    RD_SERVICE_PAUSE_PENDING,
    RD_SERVICE_PAUSED
} rd_service_status;

int rd_service_get_status(const char *service_name, rd_service_status *status);

/* Service configuration */
int rd_service_set_auto_start(const char *service_name, int auto_start);
int rd_service_set_recovery(const char *service_name, int restart_on_failure);

/* Run as service (called from main) */
int rd_service_run(int argc, char *argv[], void (*service_main)(int, char**));

/* Auto-start management (registry Run key) */
int rd_autostart_enable(const char *app_name, const char *exe_path, const char *args);
int rd_autostart_disable(const char *app_name);
int rd_autostart_is_enabled(const char *app_name);

/* UAC elevation */
int rd_uac_is_elevated(void);
int rd_uac_run_elevated(const char *exe_path, const char *args, const char *verb);

/* Service control handler (for service main) */
typedef void (*rd_service_ctrl_handler)(int ctrl_code, void *user_data);
int rd_service_set_ctrl_handler(const char *service_name, rd_service_ctrl_handler handler, void *user_data);

/* Report service status */
int rd_service_report_status(rd_service_status status, int exit_code, int wait_hint);

#ifdef __cplusplus
}
#endif

#endif