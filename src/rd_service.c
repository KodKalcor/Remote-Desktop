#include "rd_service.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Internal service context */
static struct {
    SERVICE_STATUS_HANDLE status_handle;
    SERVICE_STATUS status;
    rd_service_ctrl_handler ctrl_handler;
    void *user_data;
    char service_name[256];
} g_service_ctx = {0};

/* Forward declarations */
static void WINAPI service_main(DWORD argc, LPSTR *argv);
static DWORD WINAPI service_ctrl_handler(DWORD ctrl_code, DWORD event_type, LPVOID event_data, LPVOID context);
static void report_status(DWORD state, DWORD exit_code, DWORD wait_hint);

/* Install service */
int rd_service_install(const char *service_name, const char *display_name,
                       const char *description, const char *exe_path,
                       const char *args) {
    if (!service_name || !exe_path) return -1;

    SC_HANDLE scm = OpenSCManager(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!scm) return -1;

    char full_path[MAX_PATH * 2];
    if (args && *args) {
        snprintf(full_path, sizeof(full_path), "\"%s\" %s", exe_path, args);
    } else {
        snprintf(full_path, sizeof(full_path), "\"%s\"", exe_path);
    }

    SC_HANDLE svc = CreateServiceA(scm, service_name, display_name ? display_name : service_name,
                                    SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                                    SERVICE_AUTO_START, SERVICE_ERROR_NORMAL,
                                    full_path, NULL, NULL, NULL, NULL, NULL);

    int result = 0;
    if (!svc) {
        result = -1;
    } else {
        /* Set description */
        if (description) {
            SERVICE_DESCRIPTIONA desc = { (LPSTR)description };
            ChangeServiceConfig2A(svc, SERVICE_CONFIG_DESCRIPTION, &desc);
        }

        /* Set recovery actions */
        SC_ACTION actions[2] = {
            { SC_ACTION_RESTART, 5000 },
            { SC_ACTION_RESTART, 10000 }
        };
        SERVICE_FAILURE_ACTIONSA failure = { 86400, NULL, NULL, 2, actions };
        ChangeServiceConfig2A(svc, SERVICE_CONFIG_FAILURE_ACTIONS, &failure);

        CloseServiceHandle(svc);
    }

    CloseServiceHandle(scm);
    return result;
}

/* Uninstall service */
int rd_service_uninstall(const char *service_name) {
    if (!service_name) return -1;

    SC_HANDLE scm = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return -1;

    SC_HANDLE svc = OpenServiceA(scm, service_name, DELETE | SERVICE_STOP);
    int result = 0;

    if (svc) {
        SERVICE_STATUS status;
        ControlService(svc, SERVICE_CONTROL_STOP, &status);
        Sleep(1000);
        
        if (!DeleteService(svc)) {
            result = -1;
        }
        CloseServiceHandle(svc);
    } else {
        result = -1;
    }

    CloseServiceHandle(scm);
    return result;
}

/* Check if service is installed */
int rd_service_is_installed(const char *service_name) {
    if (!service_name) return 0;

    SC_HANDLE scm = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return 0;

    SC_HANDLE svc = OpenServiceA(scm, service_name, SERVICE_QUERY_STATUS);
    int installed = (svc != NULL);

    if (svc) CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return installed;
}

/* Start service */
int rd_service_start(const char *service_name) {
    if (!service_name) return -1;

    SC_HANDLE scm = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return -1;

    SC_HANDLE svc = OpenServiceA(scm, service_name, SERVICE_START);
    int result = 0;

    if (svc) {
        if (!StartServiceA(svc, 0, NULL)) {
            result = -1;
        }
        CloseServiceHandle(svc);
    } else {
        result = -1;
    }

    CloseServiceHandle(scm);
    return result;
}

/* Stop service */
int rd_service_stop(const char *service_name) {
    if (!service_name) return -1;

    SC_HANDLE scm = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return -1;

    SC_HANDLE svc = OpenServiceA(scm, service_name, SERVICE_STOP | SERVICE_QUERY_STATUS);
    int result = 0;

    if (svc) {
        SERVICE_STATUS status;
        if (!ControlService(svc, SERVICE_CONTROL_STOP, &status)) {
            result = -1;
        }
        CloseServiceHandle(svc);
    } else {
        result = -1;
    }

    CloseServiceHandle(scm);
    return result;
}

/* Get service status */
int rd_service_get_status(const char *service_name, rd_service_status *status) {
    if (!service_name || !status) return -1;

    SC_HANDLE scm = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return -1;

    SC_HANDLE svc = OpenServiceA(scm, service_name, SERVICE_QUERY_STATUS);
    int result = 0;

    if (svc) {
        SERVICE_STATUS_PROCESS ssp;
        DWORD bytes_needed;
        if (QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &bytes_needed)) {
            *status = (rd_service_status)ssp.dwCurrentState;
        } else {
            result = -1;
        }
        CloseServiceHandle(svc);
    } else {
        result = -1;
    }

    CloseServiceHandle(scm);
    return result;
}

/* Set auto-start */
int rd_service_set_auto_start(const char *service_name, int auto_start) {
    if (!service_name) return -1;

    SC_HANDLE scm = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return -1;

    SC_HANDLE svc = OpenServiceA(scm, service_name, SERVICE_CHANGE_CONFIG);
    int result = 0;

    if (svc) {
        if (!ChangeServiceConfigA(svc, SERVICE_NO_CHANGE, 
                                   auto_start ? SERVICE_AUTO_START : SERVICE_DEMAND_START,
                                   SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL)) {
            result = -1;
        }
        CloseServiceHandle(svc);
    } else {
        result = -1;
    }

    CloseServiceHandle(scm);
    return result;
}

/* Set recovery actions */
int rd_service_set_recovery(const char *service_name, int restart_on_failure) {
    if (!service_name) return -1;

    SC_HANDLE scm = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return -1;

    SC_HANDLE svc = OpenServiceA(scm, service_name, SERVICE_CHANGE_CONFIG);
    int result = 0;

    if (svc) {
        if (restart_on_failure) {
            SC_ACTION actions[2] = {
                { SC_ACTION_RESTART, 5000 },
                { SC_ACTION_RESTART, 10000 }
            };
            SERVICE_FAILURE_ACTIONSA failure = { 86400, NULL, NULL, 2, actions };
            if (!ChangeServiceConfig2A(svc, SERVICE_CONFIG_FAILURE_ACTIONS, &failure)) {
                result = -1;
            }
        } else {
            SERVICE_FAILURE_ACTIONSA failure = { 0, NULL, NULL, 0, NULL };
            if (!ChangeServiceConfig2A(svc, SERVICE_CONFIG_FAILURE_ACTIONS, &failure)) {
                result = -1;
            }
        }
        CloseServiceHandle(svc);
    } else {
        result = -1;
    }

    CloseServiceHandle(scm);
    return result;
}

/* Run as service */
int rd_service_run(int argc, char *argv[], void (*service_main_fn)(int, char**)) {
    SERVICE_TABLE_ENTRYA dispatch_table[] = {
        { "", service_main },
        { NULL, NULL }
    };

    if (!StartServiceCtrlDispatcherA(dispatch_table)) {
        /* Not running as service, run as console app */
        if (service_main_fn) {
            service_main_fn(argc, argv);
        }
        return -1;
    }
    return 0;
}

/* Service main entry point */
static void WINAPI service_main(DWORD argc, LPSTR *argv) {
    if (argc > 0 && argv[0]) {
        strncpy(g_service_ctx.service_name, argv[0], sizeof(g_service_ctx.service_name) - 1);
    }

    g_service_ctx.status_handle = RegisterServiceCtrlHandlerExA(
        g_service_ctx.service_name, service_ctrl_handler, NULL);

    if (!g_service_ctx.status_handle) return;

    g_service_ctx.status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_service_ctx.status.dwCurrentState = SERVICE_START_PENDING;
    g_service_ctx.status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    g_service_ctx.status.dwWin32ExitCode = 0;
    g_service_ctx.status.dwServiceSpecificExitCode = 0;
    g_service_ctx.status.dwCheckPoint = 0;
    g_service_ctx.status.dwWaitHint = 3000;

    SetServiceStatus(g_service_ctx.status_handle, &g_service_ctx.status);

    /* Report running */
    report_status(SERVICE_RUNNING, 0, 0);

    /* Call user handler if set */
    if (g_service_ctx.ctrl_handler) {
        g_service_ctx.ctrl_handler(0, g_service_ctx.user_data);  /* 0 = start */
    }
}

/* Service control handler */
static DWORD WINAPI service_ctrl_handler(DWORD ctrl_code, DWORD event_type, LPVOID event_data, LPVOID context) {
    (void)event_type; (void)event_data; (void)context;
    switch (ctrl_code) {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            report_status(SERVICE_STOP_PENDING, 0, 5000);
            if (g_service_ctx.ctrl_handler) {
                g_service_ctx.ctrl_handler(ctrl_code, g_service_ctx.user_data);
            }
            report_status(SERVICE_STOPPED, 0, 0);
            break;

        case SERVICE_CONTROL_PAUSE:
            report_status(SERVICE_PAUSE_PENDING, 0, 3000);
            if (g_service_ctx.ctrl_handler) {
                g_service_ctx.ctrl_handler(ctrl_code, g_service_ctx.user_data);
            }
            report_status(SERVICE_PAUSED, 0, 0);
            break;

        case SERVICE_CONTROL_CONTINUE:
            report_status(SERVICE_CONTINUE_PENDING, 0, 3000);
            if (g_service_ctx.ctrl_handler) {
                g_service_ctx.ctrl_handler(ctrl_code, g_service_ctx.user_data);
            }
            report_status(SERVICE_RUNNING, 0, 0);
            break;

        case SERVICE_CONTROL_INTERROGATE:
            SetServiceStatus(g_service_ctx.status_handle, &g_service_ctx.status);
            break;
    }
    return NO_ERROR;
}

/* Report service status */
static void report_status(DWORD state, DWORD exit_code, DWORD wait_hint) {
    g_service_ctx.status.dwCurrentState = state;
    g_service_ctx.status.dwWin32ExitCode = exit_code;
    g_service_ctx.status.dwWaitHint = wait_hint;

    if (state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING ||
        state == SERVICE_PAUSE_PENDING || state == SERVICE_CONTINUE_PENDING) {
        g_service_ctx.status.dwControlsAccepted = 0;
    } else {
        g_service_ctx.status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    }

    SetServiceStatus(g_service_ctx.status_handle, &g_service_ctx.status);
}

/* Public API for status reporting */
int rd_service_report_status(rd_service_status status, int exit_code, int wait_hint) {
    report_status((DWORD)status, (DWORD)exit_code, (DWORD)wait_hint);
    return 0;
}

/* Set control handler */
int rd_service_set_ctrl_handler(const char *service_name, rd_service_ctrl_handler handler, void *user_data) {
    (void)service_name;  /* Name already set in service_main */
    g_service_ctx.ctrl_handler = handler;
    g_service_ctx.user_data = user_data;
    return 0;
}

/* Auto-start management */
int rd_autostart_enable(const char *app_name, const char *exe_path, const char *args) {
    if (!app_name || !exe_path) return -1;

    HKEY hkey;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hkey) != ERROR_SUCCESS) {
        return -1;
    }

    char value[MAX_PATH * 2];
    if (args && *args) {
        snprintf(value, sizeof(value), "\"%s\" %s", exe_path, args);
    } else {
        snprintf(value, sizeof(value), "\"%s\"", exe_path);
    }

    LONG result = RegSetValueExA(hkey, app_name, 0, REG_SZ, (BYTE*)value, (DWORD)strlen(value) + 1);
    RegCloseKey(hkey);
    return result == ERROR_SUCCESS ? 0 : -1;
}

int rd_autostart_disable(const char *app_name) {
    if (!app_name) return -1;

    HKEY hkey;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hkey) != ERROR_SUCCESS) {
        return -1;
    }

    LONG result = RegDeleteValueA(hkey, app_name);
    RegCloseKey(hkey);
    return result == ERROR_SUCCESS ? 0 : -1;
}

int rd_autostart_is_enabled(const char *app_name) {
    if (!app_name) return 0;

    HKEY hkey;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE, &hkey) != ERROR_SUCCESS) {
        return 0;
    }

    DWORD type, size = 0;
    LONG result = RegQueryValueExA(hkey, app_name, NULL, &type, NULL, &size);
    RegCloseKey(hkey);
    return (result == ERROR_SUCCESS && type == REG_SZ) ? 1 : 0;
}

/* UAC elevation */
int rd_uac_is_elevated(void) {
    HANDLE token = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 0;

    TOKEN_ELEVATION elevation;
    DWORD size;
    int elevated = 0;
    if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size)) {
        elevated = elevation.TokenIsElevated;
    }
    CloseHandle(token);
    return elevated;
}

int rd_uac_run_elevated(const char *exe_path, const char *args, const char *verb) {
    if (!exe_path) return -1;

    SHELLEXECUTEINFOA sei = {0};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = verb ? verb : "runas";
    sei.lpFile = exe_path;
    sei.lpParameters = args ? args : "";
    sei.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExA(&sei)) {
        return -1;
    }

    if (sei.hProcess) {
        CloseHandle(sei.hProcess);
    }
    return 0;
}