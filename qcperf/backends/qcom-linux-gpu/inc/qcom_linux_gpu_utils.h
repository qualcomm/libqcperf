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
 * @file qcom_linux_gpu_utils.h
 * @brief Sysfs and procfs readers for the qcom-linux-gpu backend
 *
 * Two Adreno kernel drivers are supported:
 *  - kgsl (Qualcomm Linux): GPU state under /sys/class/kgsl/kgsl-3d0.
 *  - msm (upstream Linux, e.g. Ubuntu on Qualcomm boards): the clock from the
 *    GPU's devfreq device, busy time from the DRM client usage statistics in
 *    /proc/<pid>/fdinfo (drm-engine-gpu, see the kernel's
 *    Documentation/gpu/drm-usage-stats.rst).
 * Every reader takes its sysfs directory as a parameter instead of
 * hard-coding it.
 */

#ifndef QCOM_LINUX_GPU_UTILS_H
#define QCOM_LINUX_GPU_UTILS_H

#include "qcperf_common.h"

/** Kernel driver the GPU readers use */
enum QcomLinuxGpuDriver {
    QCOM_LINUX_GPU_DRIVER_NONE = 0, /**< No supported GPU driver found */
    QCOM_LINUX_GPU_DRIVER_KGSL,     /**< Qualcomm kgsl driver */
    QCOM_LINUX_GPU_DRIVER_MSM,      /**< Upstream msm DRM driver */
};

/** Default kgsl sysfs directory for the GPU */
#define QCOM_LINUX_GPU_SYSFS_ROOT "/sys/class/kgsl/kgsl-3d0"

/** File holding GPU busy time as "<N> %" */
#define QCOM_LINUX_GPU_BUSY_NODE "gpu_busy_percentage"

/** File holding the current GPU clock in Hz */
#define QCOM_LINUX_GPU_CLOCK_NODE "gpuclk"

/**
 * @brief Read GPU utilization (kgsl driver)
 * @param[in]  sysfs_root kgsl sysfs directory
 * @param[out] percent    utilization in percent (0-100)
 * @return QC_PERF_RETURN_CODE_SUCCESS, or QC_PERF_RETURN_CODE_FAILED if the
 *         node is missing or its content is not a number
 */
enum QcPerfReturnCode qcom_linux_gpu_util_read_utilization(const char* sysfs_root, double* percent);

/**
 * @brief Read the current GPU clock (kgsl driver)
 * @param[in]  sysfs_root kgsl sysfs directory
 * @param[out] mhz        clock in MHz
 * @return QC_PERF_RETURN_CODE_SUCCESS, or QC_PERF_RETURN_CODE_FAILED if the
 *         node is missing or its content is not a number
 */
enum QcPerfReturnCode qcom_linux_gpu_util_read_clock_mhz(const char* sysfs_root, double* mhz);

/** devfreq class directory searched for the msm GPU */
#define QCOM_LINUX_GPU_DEVFREQ_ROOT "/sys/class/devfreq"

/** Platform driver name of the Adreno GPU under the msm DRM driver */
#define QCOM_LINUX_GPU_MSM_PLATFORM_DRIVER "adreno"

/** devfreq file holding the current GPU clock in Hz */
#define QCOM_LINUX_GPU_DEVFREQ_CLOCK_NODE "cur_freq"

/** Value of drm-driver in fdinfo for the msm driver */
#define QCOM_LINUX_GPU_MSM_DRM_DRIVER "msm"

/** Length of the path buffers used by the readers */
#define QCOM_LINUX_GPU_PATH_LEN 256

/** Most DRM clients tracked at once; further clients are not counted */
#define QCOM_LINUX_GPU_MSM_MAX_CLIENTS 256

/**
 * Time between searches for new msm DRM clients, ns. Between searches only the
 * fdinfo files of the clients already found are read again, so a new client is
 * counted from the first search after it opens the GPU.
 */
#define QCOM_LINUX_GPU_MSM_RESCAN_NS 1000000000ULL

/**
 * Time between full scans of every process in /proc, ns. When the DRM debugfs
 * client lists (QCOM_LINUX_GPU_DRM_DEBUGFS_ROOT/<minor>/clients, root only) can
 * be read, a search looks only at the processes listed there and the clients
 * already known; a full scan still runs this often in case a client is open in a
 * process the lists do not name. Without the lists every search is a full scan.
 */
#define QCOM_LINUX_GPU_MSM_FULL_SCAN_NS 30000000000ULL

/** DRM debugfs directory holding one <minor>/clients list per DRM device */
#define QCOM_LINUX_GPU_DRM_DEBUGFS_ROOT "/sys/kernel/debug/dri"

/** Busy time of one DRM client, as last read from fdinfo, and where it was read */
struct QcomLinuxGpuMsmClient {
    uint64_t client_id; /**< drm-client-id */
    uint64_t busy_ns;   /**< drm-engine-gpu, ns */
    int32_t pid;        /**< process the client was found in */
    int32_t fd;         /**< file descriptor of the client in that process */
};

/**
 * State kept between two utilization reads on the msm driver. Busy time is a
 * running total per DRM client, so utilization is the growth of all clients'
 * totals between two reads divided by the time between them.
 */
struct QcomLinuxGpuMsmState {
    struct QcomLinuxGpuMsmClient clients[QCOM_LINUX_GPU_MSM_MAX_CLIENTS]; /**< Clients seen at the last read */
    uint32_t client_count;                                                /**< Valid entries in clients */
    uint64_t last_read_ns;                                                /**< Time of the last read */
    uint64_t last_scan_ns;                                                /**< Time of the last search for new clients */
    uint64_t last_full_scan_ns;                                           /**< Time of the last full /proc scan */
    bool primed;                                                          /**< A previous read exists */
};

/**
 * @brief Find the devfreq directory of the Adreno GPU driven by msm
 * @param[out] dir     buffer for the directory, e.g. /sys/class/devfreq/3d00000.gpu
 * @param[in]  dir_len size of dir
 * @return QC_PERF_RETURN_CODE_SUCCESS, or QC_PERF_RETURN_CODE_FAILED if no
 *         devfreq device belongs to the adreno platform driver
 */
enum QcPerfReturnCode qcom_linux_gpu_util_msm_find_devfreq(char* dir, size_t dir_len);

/**
 * @brief Read the current GPU clock from the msm GPU's devfreq device
 * @param[in]  devfreq_dir directory found by qcom_linux_gpu_util_msm_find_devfreq
 * @param[out] mhz         clock in MHz (the last set clock while the GPU is suspended)
 * @return QC_PERF_RETURN_CODE_SUCCESS, or QC_PERF_RETURN_CODE_FAILED if the
 *         node is missing or its content is not a number
 */
enum QcPerfReturnCode qcom_linux_gpu_util_msm_read_clock_mhz(const char* devfreq_dir, double* mhz);

/**
 * @brief Read GPU utilization on the msm driver since the previous call
 *
 * Sums drm-engine-gpu over all msm DRM clients in /proc/<pid>/fdinfo, each
 * client counted once (one client can be open in several processes). New
 * clients are searched for every QCOM_LINUX_GPU_MSM_RESCAN_NS (see
 * QCOM_LINUX_GPU_MSM_FULL_SCAN_NS); other reads only re-read the clients
 * already found. Only
 * processes the caller may inspect are seen, so without root (or
 * CAP_SYS_PTRACE) the GPU work of other users' processes is not counted.
 *
 * @param[in,out] state   state from the previous call; zero it before the first
 * @param[in]     now_ns  monotonic time of this read, ns
 * @param[out]    percent utilization in percent (0-100) since the previous call
 * @return QC_PERF_RETURN_CODE_SUCCESS; QC_PERF_RETURN_CODE_FAILED on the first
 *         call (no previous read to compare with) or if /proc cannot be read
 */
enum QcPerfReturnCode qcom_linux_gpu_util_msm_read_utilization(struct QcomLinuxGpuMsmState* state, uint64_t now_ns, double* percent);

#endif /* QCOM_LINUX_GPU_UTILS_H */
