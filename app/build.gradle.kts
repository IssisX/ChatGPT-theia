plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}
android {
    namespace = "com.issisx.theiadot"
    compileSdk = 35
    ndkVersion = "27.2.12479018"
    defaultConfig {
        applicationId = "com.issisx.theiadot"
        minSdk = 30
        targetSdk = 35
        versionCode = 10
        versionName = "0.10.0"
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild { cmake { cppFlags += "-std=c++20" } }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures { compose = true }
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" } }
    signingConfigs {
        create("persistent") {
            val key = System.getenv("THEIA_KEYSTORE")
            if (!key.isNullOrBlank()) {
                storeFile = file(key)
                storePassword = System.getenv("THEIA_STORE_PASSWORD")
                keyAlias = "theia"
                keyPassword = System.getenv("THEIA_KEY_PASSWORD")
            }
        }
    }
    buildTypes {
        getByName("release") { if (!System.getenv("THEIA_KEYSTORE").isNullOrBlank()) signingConfig = signingConfigs.getByName("persistent"); isMinifyEnabled = false }
    }
}
kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}
dependencies {
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation(platform("androidx.compose:compose-bom:2025.03.00"))
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
}
