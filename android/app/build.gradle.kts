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
            val envAbis = providers.environmentVariable("ANDROID_ABIS").orNull
            if (!envAbis.isNullOrBlank()) {
                abiFilters += envAbis.split(",").map { it.trim() }.filter { it.isNotEmpty() }
            } else {
                abiFilters += "arm64-v8a"
                if (File(rootProject.projectDir, "vcpkg_installed/x86_64/x64-android-release").isDirectory ||
                    File(rootProject.projectDir, "vcpkg_installed/x64-android-release").isDirectory) {
                    abiFilters += "x86_64"
                }
            }
        }

        externalNativeBuild {
            cmake {
                val vcpkgRoot = File(rootProject.projectDir, "vcpkg_installed").absolutePath.replace("\\", "/")
                arguments(
                    "-DANDROID_STL=c++_shared",
                    "-DPENUMBRA_ANDROID_VCPKG_ROOT=$vcpkgRoot",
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
