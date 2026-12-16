plugins {
    id("com.android.application")
}

val repoRoot = rootProject.projectDir.parentFile
val stageRoot = File(repoRoot, "build-android/stage/arm64-v8a")

android {
    namespace = "com.burnermanx.emotionalsense.metro"
    compileSdk = 36

    defaultConfig {
        applicationId = "com.burnermanx.emotionalsense.metro"
        minSdk = 26
        targetSdk = 36
        versionCode = 1
        versionName = "0.1.0"
        ndk {
            abiFilters += "arm64-v8a"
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

    packaging {
        jniLibs {
            useLegacyPackaging = true
            keepDebugSymbols += listOf("**/*.so")
        }
    }

    sourceSets {
        getByName("main") {
            jniLibs.directories.add(File(stageRoot, "jniLibs").absolutePath)
        }
    }
}
