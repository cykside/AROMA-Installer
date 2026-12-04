/*
 * Copyright (C) 2026 AROMA Installer Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * Modern Android Custom Recovery & AOSP Recovery helpers:
 * detection, property lookup, mount helpers, rotation, and updater execution.
 */

#ifndef __AROMA_RECOVERY_H__
#define __AROMA_RECOVERY_H__

#include <stddef.h>

typedef enum {
  AROMA_REC_UNKNOWN = 0,
  AROMA_REC_AOSP    = 1,
  AROMA_REC_TWRP    = 2,
  AROMA_REC_PBRP    = 3
} AROMA_RECOVERY_TYPE;

/* Detect active recovery environment. */
AROMA_RECOVERY_TYPE aroma_recovery_detect(void);

/* Get short recovery identifier string. */
const char * aroma_recovery_name(void);

/* Get detected recovery version string (or empty string if unavailable). */
const char * aroma_recovery_version(void);

/* Get active A/B slot suffix ("_a", "_b", or "" on A-only devices). */
const char * aroma_recovery_slot(void);

/* Get Android SDK / API level (e.g. 28..37 for Android 9-17, or 0 if unknown). */
int aroma_recovery_android_api(void);

/* Locate a recovery binary (prefers /sbin on Android 9-10 ramdisks, /system/bin on 11-17). */
const char * aroma_recovery_find_bin(const char * name, char * out, size_t out_sz);

/* Query an Android recovery system property via getprop or prop files. Caller frees result. */
char * aroma_recovery_getprop(const char * key);

/* Get display rotation angle (0, 90, 180, or 270) from env or recovery props. */
int aroma_recovery_get_rotation(void);

/* Mount / unmount a partition using custom recovery CLI or standard mount/umount fallback. */
int aroma_recovery_mount(const char * mountpoint);
int aroma_recovery_unmount(const char * mountpoint);

/* Resolve a writable install log path (handles sideload & storage paths). */
void aroma_recovery_log_path(const char * zip_path, char * out, size_t out_sz);

/*
 * Execute update-binary-installer; if it is a shell script whose shebang
 * (e.g. #!/sbin/sh) is missing on modern Android recoveries, transparently
 * re-exec via the available recovery shell. Only returns on failure.
 */
int aroma_recovery_exec_updater(const char * binary, char * const argv[]);

#endif /* __AROMA_RECOVERY_H__ */
