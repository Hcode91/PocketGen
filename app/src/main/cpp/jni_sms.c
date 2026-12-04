// JNI bridge for Master System ports (com.hcode91.pocketgen.ports.SmsNative).
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/sms.h"
#include "touch/tapmenu.h"

#define FN(name) Java_com_hcode91_pocketgen_ports_SmsNative_##name

static char last_error[256];

JNIEXPORT jlong JNICALL FN(create)(JNIEnv *env, jclass cls, jbyteArray image) {
    (void)cls;
    jsize len = (*env)->GetArrayLength(env, image);
    uint8_t *buf = (uint8_t *)malloc((size_t)len);
    if (!buf) { snprintf(last_error, sizeof last_error, "Out of memory"); return 0; }
    (*env)->GetByteArrayRegion(env, image, 0, len, (jbyte *)buf);
    const char *err = NULL;
    sms *n = sms_create(buf, len, &err);
    free(buf);
    if (!n) { snprintf(last_error, sizeof last_error, "%s", err ? err : "Could not load the cartridge"); return 0; }
    sms_reset(n);
    return (jlong)(intptr_t)n;
}

JNIEXPORT jstring JNICALL FN(lastError)(JNIEnv *env, jclass cls) {
    (void)cls;
    return (*env)->NewStringUTF(env, last_error);
}

JNIEXPORT jstring JNICALL FN(recompile)(JNIEnv *env, jclass cls, jlong h, jintArray extra) {
    (void)cls;
    sms *n = (sms *)(intptr_t)h;
    jsize count = extra ? (*env)->GetArrayLength(env, extra) : 0;
    uint32_t *keys = NULL;
    if (count > 0) {
        keys = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count);
        if (keys) (*env)->GetIntArrayRegion(env, extra, 0, count, (jint *)keys);
        else count = 0;
    }
    int ok = sms_recompile(n, keys, count);
    free(keys);
    char buf[1300];
    snprintf(buf, sizeof buf, "%s:%s", ok ? "native" : "interp", n->status_text);
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT jint JNICALL FN(runFrame)(JNIEnv *env, jclass cls, jlong h, jint inputs, jintArray pixels,
                                    jshortArray audio) {
    (void)cls;
    sms *n = (sms *)(intptr_t)h;
    static uint32_t px[SMS_W * SMS_H];
    static int16_t snd[SMS_MAX_SAMPLES];
    sms_set_inputs(n, (uint8_t)(inputs | (jint)tm_frame(n)));
    int count = sms_run_frame(n, px, snd);
    jsize cap = (*env)->GetArrayLength(env, audio);
    if (count > cap) count = cap;
    (*env)->SetIntArrayRegion(env, pixels, 0, SMS_W * SMS_H, (const jint *)px);
    (*env)->SetShortArrayRegion(env, audio, 0, count, (const jshort *)snd);
    return count;
}

JNIEXPORT jintArray JNICALL FN(takeMissed)(JNIEnv *env, jclass cls, jlong h) {
    (void)cls;
    sms *n = (sms *)(intptr_t)h;
    uint32_t *buf = (uint32_t *)malloc(sizeof(uint32_t) * 32768);
    int c = buf ? sms_take_missed(n, buf, 32768) : 0;
    jintArray out = (*env)->NewIntArray(env, c);
    if (c) (*env)->SetIntArrayRegion(env, out, 0, c, (const jint *)buf);
    free(buf);
    return out;
}

JNIEXPORT void JNICALL FN(destroy)(JNIEnv *env, jclass cls, jlong h) {
    (void)env;
    (void)cls;
    tm_detach((void *)(intptr_t)h);
    sms_destroy((sms *)(intptr_t)h);
}

static uint8_t tm_peek_board(void *b, uint32_t a) { return sms_peek((sms *)b, a); }

// Tap-to-pick menus for the loaded game, by its content id. Returns whether it has any.
JNIEXPORT jboolean JNICALL FN(setMenus)(JNIEnv *env, jclass cls, jlong h, jstring id) {
    (void)cls;
    const char *s = (*env)->GetStringUTFChars(env, id, NULL);
    int ok = tm_attach((void *)(intptr_t)h, s, tm_peek_board);
    (*env)->ReleaseStringUTFChars(env, id, s);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL FN(touch)(JNIEnv *env, jclass cls, jlong h, jint x, jint y) {
    (void)env;
    (void)cls;
    tm_tap((void *)(intptr_t)h, x, y);
}
