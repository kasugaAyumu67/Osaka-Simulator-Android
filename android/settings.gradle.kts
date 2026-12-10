// Repositories are listed with a public Google-hosted mirror of Maven Central first.
// repo.maven.apache.org rate-limits shared GitHub runner IPs (HTTP 429), which breaks
// dependency resolution for AGP. Gradle falls through to the next repository on miss.
val mavenCentralMirror = "https://maven-central.storage-download.googleapis.com/maven2/"

pluginManagement {
    repositories {
        maven { url = uri(mavenCentralMirror) }
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        maven { url = uri(mavenCentralMirror) }
        google()
        mavenCentral()
    }
}

rootProject.name = "OsakaSimulatorRecomp"
include(":app")
