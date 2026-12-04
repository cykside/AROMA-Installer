/*
 * Copyright (C) 2011 Ahmad Amarullah ( http://amarullz.com/ )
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
 * Descriptions:
 * -------------
 * Main executable for AROMA Installer Binary
 *
 */
#include <sys/reboot.h>
#include <linux/reboot.h>
#include <sys/syscall.h>
#include <signal.h>
#include "../aroma.h"
#include "../libs/aroma_recovery.h"

//*
//* GLOBAL UI VARIABLES
//*
static  FILE  * acmd_pipe;
static  int     parent_pid = 0;
static  char    currArgv[2][256];
static  byte    reboot_opt = 0;
static  char    reboot_type[32] = {0};

//*
//* Pass Recovery PIPE
//*
FILE * apipe() {
  return acmd_pipe;
}

//*
//* Init Reboot Request
//*
void a_check_reboot() {
  if (reboot_opt != 0) {
    fprintf(apipe(), "ui_print\n");
    
    if (strcmp(reboot_type, "") == 0) {
      fprintf(apipe(), "ui_print Rebooting...\n");
    }
    else {
      fprintf(apipe(), "ui_print Rebooting (%s)...\n", reboot_type);
    }
    
    fprintf(apipe(), "ui_print\n");
    usleep(2000000);
    sync();
    
    if (strcmp(reboot_type, "") == 0) {
      reboot(RB_AUTOBOOT);
    }
    else if (strcmp(reboot_type, "poweroff") == 0 || strcmp(reboot_type, "shutdown") == 0) {
      reboot(RB_POWER_OFF);
    }
    else {
      // Targeted reboot (recovery, bootloader, fastboot, edl, etc.)
      syscall(__NR_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
              LINUX_REBOOT_CMD_RESTART2, reboot_type);
    }
  }
}

//*
//* Set Reboot Request
//*
void a_reboot(byte rtype, char * type) {
  reboot_opt = rtype;
  snprintf(reboot_type, 32, "%s", type);
}

//*
//* Get Command Argument
//*
char * getArgv(int id) {
  return currArgv[id];
}

//*
//* Show Text Splash
//*
void a_splash(char * spipe) {
  int fd      = atoi(spipe);
  acmd_pipe   = fdopen(fd, "wb");
  setlinebuf(acmd_pipe);
  //#-- Print Info Into Recovery
  fprintf(apipe(), "ui_print\n"
          "ui_print Starting " AROMA_NAME " version " AROMA_VERSION "\n"
          "ui_print\n"
          "ui_print " AROMA_COPY "\n"
          "ui_print\n"
          "ui_print\n"
         );
  usleep(600000);
}

//*
//* Init All Resources
//*
byte a_init_all() {
  //-- Init Graphic (DRM/KMS or FBDEV)
  if (!ag_init()) {
    return 0;
  }
  ui_init();                        //-- Init Event Handler
  return 1;
}

//*
//* Release All Resources
//*
void a_release_all() {
  //-- Release All
  ag_closefonts();  //-- Release Fonts
  LOGS("Font Released\n");
  ev_exit();        //-- Release Input Engine
  LOGS("Input Released\n");
  az_close();       //-- Release Zip Handler
  LOGS("Archive Released\n");
  ag_close();       //-- Release Graph Engine
  LOGS("Graph Released\n");
}


//*
//* AROMA Installer Main Executable
//*
int main(int argc, char ** argv) {
#ifndef _AROMA_NODEBUG
  remove_directory("/tmp/aroma-memory");
  aroma_memory_debug_init();
#endif
  int retval = 1;
  parent_pid = getppid();
  LOGS("Initializing\n");
  //-- Normal Updater Sequences
  setbuf(stdout, NULL);
  setbuf(stderr, NULL);
  //-- Init Temporaty
  remove_directory(AROMA_TMP);
  unlink(AROMA_TMP_S);
  create_directory(AROMA_TMP);
  symlink(AROMA_TMP, AROMA_TMP_S);
  //-- Initializing Header
  printf("Starting " AROMA_NAME " version " AROMA_VERSION "\n"
         "     " AROMA_COPY "\n");
         
  //-- Check Arguments (accept >= 4 for modern Android 10-17 recovery wrappers)
  if (argc < 4) {
    LOGE("Unexpected Number of Arguments (%d)\n", argc);
    return 1;
  }
  
  //-- Check Recovery Updater Binary API Version (1, 2, 3, or 4+)
  char * endptr = NULL;
  long api_ver = strtol(argv[1], &endptr, 10);
  if (endptr == argv[1] || *endptr != '\0' || api_ver < 1) {
    LOGE("Wrong Updater Binary API!!! Expected >= 1, But got %s\n", argv[1]);
    return 2;
  }
  if (api_ver > 4) {
    LOGW("Newer Updater Binary API version %ld detected, continuing in compatibility mode\n", api_ver);
  }
  
  //-- Init Pipe & Show Splash Info
  a_splash(argv[2]);
  
  //-- Mute Parent Thread (unless disabled via AROMA_NO_MUTE_PARENT)
  byte mute_parent = (parent_pid > 1 && getenv("AROMA_NO_MUTE_PARENT") == NULL) ? 1 : 0;
  if (mute_parent) {
    LOGS("Mute Parent\n");
    aroma_memory_parentpid(parent_pid);
    kill(parent_pid, SIGSTOP);
  }
  
  //-- Detect Recovery Environment (Modern Android 9-17 Custom Recovery)
  {
    AROMA_RECOVERY_TYPE rtype = aroma_recovery_detect();
    const char * rname = aroma_recovery_name();
    const char * rver  = aroma_recovery_version();
    const char * rslot = aroma_recovery_slot();
    int          rapi  = aroma_recovery_android_api();
    char         apibuf[16];
    snprintf(apibuf, sizeof(apibuf), "%d", rapi);
    setenv("AROMA_RECOVERY_TYPE", rname, 1);
    setenv("AROMA_RECOVERY_VERSION", rver, 1);
    setenv("AROMA_IS_TWRP", (rtype == AROMA_REC_TWRP || rtype == AROMA_REC_PBRP) ? "1" : "0", 1);
    setenv("AROMA_IS_PBRP", (rtype == AROMA_REC_PBRP) ? "1" : "0", 1);
    setenv("AROMA_SLOT_SUFFIX", rslot, 1);
    if (rapi > 0) {
      setenv("AROMA_ANDROID_API", apibuf, 1);
    }
    LOGS("Detected Recovery: %s%s%s (slot=%s, api=%d)\n",
         rname, rver[0] ? " " : "", rver, rslot[0] ? rslot : "none", rapi);
    fprintf(apipe(), "ui_print Recovery: %s%s%s\n", rname, rver[0] ? " " : "", rver);
  }

  //-- Save to Argument
  LOGS("Saving Arguments\n");
  snprintf(currArgv[0], 255, "%s", argv[1]);
  snprintf(currArgv[1], 255, "%s", argv[3]);
  //-- Init Zip
  LOGS("Open Archive\n");
  
  if (az_init(argv[3])) {
    //-- Initializing All Resources
    LOGS("Initializing Resource\n");
    if (a_init_all()) {
      //-- Starting AROMA Installer UI
      LOGS("Starting Interface\n");
      
      if (aui_start()) {
        fprintf(apipe(), "ui_print " AROMA_NAME " Finished...\nui_print\nui_print\n");
        retval = 0;
      }
      
      //-- Close Graph Thread
      LOGS("Close Graph Thread\n");
      ag_close_thread();
      //-- Wait Until Clean Up
      usleep(200000);
      //-- Release All Resource
      LOGS("Starting Release\n");
      a_release_all();
    }
    else {
      LOGE("Cannot Initialize Display/Input Resources\n");
      fprintf(apipe(), "ui_print Error: Cannot initialize display (DRM/FBDEV)\n");
      az_close();
    }
  }
  else {
    LOGE("Cannot Open Archive\n");
  }
  
  //-- Unmute Parent
  if (mute_parent) {
    LOGS("Unmute Parent\n");
    kill(parent_pid, SIGCONT);
  }
  
  //-- REMOVE AROMA TEMPORARY
  LOGS("Cleanup Temporary\n");
  unlink(AROMA_TMP_S);
  remove_directory(AROMA_TMP);
  //-- Check Reboot Request
  LOGS("Check For Reboot\n");
  a_check_reboot();
  //-- Cleanup PIPE
  LOGS("Closing Recovery Pipe\n");
  fclose(acmd_pipe);
#ifndef _AROMA_NODEBUG
  aroma_dump_malloc();
#endif
  //-- Return Exit Status
  return retval;
}
