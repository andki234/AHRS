// SPDX-License-Identifier: GPL-3.0-or-later
// No libraries: only Android itself.
plugins {
    id("com.android.application")
}

android {
    namespace = "org.ahs.display"
    compileSdk {
        version = release(36) {
            minorApiLevel = 1
        }
    }
    defaultConfig {
        applicationId = "org.ahs.display"
        minSdk = 33
        targetSdk = 36
        versionCode = 2
        versionName = "0.2"
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    lint {
        warningsAsErrors = true
        // Newer versions are chosen by hand, and the two texts of the app are English only
        disable += setOf("GradleDependency", "AndroidGradlePluginVersion", "OldTargetApi")
    }
}

kotlin {
    compilerOptions {
        allWarningsAsErrors = true
    }
}
