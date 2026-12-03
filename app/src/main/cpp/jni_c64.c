// JNI bridge for C64 ports (com.hcode91.pocketgen.ports.C64Native).
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/c64.h"

#define FN(name) Java_com_hcode91_pocketgen_ports_C64Native_##name

static char last_error[256];

JNIEXPORT jlong JNICALL FN(create)(JNIEnv *env, jclass cls, jbyteArray image) {
    (void)cls;
    jsize len = (*env)->GetArrayLength(env, image);
    uint8_t *buf = (uint8_t *)malloc((size_t)len);
    if (!buf) { snprintf(last_error, sizeof last_error, "Out of memory"); return 0; }
    (*env)->GetByteArrayRegion(env, image, 0, len, (jbyte *)buf);
    const char *err = NULL;
    c64 *n = c64_create(buf, (uint32_t)len, &err);
    free(buf);
    if (!n) { snprintf(last_error, sizeof last_error, "%s", err ? err : "Could not load the disk"); return 0; }
    c64_reset(n);
    return (jlong)(intptr_t)n;
}

JNIEXPORT jstring JNICALL FN(lastError)(JNIEnv *env, jclass cls) {
    (void)cls;
    return (*env)->NewStringUTF(env, last_error);
}

JNIEXPORT jstring JNICALL FN(recompile)(JNIEnv *env, jclass cls, jlong h, jintArray extra) {
    (void)cls;
    c64 *n = (c64 *)(intptr_t)h;
    jsize count = extra ? (*env)->GetArrayLength(env, extra) : 0;
    uint32_t *keys = NULL;
    if (count > 0) {
        keys = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count);
        if (keys) (*env)->GetIntArrayRegion(env, extra, 0, count, (jint *)keys);
        else count = 0;
    }
    int ok = c64_recompile(n, keys, count, 0);
    free(keys);
    char buf[1300];
    snprintf(buf, sizeof buf, "%s:%s", ok ? "native" : "interp", n->status);
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT jint JNICALL FN(runFrame)(JNIEnv *env, jclass cls, jlong h, jint inputs, jintArray pixels,
                                    jshortArray audio) {
    (void)cls;
    c64 *n = (c64 *)(intptr_t)h;
    static uint32_t px[C64_W * C64_H];
    static int16_t snd[C64_MAX_SAMPLES];
    c64_set_inputs(n, (uint32_t)inputs);
    int count = c64_run_frame(n, px, snd);
    jsize cap = (*env)->GetArrayLength(env, audio);
    if (count > cap) count = cap;
    (*env)->SetIntArrayRegion(env, pixels, 0, C64_W * C64_H, (const jint *)px);
    (*env)->SetShortArrayRegion(env, audio, 0, count, (const jshort *)snd);
    return count;
}

JNIEXPORT jintArray JNICALL FN(takeMissed)(JNIEnv *env, jclass cls, jlong h) {
    (void)cls;
    c64 *n = (c64 *)(intptr_t)h;
    uint32_t *buf = (uint32_t *)malloc(sizeof(uint32_t) * 400000);
    int c = buf ? c64_take_missed(n, buf, 400000) : 0;
    jintArray out = (*env)->NewIntArray(env, c);
    if (c) (*env)->SetIntArrayRegion(env, out, 0, c, (const jint *)buf);
    free(buf);
    return out;
}

JNIEXPORT void JNICALL FN(destroy)(JNIEnv *env, jclass cls, jlong h) {
    (void)env;
    (void)cls;
    c64_destroy((c64 *)(intptr_t)h);
}
