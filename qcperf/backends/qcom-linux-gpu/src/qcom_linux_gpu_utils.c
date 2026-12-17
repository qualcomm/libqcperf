/*
    Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
    Redistribution and use in source and binary forms, with or without
    modification, are permitted (subject to the limitations in the
    disclaimer below) provided that the following conditions are met:
        * Redistributions of source code must retain the above copyright
          notice, this list of conditions and the following disclaimer.
        * Redistributions in binary form must reproduce the above
          copyright notice, this list of conditions and the following
          disclaimer in the documentation and/or other materials provided
          with the distribution.
        * Neither the name of Qualcomm Technologies, Inc. nor the names of its
          contributors may be used to endorse or promote products derived
          from this software without specific prior written permission.
    NO EXPRESS OR IMPLIED LICENSES TO ANY PARTY'S PATENT RIGHTS ARE
    GRANTED BY THIS LICENSE. THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT
    HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
    WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
    MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
    IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
    ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
    DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
    GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
    INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
    IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
    OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
    IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/**
 * @file qcom_linux_gpu_utils.c
 * @brief Sysfs and procfs reader implementations for the qcom-linux-gpu backend
 */

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "qcom_linux_gpu_utils.h"

/** procfs root scanned for DRM clients */
#define QCOM_LINUX_GPU_PROC_ROOT "/proc"

/** Prefix of the link target of an open DRM device file */
#define QCOM_LINUX_GPU_DRM_DEV_PREFIX "/dev/dri/"

/** Longest fdinfo line read */
#define QCOM_LINUX_GPU_FDINFO_LINE_LEN 128

static enum QcPerfReturnCode read_sysfs_value(const char* sysfs_root, const char* node, double* value) {
    enum QcPerfReturnCode ret = QC_PERF_RETURN_CODE_FAILED;
    char path[256];
    FILE* fp = NULL;

    if (NULL == sysfs_root || NULL == value || NULL == node) {
        ret = QC_PERF_RETURN_CODE_NULL_POINTER;
    } else if (snprintf(path, sizeof(path), "%s/%s", sysfs_root, node) < (int)sizeof(path)) {
        fp = fopen(path, "r");
        if (NULL != fp) {
            /* Trailing text such as the " %" in gpu_busy_percentage is ignored. */
            if (1 == fscanf(fp, "%lf", value)) {
                ret = QC_PERF_RETURN_CODE_SUCCESS;
            }
            fclose(fp);
        }
    }

    return ret;
}

enum QcPerfReturnCode qcom_linux_gpu_util_read_utilization(const char* sysfs_root, double* percent) { return read_sysfs_value(sysfs_root, QCOM_LINUX_GPU_BUSY_NODE, percent); }

enum QcPerfReturnCode qcom_linux_gpu_util_read_clock_mhz(const char* sysfs_root, double* mhz) {
    double hz                 = 0.0;
    enum QcPerfReturnCode ret = QC_PERF_RETURN_CODE_NULL_POINTER;

    if (NULL != mhz) {
        ret = read_sysfs_value(sysfs_root, QCOM_LINUX_GPU_CLOCK_NODE, &hz);
        if (QC_PERF_RETURN_CODE_SUCCESS == ret) {
            *mhz = hz / 1000000.0;
        }
    }

    return ret;
}

enum QcPerfReturnCode qcom_linux_gpu_util_msm_find_devfreq(char* dir, size_t dir_len) {
    enum QcPerfReturnCode ret = QC_PERF_RETURN_CODE_FAILED;
    DIR* devfreq_dir          = NULL;
    struct dirent* entry      = NULL;
    char link[QCOM_LINUX_GPU_PATH_LEN];
    char target[QCOM_LINUX_GPU_PATH_LEN];
    const char* driver = NULL;
    ssize_t len        = 0;

    if (NULL == dir || 0U == dir_len) {
        ret = QC_PERF_RETURN_CODE_NULL_POINTER;
    } else if (NULL != (devfreq_dir = opendir(QCOM_LINUX_GPU_DEVFREQ_ROOT))) {
        while (QC_PERF_RETURN_CODE_SUCCESS != ret && NULL != (entry = readdir(devfreq_dir))) {
            /* <devfreq>/device/driver links to the platform driver, e.g. .../drivers/adreno */
            if ('.' != entry->d_name[0] && snprintf(link, sizeof(link), "%s/%s/device/driver", QCOM_LINUX_GPU_DEVFREQ_ROOT, entry->d_name) < (int)sizeof(link)) {
                len = readlink(link, target, sizeof(target) - 1U);
                if (len > 0) {
                    target[len] = '\0';
                    driver      = strrchr(target, '/');
                    driver      = (NULL != driver) ? driver + 1 : target;
                    if (0 == strcmp(driver, QCOM_LINUX_GPU_MSM_PLATFORM_DRIVER) && snprintf(dir, dir_len, "%s/%s", QCOM_LINUX_GPU_DEVFREQ_ROOT, entry->d_name) < (int)dir_len) {
                        ret = QC_PERF_RETURN_CODE_SUCCESS;
                    }
                }
            }
        }
        closedir(devfreq_dir);
    }

    return ret;
}

enum QcPerfReturnCode qcom_linux_gpu_util_msm_read_clock_mhz(const char* devfreq_dir, double* mhz) {
    double hz                 = 0.0;
    enum QcPerfReturnCode ret = QC_PERF_RETURN_CODE_NULL_POINTER;

    if (NULL != mhz) {
        ret = read_sysfs_value(devfreq_dir, QCOM_LINUX_GPU_DEVFREQ_CLOCK_NODE, &hz);
        if (QC_PERF_RETURN_CODE_SUCCESS == ret) {
            *mhz = hz / 1000000.0;
        }
    }

    return ret;
}

/** Parse "<key>\t<unsigned number>..." into value; false if line is not that key */
static bool parse_u64_field(const char* line, const char* key, uint64_t* value) {
    size_t key_len = strlen(key);
    char* end      = NULL;
    bool parsed    = false;
    unsigned long long number;

    if (0 == strncmp(line, key, key_len)) {
        number = strtoull(line + key_len, &end, 10);
        if (end != line + key_len) {
            *value = (uint64_t)number;
            parsed = true;
        }
    }

    return parsed;
}

/** True if line is "drm-driver:\t<name>" for exactly this driver name */
static bool is_drm_driver(const char* line, const char* name) {
    static const char key[] = "drm-driver:";
    size_t name_len         = strlen(name);
    const char* p           = line;
    bool match              = false;

    if (0 == strncmp(p, key, sizeof(key) - 1U)) {
        p += sizeof(key) - 1U;
        while (' ' == *p || '\t' == *p) {
            p++;
        }
        match = (0 == strncmp(p, name, name_len)) && ('\n' == p[name_len] || '\0' == p[name_len]);
    }

    return match;
}

/** Read one fdinfo file; true if it is an msm DRM client with a busy time */
static bool read_msm_client(int fdinfo_dirfd, const char* fd_name, struct QcomLinuxGpuMsmClient* client) {
    char line[QCOM_LINUX_GPU_FDINFO_LINE_LEN];
    bool is_msm  = false;
    bool have_id = false;
    bool have_ns = false;
    FILE* fp     = NULL;
    int fd       = openat(fdinfo_dirfd, fd_name, O_RDONLY | O_CLOEXEC);

    if (fd >= 0) {
        fp = fdopen(fd, "r");
        if (NULL == fp) {
            close(fd);
        } else {
            while (NULL != fgets(line, sizeof(line), fp)) {
                is_msm  = is_msm || is_drm_driver(line, QCOM_LINUX_GPU_MSM_DRM_DRIVER);
                have_id = have_id || parse_u64_field(line, "drm-client-id:", &client->client_id);
                have_ns = have_ns || parse_u64_field(line, "drm-engine-gpu:", &client->busy_ns);
            }
            fclose(fp);
        }
    }

    return is_msm && have_id && have_ns;
}

/** Add a client unless its id is already listed (one client can be open in several processes) */
static void add_msm_client(struct QcomLinuxGpuMsmClient* clients, uint32_t* count, const struct QcomLinuxGpuMsmClient* client) {
    bool listed = false;

    for (uint32_t i = 0; i < *count && !listed; i++) {
        listed = (clients[i].client_id == client->client_id);
    }
    if (!listed && *count < QCOM_LINUX_GPU_MSM_MAX_CLIENTS) {
        clients[(*count)++] = *client;
    }
}

/** Add the msm DRM clients open in one process; processes the caller cannot inspect are skipped */
static void scan_msm_process(const char* pid, struct QcomLinuxGpuMsmClient* clients, uint32_t* count) {
    char path[QCOM_LINUX_GPU_PATH_LEN];
    char target[QCOM_LINUX_GPU_PATH_LEN];
    struct QcomLinuxGpuMsmClient client = {0};
    struct dirent* entry                = NULL;
    DIR* fd_dir                         = NULL;
    int fdinfo_dirfd                    = -1;
    ssize_t len                         = 0;

    if (snprintf(path, sizeof(path), "%s/%s/fd", QCOM_LINUX_GPU_PROC_ROOT, pid) < (int)sizeof(path)) {
        fd_dir = opendir(path);
    }
    if (NULL != fd_dir) {
        while (NULL != (entry = readdir(fd_dir))) {
            /* Only open DRM device files are read; their link target is /dev/dri/... */
            if (isdigit((unsigned char)entry->d_name[0])) {
                len = readlinkat(dirfd(fd_dir), entry->d_name, target, sizeof(target) - 1U);
                if (len > 0) {
                    target[len] = '\0';
                    /* Most processes have no DRM file, so their fdinfo directory is opened only when needed. */
                    if (0 == strncmp(target, QCOM_LINUX_GPU_DRM_DEV_PREFIX, sizeof(QCOM_LINUX_GPU_DRM_DEV_PREFIX) - 1U) && fdinfo_dirfd < 0 &&
                        snprintf(path, sizeof(path), "%s/%s/fdinfo", QCOM_LINUX_GPU_PROC_ROOT, pid) < (int)sizeof(path)) {
                        fdinfo_dirfd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
                    }
                    if (0 == strncmp(target, QCOM_LINUX_GPU_DRM_DEV_PREFIX, sizeof(QCOM_LINUX_GPU_DRM_DEV_PREFIX) - 1U) && fdinfo_dirfd >= 0 && read_msm_client(fdinfo_dirfd, entry->d_name, &client)) {
                        client.pid = (int32_t)strtol(pid, NULL, 10);
                        client.fd  = (int32_t)strtol(entry->d_name, NULL, 10);
                        add_msm_client(clients, count, &client);
                    }
                }
            }
        }
        if (fdinfo_dirfd >= 0) {
            close(fdinfo_dirfd);
        }
        closedir(fd_dir);
    }
}

/** Add every msm DRM client in /proc; false if /proc cannot be read */
static bool scan_msm_clients(struct QcomLinuxGpuMsmClient* clients, uint32_t* count) {
    DIR* proc_dir        = opendir(QCOM_LINUX_GPU_PROC_ROOT);
    struct dirent* entry = NULL;

    if (NULL != proc_dir) {
        while (NULL != (entry = readdir(proc_dir))) {
            if (isdigit((unsigned char)entry->d_name[0])) {
                scan_msm_process(entry->d_name, clients, count);
            }
        }
        closedir(proc_dir);
    }

    return (NULL != proc_dir);
}

/**
 * Add the msm DRM clients of the processes named in the DRM debugfs client lists. Each line after
 * the header is "%20s %5d ..." (command, then tgid). False if no list can be read (not root, or no
 * debugfs).
 */
static bool scan_listed_msm_clients(struct QcomLinuxGpuMsmClient* clients, uint32_t* count) {
    char path[QCOM_LINUX_GPU_PATH_LEN];
    char line[QCOM_LINUX_GPU_FDINFO_LINE_LEN];
    char pid[16];
    DIR* dri_dir         = opendir(QCOM_LINUX_GPU_DRM_DEBUGFS_ROOT);
    struct dirent* entry = NULL;
    FILE* fp             = NULL;
    bool listed          = false;
    long tgid            = 0;

    if (NULL != dri_dir) {
        while (NULL != (entry = readdir(dri_dir))) {
            if (isdigit((unsigned char)entry->d_name[0]) && snprintf(path, sizeof(path), "%s/%s/clients", QCOM_LINUX_GPU_DRM_DEBUGFS_ROOT, entry->d_name) < (int)sizeof(path) &&
                NULL != (fp = fopen(path, "r"))) {
                listed = true;
                while (NULL != fgets(line, sizeof(line), fp)) {
                    /* The command column is 20 wide, so the tgid follows it even if the command has spaces. */
                    if (strlen(line) > 20U && 1 == sscanf(line + 20, "%ld", &tgid) && tgid > 0 && snprintf(pid, sizeof(pid), "%ld", tgid) < (int)sizeof(pid)) {
                        scan_msm_process(pid, clients, count);
                    }
                }
                fclose(fp);
            }
        }
        closedir(dri_dir);
    }

    return listed;
}

/** Re-read the clients found before at the same process and fd; a client no longer there is not added */
static void reread_msm_clients(const struct QcomLinuxGpuMsmClient* known, uint32_t known_count, struct QcomLinuxGpuMsmClient* clients, uint32_t* count) {
    char path[QCOM_LINUX_GPU_PATH_LEN];
    struct QcomLinuxGpuMsmClient client = {0};

    for (uint32_t i = 0; i < known_count; i++) {
        if (snprintf(path, sizeof(path), "%s/%d/fdinfo/%d", QCOM_LINUX_GPU_PROC_ROOT, known[i].pid, known[i].fd) < (int)sizeof(path) && read_msm_client(AT_FDCWD, path, &client) &&
            client.client_id == known[i].client_id) {
            client.pid = known[i].pid;
            client.fd  = known[i].fd;
            add_msm_client(clients, count, &client);
        }
    }
}

enum QcPerfReturnCode qcom_linux_gpu_util_msm_read_utilization(struct QcomLinuxGpuMsmState* state, uint64_t now_ns, double* percent) {
    enum QcPerfReturnCode ret = QC_PERF_RETURN_CODE_FAILED;
    struct QcomLinuxGpuMsmClient current[QCOM_LINUX_GPU_MSM_MAX_CLIENTS];
    uint32_t current_count = 0;
    uint64_t busy_ns       = 0;
    double busy_percent    = 0.0;
    bool read_ok           = true;

    if (NULL == state || NULL == percent) {
        ret = QC_PERF_RETURN_CODE_NULL_POINTER;
    } else {
        /* Known clients first, so a client also found by a search keeps its known location. */
        reread_msm_clients(state->clients, state->client_count, current, &current_count);
        if (!state->primed || now_ns - state->last_full_scan_ns >= QCOM_LINUX_GPU_MSM_FULL_SCAN_NS) {
            read_ok                  = scan_msm_clients(current, &current_count);
            state->last_scan_ns      = now_ns;
            state->last_full_scan_ns = now_ns;
        } else if (now_ns - state->last_scan_ns >= QCOM_LINUX_GPU_MSM_RESCAN_NS) {
            if (!scan_listed_msm_clients(current, &current_count)) {
                read_ok                  = scan_msm_clients(current, &current_count);
                state->last_full_scan_ns = now_ns;
            }
            state->last_scan_ns = now_ns;
        }

        if (read_ok) {
            /* Growth of each client's busy total since the last read. A client's work before it is
             * first seen is not counted; a client that closed since the last read drops out. */
            if (state->primed && now_ns > state->last_read_ns) {
                for (uint32_t i = 0; i < current_count; i++) {
                    for (uint32_t j = 0; j < state->client_count; j++) {
                        if (current[i].client_id == state->clients[j].client_id && current[i].busy_ns >= state->clients[j].busy_ns) {
                            busy_ns += current[i].busy_ns - state->clients[j].busy_ns;
                        }
                    }
                }
                /* Clients can overlap on the GPU, so the sum can exceed the elapsed time. */
                busy_percent = 100.0 * (double)busy_ns / (double)(now_ns - state->last_read_ns);
                *percent     = (busy_percent > 100.0) ? 100.0 : busy_percent;
                ret          = QC_PERF_RETURN_CODE_SUCCESS;
            }

            memcpy(state->clients, current, (size_t)current_count * sizeof(current[0]));
            state->client_count = current_count;
            state->last_read_ns = now_ns;
            state->primed       = true;
        }
    }

    return ret;
}
