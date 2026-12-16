# Choosing an Origin build

[Download a release](https://github.com/betterstremio/origin/releases/latest) and match the end of the file name to your device. The test notes below reflect the [project's recorded tests](../README.md#tested-on). They do not certify every release or model.

| Device | Minimum and package | Recorded coverage and limits |
|---|---|---|
| LG TV | webOS 3 · `_arm.ipk` | Tested on 4.4 and LG C1 with 6.5. Other generations, including 3.x, 5.x and 22–26, need confirmation. |
| Android TV or Google TV | Android 7 · `_android-arm64.apk` | Google TV emulator on Android 14. Hardware playback varies with the decoder. |
| Fire TV or older Android box | Android 7 · `_android-armv7.apk` for 32-bit systems | ARM translation tested. Fire TV hardware still needs confirmation. Use `_android.apk` if unsure which CPU build to pick. |
| Android phone or tablet | Android 7 · `_android-phone-beta.apk` | Touch build tested on emulators and a tablet. |
| Windows PC | 64-bit Windows 10 or 11 · `_windows_setup.exe` or `_windows_portable.zip` | Tested on Windows 11 with NVIDIA and software rendering. Intel and AMD graphics need confirmation. |
| Mac | macOS 11 · `_macos-arm64.dmg` for Apple Silicon or `_macos-intel.dmg` for Intel | Beta tested on an M1 Mac with macOS 26. Intel and earlier systems need confirmation. |
| iPhone or iPad | iOS or iPadOS 15 · `_ios.ipa` | Requires personal signing. Verify on the device before relying on playback. |
| Apple TV | tvOS 15 · `_tvos.ipa` | Requires personal signing. Reinstall updates through the signing tool. |
| Samsung TV | Tizen 4 · `_tizen-beta.tpk` | Preview. Hardware testing is pending. See the [Tizen notes](tizen.md). |

## Install and update

- **LG** · Install the IPK in Developer Mode or use the Homebrew Channel. Update through the same channel.
- **Android and Fire TV** · Install the APK for your system. For upgrades, keep the same app variant and install over the existing copy. If the OS asks for permission, check the package source before proceeding.
- **Windows** · Run the installer or extract the portable archive into a writable folder. Close Origin before replacing portable files.
- **Mac** · Open the disk image and copy Origin into Applications. Quit Origin before replacing the app manually.
- **iPhone and iPad** · Sign and install with AltStore, SideStore or Sideloadly. Use the same signing identity for subsequent versions.
- **Apple TV** · Use Xcode's Devices window or a signing tool that supports tvOS.
- **Samsung** · Follow the linked Tizen setup instructions for the appropriate TV generation.

## If an update fails

Keep the existing installation and its data until you have a working replacement. Check free space, CPU type and signing identity. For Android and Windows on 2.1.11 or earlier, follow the [migration instructions](../README.md) through 2.1.12 before moving to 3.x. Avoid clearing the app's data to troubleshoot an update.

If playback or startup still fails, [report the issue](https://github.com/betterstremio/origin/issues) with the model, OS version, Origin version, package suffix and the last action that worked. Leave account details and private stream addresses out of the report.
