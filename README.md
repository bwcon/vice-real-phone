![Real Android Phone Mod](docs/media/banner.jpg)

# Real Android Phone

**Your own Android phone, on the phone in Vice City.** Open the in-game phone, hold **T**, and it shows the live screen of your real phone. Use it with the mouse. Calls and messages ring in the game.

**[⬇ Download](https://github.com/bwcon/vice-real-phone/releases)** · **[Install](#install)** · **[Connect your phone](#connect-your-phone)** · **[Buttons](#buttons)**

🌴 **[Check out my other mods here](https://bwcon.github.io/vcmods/)**

<p align="center"><img src="docs/media/in-game.jpg" width="520" alt="The in-game phone shows Chrome from a real Android phone"></p>

## What it does

- **Live screen:** everything that your phone shows, over USB or Wi-Fi.
- **Control:** tap, drag and scroll with the mouse. Type with the on-screen keyboard of your phone, also with swipes.
- **Calls and messages:** a card and a sound in the game, also while the in-game phone is in the pocket.
- **Safe for missions:** the in-game phone always opens as the phone of the game. You change to your own phone with one button.
- **Private:** one button hides everything at once. Nothing goes to the internet.

![A call rings in the game](docs/media/call.jpg)

### Also in 3D

The phone also works with the [stereoscopic 3D mod](https://bwcon.github.io/vcmods/#stereo-3d), which comes soon. Your phone shows in both eyes, at the right depth, and its text stays readable. The cards for calls and messages show in one eye only for now.

![Chrome on the in-game phone, in 3D side by side: one picture for each eye](docs/media/3d.jpg)

## What you need

- Game build **1.0.2.1** and your **game runner**: the program that runs Vice City on your PC. The mod is tested with one runner until now. If it does not work with yours, please tell me in the [issues](https://github.com/bwcon/vice-real-phone/issues).
- A phone with Android 11 or later. Tested with a Samsung Galaxy S23 Ultra. If you use another phone, please tell me in the [issues](https://github.com/bwcon/vice-real-phone/issues) how it works.
- [ReShade](https://reshade.me) 6.8.0 or later, the version **with full add-on support**.
- `adb`, a free tool by Google. Step 3 of the installation tells you where to get it.

You do not need ViceHook, root, or an app on your phone.

## Install

You do this one time. It takes about 10 minutes.

1. **Find the folder of your game runner.** Start the game and open the Task Manager (Ctrl+Shift+Esc). Right-click the game, and choose "Open file location". Windows shows you the program file. Keep this folder open, and close the game again.
2. **Install ReShade.** If you already have ReShade with add-on support, go to step 3.
   1. Open [reshade.me](https://reshade.me) and download the version "with full add-on support".
   2. Start it, click "Browse" and choose the program file from step 1.
   3. Choose "DirectX 10/11/12". If it asks for effects, skip them.
3. **Get adb.** Download the [SDK Platform-Tools for Windows](https://developer.android.com/tools/releases/platform-tools) from Google and open the zip.
4. **Download** the zip of this mod from [Releases](https://github.com/bwcon/vice-real-phone/releases) and open it.
5. **Copy** `vice-real-phone.addon64` into the folder from step 1.
6. **Copy** the folder `vice-phone-link` to a place that you like, for example your desktop. Put these three files from step 3 in it: `adb.exe`, `AdbWinApi.dll` and `AdbWinUsbApi.dll`.

```
The folder of your game runner
├── (the program file)         (you have this already)
├── dxgi.dll                   <- ReShade makes this in step 2
└── vice-real-phone.addon64    <- copy this

vice-phone-link
├── vice-phone-link.exe        <- from the zip
├── scrcpy-server-v5.1         <- from the zip
├── adb.exe                    <- from Google
├── AdbWinApi.dll              <- from Google
└── AdbWinUsbApi.dll           <- from Google
```

## Connect your phone

### Wi-Fi

The phone and the PC must be in the same network. Use only your own home network.

1. **Turn on the developer options of the phone.** Open Settings, About phone, Software information, and tap "Build number" 7 times. On some phones, "Build number" is directly in About phone.
2. **Start** `vice-phone-link.exe`. If Windows Firewall asks about adb, allow it for private networks.
3. **Pair the phone**, as in this picture:

![Turn on Wireless debugging, tap Pair device with pairing code, and type the code on the PC](docs/media/pairing.png)

4. **Wait for "Linked".** Then start the game.

The next time, turn on Wireless debugging, start the link, and start the game. If the link says that the phone does not know this PC, pair it again.

### USB

1. Turn on the developer options, as in step 1 above. Then turn on "USB debugging" there.
2. Samsung phones: if Auto Blocker is on, turn it off in Settings, Security and privacy. Turn it on again after you play.
3. Unlock the phone, connect the cable, and start `vice-phone-link.exe`.
4. The phone asks if you allow USB debugging. Tap "Allow".

## Use it in the game

1. Open the phone in the game.
2. Hold **T**, or **D-pad up**. Your real phone appears.
3. Move the mouse to move the pointer. Click to tap.
4. Hold **T** again to go back, or close the phone.

### Buttons

Hold means 0.6 seconds.

| Action | Keyboard and mouse | Gamepad |
|---|---|---|
| Your phone, or the phone of the game | Hold T | Hold D-pad up |
| Tap, drag | Left click | |
| Scroll | Wheel | |
| Back | Right click | |
| Mouse for the phone, or for the game | Hold Insert | |
| Answer a call | Hold PgUp | |
| Decline, or hang up | Hold PgDn | |
| Dismiss: silence the ring, but do not hang up | Hold Delete | |
| Hide everything, also calls and messages | End | Press both sticks |

**Choose your own buttons:** open `vice-real-phone.ini` in the folder of the game runner. The mod makes this file at the first start. A choice can be a combination, for example `Decline=DPad Down+B` under `[Gamepad]`. Save the file, and the game uses it at once. The game also gets these buttons, so choose some that do no harm.

### Calls and messages

![The card of a call and the card of a message](docs/media/alerts.png)

The card shows the name of your phone, the app and the person. It never shows the text of a message.

You talk through your real phone, its speaker or its headset. The game does not carry the voice. Do not use this mod for emergency calls.

## Privacy and safety

- The link is off until you start it. When the game closes, the link stops.
- Nothing goes to the internet, and the mod has no account. The picture goes from your phone to your PC only.
- The mod does not save pictures, messages or names. Its log has no names.
- **Recordings and streams show your phone and the names on the cards.** Press **End** before you record, or turn on "Do not disturb" on the phone.
- Debugging gives your PC deep access to your phone. Use it only with your own PC. After you play, turn off "Wireless debugging" or "USB debugging". To remove the PC from the phone, open "Wireless debugging", tap the PC, and tap "Forget".

## Questions

**The link says "No phone yet".** Make sure that Wireless debugging is on and that both devices are in the same network. Unlock the phone. If this does not help, use a cable.

**No pairing question appears.** Keep the pairing code window open on the phone. If nothing appears in 30 seconds, start the link with the addresses that the phone shows. The first one is in the pairing code window, the second one is on the "Wireless debugging" page: `vice-phone-link.exe --pair ADDRESS:PORT --connect ADDRESS:PORT`

**The in-game phone does not change.** Open ReShade in the game with Home, and look for "Vice Real Phone" in the tab "Add-ons". If it is not there, your ReShade has no add-on support, or the file is in the wrong folder.

**An app is black.** Banking apps, protected videos and the PIN screen do not allow a mirror. This is normal.

**A call or a message does not show.** "Do not disturb" and silent notifications on the phone also stop the alerts in the game.

**Text looks blurry while it scrolls.** The upscaler and the frame generation of the game mix several pictures. The text is sharp when it stops.

**Does it work with an iPhone?** No. It needs Android.

**Something is wrong.** Open an [issue](https://github.com/bwcon/vice-real-phone/issues) and add the file `vice-real-phone.log` from the folder of the game runner.

**How do I remove it?** Delete `vice-real-phone.addon64`, `vice-real-phone.ini` and `vice-real-phone.log` from the folder of the game runner, and delete the folder `vice-phone-link`.

## More

<details>
<summary>How it works</summary>

- `vice-phone-link.exe` uses adb to start the scrcpy server on your phone. It receives the video of the screen and puts the newest picture in shared memory.
- `vice-real-phone.addon64` is an add-on for ReShade. It finds the picture of the in-game phone while the game draws it, and copies the picture of your phone over it. It does not read or change the memory of the game, your saves or the story.
- For calls and messages, the phone itself filters its list of notifications. Only the app, the name of the sender and the time go to the PC.

</details>

<details>
<summary>Build it yourself</summary>

1. Install the Visual Studio 2022 Build Tools with C++.
2. Run `build.cmd`. The files are in the folder `build`.
3. Put `scrcpy-server-v5.1` from the [release of scrcpy 5.1](https://github.com/Genymobile/scrcpy/releases/tag/v5.1) in the folder `build`.

`build.cmd test` also runs the self-test with a pretend phone. It needs Python, ffmpeg, and the path of the `dxgi.dll` of ReShade in the variable `RESHADE_DLL`.

`python tests/stage.py` is for screenshots and videos. It shows an invented phone in the real game, and an invented person sends messages and calls. Your real phone takes no part.

</details>

## Thanks

This mod stands on the work of other people:

- **[scrcpy](https://github.com/Genymobile/scrcpy)** by Romain Vimont and Genymobile. Its server sends the screen and receives the touches. Without it, there is no mod.
- **[ReShade](https://github.com/crosire/reshade)** by Patrick Mours (crosire). Its add-on system brings the mod into the game.
- **[Dear ImGui](https://github.com/ocornut/imgui)** by Omar Cornut. It draws the cards on the screen.
- **Everybody who works on the open-source game runners.** They make it possible to play on PC, and their code answered many questions.
- **[FruitBowl](https://github.com/lethaltoast/FruitBowl)** by lethaltoast. It had the idea of a real phone companion before this mod, and it showed that the screen of the in-game phone can be found.
- The **Android Open Source Project**, for adb and its open source code.

## License

GPL-3.0, see [LICENSE](LICENSE). Parts from other projects: [THIRD_PARTY.md](THIRD_PARTY.md). Changes: [CHANGELOG.md](CHANGELOG.md).

This is a fan project. It has no connection to the makers of the game, to Google or to Samsung. The mod contains no game files.
