// x86_64 shim: asks the Java runtime to load the ARM64 mod library with the app's own class loader,
// so the emulator's ARM translation handles it. Public Android/JNI calls only run on a separate thread.
#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <string.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "XDBoot", __VA_ARGS__)
static char LIB[512] = "/data/local/tmp/libxdmod.so";
static int bad(JNIEnv* e, const char* w) {
    jthrowable t = (*e)->ExceptionOccurred(e); if (!t) return 0;
    (*e)->ExceptionClear(e); jclass c = (*e)->GetObjectClass(e, t);
    jstring s = (jstring)(*e)->CallObjectMethod(e, t, (*e)->GetMethodID(e, c, "toString", "()Ljava/lang/String;"));
    if (s) { const char* u = (*e)->GetStringUTFChars(e, s, 0); LOG("%s: %s", w, u); }
    return 1;
}
static void* run(void* x) {
    jint (*get)(JavaVM**, jsize, jsize*) = 0; void* h = dlopen("libnativehelper.so", RTLD_NOW); if (h) get = dlsym(h, "JNI_GetCreatedJavaVMs");
    if (!get && (h = dlopen("libart.so", RTLD_NOW))) get = dlsym(h, "JNI_GetCreatedJavaVMs");
    JavaVM* vm = 0; jsize n = 0; if (!get || get(&vm, 1, &n) || !vm) { LOG("no JavaVM"); return 0; }
    JNIEnv* e = 0; if ((*vm)->AttachCurrentThread(vm, &e, 0)) { LOG("attach failed"); return 0; }
    jclass at = (*e)->FindClass(e, "android/app/ActivityThread"); if (bad(e, "ActivityThread")) goto out;
    jobject app = (*e)->CallStaticObjectMethod(e, at, (*e)->GetStaticMethodID(e, at, "currentApplication", "()Landroid/app/Application;")); if (bad(e, "app") || !app) goto out;
    jclass rt = (*e)->FindClass(e, "java/lang/Runtime");
    jobject r = (*e)->CallStaticObjectMethod(e, rt, (*e)->GetStaticMethodID(e, rt, "getRuntime", "()Ljava/lang/Runtime;"));
    jmethodID load0 = (*e)->GetMethodID(e, rt, "load0", "(Ljava/lang/Class;Ljava/lang/String;)V"); if (bad(e, "load0")) goto out;
    (*e)->CallVoidMethod(e, r, load0, (*e)->GetObjectClass(e, app), (*e)->NewStringUTF(e, LIB));
    if (!bad(e, "load")) LOG("mod library loaded");
out:
    (*vm)->DetachCurrentThread(vm); return 0;
}
__attribute__((constructor)) static void init(void) {
    Dl_info di; if (dladdr((void*)init, &di) && di.dli_fname) { const char* sl = strrchr(di.dli_fname, '/'); if (sl && sl - di.dli_fname < 480) { memcpy(LIB, di.dli_fname, sl - di.dli_fname); strcpy(LIB + (sl - di.dli_fname), "/libxdmod.so"); } }
    LOG("mod library: %s", LIB); pthread_t t; pthread_create(&t, 0, run, 0); pthread_detach(t); }
