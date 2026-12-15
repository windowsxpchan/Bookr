# Bookr for Android

The phone app for technicians: Bookr's network ticket view in an app, with
notifications about new repairs and repairs still In progress. Kotlin, no
libraries beyond Android itself; Android 8 (API 26) or later.

- `MainActivity`: shows the network ticket view's pages. Calls, texts, WhatsApp
  and email links open in the phone's own apps.
- `SetupActivity`: the address of Bookr, the password, the technician's name and
  the notification settings, kept on the phone.
- `WatchService`: a foreground service that reads `/api/tickets` every 30 seconds
  and posts the notifications. `BootReceiver` starts it again after a restart.
- `Bookr.kt`: logging on (a POST to `/logon`, as the browser does) and reading the
  ticket list. Logs on again by itself when Bookr has been restarted.

## Building

Needs the Android SDK (platform 36) and a JDK 17 or later, for example the one
that comes with Android Studio. Put the SDK's path in `local.properties`
(`sdk.dir=C:/Users/you/AppData/Local/Android/Sdk`), or open the folder in
Android Studio, then:

```
gradlew assembleRelease
```

The app is in `app/build/outputs/apk/release/`. A release build is signed with
the key named in `%USERPROFILE%\.bookr\signing.properties`:

```
storeFile=C:/Users/you/.bookr/bookr-release.jks
storePassword=...
keyAlias=bookr
keyPassword=...
```

Keep that key safe: phones only take an update signed with the same key as the
app already on them. Without the file, `gradlew assembleDebug` builds a debug copy.
