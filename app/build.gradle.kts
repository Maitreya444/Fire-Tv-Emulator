import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// Addresses that are only yours. They stay out of Git: put them in local.properties.
//   khel.server=https://…          your room server (see server/README.md), for playing with a friend
//   khel.store=https://…           your store (see store/README.md), and the password you gave it
//   khel.store.password=…
// Without them the app has no online play or no store.
val local = Properties().apply { rootProject.file("local.properties").takeIf { it.exists() }?.inputStream()?.use(::load) }
fun mine(name: String): String = (providers.gradleProperty(name).orNull ?: local.getProperty(name, "")).trim().trimEnd('/')

android {
    namespace = "com.khel.app"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.khel.app"
        minSdk = 25          // Fire OS 6 and newer; your stick runs Fire OS 7 (API 28)
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0"
        buildConfigField("String", "ROOM_SERVER", "\"${mine("khel.server")}\"")
        buildConfigField("String", "STORE", "\"${mine("khel.store")}\"")
        buildConfigField("String", "STORE_PASSWORD", "\"${mine("khel.store.password")}\"")

        ndk {
            // Older Fire TV sticks run 32-bit apps; newer ones are 64-bit.
            abiFilters += listOf("armeabi-v7a", "arm64-v8a")
        }
        externalNativeBuild {
            cmake {
                cppFlags += "-std=c++17"
                // Optimised even in debug builds: without it, frames miss the TV's deadline.
                arguments += listOf(
                    "-DANDROID_STL=c++_shared", "-DKHEL_BUILD_TESTS=OFF", "-DCMAKE_BUILD_TYPE=RelWithDebInfo",
                    // Lets C++ check for functions newer than minSdk with __builtin_available.
                    "-DANDROID_WEAK_API_DEFS=ON",
                )
            }
        }
    }

    buildTypes {
        // The app file for everyone. Your store is only for you, so a release never has it.
        release {
            isMinifyEnabled = false
            // The key of this PC. The same one each time, or a TV refuses to update the app.
            signingConfig = signingConfigs.getByName("debug")
            buildConfigField("String", "STORE", "\"\"")
            buildConfigField("String", "STORE_PASSWORD", "\"\"")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }

    buildFeatures {
        prefab = true  // lets CMake find Oboe from the Gradle package
        buildConfig = true
    }

    packaging {
        jniLibs {
            // Keep .so files as real files on the device, so the engine can
            // dlopen() the emulator cores by path.
            useLegacyPackaging = true
        }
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
    implementation("androidx.leanback:leanback-grid:1.0.0")  // rows and columns made for a D-pad
    implementation("androidx.recyclerview:recyclerview:1.3.2")
    implementation("com.google.oboe:oboe:1.9.3")

    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20240303")  // on a TV it is part of Android
    testImplementation("com.squareup.okhttp3:mockwebserver:4.12.0")
}
