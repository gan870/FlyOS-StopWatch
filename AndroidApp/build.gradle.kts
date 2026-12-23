plugins {
    id("com.android.application") version "8.13.0" apply false
    id("org.jetbrains.kotlin.android") version "2.0.21" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.0.21" apply false
}

subprojects {
    val customBuild = System.getenv("FLYWATCH_BUILD_DIR")
    if (!customBuild.isNullOrBlank()) {
        layout.buildDirectory.set(file("$customBuild/${project.name}"))
    }
}
