// Repositories are listed with a public Google-hosted mirror of Maven Central first.
// repo.maven.apache.org rate-limits shared GitHub runner IPs (HTTP 429), which breaks
// dependency resolution for AGP. Gradle falls through to the next repository on miss.
// The URL is written inline: pluginManagement is evaluated before the rest of this file,
// so a top-level val is not visible inside it.

pluginManagement {
    repositories {
        maven { url = uri("https://maven-central.storage-download.googleapis.com/maven2/") }
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        maven { url = uri("https://maven-central.storage-download.googleapis.com/maven2/") }
        google()
        mavenCentral()
    }
}

rootProject.name = "OsakaSimulatorRecomp"
include(":app")
