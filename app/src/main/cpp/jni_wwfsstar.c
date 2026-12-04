// JNI bridge for the WWF Superstars port (com.hcode91.pocketgen.ports.WwfSuperstarsNative).
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/wwfsstar.h"
#include "touch/tapmenu.h"

#define FN(name) Java_com_hcode91_pocketgen_ports_WwfSuperstarsNative_##name

static int copy_region(JNIEnv *env, jbyteArray src, uint8_t *dst, size_t size) {
    if (!src) return 0;
    jsize n = (*env)->GetArrayLength(env, src);
    if ((size_t)n != size) return 0;
    (*env)->GetByteArrayRegion(env, src, 0, n, (jbyte *)dst);
    return 1;
}

JNIEXPORT jlong JNICALL FN(create)(JNIEnv *env, jclass cls, jbyteArray maincpu, jbyteArray audiocpu, jbyteArray oki,
                                   jbyteArray fg, jbyteArray sprites, jbyteArray bg) {
    (void)cls;
    wwfsstar *w = wwfsstar_create();
    if (!w) return 0;
    if (!copy_region(env, maincpu, w->maincpu, 0x40000) || !copy_region(env, audiocpu, w->audiocpu, 0x8000) ||
        !copy_region(env, oki, w->oki_rom, 0x40000) || !copy_region(env, fg, w->fgtiles, 0x20000) ||
        !copy_region(env, sprites, w->sprites, 0x200000) || !copy_region(env, bg, w->bgtiles, 0x80000)) {
        wwfsstar_destroy(w);
        return 0;
    }
    wwfsstar_reset(w);
    return (jlong)(intptr_t)w;
}

JNIEXPORT jstring JNICALL FN(recompile)(JNIEnv *env, jclass cls, jlong h, jintArray extra) {
    (void)cls;
    wwfsstar *w = (wwfsstar *)(intptr_t)h;
    jsize n = extra ? (*env)->GetArrayLength(env, extra) : 0;
    uint32_t *keys = NULL;
    if (n > 0) {
        keys = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)n);
        if (keys) (*env)->GetIntArrayRegion(env, extra, 0, n, (jint *)keys);
        else n = 0;
    }
    int ok = wwfsstar_recompile(w, keys, n, 0);
    free(keys);
    char buf[1300];
    snprintf(buf, sizeof buf, "%s:%s", ok ? "native" : "interp", w->status);
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT jint JNICALL FN(runFrame)(JNIEnv *env, jclass cls, jlong h, jint inputs, jintArray pixels, jshortArray audio) {
    (void)cls;
    wwfsstar *w = (wwfsstar *)(intptr_t)h;
    static uint32_t px[WWF_W * WWF_H];
    static int16_t snd[WWF_MAX_SAMPLES];
    wwfsstar_set_inputs(w, (uint32_t)inputs | tm_frame(w));
    int n = wwfsstar_run_frame(w, px, snd);
    (*env)->SetIntArrayRegion(env, pixels, 0, WWF_W * WWF_H, (const jint *)px);
    (*env)->SetShortArrayRegion(env, audio, 0, n, (const jshort *)snd);
    return n;
}

JNIEXPORT jintArray JNICALL FN(takeMissed)(JNIEnv *env, jclass cls, jlong h) {
    (void)cls;
    wwfsstar *w = (wwfsstar *)(intptr_t)h;
    enum { MAX = 160000 };
    uint32_t *buf = (uint32_t *)malloc(sizeof(uint32_t) * MAX);
    int n = buf ? wwfsstar_take_missed(w, buf, MAX) : 0;
    jintArray out = (*env)->NewIntArray(env, n);
    if (n) (*env)->SetIntArrayRegion(env, out, 0, n, (const jint *)buf);
    free(buf);
    return out;
}

JNIEXPORT void JNICALL FN(destroy)(JNIEnv *env, jclass cls, jlong h) {
    (void)env;
    (void)cls;
    tm_detach((void *)(intptr_t)h);
    wwfsstar_destroy((wwfsstar *)(intptr_t)h);
}

static uint8_t tm_peek_board(void *b, uint32_t a) { return wwfsstar_peek((wwfsstar *)b, a); }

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
