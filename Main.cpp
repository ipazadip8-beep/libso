#define _GNU_SOURCE
#include <list>
#include <vector>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string.h>
#include <pthread.h>
#include <thread>
#include <ctime>
#include <cstring>
#include <jni.h>
#include <unistd.h>
#include <fstream>
#include <iostream>
#include <dlfcn.h>
#include <unordered_map>
#include <stdint.h>
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <atomic>
#include <elf.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/system_properties.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/input.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/syscall.h>
#include <sys/ptrace.h>

#include "Includes/Logger.h"
#include "Includes/obfuscate.h"
#include "Includes/Utils.h"
#include "KittyMemory/MemoryPatch.h"
#include "Includes/Macros.h"

// ==================== Global Variables ====================
uintptr_t g_AnogsStart = 0;
uintptr_t g_AnogsEnd = 0;
bool g_ProtectionActive = false;

// ==================== Simple XOR Decryption ====================
std::string Decrypt(std::string data) {
    char key = 0x55;
    for (int i = 0; i < data.size(); i++) {
        data[i] ^= key;
    }
    return data;
}

// ==================== File Hiding Blacklist ====================
const char* s_DangerousPatterns[] = {
    "vbox", "qemu", "nox", "bluestacks", "genyd", "goldfish", "ranchu",
    "ldplayer", "memu", "gameloop", "magisk", "frida", "xposed",
    "supersu", "BstSharedFolder", nullptr
};

bool is_dangerous_path(const char* path) {
    if (path == nullptr) return false;
    for (int i = 0; s_DangerousPatterns[i] != nullptr; i++) {
        if (strcasestr(path, s_DangerousPatterns[i])) {
            return true;
        }
    }
    return false;
}

// ==================== Maps Monitor (محاكاة libgame) ====================
void* MapsMonitorThread(void* arg) {
    while (true) {
        FILE* fp = fopen(OBFUSCATE("/proc/self/maps"), OBFUSCATE("r"));
        if (fp) {
            char line[512];
            while (fgets(line, sizeof(line), fp)) {
                if (strstr(line, OBFUSCATE("libgg.so")) || strstr(line, OBFUSCATE("GameGuardian")) || 
                    strstr(line, OBFUSCATE("frida-agent")) || strstr(line, OBFUSCATE("re.frida")) ||
                    strstr(line, OBFUSCATE("xposed")) || strstr(line, OBFUSCATE("edxposed")) ||
                    strstr(line, OBFUSCATE("lsposed")) || strstr(line, OBFUSCATE("libsandhook")) ||
                    strstr(line, OBFUSCATE("libepic"))) {
                    LOGE(OBFUSCATE("Security: Cheat tool detected in memory! (Warning Only)"));
                    // exit(0); // تم تعطيل الإغلاق لتجنب الكراش حالياً
                }
            }
            fclose(fp);
        }
        sleep(10); // فحص أبطأ قليلاً لتقليل استهلاك الموارد
    }
    return nullptr;
}

// ==================== Anti-Debug Logic ====================
void* AntiDebugThread(void* arg) {
    while (true) {
        // Ptrace check
        if (ptrace(PTRACE_TRACEME, 0, 1, 0) < 0) {
            LOGE(OBFUSCATE("Anti-Debug: Ptrace detected! (Warning Only)"));
            // while(true) usleep(1000000); // تم تعطيل التجميد
        }
        ptrace(PTRACE_DETACH, 0, 1, 0);

        // TracerPid check
        FILE* fp = fopen(OBFUSCATE("/proc/self/status"), OBFUSCATE("r"));
        if (fp) {
            char line[256];
            while (fgets(line, sizeof(line), fp)) {
                if (strncmp(line, OBFUSCATE("TracerPid:"), 10) == 0) {
                    int tid = atoi(&line[10]);
                    if (tid != 0) {
                        LOGE(OBFUSCATE("Anti-Debug: Debugger detected via status (PID: %d)! (Warning Only)"), tid);
                        // while(true) usleep(1000000); // تم تعطيل التجميد
                    }
                    break;
                }
            }
            fclose(fp);
        }

        // Check for common debuggers/cheat tools in running processes (via unix sockets)
        const char* debug_tools[] = {
            OBFUSCATE("gdbserver"), OBFUSCATE("android_server"), 
            OBFUSCATE("frida-server"), OBFUSCATE("lldb-server")
            // تم استبعاد Magisk و SuperSU لأنها لا تعني بالضرورة وجود تصحيح
        };
        
        for (int i = 0; i < 4; i++) {
            FILE* f = fopen(OBFUSCATE("/proc/net/unix"), OBFUSCATE("r"));
            if (f) {
                char buf[256];
                while (fgets(buf, sizeof(buf), f)) {
                    if (strstr(buf, debug_tools[i])) {
                        LOGE(OBFUSCATE("Anti-Debug: Found %s in unix sockets! (Warning Only)"), debug_tools[i]);
                        // exit(0);
                    }
                }
                fclose(f);
            }
        }
        sleep(10);
    }
    return nullptr;
}

// ==================== Device Spoofing ====================
int (*orig_system_property_get)(const char *name, char *value);
int hooked_system_property_get(const char *name, char *value) {
    if (name == nullptr) return 0;
    if (strcmp(name, OBFUSCATE("ro.product.model")) == 0) { strcpy(value, OBFUSCATE("SM-S908B")); return strlen(value); }
    if (strcmp(name, OBFUSCATE("ro.product.brand")) == 0) { strcpy(value, OBFUSCATE("samsung")); return strlen(value); }
    if (strcmp(name, OBFUSCATE("ro.product.manufacturer")) == 0) { strcpy(value, OBFUSCATE("samsung")); return strlen(value); }
    if (strcmp(name, OBFUSCATE("ro.build.product")) == 0) { strcpy(value, OBFUSCATE("S22Ultra")); return strlen(value); }
    if (strcmp(name, OBFUSCATE("ro.product.name")) == 0) { strcpy(value, OBFUSCATE("s908b")); return strlen(value); }
    if (strcmp(name, OBFUSCATE("ro.product.device")) == 0) { strcpy(value, OBFUSCATE("s908b")); return strlen(value); }
    if (strcmp(name, OBFUSCATE("ro.serialno")) == 0) { strcpy(value, OBFUSCATE("R58T30E6E9L")); return strlen(value); }
    if (strcmp(name, OBFUSCATE("ro.boot.serialno")) == 0) { strcpy(value, OBFUSCATE("R58T30E6E9L")); return strlen(value); }
    if (strcmp(name, OBFUSCATE("ro.build.fingerprint")) == 0) {
        strcpy(value, OBFUSCATE("samsung/q2qxxx/q2q:12/SP1A.210812.016/S908BXXU1AVCJ:user/release-keys"));
        return strlen(value);
    }
    if (strcmp(name, OBFUSCATE("ro.hardware")) == 0) { strcpy(value, OBFUSCATE("qcom")); return strlen(value); }
    return orig_system_property_get(name, value);
}

// ==================== Emulator & Cheat File Hiding (Advanced) ====================
int (*orig_open)(const char *pathname, int flags, mode_t mode);
int hooked_open(const char *pathname, int flags, mode_t mode) {
    if (is_dangerous_path(pathname)) {
        LOGI(OBFUSCATE("≡اؤةي╕ Blocked access: %s"), pathname);
        errno = ENOENT; return -1;
    }
    return orig_open(pathname, flags, mode);
}

int (*orig_openat)(int dirfd, const char *pathname, int flags, mode_t mode);
int hooked_openat(int dirfd, const char *pathname, int flags, mode_t mode) {
    if (is_dangerous_path(pathname)) {
        LOGI(OBFUSCATE("≡اؤةي╕ Blocked access: %s"), pathname);
        errno = ENOENT; return -1;
    }
    return orig_openat(dirfd, pathname, flags, mode);
}

int (*orig_access)(const char *pathname, int mode);
int hooked_access(const char *pathname, int mode) {
    if (is_dangerous_path(pathname)) {
        LOGI(OBFUSCATE("≡اؤةي╕ Blocked access: %s"), pathname);
        errno = ENOENT; return -1;
    }
    return orig_access(pathname, mode);
}

int (*orig_stat)(const char *pathname, struct stat *statbuf);
int hooked_stat(const char *pathname, struct stat *statbuf) {
    if (is_dangerous_path(pathname)) {
        LOGI(OBFUSCATE("≡اؤةي╕ Blocked access: %s"), pathname);
        errno = ENOENT; return -1;
    }
    return orig_stat(pathname, statbuf);
}

int (*orig_lstat)(const char *pathname, struct stat *statbuf);
int hooked_lstat(const char *pathname, struct stat *statbuf) {
    if (is_dangerous_path(pathname)) {
        LOGI(OBFUSCATE("≡اؤةي╕ Blocked access: %s"), pathname);
        errno = ENOENT; return -1;
    }
    return orig_lstat(pathname, statbuf);
}

FILE* (*orig_fopen)(const char *pathname, const char *mode);
FILE* hooked_fopen(const char *pathname, const char *mode) {
    if (is_dangerous_path(pathname)) {
        LOGI(OBFUSCATE("≡اؤةي╕ Blocked access: %s"), pathname);
        return nullptr;
    }
    
    // Hide our library from /proc/self/maps if the game tries to read it
    if (strstr(pathname, OBFUSCATE("/proc/self/maps")) || (strstr(pathname, OBFUSCATE("/proc/")) && strstr(pathname, OBFUSCATE("/maps")))) {
        FILE* original_fp = orig_fopen(pathname, mode);
        if (original_fp) {
            char temp_path[] = "/data/local/tmp/.maps_XXXXXX";
            int fd = mkstemp(temp_path);
            if (fd != -1) {
                FILE* temp_fp = fdopen(fd, "w+");
                char line[512];
                while (fgets(line, sizeof(line), original_fp)) {
                    if (!strstr(line, OBFUSCATE("libanogs.so")) && !strstr(line, OBFUSCATE("libAkAudioVisiual.so"))) {
                        fputs(line, temp_fp);
                    }
                }
                fclose(original_fp);
                fseek(temp_fp, 0, SEEK_SET);
                unlink(temp_path);
                return temp_fp;
            }
            return original_fp;
        }
    }
    return orig_fopen(pathname, mode);
}

struct linux_dirent64 {
    uint64_t        d_ino;
    int64_t         d_off;
    unsigned short  d_reclen;
    unsigned char   d_type;
    char            d_name[];
};

int (*orig_getdents64)(unsigned int fd, struct linux_dirent64 *dirp, unsigned int count);
int hooked_getdents64(unsigned int fd, struct linux_dirent64 *dirp, unsigned int count) {
    int ret = orig_getdents64(fd, dirp, count);
    if (ret <= 0) return ret;

    int pos = 0;
    while (pos < ret) {
        struct linux_dirent64 *entry = (struct linux_dirent64 *)((char *)dirp + pos);
        if (is_dangerous_path(entry->d_name)) {
            LOGI(OBFUSCATE("≡اؤةي╕ Blocked access (readdir): %s"), entry->d_name);
            int entry_size = entry->d_reclen;
            int remaining = ret - (pos + entry_size);
            if (remaining > 0) {
                memmove((char *)entry, (char *)entry + entry_size, remaining);
            }
            ret -= entry_size;
            continue;
        }
        pos += entry->d_reclen;
    }
    return ret;
}

struct dirent* (*orig_readdir)(DIR *dirp);
struct dirent* hooked_readdir(DIR *dirp) {
    struct dirent *entry;
    while ((entry = orig_readdir(dirp)) != nullptr) {
        if (!is_dangerous_path(entry->d_name)) {
            return entry;
        }
        LOGI(OBFUSCATE("≡اؤةي╕ Blocked access (readdir): %s"), entry->d_name);
    }
    return nullptr;
}

// ==================== Module Hiding (إخفاء المكتبة من Maps) ====================
// تم تحسينه في هوك fopen لإخفاء المكتبة تلقائياً من /proc/self/maps

// ==================== UE4 Game Patches (أمثلة لباتشات اللعبة) ====================
void ApplyUE4Patches(uintptr_t ue4Base) {
    if (!ue4Base) return;
    
    // تخطي فحص الملفات (File Integrity)
     patchOffset(OBFUSCATE("libUE4.so"), 0x4280A64, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true);
    
		//  patchOffset(OBFUSCATE("libUE4.so"), 0x682B378, OBFUSCATE("00 00 85 43"), true);// ipadview
	  patchOffset(OBFUSCATE("libUE4.so"), 0x4E75908, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true);// Battery Info Spoof
	  patchOffset(OBFUSCATE("libUE4.so"), 0x9234950, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true);// Startup Crash Fix
	
    // تعطيل كشف الطرف الثالث (Third Party Detection)
    // patchOffset(OBFUSCATE("libUE4.so"), 0x1234567, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true);
    
    LOGI(OBFUSCATE("UE4 Game patches applied!"));
}

// ==================== Main Bypass Thread ====================
void* antiban_thread(void* arg) {
    LOGI(OBFUSCATE("Bypass Thread Started..."));

    // 1. استهدف مكتبة libanogs.so (Anticheat)
    LOGI(OBFUSCATE("Waiting for libanogs.so..."));
    while (!isLibraryLoaded(OBFUSCATE("libanogs.so"))) usleep(100000); 
    
    uintptr_t anogsBase = findLibrary(OBFUSCATE("libanogs.so"));
    if (anogsBase > 0) {
        LOGI(OBFUSCATE("libanogs.so found at 0x%lx, applying patches..."), anogsBase);
        
        // --- Integrity & Security Patches ---
        patchOffset(OBFUSCATE("libanogs.so"), 0x132C96, OBFUSCATE("00 20 70 47"), true); //c35 0x132C97
		//patchOffset(OBFUSCATE("libanogs.so"), 0x13A660, OBFUSCATE("00 20 70 47"), true); //c16
        patchOffset(OBFUSCATE("libanogs.so"), 0x189A30, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); 
        patchOffset(OBFUSCATE("libanogs.so"), 0x20A418, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); 
        patchOffset(OBFUSCATE("libanogs.so"), 0x2537D0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); 
        patchOffset(OBFUSCATE("libanogs.so"), 0x3AA750, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); 
        patchOffset(OBFUSCATE("libanogs.so"), 0x3AA610, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); 
		
// ==================== AnoSDK Core Functions ====================


// ==================== Reporting & Data Tracking ====================
patchOffset(OBFUSCATE("libanogs.so"), 0xEF0FE, OBFUSCATE("00 20 70 47"), true); // AnoSDKGetReportData
patchOffset(OBFUSCATE("libanogs.so"), 0xEF9D4, OBFUSCATE("00 20 70 47"), true); // AnoSDKDelReportData
patchOffset(OBFUSCATE("libanogs.so"), 0xF1DF8, OBFUSCATE("00 20 70 47"), true); // AnoSDKGetReportData2
patchOffset(OBFUSCATE("libanogs.so"), 0xF1E3E, OBFUSCATE("00 20 70 47"), true); // AnoSDKGetReportData3
patchOffset(OBFUSCATE("libanogs.so"), 0xF1E84, OBFUSCATE("00 20 70 47"), true); // AnoSDKDelReportData3
patchOffset(OBFUSCATE("libanogs.so"), 0xF2598, OBFUSCATE("00 20 70 47"), true); // AnoSDKGetReportData4
patchOffset(OBFUSCATE("libanogs.so"), 0xF2836, OBFUSCATE("00 20 70 47"), true); // AnoSDKDelReportData4

// ==================== Communication & Control ====================
patchOffset(OBFUSCATE("libanogs.so"), 0xF01F6, OBFUSCATE("00 20 70 47"), true); // AnoSDKOnRecvData
patchOffset(OBFUSCATE("libanogs.so"), 0xF0512, OBFUSCATE("00 20 70 47"), true); // AnoSDKIoctlOld
patchOffset(OBFUSCATE("libanogs.so"), 0xF0EF8, OBFUSCATE("00 20 70 47"), true); // AnoSDKIoctl
patchOffset(OBFUSCATE("libanogs.so"), 0xF2F4A, OBFUSCATE("00 20 70 47"), true); // AnoSDKOnRecvSignature
patchOffset(OBFUSCATE("libanogs.so"), 0xF31F4, OBFUSCATE("00 20 70 47"), true); // AnoSDKRegistInfoListener
patchOffset(OBFUSCATE("libanogs.so"), 0xF3500, OBFUSCATE("00 20 70 47"), true); // AnoSDKForExport
patchOffset(OBFUSCATE("libanogs.so"), 0x3AA700, OBFUSCATE("00 20 70 47"), true); // j_AnoSDKInit
		/////////////////////////////////////////////////////////////////////////////////
	  //  patchOffset(OBFUSCATE("libanogs.so"), 0x189A30, OBFUSCATE("00 20 70 47"), true); //bp
      //  patchOffset(OBFUSCATE("libanogs.so"), 0x1895E2, OBFUSCATE("00 20 70 47"), true); //bp
		//patchOffset(OBFUSCATE("libanogs.so"), 0x1894B0, OBFUSCATE("00 20 70 47"), true); //bp
        patchOffset(OBFUSCATE("libanogs.so"), 0xEF0FE, OBFUSCATE("00 20 70 47"), true);// Prevents Hack Reports
        patchOffset(OBFUSCATE("libanogs.so"), 0xF0EF8, OBFUSCATE("00 20 70 47"), true);// Neutralize SDK Ioctl	
        
		// ==================== AnoSDK & Core Integrity ====================
//patchOffset(OBFUSCATE("libanogs.so"), 0xED3B8, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // AnoSDKInit - تعطيل التهيئة الرئيسية
//patchOffset(OBFUSCATE("libanogs.so"), 0xE3F14, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_E3F14 - جمع معلومات الجهاز
//patchOffset(OBFUSCATE("libanogs.so"), 0x3770BC, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_3770BC - Monitor (مراقبة الذاكرة)
//patchOffset(OBFUSCATE("libanogs.so"), 0x12CAFC, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_12CAFC - فحص التوقيع وسلامة الملفات
//patchOffset(OBFUSCATE("libanogs.so"), 0x32BC58, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_32BC58 - المراقبة المستمرة
//patchOffset(OBFUSCATE("libanogs.so"), 0x1F4708, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_1F4708 - تقارير الأخطاء (Crash Reporting)
//patchOffset(OBFUSCATE("libanogs.so"), 0x1F33EC, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_1F33EC - فحص البيئة (Emulator/Root)
//patchOffset(OBFUSCATE("libanogs.so"), 0x360834, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_360834 - معالجة بيانات السيرفر
//patchOffset(OBFUSCATE("libanogs.so"), 0x361254, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_361254 - تشفير/فك تشفير البيانات
//patchOffset(OBFUSCATE("libanogs.so"), 0x1308F8, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // sub_1308F8 - كشف الـ Hooking (Frida/Xposed)

// ==================== Emulator & Environment ====================
patchOffset(OBFUSCATE("libanogs.so"), 0x3C9770, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // readlink
///patchOffset(OBFUSCATE("libanogs.so"), 0x3C9D40, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // getaddrinfo

// ==================== Root & File Check ====================
patchOffset(OBFUSCATE("libanogs.so"), 0x3C9450, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // access
patchOffset(OBFUSCATE("libanogs.so"), 0x3C9460, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // stat
patchOffset(OBFUSCATE("libanogs.so"), 0x3C94C8, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // fopen
patchOffset(OBFUSCATE("libanogs.so"), 0x3C9840, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // mkdir

// ==================== Anti-Patch & Integrity ====================
patchOffset(OBFUSCATE("libanogs.so"), 0x38AA78, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // bin_patch_cnt
///patchOffset(OBFUSCATE("libanogs.so"), 0x3C95C0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // ptrace - تعطيل الحماية ضد الـ Debugging
patchOffset(OBFUSCATE("libanogs.so"), 0x3C9CF0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // madvise - تعطيل حماية الذاكرة
patchOffset(OBFUSCATE("libanogs.so"), 0xEF0FE, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true);  // AnoSDKGetReportData - منع إرسال التقارير
patchOffset(OBFUSCATE("libanogs.so"), 0xF0EF8, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true);  // AnoSDKIoctl - شل حركة الـ SDK
		
patchOffset(OBFUSCATE("libanogs.so"), 0x3AA610, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // __cxa_atexit
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAAA0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // select
patchOffset(OBFUSCATE("libanogs.so"), 0x3AA930, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // socket
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB0D0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // tolower
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAAD0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // ptrace
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAB90, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // listen
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB170, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // mktime
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB250, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // getaddrinfo
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB2A0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // strcasecmp
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB290, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // __system_property_read
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB280, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // __system_property_find_nth
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAF90, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // isspace
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAC80, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // readlink
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB130, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // strpbrk
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB150, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // strxfrm
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB110, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // strcoll
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB120, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // strncat
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAD50, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // mkdir
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB1C0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // fflush
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB200, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // madvise
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAD70, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // abort
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB270, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // utimensat
patchOffset(OBFUSCATE("libanogs.so"), 0x3AB1F0, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // fileno
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAD90, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // munmap
patchOffset(OBFUSCATE("libanogs.so"), 0x3AAD80, OBFUSCATE("00 00 A0 E3 1E FF 2F E1"), true); // usleep
        LOGI(OBFUSCATE("libanogs.so patches applied successfully!"));
    }

    // 2. استهدف مكتبة libUE4.so (Game Engine)
    LOGI(OBFUSCATE("Waiting for libUE4.so..."));
    while (!isLibraryLoaded(OBFUSCATE("libUE4.so"))) usleep(100000);
    
    uintptr_t ue4Base = findLibrary(OBFUSCATE("libUE4.so"));
    if (ue4Base > 0) {
        LOGI(OBFUSCATE("libUE4.so found at 0x%lx, applying game patches..."), ue4Base);
        ApplyUE4Patches(ue4Base);
    }

    // 3. تطبيق هوكات النظام (System Hooks)
    LOGI(OBFUSCATE("Applying system hooks..."));
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("__system_property_get"), hooked_system_property_get, orig_system_property_get);
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("open"), hooked_open, orig_open);
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("openat"), hooked_openat, orig_openat);
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("access"), hooked_access, orig_access);
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("stat"), hooked_stat, orig_stat);
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("lstat"), hooked_lstat, orig_lstat);
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("fopen"), hooked_fopen, orig_fopen);
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("getdents64"), hooked_getdents64, orig_getdents64);
    HOOKSYM_LIB(OBFUSCATE("libc.so"), OBFUSCATE("readdir"), hooked_readdir, orig_readdir);

    LOGI(OBFUSCATE("All bypasses active. Good luck!"));
    g_ProtectionActive = true; 
    return nullptr;
}

// ==================== Library Constructor ====================
__attribute__((constructor)) void mainload() {
    pthread_t ptid, debug_tid, maps_tid;
    pthread_create(&debug_tid, NULL, AntiDebugThread, NULL);
    pthread_create(&maps_tid, NULL, MapsMonitorThread, NULL);
    pthread_create(&ptid, NULL, antiban_thread, NULL);
}
