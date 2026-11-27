# WallWalker Gradle sync notes

## Open the correct folder
In Android Studio choose **File > Open** and select the extracted `WallWalker_AS` folder — the folder that directly contains `settings.gradle`, `build.gradle`, `gradle.properties`, and `app/`. Do not open the ZIP itself or only the `app` folder.

## Required setup
- Android Studio with Android SDK Platform 36 installed.
- Gradle JDK: **JDK 21** (Android Studio: Settings > Build, Execution, Deployment > Build Tools > Gradle > Gradle JDK > Embedded JDK).
- Internet on first sync/build, because Gradle downloads Gradle/Android Gradle Plugin and CMake downloads raylib 5.5 source.
- Install NDK and CMake 3.22.1 if Android Studio prompts you.

## Sync
After opening the folder, choose **File > Sync Project with Gradle Files** if Android Studio does not start syncing automatically. If prompted, trust the project and allow Gradle to download dependencies.

## Important
This archive originally did not contain `gradlew`, `gradlew.bat`, or `gradle/wrapper/gradle-wrapper.jar`. Android Studio can import and sync a project using its Gradle integration, but command-line wrapper launchers require all three wrapper files. The wrapper properties are configured for Gradle 8.14.3; the wrapper JAR is not fabricated here.
