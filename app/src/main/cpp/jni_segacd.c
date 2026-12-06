// JNI bridge for Mega-CD ports (com.hcode91.pocketgen.ports.SegaCdNative).
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/segacd.h"
#include "touch/tapmenu.h"

#define FN(name) Java_com_hcode91_pocketgen_ports_SegaCdNative_##name

static char last_error[256];

JNIEXPORT jlong JNICALL FN(create)(JNIEnv *env, jclass cls, jstring cue) {
    (void)cls;
    const char *p = (*env)->GetStringUTFChars(env, cue, NULL);
    const char *err = NULL;
    segacd *s = segacd_create(p, &err);
    (*env)->ReleaseStringUTFChars(env, cue, p);
    if (!s) { snprintf(last_error, sizeof last_error, "%s", err ? err : "Could not start the disc"); return 0; }
    return (jlong)(intptr_t)s;
}

JNIEXPORT jstring JNICALL FN(lastError)(JNIEnv *env, jclass cls) {
    (void)cls;
    return (*env)->NewStringUTF(env, last_error);
}

JNIEXPORT jint JNICALL FN(contentCrc)(JNIEnv *env, jclass cls, jlong h) {
    (void)env; (void)cls;
    return (jint)((segacd *)(intptr_t)h)->content_crc;
}

JNIEXPORT jstring JNICALL FN(recompile)(JNIEnv *env, jclass cls, jlong h, jintArray extra) {
    (void)cls;
    segacd *s = (segacd *)(intptr_t)h;
    jsize count = extra ? (*env)->GetArrayLength(env, extra) : 0;
    uint32_t *keys = NULL;
    if (count > 0) {
        keys = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count);
        if (keys) (*env)->GetIntArrayRegion(env, extra, 0, count, (jint *)keys);
        else count = 0;
    }
    int ok = segacd_recompile(s, keys, count);
    free(keys);
    char buf[1300];
    snprintf(buf, sizeof buf, "%s:%s", ok ? "native" : "interp", s->status);
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT jint JNICALL FN(runFrame)(JNIEnv *env, jclass cls, jlong h, jint inputs, jintArray pixels, jshortArray audio) {
    (void)cls;
    segacd *s = (segacd *)(intptr_t)h;
    static uint32_t px[MD_W * MD_H];
    static int16_t snd[MD_MAX_SAMPLES];
    segacd_set_pads(s, (uint32_t)inputs | tm_frame(s), 0);
    int count = segacd_run_frame(s, px, snd);
    jsize cap = (*env)->GetArrayLength(env, audio);
    if (count > cap) count = cap;
    (*env)->SetIntArrayRegion(env, pixels, 0, MD_W * MD_H, (const jint *)px);
    (*env)->SetShortArrayRegion(env, audio, 0, count, (const jshort *)snd);
    return count;
}

JNIEXPORT jintArray JNICALL FN(takeMissed)(JNIEnv *env, jclass cls, jlong h) {
    (void)cls;
    segacd *s = (segacd *)(intptr_t)h;
    uint32_t *buf = (uint32_t *)malloc(sizeof(uint32_t) * 262144);
    int c = buf ? segacd_take_missed(s, buf, 262144) : 0;
    jintArray out = (*env)->NewIntArray(env, c);
    if (c) (*env)->SetIntArrayRegion(env, out, 0, c, (const jint *)buf);
    free(buf);
    return out;
}

JNIEXPORT void JNICALL FN(destroy)(JNIEnv *env, jclass cls, jlong h) {
    (void)env; (void)cls;
    tm_detach((void *)(intptr_t)h);
    segacd_destroy((segacd *)(intptr_t)h);
}

static uint8_t tm_peek_board(void *b, uint32_t a) { return segacd_peek((segacd *)b, a); }

JNIEXPORT jboolean JNICALL FN(setMenus)(JNIEnv *env, jclass cls, jlong h, jstring id) {
    (void)cls;
    const char *s = (*env)->GetStringUTFChars(env, id, NULL);
    int ok = tm_attach((void *)(intptr_t)h, s, tm_peek_board);
    (*env)->ReleaseStringUTFChars(env, id, s);
    return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL FN(touch)(JNIEnv *env, jclass cls, jlong h, jint x, jint y) {
    (void)env; (void)cls;
    tm_tap((void *)(intptr_t)h, x, y);
}
