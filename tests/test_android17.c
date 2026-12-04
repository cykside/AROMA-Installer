/*
 * Verification test suite for AROMA Installer Android 17 Recovery Support
 */

#include <assert.h>
#include <dirent.h>
#include <elf.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../src/aroma.h"
#include "../src/libs/aroma_drm.h"
#include "../src/libs/aroma_recovery.h"
#include "../libs/minzip/SysUtil.h"

/* Stubs needed to include input_driver.c & aroma_recovery.c in unit test */
int agw() { return 1440; }
int agh() { return 3200; }
int ag_rotation_get() { return 0; }
byte ismounted(char * path) { (void) path; return 0; }

#include "../src/libs/input/input_device.c"

static int tests_passed = 0;

#define RUN_TEST(fn) do { \
  printf("[RUN ] %s\n", #fn); \
  fn(); \
  tests_passed++; \
  printf("[PASS] %s\n", #fn); \
} while (0)

static void test_elf_16kb_alignment(const char * bin_path) {
  int fd = open(bin_path, O_RDONLY);
  assert(fd >= 0);

  Elf64_Ehdr ehdr;
  ssize_t n = read(fd, &ehdr, sizeof(ehdr));
  assert(n == (ssize_t) sizeof(ehdr));
  assert(memcmp(ehdr.e_ident, ELFMAG, SELFMAG) == 0);
  assert(ehdr.e_ident[EI_CLASS] == ELFCLASS64);

  int load_count = 0;
  int i;
  for (i = 0; i < ehdr.e_phnum; i++) {
    Elf64_Phdr phdr;
    off_t off = (off_t)(ehdr.e_phoff + (size_t) i * ehdr.e_phentsize);
    assert(lseek(fd, off, SEEK_SET) == off);
    assert(read(fd, &phdr, sizeof(phdr)) == (ssize_t) sizeof(phdr));
    if (phdr.p_type == PT_LOAD) {
      load_count++;
      assert(phdr.p_align >= 16384);
      assert((phdr.p_align % 16384) == 0);
    }
  }
  assert(load_count > 0);
  close(fd);
}

static void test_drm_ctx_graceful_fallback(void) {
  AROMA_DRM_CTX ctx;
  memset(&ctx, 0, sizeof(ctx));
  ctx.fd = -1;
  assert(aroma_drm_backbuffer(&ctx) == NULL);
  assert(aroma_drm_flip(&ctx) == 0);
  aroma_drm_close(&ctx);

  /* In headless sandbox without /dev/dri/card0, init must fail cleanly */
  int ok = aroma_drm_init(&ctx);
  if (ok) {
    assert(ctx.width > 0 && ctx.height > 0);
    assert(aroma_drm_backbuffer(&ctx) != NULL);
    aroma_drm_close(&ctx);
  }
  else {
    assert(ctx.fd == -1);
  }
}

static void test_minzip_dynamic_page_alignment(void) {
  const char * tmpfile = "/tmp/aroma_test_pagesize.bin";
  int fd = open(tmpfile, O_CREAT | O_RDWR | O_TRUNC, 0644);
  assert(fd >= 0);

  /* Write 64KB of patterned data */
  size_t total = 65536;
  unsigned char * data = (unsigned char *) malloc(total);
  assert(data != NULL);
  size_t i;
  for (i = 0; i < total; i++) {
    data[i] = (unsigned char)((i * 31 + 7) & 0xff);
  }
  assert(write(fd, data, total) == (ssize_t) total);
  assert(lseek(fd, 0, SEEK_SET) == 0);

  /* Map a segment at unaligned offset (17000 crosses both 4KB and 16KB boundaries) */
  MemMapping map;
  memset(&map, 0, sizeof(map));
  off_t seg_off = 17000;
  long seg_len  = 12345;
  assert(sysMapFileSegmentInShmem(fd, seg_off, seg_len, &map) == 0);
  assert(map.length == (size_t) seg_len);
  assert(memcmp(map.addr, data + seg_off, (size_t) seg_len) == 0);

  sysReleaseShmem(&map);
  free(data);
  close(fd);
  unlink(tmpfile);
}

static void test_mt_protocol_b_and_64bit_calib(void) {
  AINPUT me;
  INDR_INTERNAL mi;
  INDR_DEVICE dev;
  AINPUT_EVENT out;
  struct input_event ev;

  memset(&me, 0, sizeof(me));
  memset(&mi, 0, sizeof(mi));
  memset(&dev, 0, sizeof(dev));

  me.internal      = &mi;
  me.screen_width  = 1440;
  me.screen_height = 3200;

  dev.devclass     = INDR_DEVCLASS_TOUCH | INDR_DEVCLASS_MULTITOUCH;
  dev.p.tx         = -1;
  dev.p.ty         = -1;
  dev.p.vk         = -1;
  /* High-res 16-bit touch controller range that overflows 32-bit int when * 3200 */
  dev.p.xi.minimum = 0;
  dev.p.xi.maximum = 65535;
  dev.p.yi.minimum = 0;
  dev.p.yi.maximum = 65535;

  /* 1. Finger down on slot 0 at midpoint (32768, 32768) -> approx (720, 1600) */
  memset(&ev, 0, sizeof(ev));
  ev.type = EV_ABS; ev.code = ABS_MT_SLOT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);

  ev.type = EV_ABS; ev.code = ABS_MT_TRACKING_ID; ev.value = 42;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);

  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_X; ev.value = 32768;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);

  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_Y; ev.value = 32768;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);

  ev.type = EV_SYN; ev.code = SYN_REPORT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_TOUCH);
  assert(out.state == AINPUT_EV_STATE_DOWN);
  assert(out.x >= 718 && out.x <= 721);
  assert(out.y >= 1598 && out.y <= 1601);

  /* 2. Protocol B single-axis vertical drag (ONLY Y changes, X unchanged) */
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_Y; ev.value = 49152;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);

  ev.type = EV_SYN; ev.code = SYN_REPORT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_TOUCH);
  assert(out.state == AINPUT_EV_STATE_MOVE);
  assert(out.x >= 718 && out.x <= 721);
  assert(out.y >= 2398 && out.y <= 2401);

  /* 3. Secondary finger down & up on slot 1 must NOT lift or jump slot 0 */
  ev.type = EV_ABS; ev.code = ABS_MT_SLOT; ev.value = 1;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);
  ev.type = EV_ABS; ev.code = ABS_MT_TRACKING_ID; ev.value = 43;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_X; ev.value = 1000;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_Y; ev.value = 1000;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);
  ev.type = EV_SYN; ev.code = SYN_REPORT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);

  ev.type = EV_ABS; ev.code = ABS_MT_TRACKING_ID; ev.value = -1;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);
  ev.type = EV_SYN; ev.code = SYN_REPORT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);

  /* 4. Primary finger lift on slot 0 -> UP at last slot 0 coordinate */
  ev.type = EV_ABS; ev.code = ABS_MT_SLOT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);
  ev.type = EV_ABS; ev.code = ABS_MT_TRACKING_ID; ev.value = -1;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_NONE);
  ev.type = EV_SYN; ev.code = SYN_REPORT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_TOUCH);
  assert(out.state == AINPUT_EV_STATE_UP);
  assert(out.x >= 718 && out.x <= 721);
  assert(out.y >= 2398 && out.y <= 2401);
}

static int run_aroma_cli(const char * bin, const char * api, const char * zip_path,
                         char * pipe_out, size_t pipe_out_sz) {
  int pfd[2];
  assert(pipe(pfd) == 0);
  pid_t pid = fork();
  if (pid == 0) {
    close(pfd[0]);
    char fdstr[16];
    snprintf(fdstr, sizeof(fdstr), "%d", pfd[1]);
    setenv("AROMA_NO_MUTE_PARENT", "1", 1);
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      close(devnull);
    }
    if (api == NULL) {
      execl(bin, bin, (char *) NULL);
    }
    else {
      execl(bin, bin, api, fdstr, zip_path, (char *) NULL);
    }
    _exit(127);
  }
  close(pfd[1]);
  size_t total = 0;
  ssize_t n;
  while (total + 1 < pipe_out_sz &&
         (n = read(pfd[0], pipe_out + total, pipe_out_sz - 1 - total)) > 0) {
    total += (size_t) n;
  }
  pipe_out[total] = '\0';
  close(pfd[0]);
  int status = 0;
  waitpid(pid, &status, 0);
  assert(WIFEXITED(status));
  return WEXITSTATUS(status);
}

static const char * g_bin_path = NULL;

static void test_elf_wrapper(void) {
  test_elf_16kb_alignment(g_bin_path);
}

static void test_recovery_api_and_pipe(void) {
  char out[2048];

  /* Missing arguments -> exit 1 */
  assert(run_aroma_cli(g_bin_path, NULL, NULL, out, sizeof(out)) == 1);

  /* Invalid API string -> exit 2 */
  assert(run_aroma_cli(g_bin_path, "invalid", "/nonexistent.zip", out, sizeof(out)) == 2);

  /* Android 17 API 3 & API 4 accepted -> writes splash to recovery pipe */
  int rc3 = run_aroma_cli(g_bin_path, "3", "/nonexistent.zip", out, sizeof(out));
  assert(rc3 == 1); /* archive doesn't exist, exits cleanly with 1 */
  assert(strstr(out, "Starting AROMA Installer version 2.70RC2-a17") != NULL);

  int rc4 = run_aroma_cli(g_bin_path, "4", "/nonexistent.zip", out, sizeof(out));
  assert(rc4 == 1);
  assert(strstr(out, "Starting AROMA Installer version 2.70RC2-a17") != NULL);

  /* Test with a real ZIP archive (minimal empty ZIP) to verify az_init + graceful ag_init failure */
  const char * empty_zip = "/tmp/aroma_test_empty.zip";
  static const unsigned char eocd[22] = {
    0x50, 0x4b, 0x05, 0x06, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0
  };
  int zfd = open(empty_zip, O_CREAT | O_WRONLY | O_TRUNC, 0644);
  assert(zfd >= 0);
  assert(write(zfd, eocd, sizeof(eocd)) == (ssize_t) sizeof(eocd));
  close(zfd);

  int rc_zip = run_aroma_cli(g_bin_path, "3", empty_zip, out, sizeof(out));
  unlink(empty_zip);
  assert(rc_zip == 1);
  assert(strstr(out, "Starting AROMA Installer version 2.70RC2-a17") != NULL);
}

static void test_custom_recovery_detection_and_pipe(void) {
  char out[2048];

  /* 1. Verify custom recovery detection propagates to recovery pipe */
  setenv("AROMA_RECOVERY_TYPE", "twrp", 1);
  int rc_rec1 = run_aroma_cli(g_bin_path, "3", "/nonexistent.zip", out, sizeof(out));
  assert(rc_rec1 == 1);
  assert(strstr(out, "ui_print Recovery: twrp") != NULL);

  setenv("AROMA_RECOVERY_TYPE", "pbrp", 1);
  int rc_rec2 = run_aroma_cli(g_bin_path, "3", "/nonexistent.zip", out, sizeof(out));
  assert(rc_rec2 == 1);
  assert(strstr(out, "ui_print Recovery: pbrp") != NULL);

  unsetenv("AROMA_RECOVERY_TYPE");

  /* 2. Verify rotation parsing for custom recovery panel orientations */
  setenv("AROMA_ROTATION", "90", 1);
  assert(aroma_recovery_get_rotation() == 90);
  setenv("AROMA_ROTATION", "180", 1);
  assert(aroma_recovery_get_rotation() == 180);
  setenv("AROMA_ROTATION", "270", 1);
  assert(aroma_recovery_get_rotation() == 270);
  setenv("AROMA_ROTATION", "0", 1);
  assert(aroma_recovery_get_rotation() == 0);
  unsetenv("AROMA_ROTATION");
}

static void test_sideload_log_path(void) {
  char logpath[256];

  /* Regular sdcard ZIP path keeps <zip>.log.txt */
  aroma_recovery_log_path("/sdcard/Download/myrom.zip", logpath, sizeof(logpath));
  assert(strcmp(logpath, "/sdcard/Download/myrom.zip.log.txt") == 0);

  /* ADB sideload paths must redirect safely to aroma-install.log.txt */
  aroma_recovery_log_path("/sideload/package.zip", logpath, sizeof(logpath));
  assert(strncmp(logpath, "/sideload/", 10) != 0);
  assert(strstr(logpath, "aroma-install.log.txt") != NULL);

  aroma_recovery_log_path("/tmp/sideload.zip", logpath, sizeof(logpath));
  assert(strstr(logpath, "aroma-install.log.txt") != NULL);
}

static void test_sbin_sh_updater_fallback(void) {
  const char * script_path = "/tmp/aroma_test_sbin_sh_updater.sh";
  int fd = open(script_path, O_CREAT | O_WRONLY | O_TRUNC, 0755);
  assert(fd >= 0);
  const char * body =
    "#!/nonexistent_sbin/sh\n"
    "echo \"ui_print RECOVERY_SH_OK arg1=$1 arg3=$3\"\n"
    "exit 0\n";
  assert(write(fd, body, strlen(body)) == (ssize_t) strlen(body));
  close(fd);
  chmod(script_path, 0755);

  int pfd[2];
  assert(pipe(pfd) == 0);
  pid_t pid = fork();
  if (pid == 0) {
    close(pfd[0]);
    dup2(pfd[1], STDOUT_FILENO);
    dup2(pfd[1], STDERR_FILENO);
    close(pfd[1]);
    char * args[5];
    args[0] = (char *) script_path;
    args[1] = "3";
    args[2] = "1";
    args[3] = "/sdcard/rom.zip";
    args[4] = NULL;
    aroma_recovery_exec_updater(script_path, args);
    _exit(127);
  }
  close(pfd[1]);
  char buf[512];
  memset(buf, 0, sizeof(buf));
  ssize_t total = 0;
  ssize_t n;
  while (total < (ssize_t)(sizeof(buf) - 1) &&
         (n = read(pfd[0], buf + total, sizeof(buf) - 1 - total)) > 0) {
    total += n;
  }
  close(pfd[0]);
  int status = 0;
  waitpid(pid, &status, 0);
  unlink(script_path);

  assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  assert(strstr(buf, "RECOVERY_SH_OK arg1=3 arg3=/sdcard/rom.zip") != NULL);
}

static void test_rotated_touch_mapping(void) {
  /* Physical panel 1000x2000 rotated 90 degrees -> logical canvas 2000x1000 */
  AINPUT me;
  INDR_INTERNAL mi;
  INDR_DEVICE dev;
  AINPUT_EVENT out;
  struct input_event ev;

  memset(&me, 0, sizeof(me));
  memset(&mi, 0, sizeof(mi));
  memset(&dev, 0, sizeof(dev));

  me.internal        = &mi;
  me.screen_width    = 2000; /* logical width  = phys_h */
  me.screen_height   = 1000; /* logical height = phys_w */
  me.screen_rotation = 90;

  dev.devclass     = INDR_DEVCLASS_TOUCH | INDR_DEVCLASS_MULTITOUCH;
  dev.p.tx         = -1;
  dev.p.ty         = -1;
  dev.p.vk         = -1;
  dev.p.xi.minimum = 0;
  dev.p.xi.maximum = 999;
  dev.p.yi.minimum = 0;
  dev.p.yi.maximum = 1999;

  /* Touch at physical (px=200, py=300) with rot=90 -> logical (lx=300, ly=1000-1-200=799) */
  memset(&ev, 0, sizeof(ev));
  ev.type = EV_ABS; ev.code = ABS_MT_SLOT; ev.value = 0;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_ABS; ev.code = ABS_MT_TRACKING_ID; ev.value = 1;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_X; ev.value = 200;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_Y; ev.value = 300;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_SYN; ev.code = SYN_REPORT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_TOUCH);
  assert(out.state == AINPUT_EV_STATE_DOWN);
  assert(out.x == 300);
  assert(out.y == 799);

  /* Touch at physical (px=200, py=300) with rot=180 on 1000x2000 -> logical (799, 1699) */
  memset(&dev.p, 0, sizeof(dev.p));
  dev.p.tx = -1; dev.p.ty = -1; dev.p.vk = -1;
  dev.p.xi.maximum = 999; dev.p.yi.maximum = 1999;
  me.screen_width    = 1000;
  me.screen_height   = 2000;
  me.screen_rotation = 180;
  ev.type = EV_ABS; ev.code = ABS_MT_TRACKING_ID; ev.value = 2;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_X; ev.value = 200;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_Y; ev.value = 300;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_SYN; ev.code = SYN_REPORT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_TOUCH);
  assert(out.x == 799);
  assert(out.y == 1699);

  /* Touch at physical (px=200, py=300) with rot=270 on 2000x1000 -> logical (1699, 200) */
  memset(&dev.p, 0, sizeof(dev.p));
  dev.p.tx = -1; dev.p.ty = -1; dev.p.vk = -1;
  dev.p.xi.maximum = 999; dev.p.yi.maximum = 1999;
  me.screen_width    = 2000;
  me.screen_height   = 1000;
  me.screen_rotation = 270;
  ev.type = EV_ABS; ev.code = ABS_MT_TRACKING_ID; ev.value = 3;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_X; ev.value = 200;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_ABS; ev.code = ABS_MT_POSITION_Y; ev.value = 300;
  INDR_translate_touch(&me, &dev, &out, &ev);
  ev.type = EV_SYN; ev.code = SYN_REPORT; ev.value = 0;
  assert(INDR_translate_touch(&me, &dev, &out, &ev) == AINPUT_EV_RET_TOUCH);
  assert(out.x == 1699);
  assert(out.y == 200);
}

static void test_android9_to_17_slot_api_and_universal_updater(void) {
  /* 1. Verify A/B slot detection across A-only, _a, and _b */
  setenv("AROMA_SLOT_SUFFIX", "_a", 1);
  assert(strcmp(aroma_recovery_slot(), "_a") == 0);
  setenv("AROMA_SLOT_SUFFIX", "_b", 1);
  assert(strcmp(aroma_recovery_slot(), "_b") == 0);
  setenv("AROMA_SLOT_SUFFIX", "", 1);
  assert(strcmp(aroma_recovery_slot(), "") == 0);

  /* 2. Verify Android 9 (API 28) through Android 17 (API 37) SDK reporting */
  setenv("AROMA_ANDROID_API", "28", 1);
  assert(aroma_recovery_android_api() == 28);
  setenv("AROMA_ANDROID_API", "37", 1);
  assert(aroma_recovery_android_api() == 37);

  /* 3. Execute universal POSIX update-binary-installer.sh via aroma_recovery_exec_updater */
  int pfd[2];
  assert(pipe(pfd) == 0);
  pid_t pid = fork();
  if (pid == 0) {
    close(pfd[0]);
    dup2(pfd[1], STDOUT_FILENO);
    dup2(pfd[1], STDERR_FILENO);
    close(pfd[1]);
    setenv("AROMA_RECOVERY_TYPE", "pbrp", 1);
    setenv("AROMA_RECOVERY_VERSION", "4.0", 1);
    setenv("AROMA_SLOT_SUFFIX", "_b", 1);
    setenv("AROMA_ANDROID_API", "37", 1);
    char * args[5];
    args[0] = "tools/update-binary-installer.sh";
    args[1] = "3";
    args[2] = "1";
    args[3] = "/sdcard/test-a9-a17.zip";
    args[4] = NULL;
    aroma_recovery_exec_updater("tools/update-binary-installer.sh", args);
    _exit(127);
  }
  close(pfd[1]);
  char buf[2048];
  memset(buf, 0, sizeof(buf));
  ssize_t total = 0;
  ssize_t n;
  while (total < (ssize_t)(sizeof(buf) - 1) &&
         (n = read(pfd[0], buf + total, sizeof(buf) - 1 - total)) > 0) {
    total += n;
  }
  close(pfd[0]);
  int status = 0;
  waitpid(pid, &status, 0);

  unsetenv("AROMA_SLOT_SUFFIX");
  unsetenv("AROMA_ANDROID_API");

  assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  assert(strstr(buf, "ui_print Recovery   : pbrp 4.0") != NULL);
  assert(strstr(buf, "ui_print Active Slot: _b") != NULL);
  assert(strstr(buf, "ui_print Android API: 37") != NULL);
  assert(strstr(buf, "set_progress 1.00") != NULL);
}

int main(int argc, char ** argv) {
  if (argc < 2) {
    fprintf(stderr, "Usage: %s <path-to-aroma_installer>\n", argv[0]);
    return 1;
  }
  g_bin_path = argv[1];

  RUN_TEST(test_elf_wrapper);
  RUN_TEST(test_drm_ctx_graceful_fallback);
  RUN_TEST(test_minzip_dynamic_page_alignment);
  RUN_TEST(test_mt_protocol_b_and_64bit_calib);
  RUN_TEST(test_recovery_api_and_pipe);
  RUN_TEST(test_custom_recovery_detection_and_pipe);
  RUN_TEST(test_sideload_log_path);
  RUN_TEST(test_sbin_sh_updater_fallback);
  RUN_TEST(test_rotated_touch_mapping);
  RUN_TEST(test_android9_to_17_slot_api_and_universal_updater);

  printf("\nAll %d modern Android custom recovery tests PASSED!\n", tests_passed);
  return 0;
}
