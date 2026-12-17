/* The system's animations switched off (Settings > Accessibility > Remove animations, or Developer options > Animator
   duration scale: off), for app_motion_reduced(): the default of Appearance > Reduce motion. Read through JNI from the
   drawing thread (SDL's, attached to the VM): Settings.Global.getFloat(getContentResolver(), "animator_duration_scale")
 */
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <jni.h>

static jobject resolver;
static jclass global;
static jmethodID getFloat;
static jstring keyName;
static int failed;
static int prepare(JNIEnv *e) {
  if (getFloat)
    return 1;
  if (failed || !e)
    return 0;
  jobject act = (jobject)SDL_AndroidGetActivity();
  jclass ac = act ? (*e)->GetObjectClass(e, act) : NULL;
  jmethodID gr = ac ? (*e)->GetMethodID(e, ac, "getContentResolver", "()Landroid/content/ContentResolver;") : NULL;
  jobject cr = gr ? (*e)->CallObjectMethod(e, act, gr) : NULL;
  jclass g = cr ? (*e)->FindClass(e, "android/provider/Settings$Global") : NULL;
  jmethodID gf =
      g ? (*e)->GetStaticMethodID(e, g, "getFloat", "(Landroid/content/ContentResolver;Ljava/lang/String;F)F") : NULL;
  jstring k = gf ? (*e)->NewStringUTF(e, "animator_duration_scale") : NULL;
  if ((*e)->ExceptionCheck(e))
    (*e)->ExceptionClear(e);
  if (k) {
    resolver = (*e)->NewGlobalRef(e, cr);
    global = (*e)->NewGlobalRef(e, g);
    keyName = (*e)->NewGlobalRef(e, k);
    getFloat = gf;
  } else
    failed = 1; /* (asked once: no answer means animations as usual) */
  if (k)
    (*e)->DeleteLocalRef(e, k);
  if (g)
    (*e)->DeleteLocalRef(e, g);
  if (cr)
    (*e)->DeleteLocalRef(e, cr);
  if (ac)
    (*e)->DeleteLocalRef(e, ac);
  if (act)
    (*e)->DeleteLocalRef(e, act);
  return getFloat != NULL;
}
int plat_reduce_motion(void) {
  JNIEnv *e = (JNIEnv *)SDL_AndroidGetJNIEnv();
  if (!prepare(e))
    return 0;
  jfloat scale = (*e)->CallStaticFloatMethod(e, global, getFloat, resolver, keyName, (jfloat)1);
  if ((*e)->ExceptionCheck(e)) {
    (*e)->ExceptionClear(e);
    return 0;
  }
  return scale == 0;
}
