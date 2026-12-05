// JNI bridge for DOS ports (com.hcode91.pocketgen.ports.DosNative).
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/dos.h"
#include "touch/tapmenu.h"

#define FN(name) Java_com_hcode91_pocketgen_ports_DosNative_##name

static char last_error[256];

JNIEXPORT jlong JNICALL FN(create)(JNIEnv *env, jclass cls, jstring root, jstring exe) {
    (void)cls;
    const char *r = (*env)->GetStringUTFChars(env, root, NULL);
    const char *e = (*env)->GetStringUTFChars(env, exe, NULL);
    const char *err = NULL;
    dos *n = dos_create(r, e, &err);
    (*env)->ReleaseStringUTFChars(env, root, r);
    (*env)->ReleaseStringUTFChars(env, exe, e);
    if (!n) { snprintf(last_error, sizeof last_error, "%s", err ? err : "Could not start the game"); return 0; }
    return (jlong)(intptr_t)n;
}

JNIEXPORT jstring JNICALL FN(lastError)(JNIEnv *env, jclass cls) {
    (void)cls;
    return (*env)->NewStringUTF(env, last_error);
}

JNIEXPORT jstring JNICALL FN(recompile)(JNIEnv *env, jclass cls, jlong h, jintArray extra) {
    (void)cls;
    dos *n = (dos *)(intptr_t)h;
    jsize count = extra ? (*env)->GetArrayLength(env, extra) : 0;
    uint32_t *keys = NULL;
    if (count > 0) {
        keys = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)count);
        if (keys) (*env)->GetIntArrayRegion(env, extra, 0, count, (jint *)keys);
        else count = 0;
    }
    int ok = dos_recompile(n, keys, count);
    free(keys);
    char buf[1300];
    snprintf(buf, sizeof buf, "%s:%s", ok ? "native" : "interp", n->status_text);
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT jint JNICALL FN(runFrame)(JNIEnv *env, jclass cls, jlong h, jint inputs, jintArray pixels,
                                    jshortArray audio) {
    (void)cls;
    dos *n = (dos *)(intptr_t)h;
    static uint32_t px[DOS_W * DOS_H];
    static int16_t snd[DOS_MAX_SAMPLES];
    dos_set_inputs(n, (uint32_t)inputs | (n->has_menus ? tm_frame(n) : 0));
    int count = dos_run_frame(n, px, snd);
    jsize cap = (*env)->GetArrayLength(env, audio);
    if (count > cap) count = cap;
    (*env)->SetIntArrayRegion(env, pixels, 0, DOS_W * DOS_H, (const jint *)px);
    (*env)->SetShortArrayRegion(env, audio, 0, count, (const jshort *)snd);
    return count;
}

JNIEXPORT jintArray JNICALL FN(takeMissed)(JNIEnv *env, jclass cls, jlong h) {
    (void)cls;
    dos *n = (dos *)(intptr_t)h;
    uint32_t *buf = (uint32_t *)malloc(sizeof(uint32_t) * 32768);
    int c = buf ? dos_take_missed(n, buf, 32768) : 0;
    jintArray out = (*env)->NewIntArray(env, c);
    if (c) (*env)->SetIntArrayRegion(env, out, 0, c, (const jint *)buf);
    free(buf);
    return out;
}

JNIEXPORT void JNICALL FN(destroy)(JNIEnv *env, jclass cls, jlong h) {
    (void)env;
    (void)cls;
    tm_detach((void *)(intptr_t)h);
    dos_destroy((dos *)(intptr_t)h);
}

// The PC each game expects: cpu 0 = 8088, 1 = 286; speed: multiple of
// 4.77 MHz; dynamic: recompile code as it appears (packed programs);
// joystick: whether one is plugged in; keys: see dos_set_keymap (empty:
// the default). Call before recompile.
JNIEXPORT void JNICALL FN(configure)(JNIEnv *env, jclass cls, jlong h, jint cpu, jint speed, jboolean dynamic,
                                     jboolean joystick, jintArray keys) {
    (void)cls;
    dos *n = (dos *)(intptr_t)h;
    dos_set_cpu(n, cpu);
    dos_set_speed(n, speed);
    dos_set_dynamic_code(n, dynamic);
    dos_set_joystick(n, joystick);
    jsize count = keys ? (*env)->GetArrayLength(env, keys) : 0;
    if (count > 0 && count <= 24) {
        uint32_t k[24];
        (*env)->GetIntArrayRegion(env, keys, 0, count, (jint *)k);
        dos_set_keymap(n, k, count);
    }
}

static uint8_t tm_peek_board(void *b, uint32_t a) { return ((dos *)b)->mem[a & 0xFFFFF]; }

// Tap-to-pick menus for the loaded game, by its content id. Returns whether it has any.
JNIEXPORT jboolean JNICALL FN(setMenus)(JNIEnv *env, jclass cls, jlong h, jstring id) {
    (void)cls;
    const char *s = (*env)->GetStringUTFChars(env, id, NULL);
    dos *n = (dos *)(intptr_t)h;
    n->has_menus = tm_attach(n, s, tm_peek_board);
    (*env)->ReleaseStringUTFChars(env, id, s);
    return n->has_menus ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL FN(touch)(JNIEnv *env, jclass cls, jlong h, jint x, jint y) {
    (void)env; (void)cls;
    dos *n = (dos *)(intptr_t)h;
    if (n->has_menus) tm_tap(n, x, y);
    else dos_touch(n, x, y);
}
