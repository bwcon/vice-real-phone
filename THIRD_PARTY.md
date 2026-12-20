# Third-party material

The license texts are in the folder `third_party` of the repository. In the zip, they are in the folders `docs` and `vice-phone-link`.

## scrcpy server 5.1

- https://github.com/Genymobile/scrcpy, Copyright (C) 2018 Genymobile, Copyright (C) 2018-2026 Romain Vimont. Apache License 2.0, full text in `third_party/scrcpy/LICENSE`.
- The zip has the file `scrcpy-server-v5.1` from the release of scrcpy, unchanged. It runs on your phone while the link is on. It is not in this repository.
- `src/phone_link.cpp` and `tests/pretend_phone.py` use the video and control format of this server. They are our own code.

## ReShade

- https://github.com/crosire/reshade, Copyright 2014 Patrick Mours. BSD-3-Clause, full text in `third_party/reshade/LICENSE.md`.
- The folder `third_party/reshade/include` has the header files for add-ons, unchanged. ReShade itself is not in this repository or in the zip.

## Dear ImGui

- https://github.com/ocornut/imgui, Copyright (c) 2014-2026 Omar Cornut. MIT License, full text in `third_party/reshade/imgui/LICENSE.txt`.
- Two header files are here, unchanged.

## Saira

- https://github.com/Omnibus-Type/Saira, Copyright 2020 The Saira Project Authors. SIL Open Font License 1.1, full text in `third_party/saira/OFL.txt`.
- The font Saira Condensed SemiBold is inside `vice-real-phone.addon64`, unchanged.

## Facts without code

- The open source of the game runners (GPL-3.0): how they draw and how they read the mouse. No code of them is here.
- FruitBowl (https://github.com/lethaltoast/FruitBowl): its public source shows that the screen of the in-game phone is a separate picture. No code of it is here.
- Android Open Source Project: the format of the call state and the notification list.

## Not included

- adb is a part of the Android SDK Platform-Tools by Google. You download it yourself.
- This repository and the zip have no files of the game.

## Pictures

- `banner.jpg`, `cover.jpg` and `icon.png` were made with AI tools for this mod. The screen of the phone in them is our own drawing.
- `3d.jpg` is a real screenshot of the mod in 3D, one picture for each eye, with the live screen of a real phone. The notification icons are removed.
- `in-game.jpg` is a real screenshot: Chrome shows the page of the Mission Replay mod on the in-game phone. The notification icons are removed.
- `call.jpg` is staged: a part of a screenshot of the game, and a card that the code of the mod drew. The person and the phone in it are invented.
- `pairing.png` is a drawing. Android and Galaxy are names of their owners. This mod has no connection to them.
