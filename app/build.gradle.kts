plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.khel.app"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.khel.app"
        minSdk = 25          // Fire OS 6 and newer; your stick runs Fire OS 7 (API 28)
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0"

        ndk {
            // Older Fire TV sticks run 32-bit apps; newer ones are 64-bit.
            abiFilters += listOf("armeabi-v7a", "arm64-v8a")
        }
        externalNativeBuild {
            cmake {
                cppFlags += "-std=c++17"
                arguments += listOf("-DANDROID_STL=c++_shared", "-DKHEL_BUILD_TESTS=OFF")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
}

dependencies {
    implementation("androidx.core:core-ktx:1.13.1")
    implementation("androidx.appcompat:appcompat:1.7.0")
}
