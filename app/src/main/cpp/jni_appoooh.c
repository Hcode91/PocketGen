// JNI bridge for the Appoooh port (com.hcode91.pocketgen.ports.AppooohNative).
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/appoooh.h"
#include "touch/tapmenu.h"

#define FN(name) Java_com_hcode91_pocketgen_ports_AppooohNative_##name

static int copy_region(JNIEnv *env, jbyteArray src, uint8_t *dst, size_t size) {
    if (!src) return 0;
    jsize n = (*env)->GetArrayLength(env, src);
    if ((size_t)n != size) return 0;
    (*env)->GetByteArrayRegion(env, src, 0, n, (jbyte *)dst);
    return 1;
}

JNIEXPORT jlong JNICALL FN(create)(JNIEnv *env, jclass cls, jbyteArray cpu, jbyteArray gfx1,
                                   jbyteArray gfx2, jbyteArray proms, jbyteArray adpcm) {
    (void)cls;
    appoooh *a = appoooh_create();
    if (!a) return 0;
    if (!copy_region(env, cpu, a->cpu, sizeof a->cpu) || !copy_region(env, gfx1, a->gfx1, sizeof a->gfx1) ||
        !copy_region(env, gfx2, a->gfx2, sizeof a->gfx2) || !copy_region(env, proms, a->proms, sizeof a->proms) ||
        !copy_region(env, adpcm, a->adpcm, sizeof a->adpcm)) {
        appoooh_destroy(a);
        return 0;
    }
    appoooh_reset(a);
    return (jlong)(intptr_t)a;
}

JNIEXPORT jstring JNICALL FN(recompile)(JNIEnv *env, jclass cls, jlong h, jintArray extra) {
    (void)cls;
    appoooh *a = (appoooh *)(intptr_t)h;
    jsize n = extra ? (*env)->GetArrayLength(env, extra) : 0;
    uint32_t *keys = NULL;
    if (n > 0) {
        keys = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)n);
        if (keys) (*env)->GetIntArrayRegion(env, extra, 0, n, (jint *)keys);
        else n = 0;
    }
    int ok = appoooh_recompile(a, keys, n, 0);
    free(keys);
    char buf[1300];
    snprintf(buf, sizeof buf, "%s:%s", ok ? "native" : "interp", a->status);
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT void JNICALL FN(runFrame)(JNIEnv *env, jclass cls, jlong h, jint inputs, jintArray pixels,
                                    jshortArray audio) {
    (void)cls;
    appoooh *a = (appoooh *)(intptr_t)h;
    static uint32_t px[APPOOOH_W * APPOOOH_H];
    static int16_t snd[APPOOOH_SAMPLES_PER_FRAME];
    appoooh_set_inputs(a, (uint32_t)inputs | tm_frame(a));
    appoooh_run_frame(a, px, snd);
    (*env)->SetIntArrayRegion(env, pixels, 0, APPOOOH_W * APPOOOH_H, (const jint *)px);
    (*env)->SetShortArrayRegion(env, audio, 0, APPOOOH_SAMPLES_PER_FRAME, (const jshort *)snd);
}

JNIEXPORT jintArray JNICALL FN(takeMissed)(JNIEnv *env, jclass cls, jlong h) {
    (void)cls;
    appoooh *a = (appoooh *)(intptr_t)h;
    enum { MAX = 65536 };
    uint32_t *buf = (uint32_t *)malloc(sizeof(uint32_t) * MAX);
    int n = buf ? appoooh_take_missed(a, buf, MAX) : 0;
    jintArray out = (*env)->NewIntArray(env, n);
    if (n) (*env)->SetIntArrayRegion(env, out, 0, n, (const jint *)buf);
    free(buf);
    return out;
}

JNIEXPORT jlongArray JNICALL FN(stats)(JNIEnv *env, jclass cls, jlong h) {
    (void)cls;
    appoooh *a = (appoooh *)(intptr_t)h;
    jlong v[4] = {(jlong)a->interp_steps, (jlong)a->translated, (jlong)a->frames, (jlong)a->native_ok};
    jlongArray out = (*env)->NewLongArray(env, 4);
    (*env)->SetLongArrayRegion(env, out, 0, 4, v);
    return out;
}

JNIEXPORT void JNICALL FN(destroy)(JNIEnv *env, jclass cls, jlong h) {
    (void)env;
    (void)cls;
    tm_detach((void *)(intptr_t)h);
    appoooh_destroy((appoooh *)(intptr_t)h);
}

static uint8_t tm_peek_board(void *b, uint32_t a) { return appoooh_peek((appoooh *)b, a); }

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
