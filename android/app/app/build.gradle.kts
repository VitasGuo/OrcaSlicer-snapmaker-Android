// Snapmaker Orca for Android: the Compose host of liborcacore.so. The native library and the
// resources.zip asset are staged by android/build-app.sh into android/app/staging before Gradle runs,
// the same "no externalNativeBuild" layout the reference port (LucasCoraca/orcaslicer-android) uses.
plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// Every change ships a new version (see process.md).
val appVersion = "0.2.0"
val staging = rootProject.file("staging")

android {
    namespace = "com.snapmaker.orca.mobile"
    compileSdk = 34
    defaultConfig {
        applicationId = "com.snapmaker.orca.mobile"
        minSdk = 28
        targetSdk = 34
        versionName = appVersion
        versionCode = 2
        ndk { abiFilters += "arm64-v8a" }
    }
    buildTypes {
        // M1 is a testable APK, not a release: the debug build is signed with the debug keystore,
        // which is enough to adb install it.
        getByName("debug") { isMinifyEnabled = false }
        getByName("release") {
            isMinifyEnabled = false
            // Unsigned by design until the port gets a release key.
            signingConfig = signingConfigs.getByName("debug")
        }
    }
    sourceSets {
        getByName("main") {
            jniLibs.srcDir(File(staging, "jni"))
            assets.srcDir(File(staging, "assets"))
        }
    }
    buildFeatures { compose = true }
    // libc++_shared.so and liborcacore.so are loaded from the extracted native library dir.
    packaging { jniLibs { useLegacyPackaging = true } }
    composeOptions { kotlinCompilerExtensionVersion = "1.5.14" }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
}

dependencies {
    implementation(platform("androidx.compose:compose-bom:2024.09.00"))
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.activity:activity-compose:1.9.2")
    implementation("androidx.core:core-ktx:1.13.1")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.8.1")
}
