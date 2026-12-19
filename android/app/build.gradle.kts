plugins {
    id("com.android.application")
}

android {
    namespace = "com.frictionalgames.nakedpenumbra"
    compileSdk = 36
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "com.frictionalgames.nakedpenumbra"
        minSdk = 28
        targetSdk = 36
        versionCode = 1
        versionName = "1.0.0"

        ndk {
            abiFilters += listOf("arm64-v8a")
        }

        externalNativeBuild {
            cmake {
                val vcpkgPrefix = File(rootProject.projectDir, "vcpkg_installed/arm64-android-release").absolutePath.replace("\\", "/")
                arguments(
                    "-DANDROID_STL=c++_shared",
                    "-DPENUMBRA_ANDROID_VCPKG_PREFIX=$vcpkgPrefix",
                    "-DPENUMBRA_COPY_CORE_ASSETS=OFF",
                    "-DPENUMBRA_COPY_GAME_DATA=OFF"
                )
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("debug")
        }
        debug {
            isDebuggable = true
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = providers.environmentVariable("ANDROID_CMAKE_VERSION").orElse("4.1.2").get()
        }
    }

    packaging {
        jniLibs {
            useLegacyPackaging = false
        }
    }
}
