import java.util.Properties

plugins {
    id("com.android.application")
}

// The release signing key lives outside the repository: see android/README.md.
val signing = Properties().apply {
    val f = file(System.getProperty("user.home") + "/.bookr/signing.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}

android {
    namespace = "app.bookr"
    compileSdk = 36

    defaultConfig {
        applicationId = "app.bookr"
        minSdk = 26
        targetSdk = 36
        versionCode = 1900
        versionName = "0.19.0"
    }

    signingConfigs {
        if (signing.getProperty("storeFile") != null) {
            create("release") {
                storeFile = file(signing.getProperty("storeFile"))
                storePassword = signing.getProperty("storePassword")
                keyAlias = signing.getProperty("keyAlias")
                keyPassword = signing.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            if (signing.getProperty("storeFile") != null)
                signingConfig = signingConfigs.getByName("release")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
