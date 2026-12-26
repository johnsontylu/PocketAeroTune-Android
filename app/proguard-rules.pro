# Keep JNI bridge classes & methods intact
-keepclasseswithmembernames class * {
    native <methods>;
}
-keep class com.aerotune.pocket.jni.** { *; }
-keep class com.aerotune.pocket.model.** { *; }
