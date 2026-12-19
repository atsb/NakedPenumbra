#include <jni.h>
#include <android/log.h>
#include <cstdlib>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "NakedPenumbraJNI", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "NakedPenumbraJNI", __VA_ARGS__)

static std::string JStringToStdString(JNIEnv* env, jstring jstr) {
    if (!jstr) return std::string();
    const char* chars = env->GetStringUTFChars(jstr, nullptr);
    if (!chars) return std::string();
    std::string result(chars);
    env->ReleaseStringUTFChars(jstr, chars);
    return result;
}

static bool FileExistsPath(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

extern "C" {

JNIEXPORT void JNICALL
Java_com_frictionalgames_nakedpenumbra_PenumbraBridge_nativeSetPaths(
    JNIEnv* env,
    jclass,
    jstring jGameDataDir,
    jstring jCoreDir,
    jstring jUserDataDir)
{
    const std::string gameDataDir = JStringToStdString(env, jGameDataDir);
    const std::string coreDir = JStringToStdString(env, jCoreDir);
    const std::string userDataDir = JStringToStdString(env, jUserDataDir);

    if (!gameDataDir.empty()) {
        setenv("PENUMBRA_GAME_DATA_DIR", gameDataDir.c_str(), 1);
        if (chdir(gameDataDir.c_str()) != 0) {
            LOGE("chdir('%s') failed", gameDataDir.c_str());
        } else {
            LOGI("Working directory set to '%s'", gameDataDir.c_str());
        }
    }
    if (!coreDir.empty()) {
        setenv("PENUMBRA_CORE_DIR", coreDir.c_str(), 1);
        LOGI("PENUMBRA_CORE_DIR='%s'", coreDir.c_str());
    }
    if (!userDataDir.empty()) {
        setenv("PENUMBRA_USER_DATA_DIR", userDataDir.c_str(), 1);
        setenv("HOME", userDataDir.c_str(), 1);
        LOGI("PENUMBRA_USER_DATA_DIR='%s'", userDataDir.c_str());
    }
}

JNIEXPORT jboolean JNICALL
Java_com_frictionalgames_nakedpenumbra_PenumbraBridge_nativeHasValidGameData(
    JNIEnv* env,
    jclass,
    jstring jGameDataDir)
{
    const std::string gameDataDir = JStringToStdString(env, jGameDataDir);
    if (gameDataDir.empty()) return JNI_FALSE;

    const bool hasResources = FileExistsPath(gameDataDir + "/resources.cfg");
    const bool hasDefaultCfg =
        FileExistsPath(gameDataDir + "/config/default_settings.cfg") ||
        FileExistsPath(gameDataDir + "/config/default_user_keys.cfg");
    return (hasResources && hasDefaultCfg) ? JNI_TRUE : JNI_FALSE;
}

} // extern "C"
