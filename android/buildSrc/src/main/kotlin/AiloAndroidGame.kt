import com.android.build.api.dsl.ApplicationExtension
import com.android.build.api.variant.ApplicationAndroidComponentsExtension
import org.gradle.api.Project
import org.gradle.api.tasks.Exec
import org.gradle.kotlin.dsl.configure
import org.gradle.kotlin.dsl.getByType
import org.gradle.kotlin.dsl.register
import org.gradle.process.CommandLineArgumentProvider
import java.io.File

private const val CMAKE_VERSION = "3.22.1"
private val exeSuffix = if (System.getProperty("os.name").startsWith("Windows")) ".exe" else ""

/**
 * Makes this module the APK of a game: [target] is the game's CMake target, built as lib<target>.so, and [assetsDir] its
 * assets folder relative to the repository, built for Android into the APK.
 */
fun Project.ailoAndroidGame(
    target: String,
    assetsDir: String,
    label: String = "ailo $target",
    applicationId: String = "com.ailo.$target",
) {
    pluginManager.apply("com.android.application")

    val repoDir = rootProject.file("..").canonicalFile
    val hostToolsDir = providers.gradleProperty("ailo.hostToolsDir")
        .getOrElse(File(repoDir, "cmake-build-release/asset_tools").path)
    val python = providers.gradleProperty("ailo.python").getOrElse(findPython())
    val assetBuildDir = layout.buildDirectory.dir("ailo")

    extensions.configure<ApplicationExtension> {
        namespace = applicationId
        compileSdk = 36
        ndkVersion = "30.0.16248370"

        defaultConfig {
            this.applicationId = applicationId
            minSdk = 28
            targetSdk = 36
            versionCode = 1
            versionName = "1.0"
            manifestPlaceholders["libName"] = target
            manifestPlaceholders["label"] = label

            ndk {
                abiFilters += "arm64-v8a"
            }

            externalNativeBuild {
                cmake {
                    arguments += "-DAILO_HOST_TOOLS_DIR=$hostToolsDir"
                    targets += target
                }
            }
        }

        externalNativeBuild {
            cmake {
                path = File(repoDir, "CMakeLists.txt")
                version = CMAKE_VERSION
            }
        }

        sourceSets {
            getByName("main") {
                manifest.srcFile(rootProject.file("AndroidManifest.xml"))
                assets.directories.add(assetBuildDir.get().dir("assets").asFile.path)
            }
        }
    }

    val sdkDirectory = extensions.getByType<ApplicationAndroidComponentsExtension>().sdkComponents.sdkDirectory
    val buildAssets = tasks.register<Exec>("buildAssets") {
        description = "Builds the game's assets for Android."
        val ninja = sdkDirectory.map { it.file("cmake/$CMAKE_VERSION/bin/ninja$exeSuffix").asFile.path }
        val workDir = assetBuildDir.get().asFile

        workingDir(workDir)
        commandLine(
            python, File(repoDir, "build/run.py").path,
            "--source", File(repoDir, assetsDir).path,
            "--config", File(repoDir, "build/config.json").path,
            "--tools-dir", hostToolsDir,
            "--target", "android",
        )
        argumentProviders.add(CommandLineArgumentProvider { listOf("--ninja", ninja.get()) })
        // Ninja decides what is out of date.
        outputs.upToDateWhen { false }
        doFirst { workDir.mkdirs() }
    }

    tasks.named("preBuild") {
        dependsOn(buildAssets)
    }
}

// Skips empty files: Windows' app execution aliases (WindowsApps\python.exe), which Java can't start.
private fun findPython(): String {
    val names = listOf("python3$exeSuffix", "python$exeSuffix")
    for (dir in System.getenv("PATH").orEmpty().split(File.pathSeparator)) {
        for (name in names) {
            val file = File(dir, name)
            if (file.isFile && file.length() > 0) return file.path
        }
    }
    return names[0]
}
