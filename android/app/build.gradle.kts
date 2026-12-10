plugins {
    id("com.android.application")
}

// Updates only install over an existing app when the APK has the same signature and a higher
// versionCode. CI injects both through environment variables; a local build falls back to the
// debug key and versionCode 1.
val releaseKeystorePath: String? = System.getenv("OSAKA_KEYSTORE_PATH")

android {
    namespace = "com.osakasimulator.recomp"
    compileSdk = 34
    ndkVersion = "26.1.10909125"

    defaultConfig {
        applicationId = "com.osakasimulator.recomp"
        minSdk = 26
        targetSdk = 34
        versionCode = System.getenv("OSAKA_VERSION_CODE")?.toIntOrNull() ?: 1
        versionName = System.getenv("OSAKA_VERSION_NAME") ?: "1.0.0"
        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DOSAKA_SDL2_SOURCE_DIR=${rootDir}/third_party/SDL",
                    "-DANDROID_STL=c++_shared",
                    "-DCMAKE_BUILD_TYPE=Release"
                )
            }
        }
    }

    externalNativeBuild {
        cmake {
            // The game's own CMakeLists.txt at the repository root.
            path = file("../../CMakeLists.txt")
            version = "3.22.1"
        }
    }

    signingConfigs {
        if (releaseKeystorePath != null) {
            create("release") {
                storeFile = file(releaseKeystorePath)
                storePassword = System.getenv("OSAKA_KEYSTORE_PASSWORD") ?: ""
                keyAlias = System.getenv("OSAKA_KEY_ALIAS") ?: ""
                keyPassword = System.getenv("OSAKA_KEY_PASSWORD") ?: ""
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            // The persistent release keystore is required for in-place updates. Without it
            // (local builds only) the debug key is used.
            signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
        }
    }

    sourceSets {
        getByName("main") {
            // SDLActivity (Java glue) ships with the SDL2 sources fetched by CI.
            java.srcDirs("src/main/java", "../third_party/SDL/android-project/app/src/main/java")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

tasks.withType<JavaCompile>().configureEach {
    options.encoding = "UTF-8"
}
