# Patches of the downloaded libraries

The patches here are applied to the sources that CMake downloads, by the `PATCH_COMMAND` of the library in
[../dependencies.cmake](../dependencies.cmake), which runs [../apply_patch.cmake](../apply_patch.cmake). Only a
library that is downloaded with git (`GIT_REPOSITORY`) can be patched so. A patch is for a bug of a library that the
game can't work around in its own code, and is dropped once a release of the library fixes it. After a change to a
library's version, check that its patches are still needed.

A build directory that has the unpatched sources of a library applies a new patch when it is configured again. After any
other change, that is, to a patch, to the list of a library's patches (also when one is dropped) or to the version of a
patched library, delete `_deps/NAME-src` and `_deps/NAME-subbuild` in every build directory (`build`, `build-windows`,
`build-sanitize`, `build-tsan`) and configure again. Otherwise the sources may keep the old patch without a message
(always when the patch was dropped, and after any of these changes when the build directory was configured with
`FETCHCONTENT_UPDATES_DISCONNECTED=ON`, which skips the patching of sources that it already has), or configuring may
fail, since CMake carries the changed sources over to the new version. CI needs nothing: its cache of the sources is
keyed on the patches.

A build that takes a library's sources from elsewhere (`FETCHCONTENT_SOURCE_DIR_NAME`) or downloads nothing
(`FETCHCONTENT_FULLY_DISCONNECTED`) doesn't run the `PATCH_COMMAND`, so it builds the sources as they are.

To write a patch, edit the sources in `build/_deps/NAME-src` and save `git diff` from there as a file here. A library's
first patch is named in its `PATCH_COMMAND`. For another one, save only its own changes (`git diff` also shows those
of the patches that are already applied), and run the script once more with a second `COMMAND` after the first. The
patches of a library must not change lines within three lines of each other: the script couldn't tell then that the
first one is already applied, and configuring would fail the second time. Put such changes into one file.

## sdl3-audio-handle-reuse.patch

For SDL 3.4.16; not fixed in 3.4.22 or on SDL's `main` branch as of December 2026. SDL's
[issue 16133](https://github.com/libsdl-org/SDL/issues/16133) reports the same assertion (there, when a PC wakes from
sleep) and plans a fix for SDL 3.6.0: check it when updating SDL.

SDL's audio backends name each device with a handle, which for PipeWire is the id of the device's node. When a device
is removed, SDL only marks it as disconnected (a "zombie") and leaves the rest to the main thread, so the device stays
in SDL's table for a while, and for as long as it is open or the default device. PipeWire gives the id of a removed
node to the next new node at once, so SDL adds a device whose handle is still in the table. Plugging in headphones
does it on sound cards whose speaker and headphones are separate devices: the speaker's node goes and the node of the
headphones comes. Then:

- A debug build of SDL stops in an assertion:
  `Assertion failure at SDL_AddAudioDevice (SDL_audio.c:700): 'SDL_FindPhysicalAudioDeviceByHandle(handle) == NULL'`.
- A release build has two devices with one handle, and a later lookup by the handle, e.g. of the new default device,
  may give the removed one.

The patch makes the lookup by handle skip the disconnected devices, which no backend needs to find again. It also
covers the ALSA backend, whose handles are pointers that can be reused. It doesn't change the PulseAudio backend, which
finds devices by name and index on its own and may take a removed device for the default one when a device comes back
under the same name; its handles are unique, so the assertion can't fail there. SDL has that backend when it is built
with libpulse's headers installed (`libpulse-dev`, as in the release), and uses it only when PipeWire isn't running,
is older than 1.0 or shows no devices.

There is no automated test, since it needs a running PipeWire. To check by hand, run a program that opens the default
audio device with SDL and handles its events, and meanwhile make and remove PipeWire sinks one right after another,
which get the same id (`pw-dump` shows it):

```sh
pw-cli create-node adapter '{ factory.name=support.null-audio-sink node.name=test-1 node.description="Test 1"
    media.class=Audio/Sink object.linger=true audio.position=[FL FR] }'
pw-cli destroy ID_OF_TEST_1; pw-cli create-node adapter '{ ... node.name=test-2 ... }'
pw-cli destroy ID_OF_TEST_2
```

Without the patch, the assertion fails for some of the sinks made right after a removal (for 2 of 3 when tried).
