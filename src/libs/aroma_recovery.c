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

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../aroma.h"
#include "aroma_recovery.h"

static AROMA_RECOVERY_TYPE g_rec_type = AROMA_REC_UNKNOWN;
static char                g_rec_ver[64] = {0};

static int path_exists(const char * p) {
  struct stat st;
  return (p != NULL && stat(p, &st) == 0) ? 1 : 0;
}

static int dir_is_writable(const char * p) {
  struct stat st;
  if (p == NULL || stat(p, &st) != 0 || !S_ISDIR(st.st_mode)) {
    return 0;
  }
  return (access(p, W_OK) == 0) ? 1 : 0;
}

static int is_legacy_sbin_ramdisk(void) {
  /*
   * Android 9-10 TWRP/PBRP keeps recovery binaries in /sbin (ramdisk), while
   * /system/bin may contain dynamically-linked OS binaries when /system is mounted.
   * Android 11-17 TWRP/PBRP moved recovery binaries to /system/bin in ramdisk.
   */
  return (access("/sbin/recovery", X_OK) == 0 ||
          access("/sbin/twrp", X_OK) == 0 ||
          access("/sbin/pbrp", X_OK) == 0) ? 1 : 0;
}

const char * aroma_recovery_find_bin(const char * name, char * out, size_t out_sz) {
  static const char * dirs_modern[] = { "/system/bin", "/sbin", "/vendor/bin", "/bin", NULL };
  static const char * dirs_legacy[] = { "/sbin", "/system/bin", "/vendor/bin", "/bin", NULL };
  if (name == NULL || out == NULL || out_sz == 0) {
    return NULL;
  }
  const char ** dirs = is_legacy_sbin_ramdisk() ? dirs_legacy : dirs_modern;
  int i;
  for (i = 0; dirs[i] != NULL; i++) {
    snprintf(out, out_sz, "%s/%s", dirs[i], name);
    if (access(out, X_OK) == 0) {
      return out;
    }
  }
  return NULL;
}

static char * parse_prop_file(const char * filepath, const char * key) {
  FILE * fp = fopen(filepath, "r");
  if (!fp) {
    return NULL;
  }

  size_t klen = strlen(key);
  char line[1024];
  char * result = NULL;

  while (fgets(line, sizeof(line), fp) != NULL) {
    char * s = line;
    while (*s && isspace((unsigned char) *s)) {
      s++;
    }
    if (*s == '\0' || *s == '#') {
      continue;
    }
    if (strncmp(s, key, klen) == 0 && s[klen] == '=') {
      char * val = s + klen + 1;
      char * end = val + strlen(val);
      while (end > val && isspace((unsigned char) end[-1])) {
        *(--end) = '\0';
      }
      while (*val && isspace((unsigned char) *val)) {
        val++;
      }
      if (*val != '\0') {
        result = strdup(val);
      }
      break;
    }
  }

  fclose(fp);
  return result;
}

static char * run_getprop(const char * key) {
  char bin[128];
  if (aroma_recovery_find_bin("getprop", bin, sizeof(bin)) == NULL) {
    return NULL;
  }

  int pipefd[2];
  if (pipe(pipefd) != 0) {
    return NULL;
  }

  pid_t pid = fork();
  if (pid == 0) {
    close(pipefd[0]);
    dup2(pipefd[1], STDOUT_FILENO);
    close(pipefd[1]);
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
      dup2(devnull, STDERR_FILENO);
      close(devnull);
    }
    char * argv_gp[3];
    argv_gp[0] = bin;
    argv_gp[1] = (char *) key;
    argv_gp[2] = NULL;
    execv(bin, argv_gp);
    _exit(127);
  }

  close(pipefd[1]);
  if (pid < 0) {
    close(pipefd[0]);
    return NULL;
  }

  char buf[512];
  ssize_t total = 0;
  ssize_t n;
  while (total < (ssize_t)(sizeof(buf) - 1) &&
         (n = read(pipefd[0], buf + total, sizeof(buf) - 1 - total)) > 0) {
    total += n;
  }
  close(pipefd[0]);

  int status = 0;
  waitpid(pid, &status, 0);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || total <= 0) {
    return NULL;
  }

  buf[total] = '\0';
  char * end = buf + total;
  while (end > buf && isspace((unsigned char) end[-1])) {
    *(--end) = '\0';
  }
  char * start = buf;
  while (*start && isspace((unsigned char) *start)) {
    start++;
  }
  if (*start == '\0') {
    return NULL;
  }
  return strdup(start);
}

char * aroma_recovery_getprop(const char * key) {
  if (key == NULL || key[0] == '\0') {
    return NULL;
  }

  char * val = run_getprop(key);
  if (val != NULL) {
    return val;
  }

  static const char * prop_files[] = {
    "/prop.default",
    "/default.prop",
    "/system/build.prop",
    "/system_root/system/build.prop",
    "/vendor/build.prop",
    "/product/build.prop",
    "/odm/build.prop",
    "/system_ext/build.prop",
    NULL
  };

  int i;
  for (i = 0; prop_files[i] != NULL; i++) {
    if (path_exists(prop_files[i])) {
      val = parse_prop_file(prop_files[i], key);
      if (val != NULL) {
        return val;
      }
    }
  }
  return NULL;
}

AROMA_RECOVERY_TYPE aroma_recovery_detect(void) {
  if (g_rec_type != AROMA_REC_UNKNOWN) {
    return g_rec_type;
  }

  /* Allow explicit override via environment for testing or custom wrappers */
  const char * env_rec = getenv("AROMA_RECOVERY_TYPE");
  if (env_rec != NULL) {
    if (strcmp(env_rec, "pbrp") == 0) {
      g_rec_type = AROMA_REC_PBRP;
      return g_rec_type;
    }
    if (strcmp(env_rec, "twrp") == 0) {
      g_rec_type = AROMA_REC_TWRP;
      return g_rec_type;
    }
    if (strcmp(env_rec, "aosp") == 0) {
      g_rec_type = AROMA_REC_AOSP;
      return g_rec_type;
    }
  }

  /* 1. Check PBRP (PitchBlack Recovery Project — TWRP-based, check before TWRP) */
  char * pb_ver = aroma_recovery_getprop("ro.pb.version");
  if (pb_ver == NULL) {
    pb_ver = aroma_recovery_getprop("ro.pbrp.version");
  }
  const char * env_pb = getenv("PBRP_VERSION");

  if (pb_ver != NULL || env_pb != NULL ||
      path_exists("/pbres") || path_exists("/sbin/pbrp") ||
      path_exists("/system/bin/pbrp") || path_exists("/etc/pbrp.fstab")) {
    g_rec_type = AROMA_REC_PBRP;
    if (pb_ver != NULL) {
      snprintf(g_rec_ver, sizeof(g_rec_ver), "%s", pb_ver);
      free(pb_ver);
    }
    else if (env_pb != NULL) {
      snprintf(g_rec_ver, sizeof(g_rec_ver), "%s", env_pb);
    }
    return g_rec_type;
  }

  /* 2. Check TWRP (Team Win Recovery Project) */
  char * twrp_ver  = aroma_recovery_getprop("ro.twrp.version");
  char * twrp_boot = aroma_recovery_getprop("ro.twrp.boot");
  const char * env_twrp = getenv("TWRP_VERSION");

  if (twrp_ver != NULL || (twrp_boot != NULL && strcmp(twrp_boot, "1") == 0) ||
      env_twrp != NULL || path_exists("/twres") ||
      path_exists("/sbin/twrp") || path_exists("/system/bin/twrp") ||
      path_exists("/etc/twrp.fstab") || path_exists("/etc/twrp.flags")) {
    g_rec_type = AROMA_REC_TWRP;
    if (twrp_ver != NULL) {
      snprintf(g_rec_ver, sizeof(g_rec_ver), "%s", twrp_ver);
    }
    else if (env_twrp != NULL) {
      snprintf(g_rec_ver, sizeof(g_rec_ver), "%s", env_twrp);
    }
    if (twrp_ver)  free(twrp_ver);
    if (twrp_boot) free(twrp_boot);
    return g_rec_type;
  }

  if (twrp_ver)  free(twrp_ver);
  if (twrp_boot) free(twrp_boot);

  g_rec_type = AROMA_REC_AOSP;
  return g_rec_type;
}

const char * aroma_recovery_name(void) {
  switch (aroma_recovery_detect()) {
    case AROMA_REC_PBRP: return "pbrp";
    case AROMA_REC_TWRP: return "twrp";
    default:             return "aosp";
  }
}

const char * aroma_recovery_version(void) {
  aroma_recovery_detect();
  return g_rec_ver;
}

static int parse_rotation_value(const char * val) {
  if (val == NULL || val[0] == '\0') {
    return -1;
  }
  if (strcmp(val, "0") == 0 || strcmp(val, "ROTATION_NONE") == 0) {
    return 0;
  }
  if (strcmp(val, "90") == 0 || strcmp(val, "ROTATION_RIGHT") == 0) {
    return 90;
  }
  if (strcmp(val, "180") == 0 || strcmp(val, "ROTATION_DOWN") == 0) {
    return 180;
  }
  if (strcmp(val, "270") == 0 || strcmp(val, "ROTATION_LEFT") == 0) {
    return 270;
  }
  return -1;
}

int aroma_recovery_get_rotation(void) {
  int rot = parse_rotation_value(getenv("AROMA_ROTATION"));
  if (rot >= 0) {
    return rot;
  }

  char * prop = aroma_recovery_getprop("ro.minui.default_rotation");
  if (prop != NULL) {
    rot = parse_rotation_value(prop);
    free(prop);
    if (rot >= 0) {
      return rot;
    }
  }

  prop = aroma_recovery_getprop("ro.twrp.rotation");
  if (prop != NULL) {
    rot = parse_rotation_value(prop);
    free(prop);
    if (rot >= 0) {
      return rot;
    }
  }

  return 0;
}

static int run_cmd_args(char * const argv[]) {
  pid_t pid = fork();
  if (pid == 0) {
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      close(devnull);
    }
    execv(argv[0], argv);
    _exit(127);
  }
  if (pid < 0) {
    return -1;
  }
  int status = 0;
  waitpid(pid, &status, 0);
  return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

int aroma_recovery_mount(const char * mountpoint) {
  if (mountpoint == NULL || mountpoint[0] == '\0') {
    return 0;
  }
  if (ismounted((char *) mountpoint)) {
    return 1;
  }

  char bin[128];
  /* 1. Try TWRP/PBRP CLI first when running under TWRP/PBRP (handles twrp.fstab + dynamic super partitions) */
  AROMA_RECOVERY_TYPE rtype = aroma_recovery_detect();
  if ((rtype == AROMA_REC_TWRP || rtype == AROMA_REC_PBRP) &&
      aroma_recovery_find_bin("twrp", bin, sizeof(bin)) != NULL) {
    char * args_twrp[4] = { bin, "mount", (char *) mountpoint, NULL };
    run_cmd_args(args_twrp);
    if (ismounted((char *) mountpoint)) {
      return 1;
    }
  }

  /* 2. Standard mount (/system/bin/mount or /sbin/mount) */
  if (aroma_recovery_find_bin("mount", bin, sizeof(bin)) != NULL) {
    char * args_mnt[3] = { bin, (char *) mountpoint, NULL };
    run_cmd_args(args_mnt);
    if (ismounted((char *) mountpoint)) {
      return 1;
    }
  }

  return 0;
}

int aroma_recovery_unmount(const char * mountpoint) {
  if (mountpoint == NULL || mountpoint[0] == '\0') {
    return 0;
  }
  if (!ismounted((char *) mountpoint)) {
    return 1;
  }

  char bin[128];
  AROMA_RECOVERY_TYPE rtype = aroma_recovery_detect();
  if ((rtype == AROMA_REC_TWRP || rtype == AROMA_REC_PBRP) &&
      aroma_recovery_find_bin("twrp", bin, sizeof(bin)) != NULL) {
    char * args_twrp[4] = { bin, "unmount", (char *) mountpoint, NULL };
    run_cmd_args(args_twrp);
    if (!ismounted((char *) mountpoint)) {
      return 1;
    }
  }

  if (aroma_recovery_find_bin("umount", bin, sizeof(bin)) != NULL) {
    char * args_umnt[3] = { bin, (char *) mountpoint, NULL };
    run_cmd_args(args_umnt);
    if (!ismounted((char *) mountpoint)) {
      return 1;
    }
  }

  return 0;
}

const char * aroma_recovery_slot(void) {
  static char slot_buf[16];
  slot_buf[0] = '\0';

  const char * env_slot = getenv("AROMA_SLOT_SUFFIX");
  if (env_slot != NULL) {
    snprintf(slot_buf, sizeof(slot_buf), "%s", env_slot);
    return slot_buf;
  }

  char * val = aroma_recovery_getprop("ro.boot.slot_suffix");
  if (val != NULL) {
    snprintf(slot_buf, sizeof(slot_buf), "%s", val);
    free(val);
    return slot_buf;
  }

  /* Fallback: check /proc/cmdline for androidboot.slot_suffix=_a / _b */
  FILE * fp = fopen("/proc/cmdline", "r");
  if (fp != NULL) {
    char cmdline[2048];
    size_t n = fread(cmdline, 1, sizeof(cmdline) - 1, fp);
    fclose(fp);
    cmdline[n] = '\0';
    const char * p = strstr(cmdline, "androidboot.slot_suffix=");
    if (p != NULL) {
      p += 24;
      size_t i = 0;
      while (i + 1 < sizeof(slot_buf) && p[i] != '\0' && !isspace((unsigned char) p[i])) {
        slot_buf[i] = p[i];
        i++;
      }
      slot_buf[i] = '\0';
    }
  }

  return slot_buf;
}

int aroma_recovery_android_api(void) {
  const char * env_api = getenv("AROMA_ANDROID_API");
  if (env_api != NULL && env_api[0] != '\0') {
    int v = atoi(env_api);
    if (v > 0) {
      return v;
    }
  }

  static const char * keys[] = {
    "ro.build.version.sdk",
    "ro.system.build.version.sdk",
    "ro.vendor.build.version.sdk",
    "ro.vndk.version",
    NULL
  };

  int i;
  for (i = 0; keys[i] != NULL; i++) {
    char * val = aroma_recovery_getprop(keys[i]);
    if (val != NULL) {
      int v = atoi(val);
      free(val);
      if (v > 0) {
        return v;
      }
    }
  }

  return 0;
}

void aroma_recovery_log_path(const char * zip_path, char * out, size_t out_sz) {
  if (out == NULL || out_sz == 0) {
    return;
  }

  /* Sideload or temporary package path: save to TWRP/PBRP folder on /sdcard if writable */
  int is_temp_zip = (zip_path == NULL || zip_path[0] == '\0' ||
                     strncmp(zip_path, "/sideload/", 10) == 0 ||
                     strncmp(zip_path, "/tmp/", 5) == 0);

  if (!is_temp_zip) {
    snprintf(out, out_sz, "%s.log.txt", zip_path);
    return;
  }

  AROMA_RECOVERY_TYPE rtype = aroma_recovery_detect();
  if (rtype == AROMA_REC_PBRP) {
    if (dir_is_writable("/sdcard/PBRP")) {
      snprintf(out, out_sz, "/sdcard/PBRP/aroma-install.log.txt");
      return;
    }
    if (dir_is_writable("/data/media/0/PBRP")) {
      snprintf(out, out_sz, "/data/media/0/PBRP/aroma-install.log.txt");
      return;
    }
  }
  if (rtype == AROMA_REC_TWRP || rtype == AROMA_REC_PBRP) {
    if (dir_is_writable("/sdcard/TWRP")) {
      snprintf(out, out_sz, "/sdcard/TWRP/aroma-install.log.txt");
      return;
    }
    if (dir_is_writable("/data/media/0/TWRP")) {
      snprintf(out, out_sz, "/data/media/0/TWRP/aroma-install.log.txt");
      return;
    }
  }
  if (dir_is_writable("/sdcard")) {
    snprintf(out, out_sz, "/sdcard/aroma-install.log.txt");
    return;
  }
  if (dir_is_writable("/data/media/0")) {
    snprintf(out, out_sz, "/data/media/0/aroma-install.log.txt");
    return;
  }

  snprintf(out, out_sz, "/tmp/aroma-install.log.txt");
}

static int file_is_script(const char * path) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) {
    return 0;
  }
  unsigned char hdr[4] = {0};
  ssize_t n = read(fd, hdr, sizeof(hdr));
  close(fd);
  if (n >= 2 && hdr[0] == '#' && hdr[1] == '!') {
    return 1;
  }
  /* Not ELF magic (\x7fELF) -> treat as shell script if plain text */
  if (n >= 4 && hdr[0] == 0x7f && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F') {
    return 0;
  }
  return (n > 0) ? 1 : 0;
}

int aroma_recovery_exec_updater(const char * binary, char * const argv[]) {
  execv(binary, argv);

  /*
   * On Android 11-17 TWRP & PBRP, /sbin/sh is often absent (only /system/bin/sh
   * exists). Many flashable ZIP update-binary scripts start with #!/sbin/sh,
   * causing execv() to fail with ENOENT or ENOEXEC. Fallback to available sh!
   */
  if ((errno == ENOENT || errno == ENOEXEC) && file_is_script(binary)) {
    char sh_bin[128];
    if (aroma_recovery_find_bin("sh", sh_bin, sizeof(sh_bin)) != NULL) {
      int argc = 0;
      while (argv[argc] != NULL && argc < 30) {
        argc++;
      }
      char * sh_argv[32];
      sh_argv[0] = sh_bin;
      sh_argv[1] = (char *) binary;
      int i;
      for (i = 1; i < argc; i++) {
        sh_argv[i + 1] = argv[i];
      }
      sh_argv[argc + 1] = NULL;
      execv(sh_bin, sh_argv);
    }
  }

  return -1;
}
